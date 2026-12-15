// The baked abstracts: the only prose the app has, and the only place a build mistake can
// reach the screen as the wrong talk's text.
//
// The checks are about disagreement, not about compression: a record that inflates to
// exactly the length the index declares, a corpus that fits the buffer it is given, a
// ring that matches the window the bake used, and a damaged stream that is caught rather
// than printed.

#include "AbstractStore.hpp"
#include "TestHarness.hpp"

#include <cstring>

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

using fahrplan::AbstractStore;

TEST(abstracts, the_ring_matches_the_window_the_bake_used) {
    // If the bake widened its window and this ring did not, the failure at run time is
    // TINF_DICT_ERROR on some talk, late and specific. Asserted here instead.
    EXPECT_EQ(AbstractStore::kRingBytes, 1u << fahrplan_abstract_window_bits);
}

TEST(abstracts, every_record_fits_the_buffer) {
    // The store has one buffer, sized for the committed programme. A longer feed must fail
    // this test rather than be cut into a half sentence on the watch.
    for (unsigned i = 0; i < fahrplan_abstract_count; ++i) {
        const FahrplanAbstractRecord& rec = fahrplan_abstract_index[i];
        EXPECT_TRUE(rec.rlen < AbstractStore::kMaxText);
        EXPECT_TRUE(rec.off <= fahrplan_abstract_blob_len);
        EXPECT_TRUE(rec.clen <= fahrplan_abstract_blob_len - rec.off);
    }
}

TEST(abstracts, every_record_inflates_to_its_declared_length) {
    AbstractStore store;
    unsigned ok = 0;
    unsigned empty = 0;
    for (unsigned i = 0; i < fahrplan_abstract_count; ++i) {
        const FahrplanAbstractRecord& rec = fahrplan_abstract_index[i];
        const auto text = store.text(static_cast<unsigned short>(i));
        if (rec.clen == 0) {
            EXPECT_EQ(int(text.status), int(AbstractStore::Status::None));
            ++empty;
            continue;
        }
        // Ok is the only acceptable answer for a non-empty record. A short inflate (uzlib
        // returns TINF_DONE early) would show as Corrupt, which is the point of comparing
        // with the declared length instead of trusting the return code.
        EXPECT_EQ(int(text.status), int(AbstractStore::Status::Ok));
        EXPECT_EQ(text.size, static_cast<std::size_t>(rec.rlen));
        EXPECT_EQ(text.data[text.size], '\0');
        ++ok;
    }
    EXPECT_EQ(ok + empty, static_cast<unsigned>(fahrplan_abstract_count));
    EXPECT_TRUE(ok > 150);  // every talk in the committed feed has one
}

TEST(abstracts, the_first_talk_reads_as_the_feed_wrote_it) {
    // A known string, so "it decoded" cannot mean "it decoded something". The opening
    // ceremony's abstract, as fahrplan.v2.json has it.
    AbstractStore store;
    const auto text = store.text(0);
    EXPECT_EQ(int(text.status), int(AbstractStore::Status::Ok));
    EXPECT_TRUE(std::strncmp(text.data, "Model Citizens", 14) == 0);
}

TEST(abstracts, a_damaged_stream_is_corrupt_not_printed) {
    // Flip the block header of one record and decode the copy. The store must say Corrupt
    // rather than hand the screen a mangled sentence: uzlib can end a damaged stream
    // cleanly, so the declared length is what catches it.
    const unsigned talk = 3;
    const FahrplanAbstractRecord& rec = fahrplan_abstract_index[talk];
    EXPECT_TRUE(rec.clen > 8);
    if (rec.clen <= 8) return;

    static unsigned char copy[AbstractStore::kMaxText];
    std::memcpy(copy, fahrplan_abstract_blob + rec.off, rec.clen);
    copy[0] ^= 0xFF;

    static char out[AbstractStore::kMaxText];
    std::size_t produced = 0;
    const auto status = AbstractStore::decode(copy, rec.clen, rec.rlen, out, sizeof out,
                                              &produced);
    EXPECT_TRUE(status != AbstractStore::Status::Ok);
}

TEST(abstracts, a_declared_length_that_is_wrong_is_corrupt) {
    // The index says rlen; if it were ever wrong by a byte the text would still inflate,
    // and only the comparison catches it. Proving that needs a record whose stated length
    // disagrees with its stream, which is exactly this.
    const unsigned talk = 5;
    const FahrplanAbstractRecord& rec = fahrplan_abstract_index[talk];
    EXPECT_TRUE(rec.clen > 8);
    if (rec.clen <= 8) return;

    static char out[AbstractStore::kMaxText];
    std::size_t produced = 0;
    const auto status = AbstractStore::decode(fahrplan_abstract_blob + rec.off, rec.clen,
                                              rec.rlen + 1u, out, sizeof out, &produced);
    EXPECT_EQ(int(status), int(AbstractStore::Status::Corrupt));
    EXPECT_EQ(produced, static_cast<std::size_t>(rec.rlen));
}

TEST(abstracts, out_of_range_is_its_own_answer) {
    AbstractStore store;
    const auto past = store.text(static_cast<unsigned short>(fahrplan_abstract_count));
    EXPECT_EQ(int(past.status), int(AbstractStore::Status::NoSuchTalk));
}
