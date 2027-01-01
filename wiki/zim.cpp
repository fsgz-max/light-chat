#include "zim.h"
#include "zstd.h"
#include <cstring>
#include <stdexcept>
#include <unistd.h>

static void must(bool ok) { if (!ok) { throw std::runtime_error("Файл Википедии повреждён"); } }
template <typename T> static T get(const void * p) { T v; memcpy(&v, p, sizeof(T)); return v; }
static constexpr uint32_t NONE = ~0u;

Zim::Zim(int fd) : f { fd } {
    uint8_t h[80];
    f.read(0, h, sizeof(h));
    if (get<uint32_t>(h) != 0x44D495A) { throw std::runtime_error("Это не файл Википедии: нужен файл .zim"); }
    size     = lseek(fd, 0, SEEK_END);
    entries  = get<uint32_t>(h + 24);
    parts    = get<uint32_t>(h + 28);
    paths    = get<uint64_t>(h + 32);
    clusters = get<uint64_t>(h + 48);
    if (get<uint64_t>(h + 72) + 16 > size) { throw std::runtime_error("Файл Википедии скачан не до конца"); } // в самом конце - контрольная сумма
}

Zim::Record Zim::record(uint32_t i) const {
    must(i < entries);
    uint64_t at;
    f.read(paths + 8ull*i, &at, 8);
    must(at < size);
    for (size_t n = 512; ; n *= 8) {
        std::string b(std::min<uint64_t>(n, size - at), 0);
        f.read(at, b.data(), b.size());
        must(b.size() > 16);
        const bool link = get<uint16_t>(b.data()) == 0xFFFF;
        const size_t from = link ? 12 : 16, end = b.find('\0', from);
        if (end == std::string::npos) { must(n < 1 << 16 && b.size() == n); continue; }
        return { b[3], link ? NONE : get<uint32_t>(&b[8]), link ? 0 : get<uint32_t>(&b[12]), link ? get<uint32_t>(&b[8]) : NONE, b.substr(from, end - from) };
    }
}

bool Zim::find(char space, const std::string & path, Entry & e) const {
    uint32_t a = 0, b = entries;
    while (a < b) {
        const uint32_t m = a + (b - a)/2;
        const Record r = record(m);
        const int c = r.space != space ? (uint8_t) r.space - (uint8_t) space : r.path.compare(path);
        if (c == 0) {
            Record x = r;
            for (int i = 0; i < 8 && x.redirect != NONE; ++i) { x = record(x.redirect); }
            if (x.redirect != NONE || x.cluster == NONE) { return false; }
            e = { x.cluster, x.blob, x.path };
            return true;
        }
        if (c < 0) { a = m + 1; } else { b = m; }
    }
    return false;
}

void Zim::bounds(uint32_t c, uint64_t & from, uint64_t & to) const {
    must(c < parts);
    uint64_t v[2];
    f.read(clusters + 8ull*c, v, c + 1 < parts ? 16 : 8);
    from = v[0];
    to = c + 1 < parts ? v[1] : size - 16;
    if (to <= from || to > size) { to = size; } // после последнего куска может лежать и что-то другое
    must(from < size);
}

// Кусок: байт вида, потом места содержимого (по 4 или 8 байт), потом оно само
uint64_t Zim::place(const Entry & e) const {
    uint64_t from, to;
    bounds(e.cluster, from, to);
    uint8_t kind, b[8] = {};
    f.read(from, &kind, 1);
    if ((kind & 15) > 1) { throw std::runtime_error("Индекс в этом файле Википедии сжат, искать в нём нельзя"); }
    const int w = kind & 16 ? 8 : 4;
    f.read(from + 1 + (uint64_t) w*e.blob, b, w);
    return from + 1 + get<uint64_t>(b);
}

// Раскрыть кусок, прочитав из файла не больше most байт. use получает: upto(k) - распаковать первые k байт, место и размер содержимого
template <typename F> auto Zim::open(const Entry & e, uint64_t most, F && use) const {
    uint64_t from, to;
    bounds(e.cluster, from, to);
    const size_t n = std::min(to - from, most);
    std::vector<uint8_t> raw(n + Zstd::PAD);
    f.read(from, raw.data(), n);
    const int w = raw[0] & 16 ? 8 : 4, kind = raw[0] & 15;
    const size_t where = (size_t) w*e.blob;
    const auto run = [&](const auto & upto) {
        const uint8_t * d = upto(where + 2*w);
        const auto offset = [&](const uint8_t * p) { return w == 8 ? get<uint64_t>(p) : get<uint32_t>(p); };
        const uint64_t a = offset(d + where), b = offset(d + where + w);
        must(a <= b && b - a <= 64u << 20);
        return use(upto, a, b - a);
    };
    if (kind == 5) {
        Zstd z(raw.data() + 1, n - 1);
        return run([&](size_t k) { must(z.upto(k) >= k); return z.data(); });
    }
    if (kind > 1) { throw std::runtime_error("Этот файл Википедии сжат старым способом: скачайте новый"); }
    return run([&](size_t k) { must(k < n); return raw.data() + 1; });
}

std::string Zim::content(const Entry & e) const {
    return open(e, 256u << 20, [](const auto & upto, uint64_t at, uint64_t n) { return std::string((const char *) upto(at + n) + at, n); });
}

uint64_t Zim::length(const Entry & e) const {
    return open(e, 160u << 10, [](const auto &, uint64_t, uint64_t n) { return n; }); // первый блок сжатого не длиннее 128 КБ, а мест содержимого там тысячи
}

std::string Zim::meta(const std::string & name) const {
    Entry e;
    return find('M', name, e) ? content(e) : std::string();
}
