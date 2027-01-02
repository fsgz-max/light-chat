#include "wiki.h"
#include "page.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

static constexpr size_t TERMS = 12, ROUGH = 600, CLOSE = 40, PAGES = 8; // слов в запросе; сколько статей оценивать на глаз, точнее и читать целиком

// Подобраны по 80 вопросам с известными ответами; от небольших перемен результат не меняется
static constexpr double NAME = 0.5, SIZE = 0.1, LONG = 0.3, DULL = 0.1, PAGE = 0.6;
static constexpr double NEAR = 0.85; // вторую статью показываем, если она почти так же хороша // цена заголовка, величины статьи, поправки на длину, служебного слова и самой статьи против отрывка

Wiki::Wiki(int fd) : zim(fd) {
    Zim::Entry e;
    if (!zim.find('X', "fulltext/xapian", e)) { throw std::runtime_error("В этом файле Википедии нет индекса для поиска: нужен другой, не «nofts»"); }
    full = std::make_unique<Glass>(zim.file(), zim.place(e));
    if (zim.find('X', "title/xapian", e)) { names = std::make_unique<Glass>(zim.file(), zim.place(e)); }
    language = zim.meta("Language");
    title    = zim.meta("Title");
    date     = zim.meta("Date");
    articles = full->docs;
    tongue   = language == "rus" ? Tongue::RUSSIAN : language == "eng" ? Tongue::ENGLISH : Tongue::OTHER;
}

static std::string title_of(const std::string & path) {
    std::string s = path;
    std::replace(s.begin(), s.end(), '_', ' ');
    return s;
}

// Слова, из которых строят вопрос: сами по себе они ни о чём не говорят
static constexpr const char * PLAIN = "когда кто что такое где какой какая какое какие каком какого какова каков сколько почему зачем как чей чья был была было были это есть ли же "
    "в во на из от до по для при с со и или о об у к за год году года дата число количество самый самая самое самые первый первая время мир мире человек "
    "when who what which where why how many much did does do is are was were the a an of in on at by to for from and or with first year date number most world";

std::vector<Wiki::Word> Wiki::words(const std::string & query) const {
    static const auto plain = [](Tongue t) { const std::vector<std::string> v = stems(PLAIN, t); return std::set<std::string>(v.begin(), v.end()); };
    static const std::set<std::string> dull[] = { plain(Tongue::OTHER), plain(Tongue::RUSSIAN), plain(Tongue::ENGLISH) };
    std::vector<Word> out;
    const auto digits = [](const std::u32string & x) { return std::all_of(x.begin(), x.end(), [](char32_t c) { return c >= '0' && c <= '9'; }); };
    std::u32string before;
    for (const std::u32string & x : split(query)) {
        const std::u32string last = std::exchange(before, x);
        int number = ordinal(x, tongue);
        if (!last.empty() && digits(last) && x.size() < 4 && !out.empty() && out.back().number) { // «16-й» распалось на два слова
            static const std::set<std::u32string> ENDS = { U"й", U"я", U"е", U"го", U"му", U"м", U"ю", U"ый", U"ой", U"ий", U"ая", U"ое", U"ого" };
            if (ENDS.count(x)) { out.back().ordinal = true; continue; }
        }
        if (number && number < 10 && tens(last, tongue) && !out.empty()) { number += tens(last, tongue); out.pop_back(); } // «двадцать первый»
        const bool order = number;
        if (!number && x.size() < 4 && digits(x)) { for (char32_t c : x) { number = number*10 + int(c - '0'); } }
        std::string s;
        for (char32_t c : stem(x, tongue)) { put(s, c); }
        if (out.size() >= TERMS || std::any_of(out.begin(), out.end(), [&](const Word & w) { return w.stem == s; })) { continue; }
        Word w { s, spellings(x, tongue), 0, 0, number, order };
        double with = 0;
        for (const std::string & t : w.terms) { with += Glass::Posts(*full, t).total; }
        w.need = w.weight = std::log(1 + std::max(0.0, full->docs - with + 0.5)/(with + 0.5))*(dull[(int) tongue].count(s) ? DULL : 1);
        out.push_back(std::move(w));
    }
    // Номер важен не меньше прочих слов, но и не больше: редкое «шестнадцатый» иначе перевесит и президента, и страну
    double sum = 0, n = 0;
    for (const Word & w : out) { if (!w.ordinal && !dull[(int) tongue].count(w.stem)) { sum += w.weight; ++n; } }
    for (Word & w : out) { if (w.number && n) { w.need = w.ordinal ? sum/n : std::max(w.need, sum/n/2); if (!w.ordinal) { w.weight = std::max(w.weight, sum/n/3); } } } // а «3» и «9» есть в каждой статье, но в вопросе они не зря
    return out;
}

namespace {
// Слово запроса: списки документов всех его записей, слитые в один
struct Term {
    std::vector<Glass::Posts> lists;
    double weight;
    uint32_t total = 0, doc = 0, count = 0;
    Term(const Glass & g, const std::vector<std::string> & terms, const char * mark, double weight) : weight(weight) {
        for (const std::string & t : terms) { Glass::Posts p(g, mark + t); if (p.total) { total += p.total; lists.push_back(std::move(p)); } }
        for (Glass::Posts & p : lists) { p.next(); }
    }
    bool next() { // у пройденного списка номер документа - самый большой
        doc = ~0u;
        for (const Glass::Posts & p : lists) { doc = std::min(doc, p.doc); }
        count = 0;
        if (doc == ~0u) { return false; }
        for (Glass::Posts & p : lists) { if (p.doc == doc) { count += p.count; p.next(); } }
        return true;
    }
};
struct Doc { uint32_t id; double score; std::vector<uint32_t> counts; };
}
static bool better(const Doc & a, const Doc & b) { return a.score > b.score; }

// Идём по спискам документов всех слов сразу, по возрастанию номера; rate(id, counts) оценивает документ. Остаются лучшие
template <typename F> static std::vector<Doc> merge(std::vector<Term> & terms, size_t keep, F && rate) {
    std::vector<Doc> best;
    std::vector<uint32_t> counts(terms.size());
    for (Term & t : terms) { t.next(); }
    while (true) {
        uint32_t id = ~0u;
        for (const Term & t : terms) { id = std::min(id, t.doc); }
        if (id == ~0u) { return best; }
        for (size_t i = 0; i < terms.size(); ++i) {
            Term & t = terms[i];
            counts[i] = 0;
            if (t.doc == id) { counts[i] = t.count; t.next(); }
        }
        const double s = rate(id, counts);
        if (s <= 0 || (best.size() == keep && s <= best.front().score)) { continue; }
        if (best.size() == keep) { std::pop_heap(best.begin(), best.end(), better); best.pop_back(); }
        best.push_back({ id, s, counts });
        std::push_heap(best.begin(), best.end(), better);
    }
}

std::vector<Wiki::Found> Wiki::search(const std::vector<Word> & words, size_t most) const {
    double sum = 0;
    for (const Word & w : words) { sum += w.weight; }
    std::map<std::string, Found> all; // путь -> статья
    const auto add = [&](const std::string & path, double text, double name) { // путь начинается с пространства имён: C/Луна
        Zim::Entry e;
        if (path.size() < 3 || !zim.find(path[0], path.substr(2), e)) { return; }
        const auto [at, fresh] = all.try_emplace(e.path, Found { e, 0, 0, 0, 0 });
        Found & f = at->second;
        f.text = std::max(f.text, text);
        f.name = std::max(f.name, name);
        if (fresh) { f.size = std::clamp(std::log2(zim.length(e)/50e3), -2.0, 4.0); } // о важном пишут много
    };
    // Насколько заголовок и запрос об одном: какую часть запроса он покрывает и нет ли в нём лишних слов
    const auto match = [&](double weight, double known, double size) { return weight/sum*(0.4 + 0.6*std::min(1.0, known/std::max(1.0, size))); };

    // По тексту
    std::vector<Term> terms;
    for (const Word & w : words) { Term t(*full, w.terms, "", w.weight); if (t.total) { terms.push_back(std::move(t)); } }
    // слова, которые есть почти везде, ничего не уточняют, а читать их списки дольше всего
    const auto common = [&](const Term & t) { return t.total >= full->docs/8; };
    if (!std::all_of(terms.begin(), terms.end(), common)) { terms.erase(std::remove_if(terms.begin(), terms.end(), common), terms.end()); }
    const auto bm25 = [&](const std::vector<uint32_t> & c, double length) {
        double s = 0;
        for (size_t i = 0; i < c.size(); ++i) { if (c[i]) { s += terms[i].weight*c[i]*2.2/(c[i] + 1.2*(1 - LONG + LONG*length)); } }
        return s/(2.2*sum);
    };
    std::vector<Doc> docs = merge(terms, ROUGH, [&](uint32_t, const std::vector<uint32_t> & c) { return bm25(c, 1); });
    std::sort(docs.begin(), docs.end(), [](const Doc & a, const Doc & b) { return a.id < b.id; });
    Glass::Facts facts(*full);
    std::map<uint32_t, double> texts;
    for (Doc & d : docs) {
        const double length = facts.length(d.id)/full->usual;
        texts[d.id] = bm25(d.counts, length);
        d.score = texts[d.id] + SIZE*std::clamp(std::log2(length), -2.0, 4.0);
    }
    std::sort(docs.begin(), docs.end(), better);
    for (size_t i = 0; i < docs.size() && i < CLOSE; ++i) {
        const std::string path = facts.path(docs[i].id);
        const std::vector<std::string> mine = stems(title_of(path.substr(std::min<size_t>(2, path.size()))), tongue);
        double w = 0, n = 0;
        for (const Word & x : words) { if (std::find(mine.begin(), mine.end(), x.stem) != mine.end()) { w += x.weight; ++n; } }
        add(path, texts[docs[i].id], match(w, n, mine.size()));
    }

    // По заголовкам: «Эверест» - перенаправление на «Джомолунгму», текст статей о нём не знает
    if (names) {
        std::vector<Term> heads;
        for (const Word & w : words) {
            Term t(*names, w.terms, "Z", w.weight);
            if (!t.total) { t = Term(*names, w.terms, "", w.weight); } // у чисел основы нет
            if (t.total) { heads.push_back(std::move(t)); }
        }
        Glass::Facts about(*names);
        docs = merge(heads, CLOSE, [&](uint32_t id, const std::vector<uint32_t> & c) {
            double w = 0, n = 0;
            for (size_t i = 0; i < c.size(); ++i) { if (c[i]) { w += heads[i].weight; ++n; } }
            return w < 0.2*sum ? 0 : match(w, n, (about.length(id) - 1)/2.0); // каждое слово записано дважды: как есть и основой
        });
        for (const Doc & d : docs) {
            double w = 0; // сколько весят слова её текста, индекс по номеру статьи не скажет. Но то, что стоит в заголовке, в тексте повторяется много раз
            for (size_t i = 0; i < d.counts.size(); ++i) { if (d.counts[i]) { w += heads[i].weight; } }
            add(about.path(d.id), 0.9*w/sum, d.score);
        }
    }

    std::vector<Found> out;
    for (auto & [path, f] : all) { f.score = f.text + NAME*f.name + SIZE*f.size; out.push_back(f); }
    std::sort(out.begin(), out.end(), [](const Found & a, const Found & b) { return a.score > b.score; });
    if (out.size() > most) { out.resize(most); }
    return out;
}

// Строки карточки статьи. Сначала те, где есть слова запроса: «Длина: 3530 км». Слова из заголовка не в счёт, они там повсюду
std::string Wiki::card(const std::vector<Piece> & all, const std::vector<Word> & words, const std::string & title, size_t most) const {
    const std::vector<std::string> known = stems(title, tongue);
    std::string fit, rest, over; // over - подзаголовок: «Население», а под ним «• Город: 2 415 266»
    for (const Piece & p : all) {
        if (!p.head.empty()) { break; }
        if (!p.card && (!p.rows || p.table)) { continue; }
        for (size_t a = 0; a < p.text.size(); ) {
            const size_t b = std::min(p.text.find('\n', a), p.text.size());
            std::string line = p.text.substr(a, b - a) + "\n";
            a = b + 1;
            const bool sub = line.rfind("•", 0) == 0;
            if (!sub) { over = line.find(": ") == std::string::npos ? line.substr(0, line.size() - 1) + " " : ""; }
            if (line.find(": ") == std::string::npos) { continue; }
            if (sub) { line = over + line; }
            const std::vector<std::string> has = stems(line, tongue);
            const bool fits = std::any_of(words.begin(), words.end(), [&](const Word & w) { return std::find(has.begin(), has.end(), w.stem) != has.end() && std::find(known.begin(), known.end(), w.stem) == known.end(); });
            std::string & to = fits ? fit : rest;
            if (to.size() + line.size() < (fits ? most : most/2)) { to += line; }
        }
    }
    return fit.empty() ? rest : fit;
}

// Год внутри промежутка: «14 сентября 1901 — 4 марта 1909» отвечает и на вопрос о 1905. Чем промежуток уже, тем вернее: годы жизни не в счёт
static double during(const std::string & row, int year) {
    int from = 0;
    double best = 0;
    for (size_t i = 0; i < row.size(); ) {
        if (row[i] < '0' || row[i] > '9') { ++i; continue; }
        size_t n = i;
        while (n < row.size() && row[n] >= '0' && row[n] <= '9') { ++n; }
        if (n - i == 4) {
            const int y = atoi(row.substr(i, 4).c_str());
            if (from && from <= year && year <= y && y - from <= 25) { best = std::max(best, y - from <= 12 ? 0.9 : 0.7); }
            from = y;
        }
        i = n;
    }
    return best;
}

// Стоит ли слово рядом с тем же соседом, что и в вопросе
static bool beside(const std::vector<std::string> & text, const std::string & word, const std::vector<Wiki::Word> & words, size_t at) {
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] != word) { continue; }
        for (size_t k = i < 2 ? 0 : i - 2; k < text.size() && k <= i + 2; ++k) {
            if ((at && text[k] == words[at - 1].stem) || (at + 1 < words.size() && text[k] == words[at + 1].stem)) { return true; }
        }
    }
    return false;
}

// Есть ли ячейка, где стоит только это число или с него она начинается: «1994, (67th)»
static bool cell(const std::string & row, const std::string & what) {
    for (size_t a = row.find(what); a != std::string::npos; a = row.find(what, a + 1)) {
        const size_t b = a + what.size();
        if ((!a || (a > 1 && row.compare(a - 2, 2, "| ") == 0)) && (b == row.size() || row.compare(b, 2, " |") == 0 || row[b] == ',' || row[b] == '.' || row.compare(b, 2, " (") == 0)) { return true; }
    }
    return false;
}

// Строка таблицы покороче: в каждой ячейке остаётся начало
static std::string brief(const std::string & row, size_t most) {
    if (row.size() <= most) { return row; }
    std::string s;
    for (size_t a = 0; a <= row.size(); ) {
        const size_t b = std::min(row.find(" | ", a), row.size());
        const std::string cell = row.substr(a, b - a), part(shorten(cell, std::max<size_t>(60, most/4)));
        s += (a ? " | " : "") + part + (part.size() < cell.size() ? "…" : "");
        a = b + 3;
    }
    return s.size() <= most ? s : std::string(shorten(s, most)) + "…";
}

// «Список президентов Финляндии»: перечень ровно того, о чём спрашивают. Сам по себе короткий и в поиске стоит ниже
bool Wiki::list(const std::string & path, const std::vector<Word> & words) const {
    if (path.rfind("Список_", 0) != 0 && path.rfind("List_of_", 0) != 0) { return false; }
    const std::vector<std::string> have = stems(title_of(path), tongue);
    double all = 0, in = 0;
    for (const Word & w : words) { all += w.need; if (std::find(have.begin(), have.end(), w.stem) != have.end()) { in += w.need; } }
    return in >= 0.8*all;
}

std::string Wiki::find(const std::string & query, size_t most) const {
    const std::vector<Word> words = this->words(query);
    std::vector<Found> found = search(words, CLOSE);
    size_t many = PAGES;
    std::vector<Word> rest; // «второй президент Финляндии»: статья зовётся «Президент Финляндии», а «второй» - её строка
    for (const Word & w : words) { if (!w.ordinal) { rest.push_back(w); } }
    if (!rest.empty() && rest.size() < words.size()) {
        found.resize(std::min(found.size(), PAGES));
        std::vector<Found> also = search(rest, CLOSE);
        for (size_t i = 0, lists = 0; i < also.size(); ++i) {
            Found & f = also[i];
            if (i >= PAGES && (lists >= 3 || !list(f.page.path, rest))) { continue; }
            lists += i >= PAGES;
            const auto same = std::find_if(found.begin(), found.end(), [&](const Found & x) { return x.page.path == f.page.path; });
            if (same == found.end()) { found.push_back(std::move(f)); } else { same->score = std::max(same->score, f.score); }
        }
        std::stable_sort(found.begin(), found.end(), [](const Found & a, const Found & b) { return a.score > b.score; });
        many = found.size();
    }
    if (found.empty()) { return {}; }
    double sum = 0;
    for (const Word & w : words) { sum += w.need; }

    const bool exactly = std::any_of(words.begin(), words.end(), [](const Word & w) { return w.number || (w.stem.size() == 4 && w.stem[0] >= '1' && w.stem[0] <= '2'); }); // спрашивают о номере или о годе

    struct Part { size_t page, at, from, to; double score; bool row; int place; bool sure; }; // row - строка таблицы, place - её номер, если посчитан здесь и отвечает на вопрос, sure - отвечает номер, записанный в ней самой
    std::vector<std::vector<Piece>> pages;
    std::vector<Part> parts;
    std::vector<double> best; // лучшая оценка отрывка каждой статьи вместе с оценкой её самой
    const auto given = [&](const std::string & s) { const std::vector<std::string> v = stems(s, tongue); return std::set<std::string>(v.begin(), v.end()); };
    for (size_t k = 0; k < found.size() && k < many; ++k) {
        pages.push_back(pieces(zim.content(found[k].page)));
        const std::vector<std::string> name = stems(title_of(found[k].page.path), tongue);
        const std::set<std::string> title(name.begin(), name.end());
        std::set<std::string> head, columns;
        std::string head_, columns_;
        double exact = 0, extra = 0; // нет ли в заголовке лишнего: «Администрация президента Украины» - не о президентах
        for (const std::string & s : name) { if (std::any_of(words.begin(), words.end(), [&](const Word & w) { return w.stem == s; })) { ++exact; } else { extra += s.size() > 3 && s != "список" && s != "list"; } }
        exact = exact ? exact/(exact + extra) : 0;
        size_t bytes = 0, inside = 0;
        for (const Piece & p : pages.back()) { bytes += p.text.size(); inside += p.table ? p.text.size() : 0; }
        const bool listy = inside > bytes/2 || (exact > 0.75 && inside > bytes/4); // статья-таблица: весь её смысл в строках
        double top = 0;
        for (size_t i = 0; i < pages.back().size(); ++i) {
            const Piece & p = pages.back()[i];
            if (p.head != head_) { head = given(head_ = p.head); }
            if (p.columns != columns_) { columns = given(columns_ = p.columns); }
            const auto rate = [&](size_t from, size_t to, int place, bool row) {
                const std::string text = p.text.substr(from, to - from);
                const std::vector<std::string> mine = stems(text, tongue);
                std::map<std::string, int> counts;
                for (const std::string & s : mine) { ++counts[s]; }
                double s = 0;
                bool full = true;
                int counted = 0;
                bool sure = false;
                double answer = 0; // строка с нужным номером
                bool own = false; // в самой строке есть то, чего нет ни в заголовках, ни в именах столбцов
                std::vector<double> here(words.size());
                for (size_t j = 0; j < words.size(); ++j) {
                    const Word & w = words[j];
                    const auto c = counts.find(w.stem);
                    here[j] = c == counts.end() ? 0 : 0.8 + 0.2*std::min(3, c->second)/3; // одно упоминание почти так же хорошо, как три
                    if (here[j] && w.number && words.size() > 1 && !beside(mine, w.stem, words, j)) { here[j] = 0.2; } // «второй президент», а не «второй тур»
                    else if (here[j] && w.ordinal && words.size() > 1) { answer = 0.1*exact; }
                    if (row) {
                        const bool digits = w.stem[0] >= '0' && w.stem[0] <= '9';
                        if (digits && counts.count(w.stem) && cell(text, w.stem)) { here[j] = 1; }
                        if (!here[j] && digits && w.stem.size() == 4) { here[j] = during(text, atoi(w.stem.c_str())); }
                        if (w.number && place == w.number && (!p.counted || w.ordinal)) { here[j] = std::max(here[j], !p.table ? 0.6 : p.counted ? 0.75 : 1); counted = p.counted && p.table ? place : 0; if (w.ordinal && p.table) { answer = 0.15*exact; sure = !p.counted; } }
                        own |= here[j] > 0.5 && !title.count(w.stem) && !head.count(w.stem) && !columns.count(w.stem);
                    }
                }
                for (size_t j = 0; j < words.size(); ++j) { // строка без заголовка таблицы ничего не значит, но сама его не повторяет
                    const Word & w = words[j];
                    double about = std::max({ title.count(w.stem) ? (own || listy ? 0.8 : 0.55) : 0, head.count(w.stem) ? (own || listy ? 0.8 : 0.5) : 0, columns.count(w.stem) ? (own || listy ? 0.7 : 0.5) : 0 });
                    if (about && w.ordinal && words.size() > 1 && !beside(name, w.stem, words, j)) { about = 0.2; }
                    if (row && about && here[j] && here[j] < 1) { here[j] = about + 0.05; } // вся таблица об этом, строку слово не выделяет
                    s += w.need*std::max(here[j], about);
                    full &= std::max(here[j], about) >= 0.7 || w.need < 0.2*sum/words.size();
                }
                if (full && exactly) { answer += 0.1; } // номер или год на месте, и всё остальное тоже
                s = s/sum + answer + (p.head.empty() && (!row || own) ? 0.06 : 0); // главное обычно сказано во вступлении
                parts.push_back({ k, i, from, to, s, row, counted, sure });
                top = std::max(top, s);
            };
            if (!p.rows || p.card) { rate(0, p.text.size(), 0, false); continue; }
            const bool each = p.table || rest.size() < words.size(); // список без вопроса о номере берётся несколькими строками сразу
            if (!each) { rate(0, p.text.size(), 0, false); continue; }
            for (size_t a = 0, n = 0; a < p.text.size(); ++n) {
                const size_t b = std::min(p.text.find('\n', a), p.text.size());
                rate(a, b, n < p.places.size() ? p.places[n] : 0, true);
                a = b + 1;
            }
        }
        // В вопросе третий сезон, а статья о шестом; спросили о 1966, а она о 1982. И наоборот: «1966 FIFA World Cup» - ровно о том
        double number = 0;
        for (const Word & w : words) { if (w.stem[0] >= '0' && w.stem[0] <= '9') { number = title.count(w.stem) ? 0.15 : std::any_of(name.begin(), name.end(), [](const std::string & s) { return s[0] >= '0' && s[0] <= '9'; }) ? -0.15 : 0; if (number > 0) { break; } } }
        best.push_back(top + PAGE*found[k].score + number);
    }

    // Первой - статья, где нашёлся лучший отрывок: её вступление и то, что в ней сказано по вопросу
    std::vector<size_t> order(pages.size());
    for (size_t i = 0; i < order.size(); ++i) { order[i] = i; }
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return best[a] > best[b]; });
    std::string out;
    std::set<size_t> shown;
    // Второй президент Финляндии уже есть под своим номером - вторая строка списка председателей партии только собьёт
    bool known = !order.empty() && std::any_of(parts.begin(), parts.end(), [&](const Part & p) { return p.page == order[0] && p.sure; });
    for (size_t n = 0; n < order.size() && n < 2; ++n) {
        const size_t page = order[n];
        const std::vector<Piece> & all = pages[page];
        const size_t share = n ? most - std::min(most, out.size()) : most*3/4;
        if (share < 300 || (n && best[page] < NEAR*best[order[0]])) { break; }
        std::string s = "Статья «" + title_of(found[page].page.path) + "»\n";
        std::vector<Part> mine;
        for (const Part & p : parts) { if (p.page == page && !(known && p.place)) { mine.push_back(p); } }
        if (mine.empty()) { continue; }
        known |= std::any_of(mine.begin(), mine.end(), [](const Part & p) { return p.place != 0; });
        std::stable_sort(mine.begin(), mine.end(), [](const Part & a, const Part & b) { return a.score > b.score; });
        size_t lead = 0;
        while (lead < all.size() && (all[lead].rows || !all[lead].head.empty() || all[lead].text.size() < 80)) { ++lead; }
        if (lead < all.size()) { s.append(shorten(all[lead].text, mine[0].row ? share/5 : share*2/5)).append("\n"); } // ответ в таблице - вступление покороче
        s += card(all, words, title_of(found[page].page.path), share/4);
        std::set<std::string> tables; // показанные таблицы
        for (const Part & p : mine) {
            const size_t room = share - std::min(share, s.size());
            if (room < 160 || p.score < 0.6*mine[0].score) { break; }
            const Piece & x = all[p.at];
            if (p.at == lead || (x.card && x.head.empty())) { continue; } // это уже показано
            if (!p.row) {
                if (!x.head.empty()) { s += "[" + x.head + "] "; }
                s.append(shorten(x.text, room)).append("\n");
                continue;
            }
            if (!tables.insert(x.head + "\n" + x.columns).second) { continue; }
            std::vector<Part> rows; // все строки этой таблицы, которые подходят не хуже, по порядку
            for (const Part & q : mine) { if (q.row && q.score > p.score - 0.08 && all[q.at].head == x.head && all[q.at].columns == x.columns) { rows.push_back(q); } }
            std::sort(rows.begin(), rows.end(), [](const Part & a, const Part & b) { return a.at != b.at ? a.at < b.at : a.from < b.from; });
            std::string t = x.head.empty() ? "" : "[" + x.head + "] ";
            if (!x.columns.empty()) { t += std::string(x.table ? "Таблица: " : "") + std::string(shorten(x.columns, most/10)) + "\n"; }
            const auto line = [&](const Part & q) { return (q.place ? std::to_string(q.place) + "-я строка: " : "") + brief(all[q.at].text.substr(q.from, q.to - q.from), most/8) + "\n"; };
            // Подходят все подряд - значит, вопрос о таблице целиком: хватит начала и последней строки, там обычно нынешний рекорд
            const bool any = rows.size() > 5;
            const std::string last = any ? line(rows.back()) : "";
            const size_t limit = any ? std::max<size_t>(room/2, std::min<size_t>(room, 700)) : room;
            size_t n = 0;
            for (; n < rows.size(); ++n) {
                const std::string one = line(rows[n]);
                if (t.size() + one.size() + (n + 1 < rows.size() ? last.size() + 4 : 0) > limit) { break; }
                t += one;
            }
            if (n && n < rows.size() && any) { t += "…\n" + last; }
            if (n) { s += t; }
        }
        out += s;
        shown.insert(page);
    }
    std::string more;
    for (size_t i = 0, n = 0; i < found.size() && n < 3; ++i) { if (!shown.count(i)) { more += (n++ ? "; " : "") + title_of(found[i].page.path); } }
    if (!more.empty()) { out += "Другие статьи: " + more; }
    return out;
}
