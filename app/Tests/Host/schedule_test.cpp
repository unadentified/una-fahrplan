// Parser tests for the compact schedule format.
//
// These run on the host with no SDK and no watch, which is the point: the whole
// format layer is deliberately SDK-free so the failure modes that matter - a
// truncated file, a bad version, a title full of umlauts - are testable in
// milliseconds instead of only on hardware.

#include "TestHarness.hpp"

#include <cstring>
#include <string>

#include "Schedule.hpp"

using namespace fahrplan;

namespace {

// A small but realistic file: two rooms, three talks, one of them on the second day.
const char* kValid =
    "FAHRPLAN 1\n"
    "CONF 38c3 1735282800 1735603200 Europe/Berlin\n"
    "ROOM 0 Saal 1\n"
    "ROOM 1 Saal GLITCH\n"
    "TRACK 0 CCC\n"
    "TRACK 1 Security\n"
    "TALK 1735300000 60 0 0 SESS1 Opening and welcome\n"
    "TALK 1735303600 45 1 1 SEC42 How to break a smart lock\n"
    "TALK 1735400000 30 0 0 SESS2 Closing\n"
    // The display times, in the bridge's own record type. They follow the talks
    // because the index refers to the talk's position in the TALK sequence.
    "WHEN 0 11:30\n"
    "WHEN 1 12:26\n"
    "WHEN 2 14:06\n";

}  // namespace

TEST(parse, valid_file_loads) {
    Schedule s;
    EXPECT_TRUE(s.parse(kValid, std::strlen(kValid)));
    EXPECT_EQ(s.talkCount(), 3);
    EXPECT_EQ(s.roomCount(), 2);
    EXPECT_EQ(s.trackCount(), 2);
    EXPECT_STR_EQ(s.roomName(0), "Saal 1");
    EXPECT_STR_EQ(s.roomName(1), "Saal GLITCH");
    EXPECT_STR_EQ(s.trackName(1), "Security");
    EXPECT_EQ(s.errors(), 0);
    EXPECT_TRUE(!s.truncated());
}

TEST(parse, conference_fields) {
    Schedule s;
    EXPECT_TRUE(s.parse(kValid, std::strlen(kValid)));
    EXPECT_TRUE(s.conference().present);
    EXPECT_STR_EQ(s.conference().acronym, "38c3");
    EXPECT_STR_EQ(s.conference().tzName, "Europe/Berlin");
    EXPECT_EQ(s.conference().startEpoch, 1735282800);
    EXPECT_EQ(s.conference().endEpoch, 1735603200);
}

TEST(parse, talk_fields_and_end_epoch) {
    Schedule s;
    EXPECT_TRUE(s.parse(kValid, std::strlen(kValid)));
    const Talk& t = s.talk(0);
    EXPECT_EQ(t.startEpoch, 1735300000);
    EXPECT_EQ(t.durationMin, 60);
    EXPECT_EQ(t.roomIdx, 0);
    EXPECT_EQ(t.trackIdx, 0);
    EXPECT_STR_EQ(t.code, "SESS1");
    EXPECT_STR_EQ(t.title, "Opening and welcome");
    // 60 minutes after the start.
    EXPECT_EQ(t.endEpoch(), 1735300000 + 3600);
    EXPECT_TRUE(t.coversEpoch(1735300000));       // inclusive at the start
    EXPECT_TRUE(!t.coversEpoch(1735300000 + 3600));  // exclusive at the end
}

TEST(parse, title_may_contain_spaces) {
    Schedule s;
    EXPECT_TRUE(s.parse(kValid, std::strlen(kValid)));
    EXPECT_STR_EQ(s.talk(1).title, "How to break a smart lock");
}

TEST(parse, missing_header_is_refused) {
    const char* bad = "ROOM 0 Saal 1\nTALK 100 60 0 0 X Hello\n";
    Schedule s;
    EXPECT_TRUE(!s.parse(bad, std::strlen(bad)));
}

TEST(parse, unknown_version_is_refused) {
    // A future format must not be read with today's rules: a plausible-but-wrong
    // programme is worse than none.
    const char* bad = "FAHRPLAN 2\nTALK 100 60 0 0 X Hello\n";
    Schedule s;
    EXPECT_TRUE(!s.parse(bad, std::strlen(bad)));
}

TEST(parse, empty_input_is_refused) {
    Schedule s;
    EXPECT_TRUE(!s.parse("", 0));
    EXPECT_TRUE(!s.parse(nullptr, 10));
}

TEST(parse, header_only_is_valid_and_empty) {
    // A programme with the right banner and no records IS one we understand: the congress
    // has not published its talks yet. This test used to assert the opposite, on the
    // reasoning that nothing usable had been loaded - a defensible rule until the app
    // started shipping its programme compiled in, at which point "nothing yet" became the
    // state every build is in before the feed exists. A parser that cannot express it
    // forces the choice between shipping no programme as an error and shipping another
    // congress's talks as if they were this year's, and both are worse than an empty one.
    //
    // What still fails is a banner we do not know - see unknown_version_is_refused above.
    const char* only = "FAHRPLAN 1\n";
    Schedule s;
    EXPECT_TRUE(s.parse(only, std::strlen(only)));
    EXPECT_EQ(s.talkCount(), 0);
    EXPECT_EQ(s.errors(), 0);
}

TEST(parse, comments_and_blanks_ignored) {
    const char* doc =
        "# written by fahrplan_bridge\n"
        "\n"
        "FAHRPLAN 1\n"
        "# a comment in the middle\n"
        "\n"
        "CONF 38c3 1 2 Europe/Berlin\n"
        "TALK 100 60 0 0 ABC Hello\n";
    Schedule s;
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_EQ(s.talkCount(), 1);
    EXPECT_EQ(s.errors(), 0);
}

TEST(parse, unknown_record_types_are_ignored) {
    // Forward compatibility: a newer bridge may add records. They must not fail the
    // parse, or an old watch would refuse an entire programme over one new field.
    const char* doc =
        "FAHRPLAN 1\n"
        "CONF 38c3 1 2 Europe/Berlin\n"
        "SPEAKER 0 Someone Famous\n"
        "TALK 100 60 0 0 ABC Hello\n";
    Schedule s;
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_EQ(s.talkCount(), 1);
    EXPECT_EQ(s.errors(), 0);
}

TEST(parse, utf8_umlauts_are_folded_to_ascii) {
    // The watch font covers ASCII only, so an umlaut would render as a missing-glyph
    // box. Folding happens at parse time because it is the only place that can be
    // done cheaply and once.
    //
    // The escapes are split across literals on purpose: in C++ `"\xc3\x9cber"` is
    // NOT "Über" - the `\x` escape swallows every following hex digit, so it parses
    // as \x9cbe and is out of range. The compiler warns about it, and the result is
    // a silently different string.
    const char* doc =
        "FAHRPLAN 1\n"
        "CONF 38c3 1 2 Europe/Berlin\n"
        "TALK 100 60 0 0 ABC \xc3\x9c" "ber Sicherheit und Stra\xc3\x9f" "e\n";
    Schedule s;
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_STR_EQ(s.talk(0).title, "Ueber Sicherheit und Strasse");
}

TEST(parse, typographic_punctuation_is_folded) {
    // Curly quotes and dashes are common in feed titles and are not in the font.
    Schedule s;
    const char* doc =
        "FAHRPLAN 1\n"
        "CONF 38c3 1 2 Europe/Berlin\n"
        "TALK 100 60 0 0 ABC \xe2\x80\x9cQuote\xe2\x80\x9d \xe2\x80\x93 dash \xe2\x80\xa6 end\n";
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_STR_EQ(s.talk(0).title, "\"Quote\" - dash ... end");
}

TEST(parse, whitespace_is_collapsed_and_trimmed) {
    Schedule s;
    const char* doc =
        "FAHRPLAN 1\n"
        "CONF 38c3 1 2 Europe/Berlin\n"
        "TALK 100 60 0 0 ABC     too    many      spaces   \n";
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_STR_EQ(s.talk(0).title, "too many spaces");
}

TEST(parse, crlf_line_endings_work) {
    // The bridge writes LF, but a file that has been through Windows tooling or a
    // careless rsync should not silently lose every line.
    Schedule s;
    const char* doc =
        "FAHRPLAN 1\r\n"
        "CONF 38c3 1 2 Europe/Berlin\r\n"
        "TALK 100 60 0 0 ABC Hello there\r\n";
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_EQ(s.talkCount(), 1);
    EXPECT_STR_EQ(s.talk(0).title, "Hello there");
}

TEST(parse, missing_trailing_newline_still_parses_last_line) {
    // A sync interrupted mid-write leaves a final line with no terminator. Dropping
    // it would silently lose the last talk of the congress.
    Schedule s;
    const char* doc =
        "FAHRPLAN 1\n"
        "CONF 38c3 1 2 Europe/Berlin\n"
        "TALK 100 60 0 0 ABC No newline at end";
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_EQ(s.talkCount(), 1);
    EXPECT_STR_EQ(s.talk(0).title, "No newline at end");
}

TEST(parse, malformed_talk_is_counted_and_skipped) {
    Schedule s;
    const char* doc =
        "FAHRPLAN 1\n"
        "CONF 38c3 1 2 Europe/Berlin\n"
        "TALK notanumber 60 0 0 ABC Broken\n"
        "TALK 100 60 0 0 ABC Fine\n";
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_EQ(s.talkCount(), 1);   // the good one still loaded
    EXPECT_EQ(s.errors(), 1);      // and the bad one is reported, not hidden
    EXPECT_STR_EQ(s.talk(0).title, "Fine");
}

TEST(parse, bad_duration_becomes_zero_not_garbage) {
    // Duration is advisory: a talk with a junk duration should still be listed.
    Schedule s;
    const char* doc =
        "FAHRPLAN 1\n"
        "CONF 38c3 1 2 Europe/Berlin\n"
        "TALK 100 nonsense 0 0 ABC Listed anyway\n";
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_EQ(s.talkCount(), 1);
    EXPECT_EQ(s.talk(0).durationMin, 0);
}

TEST(parse, absurd_duration_is_clamped) {
    Schedule s;
    const char* doc =
        "FAHRPLAN 1\n"
        "CONF 38c3 1 2 Europe/Berlin\n"
        "TALK 100 99999 0 0 ABC All week\n";
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_EQ(s.talk(0).durationMin, 0);  // clamped, not 99999
}

TEST(parse, out_of_range_room_and_track_index_become_minus_one) {
    Schedule s;
    const char* doc =
        "FAHRPLAN 1\n"
        "CONF 38c3 1 2 Europe/Berlin\n"
        "TALK 100 60 99 99 ABC Bad indexes\n";
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_EQ(s.talk(0).roomIdx, -1);
    EXPECT_EQ(s.talk(0).trackIdx, -1);
    // roomName/trackName must not read out of bounds for a bad index.
    EXPECT_STR_EQ(s.roomName(-1), "");
    EXPECT_STR_EQ(s.roomName(99), "");
}

TEST(parse, too_many_talks_is_truncated_and_flagged) {
    // Capacity must be enforced, and the caller must be able to tell that the list
    // is incomplete rather than showing a partial programme as if it were whole.
    std::string doc = "FAHRPLAN 1\nCONF 38c3 1 2 Europe/Berlin\n";
    for (int i = 0; i < kMaxTalks + 25; ++i) {
        doc += "TALK " + std::to_string(1000 + i) + " 60 0 0 C Title\n";
    }
    Schedule s;
    EXPECT_TRUE(s.parse(doc.c_str(), doc.size()));
    EXPECT_EQ(s.talkCount(), kMaxTalks);
    EXPECT_TRUE(s.truncated());
}

TEST(parse, too_many_rooms_does_not_run_past_the_array) {
    std::string doc = "FAHRPLAN 1\nCONF 38c3 1 2 Europe/Berlin\n";
    for (int i = 0; i < kMaxRooms + 10; ++i) {
        doc += "ROOM " + std::to_string(i) + " Room\n";
    }
    doc += "TALK 100 60 0 0 ABC Hello\n";
    Schedule s;
    EXPECT_TRUE(s.parse(doc.c_str(), doc.size()));
    EXPECT_EQ(s.roomCount(), kMaxRooms);
    EXPECT_TRUE(s.errors() >= 10);
}

TEST(parse, overlong_title_is_truncated_not_overflowed) {
    std::string longTitle(500, 'x');
    std::string doc = "FAHRPLAN 1\nCONF 38c3 1 2 Europe/Berlin\nTALK 100 60 0 0 ABC " + longTitle + "\n";
    Schedule s;
    EXPECT_TRUE(s.parse(doc.c_str(), doc.size()));
    EXPECT_EQ(static_cast<int>(std::strlen(s.talk(0).title)), kTitleMax);
}

TEST(parse, reparse_clears_previous_state) {
    // The service re-reads the file when the bridge pushes a new one; a stale talk
    // surviving a reparse would show a cancelled session forever.
    Schedule s;
    EXPECT_TRUE(s.parse(kValid, std::strlen(kValid)));
    EXPECT_EQ(s.talkCount(), 3);
    const char* smaller = "FAHRPLAN 1\nCONF 38c3 1 2 Europe/Berlin\nTALK 100 60 0 0 ONE Only one\n";
    EXPECT_TRUE(s.parse(smaller, std::strlen(smaller)));
    EXPECT_EQ(s.talkCount(), 1);
    EXPECT_STR_EQ(s.talk(0).title, "Only one");
}

TEST(parse, talk_index_after) {
    Schedule s;
    EXPECT_TRUE(s.parse(kValid, std::strlen(kValid)));
    EXPECT_EQ(s.talkIndexAfter(0), 0);                 // first talk is soonest
    EXPECT_EQ(s.talkIndexAfter(1735300000), 0);        // inclusive
    EXPECT_EQ(s.talkIndexAfter(1735300001), 1);        // next one along
    EXPECT_EQ(s.talkIndexAfter(1735400001), -1);       // nothing left
}

TEST(parse, when_records_carry_the_display_time) {
    // The list screen shows this string instead of "in 90 min", so it has to arrive
    // attached to the right talk - the index is the only thing tying the two together.
    Schedule s;
    EXPECT_TRUE(s.parse(kValid, std::strlen(kValid)));
    EXPECT_EQ(s.errors(), 0);
    EXPECT_TRUE(s.talk(0).hasWhen());
    EXPECT_STR_EQ(s.talk(0).when, "11:30");
    EXPECT_STR_EQ(s.talk(1).when, "12:26");
    EXPECT_STR_EQ(s.talk(2).when, "14:06");
}

TEST(parse, a_file_without_when_records_has_no_display_times) {
    // The other direction of the compatibility promise: a bridge that predates the
    // record sends none, and the talk must not end up with a fabricated time. The
    // screens fall back to a relative time.
    const char* doc = "FAHRPLAN 1\nTALK 100 60 0 0 ABC One\n";
    Schedule s;
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_EQ(s.errors(), 0);
    EXPECT_TRUE(!s.talk(0).hasWhen());
    EXPECT_STR_EQ(s.talk(0).when, "");
}

TEST(parse, when_for_an_unknown_talk_is_counted_not_guessed) {
    // An index matching no talk is junk, not a forward reference: the bridge emits
    // every WHEN after every TALK, so there is nothing later to refer to.
    const char* doc = "FAHRPLAN 1\nTALK 100 60 0 0 ABC One\nWHEN 3 11:30\n";
    Schedule s;
    EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
    EXPECT_EQ(s.talkCount(), 1);
    EXPECT_EQ(s.errors(), 1);
    EXPECT_TRUE(!s.talk(0).hasWhen());
}

TEST(parse, when_rejects_anything_that_is_not_a_clock_time) {
    // A lenient parse would put junk on screen in the one place the user reads as a
    // time, so the shape is enforced: HH:MM, in range, nothing else.
    const char* docs[] = {
        "FAHRPLAN 1\nTALK 100 60 0 0 ABC One\nWHEN 0 24:00\n",
        "FAHRPLAN 1\nTALK 100 60 0 0 ABC One\nWHEN 0 11:60\n",
        "FAHRPLAN 1\nTALK 100 60 0 0 ABC One\nWHEN 0 1130\n",
        "FAHRPLAN 1\nTALK 100 60 0 0 ABC One\nWHEN 0 1a:30\n",
        "FAHRPLAN 1\nTALK 100 60 0 0 ABC One\nWHEN 0 -1:30\n",
        "FAHRPLAN 1\nTALK 100 60 0 0 ABC One\nWHEN 0\n",
    };
    for (const char* doc : docs) {
        Schedule s;
        EXPECT_TRUE(s.parse(doc, std::strlen(doc)));
        EXPECT_EQ(s.errors(), 1);
        EXPECT_TRUE(!s.talk(0).hasWhen());
    }
}

TEST(parse, when_minutes_is_the_compact_form_the_message_carries) {
    // The GUI message has room for minutes and not for text, so the conversion has to
    // be exact - including the two digits of a leading zero hour and minute.
    Schedule s;
    EXPECT_TRUE(s.parse(kValid, std::strlen(kValid)));
    EXPECT_EQ(s.talk(0).whenMinutes(), 11 * 60 + 30);
    EXPECT_EQ(s.talk(1).whenMinutes(), 12 * 60 + 26);
    EXPECT_EQ(s.talk(2).whenMinutes(), 14 * 60 + 6);

    const char* midnight = "FAHRPLAN 1\nTALK 100 60 0 0 ABC One\nWHEN 0 00:00\n";
    Schedule m;
    EXPECT_TRUE(m.parse(midnight, std::strlen(midnight)));
    EXPECT_EQ(m.talk(0).whenMinutes(), 0);   // midnight is a time, not "no time"

    const char* none = "FAHRPLAN 1\nTALK 100 60 0 0 ABC One\n";
    Schedule n;
    EXPECT_TRUE(n.parse(none, std::strlen(none)));
    EXPECT_EQ(n.talk(0).whenMinutes(), -1);
}

TEST(parse, when_survives_a_reparse_and_does_not_leak) {
    // A stale display time on a reloaded schedule would show yesterday's clock time
    // against today's talk, so the reparse has to clear it like everything else.
    Schedule s;
    EXPECT_TRUE(s.parse(kValid, std::strlen(kValid)));
    EXPECT_STR_EQ(s.talk(0).when, "11:30");
    const char* smaller = "FAHRPLAN 1\nTALK 100 60 0 0 ONE Only one\n";
    EXPECT_TRUE(s.parse(smaller, std::strlen(smaller)));
    EXPECT_EQ(s.talkCount(), 1);
    EXPECT_TRUE(!s.talk(0).hasWhen());
}
