#include "page.h"
#include "words.h"
#include <algorithm>
#include <cstdlib>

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

static std::string tidy(std::string s) { // без пробелов по краям и запятых, оставшихся от пустых строчек в ячейке
    std::string out;
    for (const char c : s) {
        if ((c == ',' || c == ' ') && (out.empty() || (c == ',' && (out.back() == ',' || (out.size() > 1 && out.back() == ' ' && out[out.size() - 2] == ','))))) { continue; }
        out.push_back(c);
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == ',' || out.back() == ':' || out.back() == '|')) { out.pop_back(); }
    return out;
}

// Номер строки, если она с него начинается: «2», «10, (IV)», «3.». Год - не номер
static int place(const std::string & s) {
    size_t n = 0;
    while (n < s.size() && s[n] >= '0' && s[n] <= '9') { ++n; }
    if (!n || n > 3) { return 0; }
    const View rest = View(s).substr(n);
    return rest.empty() || rest == "." || rest == ")" || rest.substr(0, 2) == ", " || rest.substr(0, 2) == " (" || (rest[0] == '.' && rest[1] == ' ') ? atoi(s.c_str()) : 0;
}

static int year(View s) { // первый год в строке
    for (size_t i = 0; i < s.size(); ) {
        if (s[i] < '0' || s[i] > '9') { ++i; continue; }
        size_t n = i;
        while (n < s.size() && s[n] >= '0' && s[n] <= '9') { ++n; }
        if (n - i == 4 && (s[i] == '1' || s[i] == '2')) { return atoi(std::string(s.substr(i, 4)).c_str()); }
        i = n;
    }
    return 0;
}

static int count(View tag, View name) { // на сколько строк или столбцов тянется ячейка
    const View v = attribute(tag, name);
    return std::clamp(v.empty() ? 1 : atoi(std::string(v.substr(0, 4)).c_str()), 1, 500);
}

namespace {
struct Cell { std::string text; bool head; int across, down; };
struct Grid { // таблица целиком: одна ячейка бывает общей для нескольких строк, и без неё не понять, о каком они годе
    bool box = false;
    std::string caption;
    std::vector<std::vector<Cell>> lines;
};

struct Reader {
    std::vector<Piece> all;
    std::string text, big, small;   // набранное; заголовки раздела и подраздела
    struct Open { View name; bool hides; int items; bool plain; }; // items - сколько пунктов списка уже было; plain - таблица только ради раскладки
    std::vector<Open> open;
    Grid grid;
    int hides = 0, tables = 0, rows = 0, cells = 0; // сколько открыто спрятанного, таблиц, их строк и ячеек
    int item = 0;                       // который это пункт списка
    bool rowish = false, fresh = false; // набираем строку списка; она в нём первая
    bool numbered = false, title = false; // у списка свои номера; набранное - название
    std::string intro;                  // короткая строчка прямо перед списком
    std::string columns;                // имена столбцов прошлой таблицы и
    int counted = 0;                    // сколько строк в ней насчитано: перечень, разбитый на несколько таблиц, считается насквозь
    std::vector<std::pair<size_t, size_t>> points; // пункты нынешнего списка: кусок и строка в нём
    char level = 0;                     // набираем заголовок этого уровня
    bool power = false;                 // начался верхний индекс: 10<sup>27</sup> без пометки прочли бы как 1027

    void add(View s) {
        if (power && !s.empty()) {
            power = false;
            if ((s[0] >= '0' && s[0] <= '9') || s[0] == '-' || s[0] == '+' || s.substr(0, 3) == "−") { text.push_back('^'); }
        }
        for (size_t i = 0; i < s.size(); ++i) {
            const char c = s[i];
            if (s.substr(i, 2) == "\xCC\x81" || s.substr(i, 2) == "\xC2\xAD") { ++i; continue; }          // ударение и место переноса: модели они только мешают
            if (s.substr(i, 3) == "\xEF\xBB\xBF" || s.substr(i, 3) == "\xE2\x80\x8B") { i += 2; continue; } // невидимые знаки
            if ((uint8_t) c <= ' ') { if (!text.empty() && text.back() != ' ') { text.push_back(' '); } } else { text.push_back(c); }
        }
    }

    // Готовый кусок. Строки одного списка или таблицы собираются вместе
    void put(View s, Piece p, int place, bool joins) {
        if (useless(big)) { return; }
        p.head = small.empty() ? big : big + " — " + small;
        if (p.rows && joins && !all.empty() && all.back().rows && all.back().head == p.head && all.back().columns == p.columns && all.back().text.size() + s.size() < GROUP) {
            all.back().text.append("\n").append(s);
            all.back().places.push_back(place);
            return;
        }
        while (s.size() > LONG) { // длинный абзац делится, чтобы из него можно было взять только нужное
            const View part = shorten(s, LONG*2/3);
            p.text = part;
            p.places.assign(1, place);
            all.push_back(p);
            s.remove_prefix(part.size());
            while (!s.empty() && s[0] == ' ') { s.remove_prefix(1); }
        }
        p.text = s;
        p.places.assign(1, place);
        all.push_back(std::move(p));
    }

    // «Второй» в списке без номеров что-то значит, только если он идёт по годам
    void judge() {
        int last = 0;
        bool steady = points.size() > 2;
        for (const auto & [piece, row] : points) {
            if (!all[piece].places[row]) { continue; }
            size_t a = 0;
            for (size_t n = 0; n < row; ++n) { a = all[piece].text.find('\n', a) + 1; }
            const View s = View(all[piece].text).substr(a, all[piece].text.find('\n', a) - a);
            const int y = year(s);
            steady = steady && y >= last && y;
            last = y;
        }
        if (!steady) { for (const auto & [piece, row] : points) { all[piece].places[row] = 0; } }
        points.clear();
    }

    void flush() {
        size_t a = 0, b = text.size();
        while (a < b && text[a] == ' ') { ++a; }
        while (b > a && (text[b - 1] == ' ' || text[b - 1] == ':' || text[b - 1] == '|')) { --b; }
        const View s = View(text).substr(a, b - a);
        if (!s.empty() && !rowish) { intro = s.size() < 120 && (text.find(':', b) != std::string::npos || title) ? s : ""; }
        if (s.size() > 2 && s != "Медиафайлы на Викискладе") {
            Piece p { {}, {}, rowish };
            p.counted = !numbered;
            if (rowish) { p.columns = intro; }
            put(rowish && numbered && item ? std::to_string(item) + ". " + std::string(s) : std::string(s), std::move(p), rowish ? item : 0, !fresh);
            if (rowish && !all.empty()) { points.emplace_back(all.size() - 1, all.back().places.size() - 1); }
            fresh = false;
        }
        text.clear();
        rowish = false;
        item = 0;
    }

    // Таблица прочитана: общие ячейки повторяются в каждой своей строке, у столбцов есть имена, у строк - номера
    void table() {
        struct Line { std::vector<std::string> cells; std::vector<char> heads, broad; bool same; bool wide; }; // same - продолжение прошлой строки; wide - подзаголовок во всю ширину
        struct Span { std::string text; int left = 0; bool head = false; };
        static constexpr size_t COLUMNS = 60, SHARED = 200;
        std::vector<Line> lines;
        std::vector<Span> spans(COLUMNS);
        size_t width = 0;
        for (auto & cells : grid.lines) {
            Line l { {}, {}, {}, false, cells.size() == 1 && cells[0].across > 1 };
            const auto carry = [&] {
                while (l.cells.size() < COLUMNS && spans[l.cells.size()].left > 0) {
                    Span & s = spans[l.cells.size()];
                    --s.left;
                    l.same |= l.cells.empty();
                    l.cells.push_back(s.text);
                    l.heads.push_back(s.head);
                    l.broad.push_back(false);
                }
            };
            for (Cell & c : cells) {
                carry();
                for (int k = 0; k < c.across && l.cells.size() < COLUMNS; ++k) {
                    if (c.down > 1) { spans[l.cells.size()] = { k ? "" : c.text.size() > SHARED ? std::string(shorten(c.text, SHARED)) + "…" : c.text, c.down - 1, c.head }; }
                    l.cells.push_back(k ? "" : c.text);
                    l.heads.push_back(c.head);
                    l.broad.push_back(c.across > 1);
                }
            }
            carry();
            width = std::max(width, l.cells.size());
            lines.push_back(std::move(l));
        }

        // Имена столбцов - верхние строки из одних заголовков
        std::vector<std::string> names(width);
        size_t top = 0;
        for (; top < lines.size() && !grid.box && lines[top].cells.size() > 1; ++top) {
            const Line & l = lines[top];
            if (std::find(l.heads.begin(), l.heads.end(), 0) != l.heads.end()) { break; }
            for (size_t i = 0; i < l.cells.size(); ++i) { if (!l.cells[i].empty() && names[i] != l.cells[i]) { names[i] += (names[i].empty() ? "" : " ") + l.cells[i]; } }
        }
        if (top == lines.size()) { top = 0; }
        if (grid.box) { // меню из одних букв: «100 м: М | Ж»
            size_t bare = 0;
            for (const Line & l : lines) { bare += l.cells.size() > 1 && !l.cells[1].empty() && std::all_of(l.cells.begin() + 1, l.cells.end(), [](const std::string & c) { return c.size() < 3 && (c.empty() || c[0] < '0' || c[0] > '9'); }); }
            if (bare > 4 && bare*2 > lines.size()) { grid = {}; return; }
        }
        std::vector<char> used(width);
        for (size_t i = top; i < lines.size(); ++i) { for (size_t c = 0; c < lines[i].cells.size(); ++c) { used[c] |= !lines[i].cells[c].empty() && !lines[i].broad[c]; } } // столбец портретов пуст

        Piece p { {}, {}, true };
        p.card = grid.box;
        p.table = top;
        p.columns = grid.caption;
        std::string s;
        if (top) {
            for (size_t c = 0; c < width; ++c) { if (used[c]) { s += (s.empty() ? "" : " | ") + names[c]; } }
            p.columns += (p.columns.empty() ? "" : ". ") + s;
        }
        if (p.columns.size() > 400) { p.columns = std::string(shorten(p.columns, 400)); }

        int own = 0;
        for (size_t i = top; i < lines.size(); ++i) { own += !lines[i].cells.empty() && !lines[i].same && place(lines[i].cells[0]); }
        p.counted = own < 2;
        // Своих номеров нет: «вторая строка» что-то значит, только если таблица идёт по времени
        bool dated = false;
        std::string all_names;
        int last = 0, steps = 0, back = 0;
        for (const std::string & x : names) {
            all_names += x + "|";
            for (View t : { "Reign", "Term", "Year", "elease", "Took office", "Год", "Дата", "Срок", "равлен", "Начал", "Период" }) { dated |= has(x, t); }
        }
        for (size_t i = top; i < lines.size(); ++i) {
            int y = 0;
            for (const std::string & c : lines[i].cells) { if (!y) { y = year(c); } }
            if (y && last) { ++steps; back += y < last; }
            if (y) { last = y; }
        }
        dated = top && (steps ? back*5 <= steps && (dated || steps*2 > (int) (lines.size() - top)) : dated);
        int n = all_names == columns ? counted : 0;
        columns = all_names;
        bool joins = false;
        for (size_t i = top; i < lines.size(); ++i) {
            const Line & l = lines[i];
            std::string s;
            size_t seen = 0;
            for (size_t c = 0; c < l.cells.size(); ++c) {
                if (top) { if (used[c] || !l.cells[c].empty()) { s += (seen++ ? " | " : "") + l.cells[c]; } continue; }
                if (l.cells[c].empty()) { continue; }
                if (!s.empty()) { s += seen == 1 && !l.wide ? ": " : " | "; } // в карточках первым стоит название
                s += l.cells[c];
                ++seen;
            }
            s = tidy(s);
            if (s.size() < 3) { continue; }
            int at = 0;
            if (!l.wide && !grid.box) {
                if (p.counted) {
                    const auto first = std::find_if(l.cells.begin(), l.cells.end(), [](const std::string & c) { return !c.empty(); });
                    const bool stand_in = first != l.cells.end() && (has(*first, "acting") || has(*first, "и. о.") || has(*first, "и.о.") || has(*first, "исполняющ")); // временные не в счёт
                    n += !l.same && !stand_in;
                    at = dated && !stand_in ? n : 0;
                } else if (!l.cells.empty()) { at = place(l.cells[0]); }
            }
            put(s, p, at, joins);
            joins = true;
        }
        counted = n;
        intro.clear();
        grid = {};
    }

    void edge() { if (tables) { add(" "); } else { flush(); } } // граница абзаца. Внутри таблицы она ничего не делит

    bool plain() const { // ближайшая таблица - только раскладка
        for (size_t i = open.size(); i--; ) { if (open[i].name == "table") { return open[i].plain; } }
        return true;
    }

    void start(View name, View tag) {
        if (name == "img") {
            if (!hides && has(attribute(tag, "class"), "mwe-math")) { // формула картинкой: рядом лежит её запись
                View f = attribute(tag, "alt");
                if (f.substr(0, 15) == "{\\displaystyle " && f.back() == '}') { f = f.substr(15, f.size() - 16); }
                add(" "); add(decode(f)); add(" ");
            }
            return;
        }
        if (name == "br") { if (!hides) { add(tables ? ", " : " "); } return; }
        if (any("hr input link meta source track wbr area base col embed param", { name })) { return; }
        const bool hide = hidden(name, tag);
        const bool part = name == "tr" || name == "td" || name == "th" || name == "tbody" || name == "thead";
        const bool flat = name == "table" ? has(attribute(tag, "role"), "presentation") || has(attribute(tag, "class"), "col-begin") || has(attribute(tag, "class"), "multicol") : part && plain();
        open.push_back({ name, hide, 0, flat });
        hides += hide;
        if (hides) { return; }
        power = name == "sup";
        if (flat) { edge(); }
        else if (name == "table") { if (!tables++) { flush(); const View look = attribute(tag, "style"); grid.box = has(attribute(tag, "class"), "infobox") || has(look, "float:right") || has(look, "float: right"); } else { add(" "); } }
        else if (name == "tr") { if (!rows++) { text.clear(); grid.lines.emplace_back(); } else { add(" "); } }
        else if (name == "td" || name == "th") {
            if (!cells++) { text.clear(); if (!grid.lines.empty()) { grid.lines.back().push_back({ {}, name == "th", count(tag, "colspan"), count(tag, "rowspan") }); } }
            else if (!text.empty()) { add(" "); }
        }
        else if (name == "li") {
            if (tables) { if (!text.empty() && text.back() != ' ') { add(", "); } return; }
            flush();
            rowish = true;
            int depth = 0;
            for (Open & o : open) { depth += o.name == "ul" || o.name == "ol"; }
            for (size_t i = open.size(); i--; ) {
                if (open[i].name != "ul" && open[i].name != "ol") { continue; }
                fresh = !open[i].items++ && depth == 1;
                item = depth == 1 ? open[i].items : 0; // у вложенных списков счёт свой, он только запутает
                numbered = open[i].name == "ol";
                break;
            }
        }
        else if (name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6') { if (tables) { add(" "); return; } flush(); level = name[1]; }
        else if (any("p div ul ol dl dd dt blockquote caption center", { name })) { // текст пункта бывает завёрнут в абзац
            if (tables) { add(" "); return; }
            const bool keep = rowish;
            const int same = item;
            flush();
            if (keep) { rowish = true; item = same; }
        }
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
            if (o.plain) { edge(); }
            else if (o.name == "table") { if (!(tables = std::max(0, tables - 1))) { rows = cells = 0; text.clear(); table(); } }
            else if (o.name == "tr") { rows = std::max(0, rows - 1); }
            else if (o.name == "td" || o.name == "th") { if (cells && !--cells && !grid.lines.empty() && !grid.lines.back().empty()) { grid.lines.back().back().text = tidy(std::move(text)); text.clear(); } }
            else if (o.name == "caption" && tables == 1 && !cells) { grid.caption = tidy(std::move(text)); text.clear(); }
            else if (level && o.name.size() == 2 && o.name[0] == 'h' && o.name[1] == level) { heading(); }
            else if (any("li p div ul ol dl dd dt blockquote caption center", { o.name }) && !tables) {
                title = o.name == "dt";
                flush();
                title = false;
                if ((o.name == "ul" || o.name == "ol") && std::none_of(open.begin(), open.end() - 1, [](const Open & x) { return x.name == "ul" || x.name == "ol"; })) { if (o.name == "ul") { judge(); } points.clear(); }
            }
        }
    }

    void heading() {
        intro.clear();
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
    if (r.tables) { r.table(); } // страница оборвалась посреди таблицы
    r.flush();
    return std::move(r.all);
}
