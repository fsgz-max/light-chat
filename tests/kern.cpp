// Проверка ядер: сравнение с простыми циклами и замер скорости одного потока
#include "kern.h"
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
int main(int argc, char **) {
    if (argc > 1) { has_i8mm = false; } // любое слово в командной строке - считать без i8mm, как на старых процессорах
    printf("i8mm: %s\n", has_i8mm ? "да" : "нет");
    std::mt19937 rng(1);
    double e_exp = 0, e_tanh = 0, e_sig = 0;
    for (float x = -20; x < 20; x += 0.0137f) {
        const v4f v = vdupq_n_f32(x);
        e_exp  = std::max(e_exp,  fabs(vgetq_lane_f32(v_exp(v), 0)/exp((double) x) - 1));
        e_tanh = std::max(e_tanh, fabs(vgetq_lane_f32(v_tanh(v), 0) - tanh((double) x)));
        e_sig  = std::max(e_sig,  fabs(vgetq_lane_f32(v_sigmoid(v), 0) - 1/(1 + exp(-(double) x))));
    }
    printf("exp rel %.1e, tanh %.1e, sigmoid %.1e\n", e_exp, e_tanh, e_sig);

    // значения весов: любые различимые
    NfTable tab;
    for (int b = 3; b <= 5; ++b) {
        int8_t c[32] = { 0 };
        for (int i = 0; i < 1 << b; ++i) { c[i] = (int) (rng() % 255) - 127; }
        tab.c[b] = { { vld1q_s8(c), vld1q_s8(c + 16) } };
        tab.norm[b] = 0.01f*b;
    }
    for (int bits = 3; bits <= 5; ++bits) {
        Nf m; m.bits = bits; m.cols = 2304; m.rows = 128; m.group = bits == 5 ? 64 : 128;
        std::vector<uint32_t> d((size_t) 4*(m.cols/m.group)*m.words());
        for (auto & v : d) { v = rng(); }
        for (int blk = 0; blk < 4; ++blk) for (int g = 0; g < m.cols/m.group; ++g) for (int r = 0; r < 32; ++r) {
            ((float16_t *) (d.data() + (size_t) (blk*(m.cols/m.group) + g)*m.words()))[r] = (float16_t) (0.5f + r*0.01f + g*0.03f);
        }
        m.data = d.data();
        const int n = 5;
        std::vector<std::vector<int8_t>> q(n, std::vector<int8_t>(2304)), p = q; std::vector<std::vector<float>> s(n, std::vector<float>(18)); std::vector<RotVec> x(n);
        for (int t = 0; t < n; ++t) { std::vector<float> y(2304); for (auto & v : y) { v = (int) (rng() % 2001)*0.001f - 1; } x[t] = { q[t].data(), p[t].data(), s[t].data() }; rot_quant(y.data(), 2304, x[t]); }
        double worst = 0, worst_n = 0; int8_t c[32]; vst1q_s8(c, tab.c[bits].val[0]); vst1q_s8(c + 16, tab.c[bits].val[1]);
        for (int blk = 0; blk < 4; ++blk) {
            float a[32], many[n][32]; float * ptr[n]; for (int t = 0; t < n; ++t) { ptr[t] = many[t]; } nf_block_n(m, blk, tab, x.data(), n, ptr);
            for (int t = 0; t < n; ++t) { nf_block1(m, blk, tab, x[t], a);
                for (int r = 0; r < 32; ++r) { double sum = 0, mag = 0;
                    for (int g = 0; g < m.cols/m.group; ++g) { const uint32_t * w = m.at(blk, g); int32_t acc = 0; for (int i = 0; i < m.group; ++i) { const int pos = i*bits; uint64_t code = w[16 + pos/32*32 + r]; if (pos % 32 + bits > 32) { code |= (uint64_t) w[16 + (pos/32 + 1)*32 + r] << 32; } acc += c[(code >> (pos % 32)) & ((1 << bits) - 1)]*q[t][g*m.group + i]; }
                        const double v = (double) acc*(float) ((const float16_t *) w)[r]*s[t][g*m.group/128]*tab.norm[bits]; sum += v; mag += fabs(v); }
                    worst = std::max(worst, fabs(a[r] - sum)/mag); worst_n = std::max(worst_n, fabs(many[t][r] - sum)/mag); } } }
        std::vector<uint32_t> big((size_t) 96*(m.cols/m.group)*m.words()); for (auto & v : big) { v = rng(); } m.data = big.data(); m.rows = 3072; float a[32]; double b1 = 1e9, bn = 1e9; std::vector<RotVec> xs(32, x[0]); std::vector<float> o(32*32); std::vector<float *> op(32); for (int t = 0; t < 32; ++t) { op[t] = o.data() + 32*t; }
        for (int rep = 0; rep < 20; ++rep) { const double t0 = now(); for (int blk = 0; blk < 96; ++blk) { nf_block1(m, blk, tab, x[rep % n], a); } b1 = std::min(b1, now() - t0); }
        for (int rep = 0; rep < 4; ++rep) { const double t0 = now(); for (int blk = 0; blk < 32; ++blk) { nf_block_n(m, blk, tab, xs.data(), 32, op.data()); } bn = std::min(bn, now() - t0); }
        printf("%d bits: one vector error %.1e, %5.1f G weights/s | batch error %.1e, 32 vectors %5.1f G/s\n", bits, worst, 96*32*2304/b1/1e9, worst_n, 32.0*32*32*2304/bn/1e9);
    }
    // эксперты
    std::vector<int8_t> book(4096); for (auto & v : book) { v = (int) (rng() % 255) - 127; } std::vector<uint32_t> full(65536); n2_make_full_table(book.data(), full.data());
    for (int rate = 4; rate <= 8; ++rate) { const int nw = (144*rate + 31)/32; std::vector<uint32_t> w((size_t) 64*nw*32); for (auto & v : w) { v = rng(); } std::vector<int8_t> x(576*2), buf(576*32); for (auto & v : x) { v = (int) (rng() % 255) - 127; }
        size_t bad = 0; for (int k = 0; k < 8; ++k) { int32_t a[32], b[32], s0[32], s1[32]; n2_tile32_dot(w.data() + k*nw*32, rate, full.data(), x.data(), a); n2_tile32_dot(w.data() + k*nw*32, rate, full.data(), x.data() + 576, b); tile_unpack(w.data() + k*nw*32, rate, full.data(), buf.data()); mm32x2(buf.data(), x.data(), x.data() + 576, 72, s0, s1); for (int r = 0; r < 32; ++r) { bad += a[r] != s0[r]; bad += b[r] != s1[r]; } }
        double t1 = 1e9, t2 = 1e9, t3 = 1e9; int32_t s[32], u[32]; for (int rep = 0; rep < 50; ++rep) { double t0 = now(); for (int k = 0; k < 64; ++k) { n2_tile32_dot(w.data() + k*nw*32, rate, full.data(), x.data(), s); } t1 = std::min(t1, now() - t0); t0 = now(); for (int k = 0; k < 64; ++k) { tile_unpack(w.data() + k*nw*32, rate, full.data(), buf.data()); } t2 = std::min(t2, now() - t0); t0 = now(); for (int k = 0; k < 64; ++k) { mm32x2(buf.data(), x.data(), x.data() + 576, 72, s, u); } t3 = std::min(t3, now() - t0); }
        const double g = 64*576.0*32/1e9; printf("rate %d: batch vs single mismatches %zu; decode+multiply %4.1f, decode only %4.1f, multiply %5.1f G/s\n", rate, bad, g/t1, g/t2, 2*g/t3); }
}
