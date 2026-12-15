#include "AbstractStore.hpp"

#include <cstring>

#include "uzlib.h"

// The generated blob and its index. Declared here rather than in a header: nothing else
// may read the compressed text directly, and a header would invite it.
extern "C" {
extern const unsigned char fahrplan_abstract_blob[];
extern const unsigned int fahrplan_abstract_blob_len;
extern const struct FahrplanAbstractRecord {
    unsigned int off;
    unsigned short clen;
    unsigned short rlen;
} fahrplan_abstract_index[];
extern const unsigned int fahrplan_abstract_count;
extern const unsigned int fahrplan_abstract_window_bits;
}

namespace fahrplan {
namespace {

// One decoder for the app. A screen shows one talk at a time and decode happens on the
// GUI task, so a second instance would be a second 5.7 KB of .bss for nothing.
uzlib_uncomp gDecoder;
unsigned char gRing[AbstractStore::kRingBytes];
bool gRingReady = false;

}  // namespace

AbstractStore::Status AbstractStore::decode(const unsigned char* src, std::size_t clen,
                                            std::size_t rlen, char* out, std::size_t cap,
                                            std::size_t* produced) {
    if (produced) *produced = 0;
    if (src == nullptr || out == nullptr || rlen >= cap) return Status::Corrupt;

    // uzlib reads the ring for back-references without checking whether the bytes it
    // reaches have been written yet (the source says so: it declines to track how much of
    // the window is filled). Zeroed once, so a malformed stream leaks zeros rather than
    // whatever else was in RAM.
    if (!gRingReady) {
        std::memset(gRing, 0, sizeof gRing);
        gRingReady = true;
    }

    uzlib_uncompress_init(&gDecoder, gRing, sizeof gRing);
    gDecoder.source = src;
    gDecoder.source_limit = src + clen;
    gDecoder.dest_start = reinterpret_cast<unsigned char*>(out);
    gDecoder.dest = reinterpret_cast<unsigned char*>(out);
    gDecoder.dest_limit = reinterpret_cast<unsigned char*>(out) + cap;

    const int rc = uzlib_uncompress(&gDecoder);
    const std::size_t got =
        static_cast<std::size_t>(gDecoder.dest - gDecoder.dest_start);
    if (produced) *produced = got;

    if (rc == TINF_DICT_ERROR) {
        // The stream wants history older than the ring: the bake used a wider window than
        // kRingBytes. A build defect, said plainly, not folded into "corrupt".
        return Status::WindowMismatch;
    }
    if (rc != TINF_DONE || got != rlen) {
        // Short output is the other half of uzlib's blind spot: a stream can end early and
        // still report TINF_DONE, so the declared length is the check that counts.
        return Status::Corrupt;
    }
    out[got] = '\0';
    return Status::Ok;
}

AbstractStore::Text AbstractStore::text(std::uint16_t talkIdx) {
    Text out;
    if (talkIdx >= fahrplan_abstract_count) {
        out.status = Status::NoSuchTalk;
        return out;
    }

    const FahrplanAbstractRecord& rec = fahrplan_abstract_index[talkIdx];
    if (rec.clen == 0) {
        // A talk the feed had no abstract for. Not a fault.
        out.status = Status::None;
        return out;
    }
    if (rec.off > fahrplan_abstract_blob_len ||
        rec.clen > fahrplan_abstract_blob_len - rec.off ||
        rec.rlen >= kMaxText) {
        out.status = Status::Corrupt;
        return out;
    }

    // One buffer, used by the screen that is open right now. It is not re-entrant, which
    // is deliberate: two screens decoding at once would be two talks on one watch.
    static char buffer[kMaxText];
    std::size_t produced = 0;
    out.status = decode(fahrplan_abstract_blob + rec.off, rec.clen, rec.rlen, buffer,
                        sizeof buffer, &produced);
    if (out.status == Status::Ok) {
        out.data = buffer;
        out.size = produced;
    }
    return out;
}

}  // namespace fahrplan
