// Распаковщик zstd по описанию формата (RFC 8878): ровно то, что нужно файлам Википедии
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

class Zstd {
public:
    static constexpr int PAD = 8; // столько байт за концом данных должно быть можно прочесть

    Zstd(const uint8_t * in, size_t n) : p(in), end(in + n) { frame(); }

    // Распаковывать, пока не наберётся need байт или не кончатся данные. Отдаёт, сколько байт готово
    size_t upto(size_t need) { while (len < need && !done) { block(); } return len; }
    const uint8_t * data() const { return out.data(); }

private:
    struct Fse { int log = -1; struct { uint16_t base; uint8_t sym, bits; } e[512]; };
    struct Huf { int log = 0;  struct { uint8_t sym, bits; } e[2048]; };

    const uint8_t * p, * end;
    std::vector<uint8_t> out, lit;
    size_t len = 0;
    bool done = false;
    uint32_t rep[3] = { 1, 4, 8 };
    Fse ll, of, ml;
    Huf huf;

    void frame();
    void block();
    const uint8_t * literals(const uint8_t * a, const uint8_t * b);
    const uint8_t * tree(const uint8_t * a, const uint8_t * b);
    void sequences(const uint8_t * a, const uint8_t * b);
    void unhuf(const uint8_t * a, size_t n, uint8_t * to, size_t count) const;
    static void build(Fse & t, const int16_t * norm, int n, int log);
    static const uint8_t * header(Fse & t, const uint8_t * a, const uint8_t * b, int most_log, int most_sym);
    static const uint8_t * table(Fse & t, int mode, const uint8_t * a, const uint8_t * b, int most_log, int most_sym, const int16_t * norm, int log);
};
