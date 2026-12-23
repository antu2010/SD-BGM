// Host tests for the "Pick music" logic (bgm_picker.h): list stepping, top-3, texts, hold-to-repeat, queue conversion.
#include "../src/bgm_picker.h"
#include "check.h"

using namespace bgm::picker;

static Song song(const char* id, const char* name, int plays) {
    Song s; s.id = id; s.name = name; s.playCount = plays; return s;
}

static void testStep() {
    CHECK_EQ(stepIndex(0, 1, 5), 1);
    CHECK_EQ(stepIndex(4, 1, 5), 0);       // wraps forward
    CHECK_EQ(stepIndex(0, -1, 5), 4);      // wraps back
    CHECK_EQ(stepIndex(2, 10, 5), 2);      // a jump of a whole lap
    CHECK_EQ(stepIndex(1, -10, 5), 1);
    CHECK_EQ(stepIndex(3, -13, 5), 0);
    CHECK_EQ(stepIndex(0, 1, 0), 0);       // empty list
    CHECK_EQ(stepIndex(7, 1, 1), 0);       // single item
}

static void testTop() {
    std::vector<Song> all = {song("a", "Zebra", 5), song("b", "Alpha", 9), song("c", "Never", 0), song("d", "Beta", 5),
                             song("a", "Zebra (dup)", 5), song("e", "Echo", 1), song("", "NoId", 50), song("f", "Aardvark", -1)};
    auto top = topPlayed(all);
    CHECK_EQ(top.size(), (size_t)3);
    CHECK_STR(top[0].id, "b");             // 9 plays
    CHECK_STR(top[1].id, "d");             // 5 plays, "Beta" before "Zebra"
    CHECK_STR(top[2].id, "a");
    CHECK_EQ(topPlayed({song("x", "X", 0), song("y", "Y", 0)}).size(), (size_t)0);   // nothing played yet
    CHECK_EQ(topPlayed({song("x", "X", 2)}).size(), (size_t)1);                     // fewer than three
    CHECK_EQ(topPlayed(all, 1).size(), (size_t)1);
}

static void testAlbums() {
    std::vector<Album> v;
    Album a; a.id = "1"; a.name = "beta"; v.push_back(a);
    a.id = "2"; a.name = "Alpha"; a.artist = "Z"; v.push_back(a);
    a.id = "3"; a.name = "alpha"; a.artist = "A"; v.push_back(a);
    a.id = "1"; a.name = "beta"; v.push_back(a);        // the same album twice (two music libraries)
    sortAlbums(v);
    CHECK_EQ(v.size(), (size_t)3);
    CHECK_STR(v[0].id, "3");                             // Alpha/A before Alpha/Z
    CHECK_STR(v[1].id, "2");
    CHECK_STR(v[2].id, "1");
}

static bool validUtf8(const std::string& s) {
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        size_t extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (c >= 0x80 && c < 0xC0) return false;
        for (size_t k = 1; k <= extra; k++) if (i + k >= s.size() || (((unsigned char)s[i + k]) & 0xC0) != 0x80) return false;
        i += extra;
    }
    return true;
}

static void testText() {
    CHECK_STR(cleanText("a\nb\t c  d\r"), "a b c d");
    CHECK_STR(cleanText("  "), "");
    CHECK_STR(clip("short", 10), "short");
    CHECK_STR(clip("0123456789", 8), "01234...");
    const std::string accents = std::string(10, 'x') + "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9";
    for (size_t n = 4; n < 20; n++) { const std::string c = clip(accents, n); CHECK(c.size() <= n); CHECK(validUtf8(c)); }
    CHECK_STR(listLine(2, 41, "Maple Treeway", false), "3/41  Maple Treeway");
    CHECK_STR(listLine(2, 41, "Maple Treeway", true), "< 3/41  Maple Treeway >");
    const std::string longLine = listLine(0, 120, std::string(200, 'y'), true);
    CHECK(longLine.size() <= kValueBytes);
    CHECK(longLine.rfind(" >") == longLine.size() - 2);  // the closing arrow survives, the title is what is cut
    CHECK(longLine.find("...") != std::string::npos);
    CHECK_STR(joinTitle("Song", ""), "Song");
    CHECK_STR(joinTitle("", "Band"), "Unknown - Band");
    Song s = song("1", "Title", 1); s.index = 7;
    CHECK_STR(songText(s), "7. Title");
    s.index = -1;
    CHECK_STR(songText(s), "Title");
    s.artist = "Band"; s.playCount = 1;
    CHECK_STR(topName(1, s), "1. Title - Band (1 play)");
    s.playCount = 12;
    CHECK_STR(topName(2, s), "2. Title - Band (12 plays)");
}

static void testRepeat() {
    CHECK(!repeatStep(0));
    CHECK(repeatStep(1));                    // the press itself
    CHECK(!repeatStep(2));
    CHECK(!repeatStep(24));
    CHECK(!repeatStep(25));
    int steps = 0;
    for (int f = 1; f <= 24 + 4 * 10; f++) if (repeatStep(f)) steps++;
    CHECK_EQ(steps, 1 + 10);                 // one press + ten repeats after the delay
}

static void testQueueConversion() {
    std::vector<Song> album = {song("a", "One", 0), song("", "Broken", 0), song("c", "Three", 0)};
    album[0].durationMs = 1234; album[0].artist = "Band"; album[0].album = "LP";
    auto tracks = toTracks(album);
    CHECK_EQ(tracks.size(), (size_t)2);      // the entry without an id is dropped
    CHECK_STR(tracks[0].id, "a");
    CHECK_EQ(tracks[0].durationMs, (int64_t)1234);
    CHECK_STR(tracks[0].album, "LP");
}

static void testMarquee() {
    CHECK_STR(marquee("short", 10, 0), "short");                                  // fits: unchanged
    const std::string text = "0123456789ABCDEFGHIJ";                              // 20 characters
    CHECK_STR(marquee(text, 8, 0), "01234567");                                   // rests at the start ...
    CHECK_STR(marquee(text, 8, 1499), "01234567");                                // ... for 1.5 s
    CHECK_STR(marquee(text, 8, 1500), "01234567");                                // (step 6 is the first move: offset 0)
    CHECK_STR(marquee(text, 8, 1750), "12345678");
    CHECK_STR(marquee(text, 8, 1500 + 250 * 14), "EFGHIJ  ");                     // near the end the gap ...
    CHECK(marquee(text, 8, 1500 + 250 * 19).find("012") != std::string::npos);    // ... and the start again
    // the same moment always gives the same picture, and it repeats
    const int64_t period = (20 + 3 + 6) * 250;
    CHECK_STR(marquee(text, 8, 3000), marquee(text, 8, 3000 + period));
    // never longer than asked, whatever the moment
    for (int64_t t = 0; t < 20000; t += 137) CHECK(splitChars(marquee(text, 8, t)).size() <= 8);
    // UTF-8 stays whole and the byte limit holds
    const std::string kanji = "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x81\xAE\xE6\x9B\xB2\xE3\x81\xAE\xE5\x90\x8D\xE5\x89\x8D";   // 7 characters, 21 bytes
    for (int64_t t = 0; t < 20000; t += 91) {
        const std::string w = marquee(kanji, 5, t, 12);
        CHECK(w.size() <= 12);
        CHECK(validUtf8(w));
    }
    CHECK_STR(marquee("abc", 0, 0), "");                                          // no room at all: nothing
}

static void testScrollLine() {
    CHECK_STR(scrollLine(2, 41, "Maple Treeway", false, 0), "3/41  Maple Treeway");
    CHECK_STR(scrollLine(2, 41, "Maple Treeway", true, 0), "< 3/41  Maple Treeway >");
    const std::string longTitle(120, 'y');
    for (int64_t t = 0; t < 30000; t += 211) {
        const std::string line = scrollLine(0, 120, longTitle, true, t);
        CHECK(line.size() <= kValueBytes);
        CHECK(line.rfind("< 1/120  ", 0) == 0);
        CHECK(line.size() >= 2 && line.compare(line.size() - 2, 2, " >") == 0);   // the arrow never scrolls away
    }
}

static void testDisplayText() {
    CHECK_STR(displayText("Plain ASCII - Song (Live)"), "Plain ASCII - Song (Live)");
    const std::string latin = std::string("Caf\xC3\xA9 ") + "\xC3\x9C" + "ber \xC5\x81\xC3\xB3" + "d\xC5\xBA";   // (split so that hex escapes do not swallow letters)
    CHECK_STR(displayText(latin), latin);                                                    // Latin with accents stays
    CHECK_STR(displayText("\xD0\x9C\xD0\xBE\xD1\x81\xD0\xBA\xD0\xB2\xD0\xB0 \xCE\x91\xCE\xB8\xCE\xAE\xCE\xBD\xCE\xB1"), "\xD0\x9C\xD0\xBE\xD1\x81\xD0\xBA\xD0\xB2\xD0\xB0 \xCE\x91\xCE\xB8\xCE\xAE\xCE\xBD\xCE\xB1");   // Cyrillic and Greek stay
    // Japanese: one "?" for a whole run, also across spaces
    const std::string jp = "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E \xE3\x81\xAE \xE6\x9B\xB2 (English Version)";
    CHECK_STR(displayText(jp), "? (English Version)");
    CHECK_STR(displayText("Song \xE6\x97\xA5\xE6\x9C\xAC"), "Song ?");
    CHECK_STR(displayText("\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E"), "?");
    CHECK_STR(displayText("A \xF0\x9F\x8E\xB5 B"), "A ? B");                               // an emoji (4 bytes)
    CHECK_STR(displayText("a \xEE\x80\x81 b"), "a ? b");                                  // private-use (the console's button glyphs) are not text
    CHECK_STR(displayText("x\xFF\xFEy"), "x?y");                                          // invalid UTF-8 never crashes or leaks
    CHECK_STR(displayText("trunc\xE6\x97"), "trunc?");                                    // a cut-off character
    CHECK_STR(displayText(""), "");
    CHECK_STR(displayText("line\nbreak"), "line break");
    for (int c = 0; c < 256; c++) {                                                          // whatever the input: valid, short, no control characters
        const std::string s = std::string("a") + (char)c + "b" + (char)c + (char)c;
        const std::string d = displayText(s);
        for (unsigned char x : d) CHECK(x >= 0x20 && x != 0x7f);
        CHECK(d.size() <= s.size() + 2);
    }
    CHECK(glyphOk('A') && glyphOk(0xE9) && glyphOk(0x416) && !glyphOk(0x65E5) && !glyphOk(0xAC00) && !glyphOk(0x1F3B5) && !glyphOk(0x7F));
    // the menu texts built from titles use it
    CHECK_STR(joinTitle(jp, "\xE3\x82\xA2\xE3\x83\xBC\xE3\x83\x86\xE3\x82\xA3\xE3\x82\xB9\xE3\x83\x88"), "? (English Version) - ?");
    Song s; s.name = "\xE6\x97\xA5\xE6\x9C\xAC"; s.index = 3;
    CHECK_STR(songText(s), "3. ?");
    for (int64_t t = 0; t < 20000; t += 250) {                                               // a scrolling Japanese title never shows a box-making character
        const std::string line = scrollLine(0, 5, jp + std::string(80, 'x'), true, t);
        for (size_t i = 0; i < line.size(); i++) CHECK((unsigned char)line[i] < 0x80);
    }
}

int main() {
    testStep(); testTop(); testAlbums(); testText(); testRepeat(); testQueueConversion(); testMarquee(); testScrollLine(); testDisplayText();
    return check::finish("test_picker");
}
