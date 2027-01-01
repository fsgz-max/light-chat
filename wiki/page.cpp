#include "page.h"
#include "words.h"
#include <algorithm>

using View = std::string_view;
static constexpr size_t GROUP = 700, LONG = 1600; // до скольких байт собирать строки вместе и с какой длины делить абзац

static bool has(View s, View what) { return s.find(what) != View::npos; }

static std::string decode(View s) { // &amp; -> &
    static constexpr struct { View name; char32_t c; } NAMES[] = { { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' }, { "nbsp", ' ' }, { "thinsp", ' ' }, { "ensp", ' ' }, { "emsp", ' ' },
        { "mdash", 0x2014 }, { "ndash", 0x2013 }, { "laquo", 0xAB }, { "raquo", 0xBB }, { "minus", 0x2212 }, { "times", 0xD7 }, { "deg", 0xB0 }, { "middot", 0xB7 }, { "bull", 0x2022 }, { "hellip", 0x2026 }, { "shy", 0 } };
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const size_t end = s[i] == '&' ? s.substr(i, 12).find(';') : View::npos;
        if (end == View::npos) { out.push_back(s[i]); continue; }
        const View name = s.substr(i + 1, end - 1);
        char32_t c = 0xFFFF;
        if (name.size() > 1 && name[0] == '#') {
            const bool hex = name[1] == 'x' || name[1] == 'X';
            c = strtoul(std::string(name.substr(hex ? 2 : 1)).c_str(), nullptr, hex ? 16 : 10);
            if (c == 0xA0 || c < 32 || (c >= 0xD800 && c < 0xE000) || c > 0x10FFFF) { c = ' '; }
        } else {
            for (const auto & n : NAMES) { if (n.name == name) { c = n.c; } }
        }
        if (c == 0xFFFF) { out.push_back(s[i]); continue; }
        if (c) { put(out, c); }
        i += end;
    }
    return out;
}

// Значение свойства в записи вида: class="infobox geo" style="..."
static View attribute(View tag, View name) {
    for (size_t at = tag.find(name); at != View::npos; at = tag.find(name, at + 1)) {
        const size_t q = at + name.size();
        if (at && tag[at - 1] <= ' ' && q + 1 < tag.size() && tag[q] == '=' && (tag[q + 1] == '"' || tag[q + 1] == '\'')) {
            const size_t end = tag.find(tag[q + 1], q + 2);
            return tag.substr(q + 2, end == View::npos ? end : end - q - 2);
        }
    }
    return {};
}

static bool any(View list, std::initializer_list<View> names) { // есть ли в списке через пробел хоть одно из слов
    for (size_t a = 0; a < list.size(); ) {
        const size_t b = std::min(list.find(' ', a), list.size());
        for (View n : names) { if (list.substr(a, b - a) == n) { return true; } }
        a = b + 1;
    }
    return false;
}

// Сноски, ссылки на правку, картинки, навигация: модели они ни к чему
static bool hidden(View name, View tag) {
    if (any("figure nav footer button audio video math head noscript", { name })) { return true; }
    const View c = attribute(tag, "class"), style = attribute(tag, "style");
    return has(style, "display:none") || has(style, "display: none") || has(c, "navbox") || has(c, "sistersitebox") || has(c, "reflist") || has(c, "mw-editsection")
        || any(c, { "reference", "references", "noprint", "toc", "catlinks", "ambox", "hatnote", "navigation-not-searchable", "ts-fix-template", "hidden-ref", "ref-info", "printfooter", "metadata", "thumb", "gallery", "error", "zim-footer", "IPA", "infobox-image" });
}

static bool useless(View head) { // разделы без сведений
    return any(head, { "Примечания", "Литература", "Ссылки", "Источники", "References", "Notes", "Bibliography", "Citations", "Sources" }) || head == "См. также" || head == "See also" || head == "External links" || head == "Further reading"
        || head == "Комментарии" || head == "Footnotes";
}

View shorten(View s, size_t most) {
    if (s.size() <= most) { return s; }
    size_t end = 0;
    for (size_t i = 1; i + 1 < most; ++i) { if (s[i] == '\n' || (s[i] == ' ' && (s[i - 1] == '.' || s[i - 1] == '!' || s[i - 1] == '?' || s[i - 1] == ';'))) { end = i; } }
    if (end < most/2) { end = s.rfind(' ', most); } // предложение слишком длинное: режем между словами
    if (end == View::npos || end < most/2) { end = most; while (end && (s[end] & 0xC0) == 0x80) { --end; } }
    return s.substr(0, end);
}

namespace {
struct Reader {
    std::vector<Piece> all;
    std::string text, big, small;   // набранное; заголовки раздела и подраздела
    struct Open { View name; bool hides; };
    std::vector<Open> open;
    int hides = 0, rows = 0, cells = 0; // сколько открыто спрятанного, строк таблиц и ячеек
    bool rowish = false, label = false; // набираем строку списка или таблицы; последней ячейкой было название
    char level = 0;                     // набираем заголовок этого уровня
    bool power = false;                 // начался верхний индекс: 10<sup>27</sup> без пометки прочли бы как 1027

    void add(View s) {
        if (power && !s.empty()) {
            power = false;
            if ((s[0] >= '0' && s[0] <= '9') || s[0] == '-' || s[0] == '+' || s.substr(0, 3) == "−") { text.push_back('^'); }
        }
        for (size_t i = 0; i < s.size(); ++i) {
            const char c = s[i];
            if (s.substr(i, 2) == "\xCC\x81") { ++i; continue; }                                       // знак ударения: модели он только мешает
            if (s.substr(i, 3) == "\xEF\xBB\xBF" || s.substr(i, 3) == "\xE2\x80\x8B") { i += 2; continue; } // невидимые знаки
            if ((uint8_t) c <= ' ') { if (!text.empty() && text.back() != ' ') { text.push_back(' '); } } else { text.push_back(c); }
        }
    }

    void flush() {
        size_t a = 0, b = text.size();
        while (a < b && text[a] == ' ') { ++a; }
        while (b > a && (text[b - 1] == ' ' || text[b - 1] == ':' || text[b - 1] == '|')) { --b; }
        const View s = View(text).substr(a, b - a);
        if (s.size() > 2 && !useless(big) && s != "Медиафайлы на Викискладе") {
            const std::string head = small.empty() ? big : big + " — " + small;
            if (rowish && !all.empty() && all.back().rows && all.back().head == head && all.back().text.size() + s.size() < GROUP) { all.back().text.append("\n").append(s); }
            else {
                View rest = s;
                while (rest.size() > LONG) { // длинный абзац делится, чтобы из него можно было взять только нужное
                    const View part = shorten(rest, LONG*2/3);
                    all.push_back({ head, std::string(part), rowish });
                    rest.remove_prefix(part.size());
                    while (!rest.empty() && rest[0] == ' ') { rest.remove_prefix(1); }
                }
                all.push_back({ head, std::string(rest), rowish });
            }
        }
        text.clear();
        rowish = false;
    }

    void edge() { if (cells) { add(" "); } else { flush(); } } // граница абзаца. Внутри ячейки таблицы она ничего не делит

    void start(View name, View tag) {
        if (name == "img") {
            if (!hides && has(attribute(tag, "class"), "mwe-math")) { // формула картинкой: рядом лежит её запись
                View f = attribute(tag, "alt");
                if (f.substr(0, 15) == "{\\displaystyle " && f.back() == '}') { f = f.substr(15, f.size() - 16); }
                add(" "); add(decode(f)); add(" ");
            }
            return;
        }
        if (name == "br") { if (!hides) { add(cells ? ", " : " "); } return; }
        if (any("hr input link meta source track wbr area base col embed param", { name })) { return; }
        const bool hide = hidden(name, tag);
        open.push_back({ name, hide });
        hides += hide;
        if (hides) { return; }
        power = name == "sup";
        if (name == "tr") { if (!rows++) { flush(); rowish = true; } else { add(" "); } }
        else if (name == "td" || name == "th") {
            if (!cells++ && rows == 1) {
                const bool first = text.find_first_not_of(' ') == std::string::npos;
                if (!first) { while (text.back() == ' ') { text.pop_back(); } add(label ? ": " : " | "); }
                label = name == "th" || (first && !has(tag, "colspan")); // в русских карточках название стоит в обычной ячейке
            }
        }
        else if (name == "li") { if (cells) { if (!text.empty() && text.back() != ' ') { add(", "); } } else { flush(); rowish = true; } }
        else if (name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6') { flush(); level = name[1]; }
        else if (any("p div ul ol dl dd dt table blockquote caption center", { name })) { const bool keep = rowish && name != "table"; edge(); rowish = keep && !rows ? true : rowish; }
    }

    void finish(View name) {
        size_t i = open.size();
        while (i > 0 && open[i - 1].name != name) { --i; }
        if (!i) { return; } // закрыли то, что не открывали
        for (; open.size() >= i; open.pop_back()) {
            const Open o = open.back();
            const bool was = hides;
            hides -= o.hides;
            if (was) { continue; }
            if (o.name == "tr") { if (!--rows) { cells = 0; flush(); } }
            else if (o.name == "td" || o.name == "th") { cells = std::max(0, cells - 1); }
            else if (level && o.name.size() == 2 && o.name[0] == 'h' && o.name[1] == level) { heading(); }
            else if (o.name == "li" && !cells) { flush(); }
            else if (any("p div ul ol dl dd dt table blockquote caption center", { o.name }) && !cells) { flush(); }
        }
    }

    void heading() {
        while (!text.empty() && text.back() == ' ') { text.pop_back(); }
        if (level == '2') { big = text; small.clear(); } else if (level > '2') { small = text; }
        level = 0;
        text.clear();
    }
};
}

std::vector<Piece> pieces(View s) {
    Reader r;
    for (size_t at = std::min(s.find("<body"), s.size()); at < s.size(); ) {
        const size_t open = std::min(s.find('<', at), s.size());
        if (!r.hides && open > at) { r.add(decode(s.substr(at, open - at))); }
        if (open + 1 >= s.size()) { break; }
        if (s.compare(open, 4, "<!--") == 0) { at = s.find("-->", open); at = at == View::npos ? s.size() : at + 3; continue; }
        size_t end = open + 1;
        for (char quote = 0; end < s.size() && (quote || s[end] != '>'); ++end) { // внутри кавычек знак > ничего не закрывает
            if (quote) { if (s[end] == quote) { quote = 0; } } else if (s[end] == '"' || s[end] == '\'') { quote = s[end]; }
        }
        if (end >= s.size()) { break; }
        View tag = s.substr(open + 1, end - open - 1);
        at = end + 1;
        const bool close = !tag.empty() && tag[0] == '/';
        if (close) { tag.remove_prefix(1); }
        size_t n = 0;
        while (n < tag.size() && (((tag[n] | 32) >= 'a' && (tag[n] | 32) <= 'z') || (tag[n] >= '0' && tag[n] <= '9'))) { ++n; }
        const View name = tag.substr(0, n);
        if (name.empty()) { continue; }
        if (close) { r.finish(name); continue; }
        if (name == "script" || name == "style") { at = s.find(name == "style" ? "</style" : "</script", at); if (at == View::npos) { break; } at = std::min(s.find('>', at), s.size() - 1) + 1; continue; }
        if (tag.back() == '/' && name != "img" && name != "br") { continue; }
        r.start(name, tag);
    }
    r.flush();
    return std::move(r.all);
}
