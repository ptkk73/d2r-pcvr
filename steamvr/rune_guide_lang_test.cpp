#include "rune_guide_lang.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <sstream>

using namespace framevr::runeguide::lang;
namespace {
// rune_guide_text.tsv as Setup writes it: two languages told apart by two item-runes strings.
const char* File =
    "# rune guide text 1\n"
    "# probes Runeword1 Runeword2\n"
    "enUS\tprobe\tAncients' Pledge\x1f" "Black\n"
    "plPL\tprobe\tPrzysi\xC4\x99ga Przodk\xC3\xB3w\x1f" "Czer\xC5\x84\n"
    "enUS\tword 20\tInsight\n"
    "plPL\tword 20\tWgl\xC4\x85" "d\n"
    "plPL\tstats 20\tLine one|Line two\n"
    "plPL\troll dmg% \t+#% Zwi\xC4\x99kszone obra\xC5\xBC" "enia\n";
void Detects() {
    std::istringstream in(File);
    auto* text = new GameText;
    assert(text->Parse(in));
    assert(text->probes.size() == 2);
    assert(text->Detect({"Ancients' Pledge", "Black"}) == enUS);
    assert(text->Detect({"Przysi\xC4\x99ga Przodk\xC3\xB3w", "Czer\xC5\x84"}) == plPL);
    assert(text->Detect({"Ancients' Pledge", "Czer\xC5\x84"}) == -1);   // no language has both
    assert(text->Detect({"Black"}) == -1);
    // A mod that renames one probe (a loot filter's colour code) leaves the other to tell.
    assert(text->Detect({"Przysi\xC4\x99ga Przodk\xC3\xB3w", "\xC3\xBF" "c1Czer\xC5\x84"}) == plPL);
    loaded.store(text);
}
void Lookups() {
    current.store(plPL);
    assert(Word(1020, "Insight") == "Wgl\xC4\x85" "d");   // a split card's id is its Runes row plus 1000
    assert(Stats(20).size() == 2 && Stats(20)[1] == "Line two");
    assert(Stats(21).empty());
    assert(RollLabel("dmg%", "", "Enhanced damage").find('#') != std::string::npos);
    assert(Rune(7) == "Tal");   // not in the file: the English name
    assert(std::strcmp(Tr("Close"), "Zamknij") == 0);
    assert(Tr("Level {0}", {"5"}) == "Poziom 5");
    assert(std::strcmp(Tr("Not translated"), "Not translated") == 0);
    current.store(enUS);
    assert(Word(20, "Insight") == "Insight");
    assert(std::strcmp(Tr("Close"), "Close") == 0);
    assert(Types("swor axe swor") == "Swords, Axes");
}
void EveryRowIsTranslated() {
    for (const auto& p : Phrases)
        for (const char* t : p.t) assert(t && *t);
}
}   // namespace

int main() {
    Detects();
    Lookups();
    EveryRowIsTranslated();
    std::puts("rune guide language: ok");
    return 0;
}
