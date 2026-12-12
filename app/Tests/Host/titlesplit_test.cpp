// Where a title breaks is a design decision, so it is tested rather than eyeballed.
//
// Every title in this file is a real 40C3 talk (the awkward ones are the reason the splitter
// exists): a colon that separates a label from a title, a spaced dash that separates a claim
// from its explanation, a question mark, and two titles with no boundary at all.

#include "TitleSplit.hpp"

#include <cstdio>
#include <cstring>

namespace {

int gFailures = 0;
int gChecks = 0;

void check(bool ok, const char* what, const char* got, const char* want)
{
    ++gChecks;
    if (!ok) {
        ++gFailures;
        std::printf("  FAIL %s\n    got:  '%s'\n    want: '%s'\n", what, got, want);
    }
}

void expectSplit(const char* title, const char* head, const char* tail)
{
    const fahrplan::TitleParts p = fahrplan::splitTitle(title);
    check(std::strcmp(p.head, head) == 0, title, p.head, head);
    check(std::strcmp(p.tail, tail) == 0, title, p.tail, tail);
}

}  // namespace

int main()
{
    // A colon: the label stays on the headline, the title becomes the subtitle.
    expectSplit("40C3: Opening Ceremony", "40C3:", "Opening Ceremony");

    // A spaced dash: the claim is the headline, the explanation the subtitle.
    expectSplit("KI-Bullshit im Beruf - und was man als Betriebsrat dagegen tun kann",
                "KI-Bullshit im Beruf", "und was man als Betriebsrat dagegen tun kann");

    // The en dash spelling the feed also uses.
    expectSplit("Kaffee, Kuchen, Kalter Krieg \xE2\x80\x93 backen im Bunker",
                "Kaffee, Kuchen, Kalter Krieg", "backen im Bunker");

    // A question mark keeps its place.
    expectSplit("The big lobby hack? EU Digital Omnibus targeting GDPR",
                "The big lobby hack?", "EU Digital Omnibus targeting GDPR");

    // No punctuation, but a phrase boundary: the owner would rather read a break a speaker
    // would pause at ("They Can't" / "Stop the Signal") than one wide blank headline.
    expectSplit("Notes from AI Hell", "Notes from", "AI Hell");
    expectSplit("They Can't Stop the Signal", "They Can't", "Stop the Signal");

    // Without a function word near the middle, nothing is invented.
    expectSplit("Chaos Community Creations", "Chaos Community Creations", "");

    // A short head is refused - "AI:" alone is not a headline, so the width fallback runs.
    expectSplit("AI: was nun", "AI: was nun", "");

    // A title with no spaces at all cannot be broken without cutting a word.
    expectSplit("Supercalifragilistic", "Supercalifragilistic", "");

    // Empty input must not crash or produce garbage.
    expectSplit("", "", "");

    std::printf("Results: %d passed, %d failed, %d total\n",
                gChecks - gFailures, gFailures, gChecks);
    return gFailures == 0 ? 0 : 1;
}
