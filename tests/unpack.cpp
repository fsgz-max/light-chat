// Сверяет быстрые функции с эталоном на случайных данных и меряет скорость распаковки
#include "n2-neon.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>

// эталон из патча danslo/neutrino2-vulkan
static void ref_tile(const uint32_t * tile, int rate, const int8_t * codebook, float * out) {
    const int n_words = (144*rate + 31)/32, lead = (rate & 1) ? 16 : 0;
    uint64_t window = ((uint64_t) tile[32*(n_words - 1)] << 32) | tile[0];
    int k = 0;
    for (int t = 0; t < 144; ++t) {
        const int end = lead + (t + 1)*rate;
        if (end > 32*(k + 1)) window = (window << 32) | tile[32*(++k)];
        uint32_t m = (uint32_t) (window >> (32*(k + 1) - end)) & 0xFFFF;
        m ^= m >> 8; m = (m*0x88B5) & 0xFFFF; m ^= m >> 7; m = (m*0xDB2D) & 0xFFFF; m ^= m >> 9;
        const int8_t * e = codebook + 4*(m & 1023);
        for (int i = 0; i < 4; ++i) { const float v = e[(i + (m >> 14)) & 3]; out[4*t + i] = (m >> (10 + i)) & 1 ? -v : v; }
    }
}

int main() {
    std::mt19937 rng(1); int bad = 0;
    std::vector<int8_t> book(4096); for (auto & v : book) v = (int) (rng() % 255) - 127;
    std::vector<uint32_t> table(4096); n2_make_rot_table(book.data(), table.data());
    std::vector<uint32_t> full(65536); n2_make_full_table(book.data(), full.data());
    std::vector<int8_t> w(144*128), x(576); for (auto & v : x) v = (int) (rng() % 255) - 127;
    for (int rate = 4; rate <= 8; ++rate) {
        std::vector<uint32_t> tile(32*36); for (auto & v : tile) v = rng();
        n2_decode_tile32(tile.data(), rate, table.data(), w.data());
        int32_t sums[32]; n2_dot32(w.data(), x.data(), 144, sums);
        for (int r = 0; r < 32; ++r) {
            float ref[576]; ref_tile(tile.data() + r, rate, book.data(), ref);
            int32_t s = 0;
            for (int i = 0; i < 576; ++i) { bad += ref[i] != w[(i/4)*128 + 4*r + i%4]; s += (int32_t) ref[i]*x[i]; }
            bad += s != sums[r];
        }
        // полная таблица обязана давать те же веса и суммы
        std::vector<int8_t> w2(144*128); int32_t sums2[32];
        n2_decode_tile32_full(tile.data(), rate, full.data(), w2.data());
        n2_tile32_dot(tile.data(), rate, full.data(), x.data(), sums2);
        bad += w2 != w; bad += memcmp(sums, sums2, sizeof(sums)) != 0;
    }
    printf("trellis mismatches: %d\n", bad);
    int bad2 = 0;
    for (int bits = 3; bits <= 5; ++bits) for (int group : { 64, 128 }) {
        int8_t cent[32]; for (auto & v : cent) v = (int) (rng() % 255) - 127;
        std::vector<uint32_t> pairs(1 << (2*bits)), codes(32*group*bits/32);
        for (size_t p = 0; p < pairs.size(); ++p) pairs[p] = (uint8_t) cent[p & ((1 << bits) - 1)] | (uint32_t) (uint8_t) cent[p >> bits] << 8;
        for (auto & v : codes) v = rng();
        int32_t sums[32]; n2_nf_group32(bits, codes.data(), n2_centroids(pairs.data(), bits), x.data(), group, sums);
        for (int r = 0; r < 32; ++r) {
            int32_t s = 0;
            for (int i = 0; i < group; i += 2) { // как в эталоне
                const int pos = i*bits; uint64_t code = codes[pos/32*32 + r];
                if (pos%32 + 2*bits > 32) code |= (uint64_t) codes[(pos/32 + 1)*32 + r] << 32;
                const uint32_t pair = pairs[(code >> (pos%32)) & ((1u << (2*bits)) - 1)];
                s += (int8_t) (pair & 0xFF)*x[i] + (int8_t) (pair >> 8)*x[i + 1];
            }
            bad2 += s != sums[r];
        }
    }
    printf("nf mismatches: %d\n", bad2);
    for (auto [nq, nh] : { std::pair{ 9, 256 }, { 9, 128 }, { 3, 1024 } }) { // поворот против простого расчёта
        const int n = nq*nh; std::vector<float> a(n), sg(n), q(nq*nq), y(n), r(n); std::vector<double> h(n);
        for (int i = 0; i < n; ++i) { a[i] = (int) (rng() % 2001) - 1000; sg[i] = rng() & 1 ? 1 : -1; }
        for (auto & v : q) v = ((int) (rng() % 2001) - 1000)/1000.0f;
        n2_rotate(a.data(), sg.data(), q.data(), nq, nh, y.data());
        double worst = 0, peak = 0;
        for (int k = 0; k < nq; ++k) for (int i = 0; i < nh; ++i) { double s = 0; for (int j = 0; j < nh; ++j) s += (__builtin_popcount(i & j) & 1 ? -1.0 : 1.0)*a[k*nh + j]*sg[k*nh + j]; h[k*nh + i] = s/sqrt((double) nh); }
        for (int k = 0; k < nq; ++k) for (int i = 0; i < nh; ++i) { double s = 0; for (int j = 0; j < nq; ++j) s += q[k*nq + j]*h[j*nh + i]; worst = std::max(worst, fabs(s - y[k*nh + i])); peak = std::max(peak, fabs(s)); }
        printf("rotate %dx%d: worst relative error %.1e\n", nq, nh, worst/peak); bad2 += worst/peak > 1e-5;
    }
    std::vector<uint32_t> tile(32*36); for (auto & v : tile) v = rng();
    volatile int32_t sink = 0; const int reps = 20000;
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < reps; ++i) { tile[i % 100]++; int32_t s[32]; n2_decode_tile32(tile.data(), 5, table.data(), w.data()); n2_dot32(w.data(), x.data(), 144, s); sink = sink + s[0]; }
    const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const double gw = reps*32.0*576/sec/1e9;
    printf("one core: %.2f G weights/s; experts need 3.06 G weights per token -> %.2f tok/s per core\n", gw, gw/3.06);
    std::vector<uint32_t> tiles(32*36*64); for (auto & v : tiles) v = rng();
    for (int mode = 0; mode < 2; ++mode) for (int rate : { 5, 6 }) {
        t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < reps; ++i) {
            const uint32_t * tl = tiles.data() + 32*36*(i % 64); int32_t s[32];
            if (mode) { n2_tile32_dot(tl, rate, full.data(), x.data(), s); }
            else { n2_decode_tile32(tl, rate, table.data(), w.data()); n2_dot32(w.data(), x.data(), 144, s); }
            sink = sink + s[0];
        }
        printf("%s rate %d: %.2f G weights/s\n", mode ? "full table" : "hash      ", rate, reps*32.0*576/std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()/1e9);
    }
    t0 = std::chrono::steady_clock::now(); float ref[576]; volatile float fs = 0;
    for (int i = 0; i < 2000; ++i) for (int r = 0; r < 32; ++r) { ref_tile(tile.data() + r, 5, book.data(), ref); float s = 0; for (int j = 0; j < 576; ++j) s += ref[j]*x[j]; fs = fs + s; }
    printf("reference: %.2f G weights/s\n", 2000*32.0*576/std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()/1e9);
    return bad || bad2;
}
