// One talk's abstract, deflated at bake time and inflated on demand.
//
// Why this exists: the Detail screen is the only screen with room to say what a talk is
// about, and there is nowhere else for prose to come from. The 216-byte message pool is
// spent (55 header + 144 title + 12 room + 1 track + 4 credit = 216 exactly), so the
// text is compiled in beside the programme - 135,753 bytes of abstract deflated to
// 80,130 (59%), one stream per talk.
//
// One stream per talk, not one for the lot: a single stream is smaller (59.5 KB) but
// reaching talk 200 would mean inflating the 130 KB in front of it. Per talk the worst
// case is one 3,324-byte record.
//
// The text is looked up by the talk's PLACE in the programme, because the bake resolved
// identity when it wrote the file: entry N is talk N. There is no search here, no guid
// and no binary search - a lookup is one array read, and a guid table would cost 16
// bytes a record to re-answer a question already settled.
//
// Storage is static, not stack: one buffer of kMaxText, one 1 KiB ring, one decoder
// struct, all of it in .bss. That RAM is paid whether or not anyone opens a talk (the
// image is loaded into RAM, so .bss is as expensive as code here), and it is paid once
// rather than per call because a decode happens on the GUI task only - one screen, one
// talk at a time.
//
// The failure that matters is a BAKE MISMATCH, and it is reported as its own status
// rather than as "failed": a stream that reaches further back than the ring means the
// text was baked at a wider window than this ring was sized for, which is a build
// problem, not bad data.

#pragma once

#include <cstddef>
#include <cstdint>

namespace fahrplan {

class AbstractStore {
public:
    enum class Status {
        /// The talk's abstract is in the buffer, NUL-terminated.
        Ok,
        /// The programme has no abstract for this talk (the record is empty). Not a
        /// fault: the feed is allowed not to have one, and the screen says so.
        None,
        /// Out of range for this programme.
        NoSuchTalk,
        /// The record did not inflate to the length the index declares. Either the blob
        /// is damaged or the index and the blob disagree.
        Corrupt,
        /// The stream referenced data further back than the ring holds: baked with a
        /// wider window than kRingBytes was sized for.
        WindowMismatch,
    };

    struct Text {
        Status status = Status::None;
        /// NUL-terminated; empty unless status is Ok. Points into the store's buffer,
        /// so it is valid until the next call - which is why a screen decodes once, on
        /// entering a talk, and renders from here while the user scrolls.
        const char* data = "";
        std::size_t size = 0;
    };

    /// Inflate talk @p talkIdx (its place in the programme) into the shared buffer.
    Text text(std::uint16_t talkIdx);

    /// Decode one record from raw bytes into @p out. Public because the blob is const and
    /// shared, so the only way to test what happens to a DAMAGED stream is to hand this a
    /// copy of one. Production reaches it through text(), and nothing else may.
    static Status decode(const unsigned char* src, std::size_t clen, std::size_t rlen,
                         char* out, std::size_t cap, std::size_t* produced);

    /// The largest record in the committed programme is 3,324 bytes (the abstract of the
    /// longest one); 3,360 leaves room for the NUL and for a slightly longer feed. A test
    /// walks the generated index and fails if the bake ever exceeds this.
    static constexpr std::size_t kMaxText = 3360;

    /// Deflate's window, as the bake sizes it: 1 KiB (window bits 10). The bake writes
    /// the bits it used into the generated file; a test asserts they agree.
    static constexpr std::size_t kRingBytes = 1u << 10;
};

}  // namespace fahrplan
