#include "zstd.h"
#include <cstring>
#include <stdexcept>

[[noreturn]] static void bad() { throw std::runtime_error("Файл Википедии повреждён"); }
static void must(bool ok) { if (!ok) { bad(); } }

static uint64_t load(const uint8_t * p) { uint64_t v; memcpy(&v, p, 8); return v; }
static uint64_t mask(int n) { return (1ull << n) - 1; }
static int top(uint32_t v) { return 31 - __builtin_clz(v); } // номер старшего единичного бита

// Биты, которые читаются от конца к началу. Перед началом как будто стоят нули
struct Back {
    const uint8_t * p;
    int64_t left; // сколько бит ещё не прочитано; меньше нуля - прочитали лишнее
    Back(const uint8_t * a, size_t n) : p(a) {
        must(n > 0 && a[n - 1]);
        left = (int64_t) (n - 1)*8 + top(a[n - 1]);
    }
    uint32_t peek(int n) const {
        const int64_t at = left - n;
        if (at >= 0) { return load(p + (at >> 3)) >> (at & 7) & mask(n); }
        return left > 0 ? (load(p) & mask(left)) << -at : 0;
    }
    uint32_t get(int n) { const uint32_t v = peek(n); left -= n; return v; }
};

// ---- таблицы ----

void Zstd::build(Fse & t, const int16_t * norm, int n, int log) {
    const int size = 1 << log, step = (size >> 1) + (size >> 3) + 3;
    uint16_t next[256];
    int high = size - 1, at = 0;
    for (int s = 0; s < n; ++s) {
        next[s] = norm[s] < 0 ? 1 : norm[s];
        if (norm[s] < 0) { t.e[high--].sym = s; }
    }
    for (int s = 0; s < n; ++s) {
        for (int i = 0; i < norm[s]; ++i) {
            t.e[at].sym = s;
            do { at = (at + step) & (size - 1); } while (at > high);
        }
    }
    must(at == 0);
    for (int i = 0; i < size; ++i) {
        const uint32_t x = next[t.e[i].sym]++;
        t.e[i].bits = log - top(x);
        t.e[i].base = (x << t.e[i].bits) - size;
    }
    t.log = log;
}

const uint8_t * Zstd::header(Fse & t, const uint8_t * a, const uint8_t * b, int most_log, int most_sym) {
    must(a < b);
    int16_t norm[256] = {};
    size_t at = 4;
    const auto peek = [&](int n) { must(at + n <= (size_t) (b - a)*8 + 7); return (int) (load(a + (at >> 3)) >> (at & 7) & mask(n)); };
    const int log = (a[0] & 15) + 5;
    must(log <= most_log);
    int rest = 1 << log, n = 0;
    while (rest > 0) {
        must(n <= most_sym);
        const int bits = top(rest + 1) + 1, low = (1 << (bits - 1)) - 1, edge = (1 << bits) - 1 - (rest + 1);
        int v = peek(bits);
        if ((v & low) < edge) { v &= low; at += bits - 1; } else { if (v > low) { v -= edge; } at += bits; }
        norm[n++] = --v;
        rest -= v < 0 ? 1 : v;
        for (int more = v == 0 ? 3 : 0; more == 3; ) { more = peek(2); at += 2; n += more; must(n <= most_sym + 1); }
    }
    must(rest == 0 && (at + 7)/8 <= (size_t) (b - a));
    build(t, norm, n, log);
    return a + (at + 7)/8;
}

const uint8_t * Zstd::table(Fse & t, int mode, const uint8_t * a, const uint8_t * b, int most_log, int most_sym, const int16_t * norm, int log) {
    if (mode == 0) { build(t, norm, most_sym + 1, log); return a; }
    if (mode == 2) { return header(t, a, b, most_log, most_sym); }
    if (mode == 3) { must(t.log >= 0); return a; }
    must(a < b && *a <= most_sym); // одно и то же значение
    t.log = 0;
    t.e[0] = { 0, *a, 0 };
    return a + 1;
}

// ---- буквы ----

const uint8_t * Zstd::tree(const uint8_t * a, const uint8_t * b) {
    must(a < b);
    uint8_t w[256] = {};
    int n = 0;
    const int head = *a++;
    if (head >= 128) {
        n = head - 127;
        must(b - a >= (n + 1)/2);
        for (int i = 0; i < n; ++i) { w[i] = i & 1 ? a[i/2] & 15 : a[i/2] >> 4; }
        a += (n + 1)/2;
    } else {
        must(b - a >= head);
        Fse t;
        const uint8_t * from = header(t, a, a + head, 6, 255);
        Back in(from, a + head - from);
        uint32_t s[2] = { in.get(t.log), in.get(t.log) };
        for (int k = 0; ; k ^= 1) {
            must(n < 254);
            w[n++] = t.e[s[k]].sym;
            if (in.left < t.e[s[k]].bits) { w[n++] = t.e[s[k ^ 1]].sym; break; }
            s[k] = t.e[s[k]].base + in.get(t.e[s[k]].bits);
        }
        a += head;
    }
    uint32_t sum = 0;
    for (int i = 0; i < n; ++i) { must(w[i] <= 11); sum += w[i] ? 1u << (w[i] - 1) : 0; }
    must(sum > 0);
    huf.log = top(sum) + 1;
    const uint32_t rest = (1u << huf.log) - sum; // вес последней буквы не записан: он дополняет сумму до степени двойки
    must(huf.log <= 11 && !(rest & (rest - 1)));
    w[n++] = top(rest) + 1;
    int at = 0;
    for (int weight = 1; weight <= huf.log; ++weight) {
        for (int i = 0; i < n; ++i) {
            if (w[i] != weight) { continue; }
            for (int k = 0; k < 1 << (weight - 1); ++k) { huf.e[at++] = { (uint8_t) i, (uint8_t) (huf.log + 1 - weight) }; }
        }
    }
    must(at == 1 << huf.log);
    return a;
}

void Zstd::unhuf(const uint8_t * a, size_t n, uint8_t * to, size_t count) const {
    Back in(a, n);
    for (size_t i = 0; i < count; ++i) {
        const auto & e = huf.e[in.peek(huf.log)];
        to[i] = e.sym;
        in.left -= e.bits;
    }
    must(in.left == 0);
}

const uint8_t * Zstd::literals(const uint8_t * a, const uint8_t * b) {
    must(a < b);
    const int type = a[0] & 3, form = a[0] >> 2 & 3;
    if (type < 2) { // как есть или одна и та же буква
        const int head = form == 1 ? 2 : form == 3 ? 3 : 1;
        must(b - a >= head);
        const size_t n = head == 1 ? a[0] >> 3 : (load(a) & mask(head*8)) >> 4;
        a += head;
        const size_t body = type ? 1 : n;
        must(n <= 1 << 17 && (size_t) (b - a) >= body);
        if (type) { lit.assign(n, *a); } else { lit.assign(a, a + n); }
        return a + body;
    }
    const int head = form < 2 ? 3 : form + 2, bits = form < 2 ? 10 : form == 2 ? 14 : 18;
    must(b - a >= head);
    const uint64_t h = load(a) >> 4;
    const size_t n = h & mask(bits), packed = h >> bits & mask(bits);
    a += head;
    must(n <= 1 << 17 && (size_t) (b - a) >= packed);
    b = a + packed;
    if (type == 2) { a = tree(a, b); } else { must(huf.log > 0); }
    lit.resize(n);
    if (form == 0) { unhuf(a, b - a, lit.data(), n); return b; }
    must(b - a >= 6);
    const size_t part = (n + 3)/4;
    size_t size[4] = { (size_t) (a[0] | a[1] << 8), (size_t) (a[2] | a[3] << 8), (size_t) (a[4] | a[5] << 8), 0 };
    a += 6;
    must((size_t) (b - a) > size[0] + size[1] + size[2] && n >= 3*part);
    size[3] = b - a - size[0] - size[1] - size[2];
    for (int i = 0; i < 4; ++i) {
        unhuf(a, size[i], lit.data() + i*part, i < 3 ? part : n - 3*part);
        a += size[i];
    }
    return b;
}

// ---- повторы ----

static const int16_t LL_NORM[36] = { 4,3,2,2,2,2,2,2,2,2,2,2,2,1,1,1,2,2,2,2,2,2,2,2,2,3,2,1,1,1,1,1,-1,-1,-1,-1 };
static const int16_t OF_NORM[32] = { 1,1,1,1,1,1,2,2,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,-1,-1,-1,-1,-1,0,0,0 };
static const int16_t ML_NORM[53] = { 1,4,3,2,2,2,2,2,2,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,-1,-1,-1,-1,-1,-1,-1 };
static const uint32_t LL_BASE[20] = { 16,18,20,22,24,28,32,40,48,64,128,256,512,1024,2048,4096,8192,16384,32768,65536 };
static const uint8_t  LL_BITS[20] = { 1,1,1,1,2,2,3,3,4,6,7,8,9,10,11,12,13,14,15,16 };
static const uint32_t ML_BASE[21] = { 35,37,39,41,43,47,51,59,67,83,99,131,259,515,1027,2051,4099,8195,16387,32771,65539 };
static const uint8_t  ML_BITS[21] = { 1,1,1,1,2,2,3,3,4,4,5,7,8,9,10,11,12,13,14,15,16 };

void Zstd::sequences(const uint8_t * a, const uint8_t * b) {
    must(a < b);
    size_t count = *a++, from = 0;
    if (count >= 128) {
        must(b - a >= 2);
        if (count < 255) { count = (count - 128) << 8 | *a++; } else { count = a[0] + (a[1] << 8) + 0x7F00; a += 2; }
    }
    const size_t most = len + (1 << 17);
    if (out.size() < most) { out.resize(std::max(most, out.size()*2)); }
    uint8_t * o = out.data();
    if (count) {
        must(a < b);
        const int modes = *a++;
        a = table(ll, modes >> 6,     a, b, 9, 35, LL_NORM, 6);
        a = table(of, modes >> 4 & 3, a, b, 8, 31, OF_NORM, 5);
        a = table(ml, modes >> 2 & 3, a, b, 9, 52, ML_NORM, 6);
        Back in(a, b - a);
        uint32_t l = in.get(ll.log), f = in.get(of.log), m = in.get(ml.log);
        for (size_t i = 0; i < count; ++i) {
            const int lc = ll.e[l].sym, fc = of.e[f].sym, mc = ml.e[m].sym;
            const uint32_t far = (1u << fc) + in.get(fc);
            const size_t copy = mc < 32 ? mc + 3 : ML_BASE[mc - 32] + in.get(ML_BITS[mc - 32]);
            const size_t text = lc < 16 ? lc : LL_BASE[lc - 16] + in.get(LL_BITS[lc - 16]);
            uint32_t back;
            if (far > 3) {
                back = far - 3;
                rep[2] = rep[1]; rep[1] = rep[0]; rep[0] = back;
            } else { // одно из трёх последних расстояний
                const int k = far - 1 + (text == 0);
                back = k < 3 ? rep[k] : rep[0] - 1;
                if (k > 1) { rep[2] = rep[1]; }
                if (k > 0) { rep[1] = rep[0]; }
                rep[0] = back;
            }
            must(in.left >= 0 && text <= lit.size() - from && len + text + copy <= most && back && back <= len + text);
            memcpy(o + len, lit.data() + from, text);
            from += text;
            len += text;
            if (back >= copy) { memcpy(o + len, o + len - back, copy); } else { for (size_t k = 0; k < copy; ++k) { o[len + k] = o[len + k - back]; } }
            len += copy;
            if (i + 1 < count) {
                l = ll.e[l].base + in.get(ll.e[l].bits);
                m = ml.e[m].base + in.get(ml.e[m].bits);
                f = of.e[f].base + in.get(of.e[f].bits);
            }
        }
        must(in.left == 0);
    }
    const size_t rest = lit.size() - from;
    must(len + rest <= most);
    memcpy(o + len, lit.data() + from, rest);
    len += rest;
}

// ---- рамка ----

void Zstd::frame() {
    must(end - p >= 6 && (uint32_t) load(p) == 0xFD2FB528);
    const int d = p[4], dict = (d & 3) == 3 ? 4 : d & 3, single = d >> 5 & 1, size = d >> 6 ? 1 << (d >> 6) : single;
    must(!dict && end - p > 5 + !single + size); // со словарями файлы Википедии не бывают
    p += 5 + !single + size;
}

void Zstd::block() {
    must(end - p >= 3);
    const uint32_t h = p[0] | p[1] << 8 | p[2] << 16, type = h >> 1 & 3, n = h >> 3;
    p += 3;
    done = h & 1;
    must(type < 3 && n <= 1 << 17 && (size_t) (end - p) >= (type == 1 ? 1 : n));
    if (type == 2) {
        sequences(literals(p, p + n), p + n);
        p += n;
        return;
    }
    if (out.size() < len + n) { out.resize(std::max(len + n, out.size()*2)); }
    if (type) { memset(out.data() + len, *p++, n); } else { memcpy(out.data() + len, p, n); p += n; }
    len += n;
}
