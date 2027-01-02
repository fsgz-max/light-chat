#include "words.h"
#include <algorithm>

static constexpr std::u32string_view LATIN = // U+00C0...U+017F без надстрочных знаков; то, что на букву и знак не делится, остаётся
    U"aaaaaaæceeeeiiiiðnooooo×øuuuuyþßaaaaaaæceeeeiiiiðnooooo÷øuuuuyþy"
    U"aaaaaaccccccccddđđeeeeeeeeeegggggggghhħħiiiiiiiiiıĳĳjjkkĸllllllŀŀłłnnnnnnŉŋŋooooooœœrrrrrrssssssssttttŧŧuuuuuuuuuuuuwwyyyzzzzzzs";
static_assert(LATIN.size() == 0xC0);

char32_t fold(char32_t c) {
    if (c < 0x80) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
    if (c >= 0xC0 && c < 0x180) { return LATIN[c - 0xC0]; }
    if (c >= 0x410 && c < 0x430) { c += 32; }
    if (c >= 0x400 && c < 0x410) { c += 80; }
    if (c == 0x45D) { return 0x438; }                                  // ѝ
    if (c == 0x450 || c == 0x451) { return 0x435; }                    // ѐ, ё
    if (c == 0x453) { return 0x433; }
    if (c == 0x457) { return 0x456; }
    if (c == 0x45C) { return 0x43A; }
    if (c == 0x45E) { return 0x443; }
    if (c >= 0x391 && c <= 0x3A9) { return c + 32; }
    if ((c >= 0x300 && c < 0x370) || c == 0xAD) { return 0; }          // ударения и мягкий перенос
    return c == 0x2019 || c == 0x2BC ? '\'' : c;
}

char32_t next(std::string_view s, size_t & at) {
    const uint8_t c = s[at++];
    const int more = c < 0xC0 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
    if (!more) { return c < 0x80 ? c : 0xFFFD; }
    if (at + more > s.size()) { return 0xFFFD; }
    char32_t v = c & 0x3F >> more;
    for (int i = 0; i < more; ++i) { v = v << 6 | (s[at + i] & 0x3F); }
    at += more;
    return v;
}

void put(std::string & s, char32_t c) {
    if (c < 0x80) { s.push_back(c); return; }
    const int more = c < 0x800 ? 1 : c < 0x10000 ? 2 : 3;
    s.push_back(0xFF00 >> (more + 1) | c >> 6*more);
    for (int i = more - 1; i >= 0; --i) { s.push_back(0x80 | (c >> 6*i & 0x3F)); }
}

static bool digit(char32_t c) { return c >= '0' && c <= '9'; }
static bool letter(char32_t c) { // годится в слово
    if (c < 0x80) { return digit(c) || (c >= 'a' && c <= 'z') || c == '_'; }
    return c >= 0xC0 && c != 0xD7 && c != 0xF7 && !(c >= 0x2000 && c < 0x2C00) && !(c >= 0x3000 && c < 0x3005) && c < 0xFE00;
}

static std::string bytes(const std::u32string & w) { std::string s; for (char32_t c : w) { put(s, c); } return s; }

std::vector<std::u32string> split(std::string_view text) {
    std::vector<std::u32string> all;
    std::u32string w;
    const auto end = [&] {
        while (!w.empty() && !letter(w.back())) { w.pop_back(); }
        if (!w.empty() && w.size() <= 60) { all.push_back(w); }
        w.clear();
    };
    for (size_t at = 0; at < text.size(); ) {
        const char32_t c = fold(next(text, at));
        if (!c) { continue; }
        if (letter(c)) {
            if (!w.empty() && !letter(w.back()) && w.back() != '\'' && !digit(c)) { end(); } // точка и запятая соединяют только цифры
            w.push_back(c);
        } else if (!w.empty() && letter(w.back()) && (c == '\'' || ((c == '.' || c == ',') && digit(w.back())))) {
            w.push_back(c);
        } else {
            end();
        }
    }
    end();
    return all;
}

std::vector<std::string> stems(std::string_view text, Tongue t) {
    std::vector<std::string> all;
    for (std::u32string & w : split(text)) { all.push_back(bytes(stem(std::move(w), t))); }
    return all;
}

// ---- основа ----

using Word = std::u32string;
using Part = std::u32string_view;

static bool ends(const Word & w, Part e, size_t from = 0) { return w.size() >= from + e.size() && w.compare(w.size() - e.size(), e.size(), e) == 0; }
static bool in(char32_t c, Part set) { return set.find(c) != Part::npos; }

// Самое длинное из окончаний, которое стоит не раньше места from
static size_t longest(const Word & w, size_t from, std::initializer_list<Part> all) {
    size_t n = 0;
    for (Part e : all) { if (e.size() > n && ends(w, e, from)) { n = e.size(); } }
    return n;
}

// Место после первого согласного, который идёт за гласным
static size_t region(const Word & w, size_t from, Part vowels) {
    size_t i = from;
    while (i < w.size() && !in(w[i], vowels)) { ++i; }
    while (i < w.size() && in(w[i], vowels)) { ++i; }
    return std::min(i + 1, w.size());
}

static const std::initializer_list<Part> ADJECTIVE = { U"ее", U"ие", U"ые", U"ое", U"ими", U"ыми", U"ей", U"ий", U"ый", U"ой", U"ем", U"им", U"ым", U"ом", U"его", U"ого", U"ему", U"ому", U"их", U"ых",
    U"ую", U"юю", U"ая", U"яя", U"ою", U"ею" };

static void russian(Word & w) {
    static constexpr Part V = U"аеиоуыэюя";
    size_t rv = 0;
    while (rv < w.size() && !in(w[rv], V)) { ++rv; }
    rv = std::min(rv + 1, w.size());
    const size_t r2 = region(w, region(w, 0, V), V);
    const auto cut = [&](size_t n) { w.resize(w.size() - n); return n > 0; };
    // окончания, которые убираются только после «а» или «я»
    const auto after = [&](size_t n) { return n && w.size() >= rv + n + 1 && in(w[w.size() - n - 1], U"ая") ? n : 0; };
    const auto better = [&](std::initializer_list<Part> soft, std::initializer_list<Part> hard) { // soft - после «а» и «я», hard - всегда; выбирает самое длинное
        const size_t a = longest(w, rv, soft), b = longest(w, rv, hard);
        return a > b ? after(a) : b;
    };
    if (!cut(better({ U"в", U"вши", U"вшись" }, { U"ив", U"ивши", U"ившись", U"ыв", U"ывши", U"ывшись" }))) {
        cut(longest(w, rv, { U"ся", U"сь" }));
        if (cut(longest(w, rv, ADJECTIVE))) {
            cut(better({ U"ем", U"нн", U"вш", U"ющ", U"щ" }, { U"ивш", U"ывш", U"ующ" }));
        } else if (!cut(better({ U"ла", U"на", U"ете", U"йте", U"ли", U"й", U"л", U"ем", U"н", U"ло", U"но", U"ет", U"ют", U"ны", U"ть", U"ешь", U"нно" },
                { U"ила", U"ыла", U"ена", U"ейте", U"уйте", U"ите", U"или", U"ыли", U"ей", U"уй", U"ил", U"ыл", U"им", U"ым", U"ен", U"ило", U"ыло", U"ено", U"ят", U"ует", U"уют", U"ит", U"ыт",
                  U"ены", U"ить", U"ыть", U"ишь", U"ую", U"ю" }))) {
            cut(longest(w, rv, { U"а", U"ев", U"ов", U"ие", U"ье", U"е", U"иями", U"ями", U"ами", U"еи", U"ии", U"и", U"ией", U"ей", U"ой", U"ий", U"й", U"иям", U"ям", U"ием", U"ем", U"ам", U"ом",
                U"о", U"у", U"ах", U"иях", U"ях", U"ы", U"ь", U"ию", U"ью", U"ю", U"ия", U"ья", U"я" }));
        }
    }
    cut(longest(w, rv, { U"и" }));
    cut(longest(w, std::max(r2, rv), { U"ост", U"ость" }));
    if (cut(longest(w, rv, { U"ейш", U"ейше" })) || ends(w, U"нн", rv)) { if (ends(w, U"нн", rv)) { cut(1); } } else { cut(longest(w, rv, { U"ь" })); }
}

// Английские правила (Porter2)
static void english(Word & w) {
    static constexpr Part V = U"aeiouy", DOUBLE = U"bdfgmnprt", LI = U"cdeghkmnrt";
    struct Pair { Part from, to; };
    static constexpr Pair ODD[] = { { U"skis", U"ski" }, { U"skies", U"sky" }, { U"dying", U"die" }, { U"lying", U"lie" }, { U"tying", U"tie" }, { U"idly", U"idl" }, { U"gently", U"gentl" }, { U"ugly", U"ugli" },
        { U"early", U"earli" }, { U"only", U"onli" }, { U"singly", U"singl" }, { U"sky", U"sky" }, { U"news", U"news" }, { U"howe", U"howe" }, { U"atlas", U"atlas" }, { U"cosmos", U"cosmos" }, { U"bias", U"bias" }, { U"andes", U"andes" } };
    if (w.size() <= 2) { return; }
    for (const Pair & p : ODD) { if (w == p.from) { w = p.to; return; } }
    if (w[0] == '\'') { w.erase(0, 1); }
    for (size_t i = 0; i < w.size(); ++i) { if (w[i] == 'y' && (i == 0 || in(w[i - 1], V))) { w[i] = 'Y'; } } // согласная y
    size_t r1 = region(w, 0, V);
    for (Part p : { Part(U"gener"), Part(U"commun"), Part(U"arsen") }) { if (w.compare(0, p.size(), p) == 0) { r1 = p.size(); } }
    const size_t r2 = region(w, r1, V);
    const auto vowel = [&](size_t n) { for (size_t i = 0; i < n; ++i) { if (in(w[i], V)) { return true; } } return false; };
    const auto curt = [&](size_t n) { // кончаются ли первые n букв кратким слогом
        if (n == 2) { return in(w[0], V) && !in(w[1], V); }
        return n > 2 && !in(w[n - 3], V) && in(w[n - 2], V) && !in(w[n - 1], V) && !in(w[n - 1], U"wxY");
    };
    const auto cut = [&](size_t n) { w.resize(w.size() - n); };
    const auto swap = [&](size_t n, Part to) { cut(n); w += to; };

    cut(longest(w, 0, { U"'", U"'s", U"'s'" }));
    if (ends(w, U"sses")) { cut(2); }
    else if (ends(w, U"ied") || ends(w, U"ies")) { cut(w.size() > 4 ? 2 : 1); }
    else if (ends(w, U"s") && !ends(w, U"us") && !ends(w, U"ss") && w.size() > 2 && vowel(w.size() - 2)) { cut(1); }
    bool odd = false;
    for (Part p : { Part(U"inning"), Part(U"outing"), Part(U"canning"), Part(U"herring"), Part(U"earring"), Part(U"proceed"), Part(U"exceed"), Part(U"succeed") }) { odd |= w == p; }
    if (!odd) {
        const size_t e = longest(w, 0, { U"eed", U"eedly", U"ed", U"edly", U"ing", U"ingly" });
        const bool eed = ends(w, U"eed") || ends(w, U"eedly");
        if (eed) { if (w.size() - e >= r1) { swap(e, U"ee"); } }
        else if (e && vowel(w.size() - e)) {
            cut(e);
            const size_t n = w.size();
            if (ends(w, U"at") || ends(w, U"bl") || ends(w, U"iz")) { w += U"e"; }
            else if (n > 1 && w[n - 1] == w[n - 2] && in(w[n - 1], DOUBLE)) { cut(1); }
            else if (r1 >= n && curt(n)) { w += U"e"; }
        }
        if (w.size() > 2 && in(w.back(), U"yY") && !in(w[w.size() - 2], V)) { w.back() = 'i'; }
        static constexpr Pair TWO[] = { { U"tional", U"tion" }, { U"enci", U"ence" }, { U"anci", U"ance" }, { U"abli", U"able" }, { U"entli", U"ent" }, { U"izer", U"ize" }, { U"ization", U"ize" }, { U"ational", U"ate" },
            { U"ation", U"ate" }, { U"ator", U"ate" }, { U"alism", U"al" }, { U"aliti", U"al" }, { U"alli", U"al" }, { U"fulness", U"ful" }, { U"ousli", U"ous" }, { U"ousness", U"ous" }, { U"iveness", U"ive" },
            { U"iviti", U"ive" }, { U"biliti", U"ble" }, { U"bli", U"ble" }, { U"fulli", U"ful" }, { U"lessli", U"less" }, { U"ogi", U"og" }, { U"li", U"" } };
        static constexpr Pair THREE[] = { { U"tional", U"tion" }, { U"ational", U"ate" }, { U"alize", U"al" }, { U"icate", U"ic" }, { U"iciti", U"ic" }, { U"ical", U"ic" }, { U"ful", U"" }, { U"ness", U"" }, { U"ative", U"" } };
        const Pair * best = nullptr;
        for (const Pair & p : TWO) { if (ends(w, p.from) && (!best || p.from.size() > best->from.size())) { best = &p; } }
        if (best && w.size() - best->from.size() >= r1) {
            const size_t n = w.size() - best->from.size();
            const bool ok = best->from == U"ogi" ? n > 0 && w[n - 1] == 'l' : best->from == U"li" ? n > 0 && in(w[n - 1], LI) : true;
            if (ok) { swap(best->from.size(), best->to); }
        }
        best = nullptr;
        for (const Pair & p : THREE) { if (ends(w, p.from) && (!best || p.from.size() > best->from.size())) { best = &p; } }
        if (best && w.size() - best->from.size() >= (best->from == U"ative" ? r2 : r1)) { swap(best->from.size(), best->to); }
        const size_t four = longest(w, 0, { U"al", U"ance", U"ence", U"er", U"ic", U"able", U"ible", U"ant", U"ement", U"ment", U"ent", U"ism", U"ate", U"iti", U"ous", U"ive", U"ize", U"ion" });
        if (four && w.size() - four >= r2 && (!ends(w, U"ion") || (w.size() > 3 && in(w[w.size() - 4], U"st")))) { cut(four); }
        if (ends(w, U"e") && (w.size() - 1 >= r2 || (w.size() - 1 >= r1 && !curt(w.size() - 1)))) { cut(1); }
        else if (ends(w, U"ll") && w.size() - 1 >= r2) { cut(1); }
    }
    for (char32_t & c : w) { if (c == 'Y') { c = 'y'; } }
}

Word stem(Word w, Tongue t) {
    if (w.empty() || digit(w[0])) { return w; }
    if (t == Tongue::RUSSIAN) { russian(w); } else if (t == Tongue::ENGLISH) { english(w); }
    return w;
}

std::vector<std::string> spellings(const Word & word, Tongue t) {
    const auto there = [&](Word w) { std::replace(w.begin(), w.end(), U'й', U'и'); return bytes(stem(std::move(w), t)); };
    std::vector<std::string> all = { there(word) };
    if (t == Tongue::RUSSIAN && word.size() > 3 && !digit(word[0])) {
        const size_t n = longest(word, 2, ADJECTIVE);
        const Word base = n ? word.substr(0, word.size() - n) : stem(word, t);
        for (Part end : { U"ая", U"ой", U"ый" }) { all.push_back(there(base + Word(end))); }
        std::sort(all.begin(), all.end());
        all.erase(std::unique(all.begin(), all.end()), all.end());
    }
    return all;
}

struct Number { Part name; int value; };

int ordinal(const Word & w, Tongue t) {
    if (t == Tongue::ENGLISH) {
        static constexpr Number ALL[] = { { U"first", 1 }, { U"second", 2 }, { U"third", 3 }, { U"fourth", 4 }, { U"fifth", 5 }, { U"sixth", 6 }, { U"seventh", 7 }, { U"eighth", 8 }, { U"ninth", 9 }, { U"tenth", 10 }, { U"eleventh", 11 },
            { U"twelfth", 12 }, { U"thirteenth", 13 }, { U"fourteenth", 14 }, { U"fifteenth", 15 }, { U"sixteenth", 16 }, { U"seventeenth", 17 }, { U"eighteenth", 18 }, { U"nineteenth", 19 }, { U"twentieth", 20 }, { U"thirtieth", 30 },
            { U"fortieth", 40 }, { U"fiftieth", 50 }, { U"sixtieth", 60 }, { U"seventieth", 70 }, { U"eightieth", 80 }, { U"ninetieth", 90 }, { U"hundredth", 100 } };
        for (const Number & n : ALL) { if (w == n.name) { return n.value; } }
        if (w.size() > 2 && w.size() < 6 && digit(w[0]) && digit(w[w.size() - 3]) && (ends(w, U"st") || ends(w, U"nd") || ends(w, U"rd") || ends(w, U"th"))) {
            int v = 0;
            for (size_t i = 0; i + 2 < w.size(); ++i) { if (!digit(w[i])) { return 0; } v = v*10 + int(w[i] - '0'); }
            return v;
        }
    }
    if (t == Tongue::RUSSIAN) {
        static constexpr Number ALL[] = { { U"перв", 1 }, { U"втор", 2 }, { U"четверт", 4 }, { U"пят", 5 }, { U"шест", 6 }, { U"седьм", 7 }, { U"восьм", 8 }, { U"девят", 9 }, { U"десят", 10 }, { U"одиннадцат", 11 }, { U"двенадцат", 12 },
            { U"тринадцат", 13 }, { U"четырнадцат", 14 }, { U"пятнадцат", 15 }, { U"шестнадцат", 16 }, { U"семнадцат", 17 }, { U"восемнадцат", 18 }, { U"девятнадцат", 19 }, { U"двадцат", 20 }, { U"тридцат", 30 }, { U"сороков", 40 },
            { U"пятидесят", 50 }, { U"шестидесят", 60 }, { U"семидесят", 70 }, { U"восьмидесят", 80 }, { U"девяност", 90 }, { U"сот", 100 } };
        static constexpr Part ENDS[] = { U"ый", U"ой", U"ая", U"ое", U"ого", U"ому", U"ым", U"ом", U"ую", U"ые", U"ых", U"ыми" }, THIRD[] = { U"ий", U"ья", U"ье", U"ьего", U"ьему", U"ьим", U"ьем", U"ьей", U"ью", U"ьи", U"ьих", U"ьими" };
        for (Part e : ENDS) {
            if (!ends(w, e)) { continue; }
            for (const Number & n : ALL) { if (Part(w).substr(0, w.size() - e.size()) == n.name) { return n.value; } }
        }
        for (Part e : THIRD) { if (ends(w, e) && Part(w).substr(0, w.size() - e.size()) == U"трет") { return 3; } }
    }
    return 0;
}

int tens(const Word & w, Tongue t) {
    static constexpr Number RUSSIAN[] = { { U"двадцать", 20 }, { U"тридцать", 30 }, { U"сорок", 40 }, { U"пятьдесят", 50 }, { U"шестьдесят", 60 }, { U"семьдесят", 70 }, { U"восемьдесят", 80 }, { U"девяносто", 90 } },
        ENGLISH[] = { { U"twenty", 20 }, { U"thirty", 30 }, { U"forty", 40 }, { U"fifty", 50 }, { U"sixty", 60 }, { U"seventy", 70 }, { U"eighty", 80 }, { U"ninety", 90 } };
    for (const Number & n : t == Tongue::ENGLISH ? ENGLISH : RUSSIAN) { if (w == n.name) { return n.value; } }
    return 0;
}
