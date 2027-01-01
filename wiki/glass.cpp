#include "glass.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <unistd.h>
#include <zlib.h>

[[noreturn]] static void bad() { throw std::runtime_error("Поисковый индекс Википедии повреждён"); }
static void must(bool ok) { if (!ok) { bad(); } }

void File::read(uint64_t at, void * to, size_t n) const {
    for (char * p = (char *) to; n; ) {
        const ssize_t k = pread(fd, p, n, at);
        if (k <= 0) { throw std::runtime_error("Не удалось прочитать файл Википедии"); }
        p += k; at += k; n -= k;
    }
}

static int two(const uint8_t * p) { return p[0] << 8 | p[1]; }

// Число по семь бит, младшие вперёд
static uint32_t number(const std::string & s, size_t & at) {
    uint64_t v = 0;
    for (int shift = 0; ; shift += 7) {
        must(at < s.size() && shift < 64);
        const uint8_t c = s[at++];
        v |= (uint64_t) (c & 127) << shift;
        if (c < 128) { return std::min<uint64_t>(v, ~0u); }
    }
}

// Номер документа в ключе: записан так, чтобы ключи стояли по порядку номеров. Единицы в начале говорят, сколько в нём байт
static std::string ordered(uint32_t v) {
    int more = 0;
    while (v >> (15 + 7*more)) { ++more; }
    std::string s;
    for (int i = more + 1; i >= 0; --i) { s.push_back(i < 4 ? v >> 8*i : 0); }
    s[0] |= 0xFF00 >> more;
    return s;
}
static uint32_t ordered(const std::string & s, size_t at) {
    must(at < s.size());
    const uint8_t c = s[at];
    int more = 0;
    while (more < 8 && c & 0x80 >> more) { ++more; }
    must(at + more + 2 <= s.size() && more < 4);
    uint32_t v = c & 0x7F >> more;
    for (int i = 1; i < more + 2; ++i) { v = v << 8 | (uint8_t) s[at + i]; }
    return v;
}

Glass::Glass(const File & f, uint64_t at) : f(f), at(at) {
    std::string s(512, 0);
    f.read(at, s.data(), s.size());
    must(s.compare(0, 14, "\x0f\x0dXapian Glass") == 0);
    size_t p = 32; // дальше - описания шести таблиц
    number(s, p);
    for (int i = 0; i < 6; ++i) {
        const uint32_t root = number(s, p), form = number(s, p);
        number(s, p);
        const uint32_t size = number(s, p) << 11;
        number(s, p);
        p += number(s, p);
        const int table = i == 0 ? POSTS : DATA;
        if (i < 2) { must(!(form & 1) && size >= 2048 && size <= 65536 && form >> 2 < 12); tables[table] = { root, size, (int) (form >> 2) }; }
    }
    docs = number(s, p);
    for (int i = 0; i < 5; ++i) { number(s, p); }
    uint64_t words = 0;
    for (int shift = 0; p < s.size(); shift += 7) { words |= (uint64_t) (s[p] & 127) << shift; if (!(s[p++] & 128)) { break; } }
    must(docs > 0);
    usual = std::max(1.0, (double) words/docs);
}

// ---- дерево ----

// Блок: [5] - сколько ступеней до листьев, [9] - где кончается список записей, с 11 - их места по два байта
static int count(const std::vector<uint8_t> & b) { return (two(&b[9]) - 11)/2; }

void Glass::Cursor::load(Level & l, uint32_t n) const {
    if (l.n == n) { return; }
    const Table & t = g->tables[table];
    l.b.resize(t.size + 8);
    l.n = ~0u;
    g->f.read(g->at + (uint64_t) n*t.size, l.b.data(), t.size);
    must(two(&l.b[9]) >= 13 && two(&l.b[9]) <= (int) t.size && l.b[4] == t.level - (&l - path.data()));
    l.n = n;
}

// Запись листа: длина с пометками, ключ, номер части (если не первая), содержимое. Запись ветки: номер блока, ключ, номер части
struct Item { const uint8_t * key, * body, * end; int length, part; bool last, packed; };
static Item item(const std::vector<uint8_t> & b, int i) {
    const size_t at = two(&b[11 + 2*i]);
    must(at + 7 <= b.size());
    const uint8_t * p = &b[at];
    const bool leaf = b[4] == 0;
    Item t;
    t.length = p[leaf ? 2 : 4];
    t.key = p + (leaf ? 3 : 5);
    t.body = t.key + t.length;
    const int head = leaf ? two(p) : 0;
    t.end = leaf ? p + (head & 0x1FFF) + 3 : t.body + 2;
    t.last = head & 0x4000;
    t.packed = head & 0x8000;
    must(t.end <= b.data() + b.size() && t.body <= t.end);
    t.part = 1;
    if (!leaf || !(head & 0x2000)) { must(t.body + 2 <= t.end); t.part = two(t.body); t.body += 2; }
    return t;
}

int Glass::Cursor::compare(const Level & l, int i, const std::string & key) const {
    const Item t = item(l.b, i);
    const int c = memcmp(t.key, key.data(), std::min<size_t>(t.length, key.size()));
    return c ? c : t.length != (int) key.size() ? t.length - (int) key.size() : t.part - 1;
}

bool Glass::Cursor::seek(const std::string & key) {
    const Table & t = g->tables[table];
    path.resize(t.level + 1);
    uint32_t n = t.root;
    for (Level & l : path) {
        load(l, n);
        int a = 0, b = count(l.b); // ищем первую, которая больше
        while (a < b) { const int m = (a + b)/2; if (compare(l, m, key) <= 0) { a = m + 1; } else { b = m; } }
        const bool leaf = &l == &path.back();
        l.i = leaf ? a - 1 : std::max(0, a - 1);
        if (!leaf) { const size_t p = two(&l.b[11 + 2*l.i]); n = (uint32_t) two(&l.b[p]) << 16 | two(&l.b[p + 2]); }
    }
    bool found = true;
    if (path.back().i < 0) { path.back().i = 0; found = step(-1); }
    while (found && item(path.back().b, path.back().i).part > 1) { found = step(-1); } // попали в середину длинной
    return found;
}

bool Glass::Cursor::step(int to) {
    int d = path.size() - 1;
    while (d >= 0 && (path[d].i + to < 0 || path[d].i + to >= count(path[d].b))) { --d; }
    if (d < 0) { return false; }
    path[d].i += to;
    for (; d + 1 < (int) path.size(); ++d) {
        const Level & l = path[d];
        const size_t p = two(&l.b[11 + 2*l.i]);
        load(path[d + 1], (uint32_t) two(&l.b[p]) << 16 | two(&l.b[p + 2]));
        path[d + 1].i = to > 0 ? 0 : count(path[d + 1].b) - 1;
    }
    return true;
}

std::string Glass::Cursor::key() const {
    const Item t = item(path.back().b, path.back().i);
    return std::string((const char *) t.key, t.length);
}

static std::string inflate(const std::string & s) {
    z_stream z {};
    must(inflateInit2(&z, -15) == Z_OK);
    std::string out;
    z.next_in = (Bytef *) s.data();
    z.avail_in = s.size();
    int r = Z_OK;
    while (r == Z_OK && out.size() < 1 << 20) {
        const size_t n = out.size();
        out.resize(n + 4096);
        z.next_out = (Bytef *) &out[n];
        z.avail_out = 4096;
        r = ::inflate(&z, Z_NO_FLUSH);
        out.resize(n + 4096 - z.avail_out);
        if (r == Z_OK && z.avail_out == 4096) { break; }
    }
    inflateEnd(&z);
    must(r == Z_STREAM_END || r == Z_OK);
    return out;
}

std::string Glass::Cursor::tag() {
    std::string s;
    while (true) {
        const Item t = item(path.back().b, path.back().i);
        s.append((const char *) t.body, t.end - t.body);
        if (t.last) { return t.packed ? inflate(s) : s; }
        must(step() && s.size() < 1 << 20);
    }
}

// ---- слова ----

// Список документов слова порезан на куски. Ключ первого - само слово, у остальных дальше нулевой байт и номер первого документа.
// В куске: последний ли он, сколько до последнего номера, а потом пары «на сколько вырос номер, сколько раз слово встретилось»
Glass::Posts::Posts(const Glass & g, const std::string & word) : c(g, POSTS), head(word) {
    if (word.empty() || word.size() > 240 || !c.seek(word) || c.key() != word) { return; }
    head.push_back(0);
    chunk = c.tag();
    size_t p = 0;
    total = number(chunk, p);
    number(chunk, p);
    const uint32_t first = number(chunk, p) + 1;
    open(p, first);
}

void Glass::Posts::open(size_t from, uint32_t first) {
    must(from < chunk.size());
    last = chunk[from++] == '1';
    number(chunk, from);
    doc = first;
    count = number(chunk, from);
    at = from;
    fresh = true;
}

bool Glass::Posts::next() {
    if (fresh) { fresh = false; return true; } // первый документ куска уже прочитан
    if (at < chunk.size()) {
        doc += number(chunk, at) + 1;
        count = number(chunk, at);
        return true;
    }
    if (last || !c.step()) { doc = ~0u; return false; }
    const std::string k = c.key();
    must(k.compare(0, head.size(), head) == 0);
    chunk = c.tag();
    open(0, ordered(k, head.size()));
    fresh = false;
    return true;
}

// ---- документы ----

uint32_t Glass::Facts::length(uint32_t want) {
    static const std::string head("\0\xe0", 2);
    if (doc > want || doc == 0 || at >= chunk.size()) { doc = 0; }
    for (int turn = 0; turn < 2; ++turn) {
        while (doc && doc < want && at < chunk.size()) { doc += number(chunk, at) + 1; len = number(chunk, at); }
        if (doc == want) { return len; }
        if (turn) { break; }
        must(lens.seek(head + ordered(want)));
        const std::string k = lens.key();
        must(k.compare(0, 2, head) == 0);
        chunk = lens.tag();
        at = 0;
        doc = 1;
        if (k.size() > 2) { doc = ordered(k, 2); } else { number(chunk, at); number(chunk, at); doc = number(chunk, at) + 1; }
        ++at;
        number(chunk, at);
        len = number(chunk, at);
    }
    return 1;
}

std::string Glass::Facts::name(uint32_t want) {
    static const std::string head("\0\xd8\0", 3);
    if (!names.seek(head + ordered(want))) { return {}; }
    const std::string k = names.key();
    if (k.compare(0, 3, head) != 0) { return {}; }
    const std::string s = names.tag();
    uint32_t d = ordered(k, 3);
    for (size_t p = 0; p < s.size(); ) {
        const uint32_t n = number(s, p);
        must(p + n <= s.size());
        if (d == want) { return s.substr(p, n); }
        p += n;
        if (d > want || p >= s.size()) { break; }
        d += number(s, p) + 1;
    }
    return {};
}

std::string Glass::Facts::path(uint32_t want) { return paths.seek(ordered(want)) && paths.key() == ordered(want) ? paths.tag() : std::string(); }
