// Словарь модели: текст -> номера слов и обратно. Сами слова не копируются, а читаются из файла модели
#pragma once
#include "gguf.h"
#include "unicode.h"
#include <queue>
#include <string>
#include <string_view>
#include <vector>

class Vocab {
public:
    // Служебные знаки: из них строится разговор
    enum : int32_t { USER = 200000, MODEL = 200001, SYSTEM = 200002, TOOL = 200003, TEXT = 200004, STOP = 200006, THINK = 200008, END = 200010,
                     TOOLS = 200024, CALL = 200049 }; // TOOLS - список инструментов, CALL - модель вызывает один из них
    static constexpr int32_t WORDS = 199998; // дальше только служебные

    void load(const Gguf & file) {
        const auto it = file.arrays.find("tokenizer.ggml.tokens");
        if (it == file.arrays.end() || it->second.type != 8 || it->second.n < (uint64_t) WORDS) { throw std::runtime_error("в файле модели нет словаря"); }
        for (int i = 0, n = 0; i < 256; ++i) { // слова в файле записаны печатными знаками: остальные байты сдвинуты за 256
            const bool plain = (i > 32 && i < 127) || (i > 160 && i != 173);
            if (!plain) { shifted[n++] = i; }
        }
        base = it->second.p;
        at.resize(WORDS);
        table.assign(SIZE, -1);
        size_t p = 0;
        std::string w;
        for (int32_t id = 0; id < WORDS; ++id) {
            uint64_t len;
            memcpy(&len, base + p, 8);
            at[id] = p;
            p += 8 + len;
            w.clear();
            append(id, w);
            uint32_t h = hash(w);
            while (table[h] >= 0) { h = (h + 1) % SIZE; }
            table[h] = id;
        }
        for (int i = 0; i < 256; ++i) {
            const char c = i;
            if ((byte_id[i] = find({ &c, 1 })) < 0) { throw std::runtime_error("в словаре модели нет всех байтов"); }
        }
    }

    // Дописать к out байты слова. Знак текста может быть разрезан между словами: собирать целиком должен тот, кто печатает
    void append(int32_t id, std::string & out) const {
        if (id < 0 || id >= WORDS) { return; }
        each_byte(id, [&](uint8_t b) { out.push_back(b); return true; });
    }

    // Обычный текст: служебные знаки внутри него не распознаются, это просто буквы
    void encode(std::string_view text, std::vector<int32_t> & out) const {
        std::vector<uint32_t> code, start; // знаки и где они начинаются
        std::vector<uint8_t>  kind;
        for (size_t i = 0; i < text.size(); ) {
            uint32_t c = 0xFFFD;
            const size_t n = decode(text, i, c);
            code.push_back(c); start.push_back(i); kind.push_back(c == 0xFFFD ? OTHER : char_kind(c));
            i += n;
        }
        start.push_back(text.size());
        const int n = code.size();
        for (int i = 0; i < n; ) {
            const int j = piece(code, kind, i, n);
            merge(text.substr(start[i], start[j] - start[i]), out);
            i = j;
        }
    }

private:
    static constexpr uint32_t SIZE = 1 << 19;
    const uint8_t *       base = nullptr; // список слов в файле: длина (8 байт) и буквы
    std::vector<uint32_t> at;             // где в нём слово
    std::vector<int32_t>  table;          // поиск слова по буквам
    int32_t               byte_id[256];
    uint8_t               shifted[256] = { 0 };

    static uint32_t hash(std::string_view s) {
        uint64_t h = 1469598103934665603u;
        for (uint8_t c : s) { h = (h ^ c)*1099511628211u; }
        return (h ^ h >> 29) % SIZE;
    }

    template <typename F> bool each_byte(int32_t id, F && f) const {
        const uint8_t * p = base + at[id];
        uint64_t len;
        memcpy(&len, p, 8);
        p += 8;
        for (const uint8_t * end = p + len; p < end; ) {
            uint32_t c = *p++;
            if (c >= 0xC0 && p < end) { c = (c & 31) << 6 | (*p++ & 63); }
            if (!f(c < 256 ? (uint8_t) c : shifted[c & 255])) { return false; }
        }
        return true;
    }

    int32_t find(std::string_view s) const {
        for (uint32_t h = hash(s); table[h] >= 0; h = (h + 1) % SIZE) {
            size_t i = 0;
            if (each_byte(table[h], [&](uint8_t b) { return i < s.size() && (uint8_t) s[i++] == b; }) && i == s.size()) { return table[h]; }
        }
        return -1;
    }

    // Один знак UTF-8; испорченные байты идут по одному
    static size_t decode(std::string_view s, size_t i, uint32_t & c) {
        const uint8_t a = s[i];
        if (a < 0x80) { c = a; return 1; }
        const int n = a >= 0xF0 && a < 0xF5 ? 4 : a >= 0xE0 && a < 0xF0 ? 3 : a >= 0xC2 && a < 0xE0 ? 2 : 0;
        if (!n || i + n > s.size()) { return 1; }
        uint32_t v = a & (0x7F >> n);
        for (int k = 1; k < n; ++k) {
            if ((s[i + k] & 0xC0) != 0x80) { return 1; }
            v = v << 6 | (s[i + k] & 63);
        }
        c = v;
        return n;
    }

    // Конец куска, который начинается со знака i. Правила те же, по которым резали текст при обучении модели (как у GPT-4o):
    // слово с одним знаком впереди; до трёх цифр; знаки препинания; пробелы и переводы строк
    static int piece(const std::vector<uint32_t> & c, const std::vector<uint8_t> & k, int i, int n) {
        const auto loose = [&](int j) { return k[j] == LETTER || k[j] == MARK; };  // годится и как заглавная, и как строчная
        const auto big   = [&](int j) { return k[j] == UPPER || loose(j); };
        const auto small = [&](int j) { return k[j] == LOWER || loose(j); };
        const auto sign  = [&](int j) { return k[j] == OTHER || k[j] == MARK; };
        const auto tail  = [&](int j) { // английские окончания: 's 't 're 've 'm 'll 'd
            if (j + 1 >= n || c[j] != '\'') { return j; }
            const auto low = [&](int x) { return x >= n ? 0 : c[x] == 0x17F ? 's' : c[x] < 128 ? c[x] | 32 : 0; };
            const uint32_t a = low(j + 1), b = low(j + 2);
            if (a == 's' || a == 't' || a == 'm' || a == 'd') { return j + 2; }
            return (b == 'e' && (a == 'r' || a == 'v')) || (a == 'l' && b == 'l') ? j + 3 : j;
        };
        const bool lead = sign(i) || k[i] == SPACE;

        // заглавные, за ними хотя бы одна строчная
        for (int from = i + lead; from >= i; --from) {
            int j = from;
            while (j < n && big(j)) { ++j; }
            if (j < n && k[j] == LOWER) {
                while (j < n && small(j)) { ++j; }
                return tail(j);
            }
            while (j > from && !loose(j - 1)) { --j; }
            if (j > from) { return tail(j); }
        }
        // только заглавные
        for (int from = i + lead; from >= i; --from) {
            int j = from;
            while (j < n && big(j)) { ++j; }
            if (j > from) { return tail(j); }
        }
        if (k[i] == DIGIT) {
            int j = i + 1;
            while (j < n && j < i + 3 && k[j] == DIGIT) { ++j; }
            return j;
        }
        int j = i + (c[i] == ' ');
        if (j < n && sign(j)) {
            while (j < n && sign(j)) { ++j; }
            while (j < n && (k[j] == NEWLINE || c[j] == '/')) { ++j; }
            return j;
        }
        // пробелы: до последнего перевода строки; иначе последний пробел отходит к следующему слову
        int last = 0;
        for (j = i; j < n && k[j] >= SPACE; ++j) { if (k[j] == NEWLINE) { last = j + 1; } }
        return last ? last : j == n || j == i + 1 ? j : j - 1;
    }

    // Кусок целиком есть в словаре - готово. Иначе склеиваем соседей: каждый раз пару, чьё общее слово имеет меньший номер
    void merge(std::string_view s, std::vector<int32_t> & out) const {
        const int32_t whole = find(s);
        if (whole >= 0) { out.push_back(whole); return; }
        struct Part { int prev, next, len; int32_t id; };
        struct Pair { int32_t id; int at, len; bool operator<(const Pair & o) const { return id != o.id ? id > o.id : at > o.at; } };
        const int n = s.size();
        std::vector<Part> part(n);
        std::priority_queue<Pair> best;
        const auto offer = [&](int a) {
            const int b = part[a].next;
            if (b >= n) { return; }
            const int len = part[a].len + part[b].len;
            const int32_t id = len > LONGEST ? -1 : find(s.substr(a, len));
            if (id >= 0) { best.push({ id, a, len }); }
        };
        for (int i = 0; i < n; ++i) { part[i] = { i - 1, i + 1, 1, byte_id[(uint8_t) s[i]] }; }
        for (int i = 0; i < n; ++i) { offer(i); }
        while (!best.empty()) {
            const Pair p = best.top();
            best.pop();
            Part & a = part[p.at];
            if (!a.len || a.next >= n || a.len + part[a.next].len != p.len) { continue; } // пара уже распалась
            Part & b = part[a.next];
            a.id  = p.id;
            a.len = p.len;
            b.len = 0;
            a.next = b.next;
            if (a.next < n) { part[a.next].prev = p.at; }
            offer(p.at);
            if (a.prev >= 0) { offer(a.prev); }
        }
        for (int i = 0; i < n; i = part[i].next) { out.push_back(part[i].id); }
    }

    static constexpr int LONGEST = 256; // длиннее слов в словаре нет
};
