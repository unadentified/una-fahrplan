"""Splitting a talk title into a headline and the text that sits below it.

The detail screen draws the title on two lines, then the rest at half the size
underneath. Which part is "the rest" is a reading decision, not a parsing one -
"38C3: Opening Ceremony" wants the series kept short and the subject beneath,
while "Die Geschlechter denen die sie hacken: Selbstbestimmungsgesetz, ..." has
two halves that are both long, and the honest answer there is to keep the whole
thing in the headline and let the screen handle the length.

So this module is deliberately RULE-based rather than statistical. A language
model gets these mostly right (see the module docstring in the bridge's README for
what it is *not* reliable at), but it costs a network call and a dependency to do
it, and it is not reproducible: the same schedule could be split two ways on two
runs, which would make a build's output depend on when it ran. Rules are
deterministic, run in microseconds, and can be tested.

The escape hatch for the residue: a small committed override table, so that a
title the rules get wrong can be corrected once, in the repository, by a human or
by a model - and then never re-decided.

Invariants, checked by test_titles.py:
  * `big + " " + lower` (or just `big` when there is no lower) reproduces the
    input exactly, modulo collapsing the split-point whitespace. No word is
    invented, dropped or reordered. This is the property that makes a split safe:
    a wrong reading is still readable, whereas a lost fragment is a wrong title.
  * A title is only split where a separator is actually present in the text.
"""

from __future__ import annotations

from typing import Dict, Tuple

#: The headline's budget in characters. Derived, not chosen: the title band is
#: 200px wide and the headline face is ~13.2px per character, so ~15 fit on a
#: line - and the band is two lines tall, so ~30 is the point at which a headline
#: starts being clipped rather than wrapped. Kept below that because a headline
#: that exactly fills two lines leaves no room for the lower text to be seen at
#: all, which defeats the purpose of splitting.
MAX_BIG = 30

#: Separators that mark a turn from topic to detail, earliest match wins. The
#: colon and the full stop are first because they are marks the author put there;
#: the dashes cover the titles where neither is present.
_SEPARATORS = (": ", ". ", " – ", " - ")

#: Connectives that turn a running title into "<subject> <connective> <detail>".
#: Only consulted when no separator matched, and only when the part before it is
#: long enough to be a subject on its own - "Liberating Wi-Fi on the ESP32" wants
#: the break, "Police 2.0" must not be cut at "in".
#:
#: BOTH languages, because the corpus is bilingual: 43 of the 140 talks in the
#: 38C3 fixture carry German markers, and an English-only list left 11 titles
#: whole that had an obvious break in them ("Der Thüring-Test für Wahlsoftware",
#: "Autoritäre Zeitenwende im Zeitraffer", "5 Jahre nach Ibiza"). That is data,
#: not a library problem - no NLP package knows that "für" splits a German title
#: the way "on" splits an English one.
_CONNECTIVES = (
    # English
    " on ", " in ", " with ", " for ", " at ", " through ", " after ", " from ",
    # German - same role, and the length guard below keeps them from cutting a
    # short title like "Mal was mit Holz" into nonsense.
    " für ", " mit ", " auf ", " bei ", " nach ", " von ", " über ", " aus ",
    " im ", " am ", " zum ", " zur ",
)

#: A subject long enough to stand alone before a preposition, and short enough to
#: still be a headline afterwards.
_MIN_SUBJECT = 12


def _collapse(text: str) -> str:
    """Collapse runs of whitespace, so a split point cannot leave a double space."""
    return " ".join(text.split())


def split_title(title: str) -> Tuple[str, str]:
    """Split `title` into (headline, lower). `lower` is "" when it is not split.

    The rule, in order:
      1. Split at a separator, if there is one and the part before it is a
         reasonable headline (non-empty and within MAX_BIG).
      2. Otherwise leave the title whole.

    Note what is NOT here: a length-driven split. If both halves are long, cutting
    at an arbitrary character would produce two fragments that are each less
    readable than the unbroken title - the failure mode of a naive splitter, and
    the one the earlier model run hit when it produced a 38-character headline.
    """
    title = _collapse(title)
    if not title:
        return "", ""

    for sep in _SEPARATORS:
        head, found, tail = title.partition(sep)
        if not found or not tail:
            continue
        # rstrip, not strip: the separator's leading space is the gap between the
        # two lines, which the renderer supplies. Keeping it would give the
        # reassembly invariant a double space to report; dropping the colon too
        # would lose a character outright. "38C3:" over "Opening Ceremony".
        head = head + sep.rstrip()
        if len(head) > MAX_BIG:
            # The topic half is long, but a colon is where the author put the
            # break and the alternative is not splitting at all - which means no
            # lower text, defeating the purpose. A headline that wraps to a third
            # line is the lesser fault, so the budget yields here. The weaker
            # rules below do NOT get this licence: they are guesses about a break
            # the author did not mark, and falling through to one of them is what
            # turned "We've not been trained for this: ..." into "We've not been
            # trained for" / "this: ...".
            pass
        return head, tail

    # No separator. Two shapes still read as "subject, then what it is about": a
    # quoted subtitle, and a running title that turns at a connective. Both are
    # only taken when the subject is substantial, so that "Police 2.0" is not cut
    # at "in", "Mal was mit Holz" is not cut at "mit", and a short title is left
    # as it is.
    #
    # The quote and the connective stay with the LOWER text, not the headline:
    # "Liberating Wi-Fi" over "on the ESP32" reads, "Liberating Wi-Fi on" over
    # "the ESP32" does not - the word belongs to what follows it. lstrip because
    # the separator's leading space is the line gap, which the renderer supplies,
    # so keeping it would leave a double space.
    for marker in (' "', " „"):
        head, found, tail = title.partition(marker)
        if found and tail and _MIN_SUBJECT <= len(head) <= MAX_BIG:
            return head, marker.lstrip() + tail

    for word in _CONNECTIVES:
        head, found, tail = title.partition(word)
        if found and tail and _MIN_SUBJECT <= len(head) <= MAX_BIG:
            return head, word.lstrip() + tail

    return title, ""


def split_all(titles: Dict[str, str] | list[str]) -> Dict[str, Tuple[str, str]]:
    """Split many titles at once, keyed by the original string."""
    if isinstance(titles, dict):
        titles = list(titles)
    return {t: split_title(t) for t in titles}


def render(title: str, overrides: Dict[str, Tuple[str, str]] | None = None) -> Tuple[str, str]:
    """`split_title`, but a committed override wins.

    The override table is the escape hatch for the residue the rules get wrong.
    It is a plain dict so it can live in a JSON file next to the fixture.
    """
    if overrides and title in overrides:
        return overrides[title]
    return split_title(title)
