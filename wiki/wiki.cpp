#include "wiki.h"
#include "page.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>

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
    for (const std::u32string & x : split(query)) {
        std::string s;
        for (char32_t c : stem(x, tongue)) { put(s, c); }
        if (out.size() >= TERMS || std::any_of(out.begin(), out.end(), [&](const Word & w) { return w.stem == s; })) { continue; }
        Word w { s, spellings(x, tongue), 0 };
        double with = 0;
        for (const std::string & t : w.terms) { with += Glass::Posts(*full, t).total; }
        w.weight = std::log(1 + std::max(0.0, full->docs - with + 0.5)/(with + 0.5))*(dull[(int) tongue].count(s) ? DULL : 1);
        out.push_back(std::move(w));
    }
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
        if (!p.rows) { continue; }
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

std::string Wiki::find(const std::string & query, size_t most) const {
    const std::vector<Word> words = this->words(query);
    const std::vector<Found> found = search(words, CLOSE);
    if (found.empty()) { return {}; }
    double sum = 0;
    for (const Word & w : words) { sum += w.weight; }

    struct Part { size_t page, at; double score; };
    std::vector<std::vector<Piece>> pages;
    std::vector<Part> parts;
    std::vector<double> best; // лучшая оценка отрывка каждой статьи вместе с оценкой её самой
    const auto given = [&](const std::string & s) { const std::vector<std::string> v = stems(s, tongue); return std::set<std::string>(v.begin(), v.end()); };
    for (size_t k = 0; k < found.size() && k < PAGES; ++k) {
        pages.push_back(pieces(zim.content(found[k].page)));
        const std::set<std::string> title = given(title_of(found[k].page.path));
        double top = 0;
        for (size_t i = 0; i < pages.back().size(); ++i) {
            const Piece & p = pages.back()[i];
            std::map<std::string, int> counts;
            for (std::string & s : stems(p.text, tongue)) { ++counts[std::move(s)]; }
            const std::set<std::string> head = given(p.head);
            double s = 0;
            for (const Word & w : words) {
                const auto c = counts.find(w.stem);
                const double here = c == counts.end() ? 0 : 0.8 + 0.2*std::min(3, c->second)/3; // одно упоминание почти так же хорошо, как три
                s += w.weight*std::max({ here, title.count(w.stem) ? 0.55 : 0, head.count(w.stem) ? 0.5 : 0 });
            }
            s = s/sum + (p.head.empty() ? 0.06 : 0); // главное обычно сказано во вступлении
            parts.push_back({ k, i, s });
            top = std::max(top, s);
        }
        best.push_back(top + PAGE*found[k].score);
    }

    // Первой - статья, где нашёлся лучший отрывок: её вступление и то, что в ней сказано по вопросу
    std::vector<size_t> order(pages.size());
    for (size_t i = 0; i < order.size(); ++i) { order[i] = i; }
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return best[a] > best[b]; });
    std::string out;
    std::set<size_t> shown;
    for (size_t n = 0; n < order.size() && n < 2; ++n) {
        const size_t page = order[n];
        const std::vector<Piece> & all = pages[page];
        const size_t share = n ? most - std::min(most, out.size()) : most*3/4;
        if (share < 300 || (n && best[page] < NEAR*best[order[0]])) { break; }
        std::string s = "Статья «" + title_of(found[page].page.path) + "»\n";
        std::vector<Part> mine;
        for (const Part & p : parts) { if (p.page == page) { mine.push_back(p); } }
        std::stable_sort(mine.begin(), mine.end(), [](const Part & a, const Part & b) { return a.score > b.score; });
        size_t lead = 0;
        while (lead < all.size() && (all[lead].rows || !all[lead].head.empty() || all[lead].text.size() < 80)) { ++lead; }
        if (lead < all.size()) { s.append(shorten(all[lead].text, share*2/5)).append("\n"); }
        s += card(all, words, title_of(found[page].page.path), share/4);
        for (const Part & p : mine) {
            const size_t room = share - std::min(share, s.size());
            if (room < 160 || p.score < 0.6*mine[0].score) { break; }
            const Piece & x = all[p.at];
            if (p.at == lead || (x.rows && x.head.empty())) { continue; } // это уже показано
            if (!x.head.empty()) { s += "[" + x.head + "] "; }
            s.append(shorten(x.text, room)).append("\n");
        }
        out += s;
        shown.insert(page);
    }
    std::string more;
    for (size_t i = 0, n = 0; i < found.size() && n < 3; ++i) { if (!shown.count(i)) { more += (n++ ? "; " : "") + title_of(found[i].page.path); } }
    if (!more.empty()) { out += "Другие статьи: " + more; }
    return out;
}
