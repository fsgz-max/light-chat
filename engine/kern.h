// Вычислительные ядра движка Neutrino-2 (ARM NEON): функции, векторы, матрицы внимания, пакетные эксперты.
// Решётчатый код экспертов и поворот вектора лежат в n2-neon.h, здесь всё остальное.
#pragma once
#include "n2-neon.h"
#include <algorithm>
#include <cstddef>
#ifdef __linux__
#include <asm/hwcap.h>
#include <sys/auxv.h>
#endif

typedef float32x4_t v4f;

// ---- функции ------------------------------------------------------------------------------------------------------

// e^x = k*(1 + j), k - степень двойки. Отдельные k и j нужны тангенсу: так он точен и возле нуля
N2_INLINE void v_exp_parts(v4f x, v4f & k, v4f & j) {
    x = vminq_f32(vmaxq_f32(x, vdupq_n_f32(-87.0f)), vdupq_n_f32(88.0f));
    const v4f r = vdupq_n_f32(0x1.8p23f);
    const v4f z = vfmaq_f32(r, x, vdupq_n_f32(0x1.715476p+0f));
    const v4f n = vsubq_f32(z, r);
    const v4f b = vfmsq_f32(vfmsq_f32(x, n, vdupq_n_f32(0x1.62e4p-1f)), n, vdupq_n_f32(0x1.7f7d1cp-20f));
    k = vreinterpretq_f32_u32(vaddq_u32(vshlq_n_u32(vreinterpretq_u32_f32(z), 23), vreinterpretq_u32_f32(vdupq_n_f32(1.0f))));
    const v4f u = vmulq_f32(b, b);
    j = vfmaq_f32(vmulq_f32(vdupq_n_f32(0x1.ffffecp-1f), b),
                  vfmaq_f32(vfmaq_f32(vdupq_n_f32(0x1.fffdb6p-2f), vdupq_n_f32(0x1.555e66p-3f), b),
                            vfmaq_f32(vdupq_n_f32(0x1.573e2ep-5f), vdupq_n_f32(0x1.0e4020p-7f), b), u), u);
}

N2_INLINE v4f v_exp(v4f x) {
    v4f k, j;
    v_exp_parts(x, k, j);
    return vfmaq_f32(k, k, j);
}

N2_INLINE v4f v_tanh(v4f x) {
    v4f k, j;
    x = vminq_f32(vmaxq_f32(x, vdupq_n_f32(-20.0f)), vdupq_n_f32(20.0f));
    v_exp_parts(vaddq_f32(x, x), k, j);
    const v4f one = vdupq_n_f32(1.0f);
    const v4f kj  = vmulq_f32(k, j);
    return vdivq_f32(vaddq_f32(vsubq_f32(k, one), kj), vaddq_f32(vaddq_f32(k, one), kj));
}

N2_INLINE v4f v_sigmoid(v4f x) {
    const v4f one = vdupq_n_f32(1.0f);
    return vdivq_f32(one, vaddq_f32(one, v_exp(vnegq_f32(x))));
}

// ---- векторы ------------------------------------------------------------------------------------------------------

N2_INLINE float dot_f32(const float * a, const float * b, int n) {
    v4f s0 = vdupq_n_f32(0.0f), s1 = s0, s2 = s0, s3 = s0;
    int i = 0;
    for (; i + 16 <= n; i += 16) {
        s0 = vfmaq_f32(s0, vld1q_f32(a + i),      vld1q_f32(b + i));
        s1 = vfmaq_f32(s1, vld1q_f32(a + i + 4),  vld1q_f32(b + i + 4));
        s2 = vfmaq_f32(s2, vld1q_f32(a + i + 8),  vld1q_f32(b + i + 8));
        s3 = vfmaq_f32(s3, vld1q_f32(a + i + 12), vld1q_f32(b + i + 12));
    }
    float s = vaddvq_f32(vaddq_f32(vaddq_f32(s0, s1), vaddq_f32(s2, s3)));
    for (; i < n; ++i) {
        s += a[i]*b[i];
    }
    return s;
}

// y += a*x
N2_INLINE void axpy(float * y, const float * x, float a, int n) {
    for (int i = 0; i < n; i += 4) {
        vst1q_f32(y + i, vfmaq_n_f32(vld1q_f32(y + i), vld1q_f32(x + i), a));
    }
}

// Обратная величина среднеквадратичного: 1/sqrt(mean(x^2) + eps)
N2_INLINE float inv_rms(const float * x, int n, float eps) {
    return 1.0f/sqrtf(dot_f32(x, x, n)/n + eps);
}

// y = x*s*w (нормировка с весом на каждый канал)
N2_INLINE void scale_mul(float * y, const float * x, float s, const float * w, int n) {
    for (int i = 0; i < n; i += 4) {
        vst1q_f32(y + i, vmulq_f32(vmulq_n_f32(vld1q_f32(x + i), s), vld1q_f32(w + i)));
    }
}

// Строка Q8_0 (блоки по 32 числа int8 с множителем F16, 34 байта) на вектор float
N2_INLINE float dot_q8(const uint8_t * row, const float * x, int n) {
    float32x4_t total = vdupq_n_f32(0.0f);
    for (int i = 0; i < n; i += 32, row += 34, x += 32) {
        float16_t d;
        memcpy(&d, row, 2);
        v4f s = vdupq_n_f32(0.0f), r = s;
        for (int j = 0; j < 32; j += 16) {
            const int8x16_t q = vld1q_s8((const int8_t *) row + 2 + j);
            const int16x8_t l = vmovl_s8(vget_low_s8(q)), h = vmovl_high_s8(q);
            s = vfmaq_f32(s, vcvtq_f32_s32(vmovl_s16(vget_low_s16(l))), vld1q_f32(x + j));
            r = vfmaq_f32(r, vcvtq_f32_s32(vmovl_high_s16(l)),          vld1q_f32(x + j + 4));
            s = vfmaq_f32(s, vcvtq_f32_s32(vmovl_s16(vget_low_s16(h))), vld1q_f32(x + j + 8));
            r = vfmaq_f32(r, vcvtq_f32_s32(vmovl_high_s16(h)),          vld1q_f32(x + j + 12));
        }
        total = vfmaq_n_f32(total, vaddq_f32(s, r), (float) d);
    }
    return vaddvq_f32(total);
}

N2_INLINE void row_q8(const uint8_t * row, float * y, int n) {
    for (int i = 0; i < n; i += 32, row += 34) {
        float16_t d;
        memcpy(&d, row, 2);
        for (int j = 0; j < 32; ++j) {
            y[i + j] = (float) d*(float) (int8_t) row[2 + j];
        }
    }
}

// Строка F16 на вектор float
N2_INLINE float dot_f16(const float16_t * a, const float * x, int n) {
    v4f s = vdupq_n_f32(0.0f), r = s;
    for (int i = 0; i < n; i += 8) {
        const float16x8_t v = vld1q_f16(a + i);
        s = vfmaq_f32(s, vcvt_f32_f16(vget_low_f16(v)), vld1q_f32(x + i));
        r = vfmaq_f32(r, vcvt_high_f32_f16(v),          vld1q_f32(x + i + 4));
    }
    return vaddvq_f32(vaddq_f32(s, r));
}

// ---- матрицы внимания: 3-5 бит на вес -------------------------------------------------------------------------------
// Формат: на 32 строки и группу столбцов (128, для 5 бит 64): 32 множителя F16, затем коды; слова 32 строк лежат вперемешку.
// Вектор: int8 с множителем на каждые 128 чисел. perm - тот же вектор, где в каждой восьмёрке сначала чётные, потом нечётные:
// в таком порядке 4-битные коды достаются из слова одной командой

struct RotVec {            // повёрнутый и сжатый вектор
    int8_t * q;            // [n] обычный порядок
    int8_t * p;            // [n] порядок 0 2 4 6 1 3 5 7
    float  * s;            // [n/128]
};

N2_INLINE void rot_quant(const float * y, int n, const RotVec & v) {
    for (int i = 0; i < n; i += 128) {
        v.s[i/128] = n2_quantize(y + i, v.q + i, 128);
        for (int j = 0; j < 128; j += 16) {
            const int8x16_t a = vld1q_s8(v.q + i + j);
            static const uint8_t order[16] = { 0, 2, 4, 6, 1, 3, 5, 7, 8, 10, 12, 14, 9, 11, 13, 15 };
            vst1q_s8(v.p + i + j, vqtbl1q_s8(a, vld1q_u8(order)));
        }
    }
}

struct Nf {                // матрица внимания
    const uint32_t * data = nullptr;
    int bits = 0, cols = 0, rows = 0, group = 0;
    int words()  const { return 16 + group*bits; }                       // слов на группу
    const uint32_t * at(int blk, int g) const { return data + (size_t) (blk*(cols/group) + g)*words(); }
};

struct NfTable {           // значения весов для 3, 4 и 5 бит
    int8x16x2_t c[6];
    float       norm[6];
};

// Четыре строки x 4 веса из 20 (5 бит) или 12 (3 бита) бит окна: сдвигами раскладываем коды по байтам
template <int BITS> N2_INLINE uint8x16_t spread(uint32x4_t b) {
    const uint32x4_t a = vsliq_n_u32(b, vshrq_n_u32(b, 2*BITS), 16);
    const uint16x8_t h = vreinterpretq_u16_u32(a);
    return vandq_u8(vreinterpretq_u8_u16(vsliq_n_u16(h, vshrq_n_u16(h, BITS), 8)), vdupq_n_u8((1 << BITS) - 1));
}

// Один вектор: блок из 32 строк, все группы. out[32]
template <int BITS>
static inline void nf_block1(const Nf & m, int blk, const NfTable & tab, const RotVec & x, float * out) {
    v4f sum[8];
    for (auto & s : sum) {
        s = vdupq_n_f32(0.0f);
    }
    const int8x16x2_t cent = tab.c[BITS];
    const float norm = tab.norm[BITS];
    const int groups = m.cols/m.group;
    for (int g = 0; g < groups; ++g) {
        const uint32_t  * w  = m.at(blk, g);
        const float16_t * rs = (const float16_t *) w;
        __builtin_prefetch(w + m.words()*2);
        w += 16;
        int32x4_t s[8];
        for (auto & v : s) {
            v = vdupq_n_s32(0);
        }
        if constexpr (BITS == 4) {
            const int8_t * p = x.p + g*128;
            const uint8x16_t low = vdupq_n_u8(15);
            for (int k = 0; k < 16; ++k, w += 32, p += 8) {
                const int8x8_t  x8 = vld1_s8(p);
                const int32x2_t x2 = vreinterpret_s32_s8(x8);
                for (int i = 0; i < 8; ++i) {
                    const uint8x16_t c = vreinterpretq_u8_u32(vld1q_u32(w + 4*i));
                    s[i] = vdotq_lane_s32(s[i], vqtbl1q_s8(cent.val[0], vandq_u8(c, low)),    vreinterpret_s8_s32(x2), 0);
                    s[i] = vdotq_lane_s32(s[i], vqtbl1q_s8(cent.val[0], vshrq_n_u8(c, 4)),    vreinterpret_s8_s32(x2), 1);
                }
            }
        } else {
            const int8_t * q = x.q + g*m.group;
            for (int c = 0; c < m.group; c += 4) {
                const int        pos = c*BITS, sh = pos & 31;
                const uint32_t * lo  = w + (pos >> 5)*32;
                const int32x4_t  vr  = vdupq_n_s32(-sh), vl = vdupq_n_s32(32 - sh);
                const int8x16_t  v   = vreinterpretq_s8_s32(vld1q_dup_s32((const int32_t *) (q + c)));
                for (int i = 0; i < 8; ++i) {
                    uint32x4_t b = vshlq_u32(vld1q_u32(lo + 4*i), vr);
                    if (sh + 4*BITS > 32) {
                        b = vorrq_u32(b, vshlq_u32(vld1q_u32(lo + 32 + 4*i), vl));
                    }
                    const uint8x16_t e = spread<BITS>(b);
                    s[i] = vdotq_s32(s[i], BITS == 5 ? vqtbl2q_s8(cent, e) : vqtbl1q_s8(cent.val[0], e), v);
                }
            }
        }
        const float f = x.s[g*m.group/128];
        for (int i = 0; i < 8; ++i) {
            sum[i] = vfmaq_f32(sum[i], vcvtq_f32_s32(s[i]), vmulq_n_f32(vmulq_n_f32(vcvt_f32_f16(vld1_f16(rs + 4*i)), norm), f)); // тем же порядком, что nf_block_n: ответ не зависит от размера пачки
        }
    }
    for (int i = 0; i < 8; ++i) {
        vst1q_f32(out + 4*i, sum[i]);
    }
}

static inline void nf_block1(const Nf & m, int blk, const NfTable & tab, const RotVec & x, float * out) {
    switch (m.bits) {
        case 3: nf_block1<3>(m, blk, tab, x, out); break;
        case 4: nf_block1<4>(m, blk, tab, x, out); break;
        case 5: nf_block1<5>(m, blk, tab, x, out); break;
    }
}

// Распаковать группу в int8 для умножения «2 строки x 2 вектора»: 16 байт = 8 весов строки r и 8 весов строки r+1.
// Порядок весов в восьмёрке: 0 2 4 6 1 3 5 7, как у RotVec::p
template <int BITS>
static inline void nf_unpack(const uint32_t * w, int group, const int8x16x2_t cent, int8_t * out) {
    for (int c = 0; c < group; c += 8, out += 256) {
        for (int i = 0; i < 8; ++i) {
            int8x16_t a, b; // чётные и нечётные столбцы четырёх строк
            if constexpr (BITS == 4) {
                const uint8x16_t v = vreinterpretq_u8_u32(vld1q_u32(w + c/8*32 + 4*i));
                a = vqtbl1q_s8(cent.val[0], vandq_u8(v, vdupq_n_u8(15)));
                b = vqtbl1q_s8(cent.val[0], vshrq_n_u8(v, 4));
            } else {
                uint8x16_t e[2];
                for (int h = 0; h < 2; ++h) {
                    const int        pos = (c + 4*h)*BITS, sh = pos & 31;
                    const uint32_t * lo  = w + (pos >> 5)*32;
                    uint32x4_t t = vshlq_u32(vld1q_u32(lo + 4*i), vdupq_n_s32(-sh));
                    if (sh + 4*BITS > 32) {
                        t = vorrq_u32(t, vshlq_u32(vld1q_u32(lo + 32 + 4*i), vdupq_n_s32(32 - sh)));
                    }
                    e[h] = spread<BITS>(t);
                }
                // e[0]: столбцы 0-3 каждой строки, e[1]: 4-7 -> чётные 0 2 4 6 и нечётные 1 3 5 7
                static const uint8_t even[16] = { 0, 2, 16, 18, 4, 6, 20, 22, 8, 10, 24, 26, 12, 14, 28, 30 };
                static const uint8_t odd[16]  = { 1, 3, 17, 19, 5, 7, 21, 23, 9, 11, 25, 27, 13, 15, 29, 31 };
                const uint8x16x2_t pair = { { e[0], e[1] } };
                const uint8x16_t   ce   = vqtbl2q_u8(pair, vld1q_u8(even)), co = vqtbl2q_u8(pair, vld1q_u8(odd));
                a = BITS == 5 ? vqtbl2q_s8(cent, ce) : vqtbl1q_s8(cent.val[0], ce);
                b = BITS == 5 ? vqtbl2q_s8(cent, co) : vqtbl1q_s8(cent.val[0], co);
            }
            vst1q_s8(out + 32*i,      vreinterpretq_s8_s32(vzip1q_s32(vreinterpretq_s32_s8(a), vreinterpretq_s32_s8(b))));
            vst1q_s8(out + 32*i + 16, vreinterpretq_s8_s32(vzip2q_s32(vreinterpretq_s32_s8(a), vreinterpretq_s32_s8(b))));
        }
    }
}

// Есть ли у процессора i8mm (Snapdragon 8 Gen 1 и новее). Без неё - например, на Helio G99 - то же самое, до последнего знака, считает dotprod
#ifdef __linux__
inline bool has_i8mm = getauxval(AT_HWCAP2) & HWCAP2_I8MM;
#else
inline bool has_i8mm = true;
#endif

// Распакованные веса (steps восьмёрок столбцов, 32 строки) на вектор
static inline void mm32x1(const int8_t * w, const int8_t * x, int steps, int32_t * out) {
    int32x4_t s[16];
    for (auto & v : s) {
        v = vdupq_n_s32(0);
    }
    for (int t = 0; t < steps; ++t, w += 256) {
        const int8x16_t v = vreinterpretq_s8_s64(vld1q_dup_s64((const int64_t *) (x + 8*t)));
        for (int i = 0; i < 16; ++i) {
            s[i] = vdotq_s32(s[i], vld1q_s8(w + 16*i), v);
        }
    }
    for (int i = 0; i < 16; i += 2) { // у каждой строки две половины суммы
        vst1q_s32(out + 2*i, vpaddq_s32(s[i], s[i + 1]));
    }
}

// На пару векторов сразу. Команду i8mm разрешаем только здесь: в остальном движке её не должно быть
__attribute__((target("i8mm"))) static inline void mm32x2_i8mm(const int8_t * w, const int8_t * x0, const int8_t * x1, int steps, int32_t * s0, int32_t * s1) {
    int32x4_t s[16];
    for (auto & v : s) {
        v = vdupq_n_s32(0);
    }
    for (int t = 0; t < steps; ++t, w += 256) {
        const int8x16_t x = vcombine_s8(vld1_s8(x0 + 8*t), vld1_s8(x1 + 8*t));
        for (int i = 0; i < 16; ++i) {
            s[i] = vmmlaq_s32(s[i], vld1q_s8(w + 16*i), x);
        }
    }
    for (int i = 0; i < 16; i += 2) { // [r0*x0 r0*x1 r1*x0 r1*x1] -> по векторам
        vst1q_s32(s0 + 2*i, vuzp1q_s32(s[i], s[i + 1]));
        vst1q_s32(s1 + 2*i, vuzp2q_s32(s[i], s[i + 1]));
    }
}

// Для нечётного вектора x1 = x0
static inline void mm32x2(const int8_t * w, const int8_t * x0, const int8_t * x1, int steps, int32_t * s0, int32_t * s1) {
    if (has_i8mm) { mm32x2_i8mm(w, x0, x1, steps, s0, s1); return; }
    mm32x1(w, x0, steps, s0);
    if (x1 != x0) { mm32x1(w, x1, steps, s1); } else { memcpy(s1, s0, 32*sizeof(int32_t)); }
}

// Блок из 32 строк на n векторов сразу: веса распаковываются один раз. out[t] указывает на 32 числа вектора t
static inline void nf_block_n(const Nf & m, int blk, const NfTable & tab, const RotVec * x, int n, float * const * out) {
    alignas(64) int8_t w[32*128];
    for (int t = 0; t < n; ++t) {
        memset(out[t], 0, 32*sizeof(float));
    }
    const int groups = m.cols/m.group;
    for (int g = 0; g < groups; ++g) {
        const uint32_t  * d  = m.at(blk, g);
        const float16_t * rs = (const float16_t *) d;
        switch (m.bits) {
            case 3: nf_unpack<3>(d + 16, m.group, tab.c[3], w); break;
            case 4: nf_unpack<4>(d + 16, m.group, tab.c[4], w); break;
            case 5: nf_unpack<5>(d + 16, m.group, tab.c[5], w); break;
        }
        v4f scale[8];
        for (int i = 0; i < 8; ++i) {
            scale[i] = vmulq_n_f32(vcvt_f32_f16(vld1_f16(rs + 4*i)), tab.norm[m.bits]);
        }
        for (int t = 0; t < n; t += 2) {
            const int u = t + 1 < n ? t + 1 : t;
            alignas(16) int32_t s[2][32];
            mm32x2(w, x[t].p + g*m.group, x[u].p + g*m.group, m.group/8, s[0], s[1]);
            for (int k = 0; k <= u - t; ++k) {
                const float f = x[t + k].s[g*m.group/128];
                for (int i = 0; i < 8; ++i) {
                    float * o = out[t + k] + 4*i;
                    vst1q_f32(o, vfmaq_f32(vld1q_f32(o), vcvtq_f32_s32(vld1q_s32(s[k] + 4*i)), vmulq_n_f32(scale[i], f)));
                }
            }
        }
    }
}

// ---- эксперты пакетом ---------------------------------------------------------------------------------------------

// Плитка решётчатого кода -> int8 для mm32x2: 72 восьмёрки столбцов, 32 строки
static inline void tile_unpack(const uint32_t * tile, int rate, const uint32_t * table, int8_t * out) {
    int8x16_t half[8];
    n2_walk_tile32(tile, rate, table, [&](int t, int i, int8x16_t v) __attribute__((always_inline)) {
        if (!(t & 1)) {
            half[i] = v;
            return;
        }
        const int32x4_t a = vreinterpretq_s32_s8(half[i]), b = vreinterpretq_s32_s8(v);
        vst1q_s8(out + t/2*256 + 32*i,      vreinterpretq_s8_s32(vzip1q_s32(a, b)));
        vst1q_s8(out + t/2*256 + 32*i + 16, vreinterpretq_s8_s32(vzip2q_s32(a, b)));
    });
}
