// Быстрые вычисления Neutrino-2 для процессоров ARM (NEON + dotprod).
// Заменяют эталонные функции из патча danslo/neutrino2-vulkan (MIT): формат данных тот же, см. FORMAT.md там.
// Главная идея: в файле слова 32 соседних строк матрицы лежат вперемешку, поэтому 32 строки можно
// распаковывать одновременно одной и той же последовательностью команд.
#pragma once

#if defined(__ARM_NEON) && defined(__ARM_FEATURE_DOTPROD)
#define N2_NEON 1

#include <arm_neon.h>
#include <cmath>
#include <cstdint>
#include <cstring>

#define N2_INLINE static inline __attribute__((always_inline))

// ---- общая часть -----------------------------------------------------------------------------------------------

// Переводит n чисел в int8 с одним общим множителем; возвращает множитель (x ~ out * множитель)
static inline float n2_quantize(const float * x, int8_t * out, int n) {
    float32x4_t peak = vdupq_n_f32(0.0f);
    for (int i = 0; i < n; i += 4) {
        peak = vmaxq_f32(peak, vabsq_f32(vld1q_f32(x + i)));
    }
    const float p   = vmaxvq_f32(peak);
    const float inv = p > 0.0f ? 127.0f/p : 0.0f;
    for (int i = 0; i < n; i += 16) {
        const int32x4_t a = vcvtnq_s32_f32(vmulq_n_f32(vld1q_f32(x + i),      inv));
        const int32x4_t b = vcvtnq_s32_f32(vmulq_n_f32(vld1q_f32(x + i + 4),  inv));
        const int32x4_t c = vcvtnq_s32_f32(vmulq_n_f32(vld1q_f32(x + i + 8),  inv));
        const int32x4_t d = vcvtnq_s32_f32(vmulq_n_f32(vld1q_f32(x + i + 12), inv));
        vst1q_s8(out + i, vcombine_s8(vqmovn_s16(vcombine_s16(vqmovn_s32(a), vqmovn_s32(b))),
                                      vqmovn_s16(vcombine_s16(vqmovn_s32(c), vqmovn_s32(d)))));
    }
    return p/127.0f;
}

// Умножает распакованный кусок (steps шагов по 4 веса, 32 строки) на вектор int8. Результат: 32 суммы int32
static inline void n2_dot32(const int8_t * w, const int8_t * x, int steps, int32_t * sums) {
    int32x4_t s[8];
    for (int i = 0; i < 8; ++i) {
        s[i] = vdupq_n_s32(0);
    }
    for (int t = 0; t < steps; ++t) {
        const int8x16_t v = vreinterpretq_s8_s32(vld1q_dup_s32((const int32_t *) (x + 4*t)));
        for (int i = 0; i < 8; ++i) {
            s[i] = vdotq_s32(s[i], vld1q_s8(w + 128*t + 16*i), v);
        }
    }
    for (int i = 0; i < 8; ++i) {
        vst1q_s32(sums + 4*i, s[i]);
    }
}

// out[0..31] += sums * scale. Умножение и сложение нарочно раздельные: видеоядро округляет так же, и ответы совпадают до последнего знака
static inline void n2_add_scaled(float * out, const int32_t * sums, float scale) {
    for (int i = 0; i < 32; i += 4) {
        vst1q_f32(out + i, vaddq_f32(vld1q_f32(out + i), vmulq_n_f32(vcvtq_f32_s32(vld1q_s32(sums + i)), scale)));
    }
}

// Поворот вектора: знаки, быстрое преобразование Адамара порядка n_h, затем маленькая матрица q (n_q x n_q)
static inline void n2_rotate(const float * x, const float * sign, const float * q, int n_q, int n_h, float * y) {
    const int   n    = n_q*n_h;
    const float norm = 1.0f/sqrtf((float) n_h);
    float tmp[4096];
    float * z = n <= 4096 ? tmp : new float[n];
    for (int i = 0; i < n; i += 4) {
        // первые два шага преобразования (длины 1 и 2) внутри одного регистра
        const float32x4_t v = vmulq_f32(vmulq_f32(vld1q_f32(x + i), vld1q_f32(sign + i)), vdupq_n_f32(norm));
        const float32x4_t p = vtrn1q_f32(v, v);                            // a a c c
        const float32x4_t m = vtrn2q_f32(v, v);                            // b b d d
        const float32x4_t s = vtrn1q_f32(vaddq_f32(p, m), vsubq_f32(p, m)); // a+b a-b c+d c-d
        const float32x4_t l = vcombine_f32(vget_low_f32(s),  vget_low_f32(s));
        const float32x4_t h = vcombine_f32(vget_high_f32(s), vneg_f32(vget_high_f32(s)));
        vst1q_f32(z + i, vaddq_f32(l, h));
    }
    for (int len = 4; len < n_h; len *= 2) {
        for (int i = 0; i < n; i += 2*len) {
            for (int j = i; j < i + len; j += 4) {
                const float32x4_t a = vld1q_f32(z + j);
                const float32x4_t b = vld1q_f32(z + j + len);
                vst1q_f32(z + j,       vaddq_f32(a, b));
                vst1q_f32(z + j + len, vsubq_f32(a, b));
            }
        }
    }
    for (int i = 0; i < n_q; ++i) {
        for (int j = 0; j < n_h; j += 8) {
            float32x4_t a = vdupq_n_f32(0.0f), b = a;
            for (int k = 0; k < n_q; ++k) {
                a = vfmaq_n_f32(a, vld1q_f32(z + k*n_h + j),     q[i*n_q + k]);
                b = vfmaq_n_f32(b, vld1q_f32(z + k*n_h + j + 4), q[i*n_q + k]);
            }
            vst1q_f32(y + i*n_h + j,     a);
            vst1q_f32(y + i*n_h + j + 4, b);
        }
    }
    if (z != tmp) {
        delete[] z;
    }
}

// ---- эксперты: решётчатый код, 1-2 бита на вес --------------------------------------------------------------------

// Таблица 1024 записи x 4 поворота: избавляет от поворота четвёрки весов на лету. 16 КБ, помещается в кэш L1
static inline void n2_make_rot_table(const int8_t * codebook, uint32_t * table) {
    for (int e = 0; e < 1024; ++e) {
        for (int rot = 0; rot < 4; ++rot) {
            int8_t v[4];
            for (int i = 0; i < 4; ++i) {
                v[i] = codebook[4*e + ((i + rot) & 3)];
            }
            memcpy(table + rot*1024 + e, v, 4);
        }
    }
}

// Распаковывает одну плитку (144 шага по 4 веса) сразу для 32 строк: w[шаг][строка][4]
static inline void n2_decode_tile32(const uint32_t * tile, int rate, const uint32_t * table, int8_t * w) {
    static const uint8_t dup_hi[16] = { 1, 1, 1, 1, 5, 5, 5, 5, 9, 9, 9, 9, 13, 13, 13, 13 };
    static const uint8_t bit_of[16] = { 4, 8, 16, 32, 4, 8, 16, 32, 4, 8, 16, 32, 4, 8, 16, 32 };
    const uint8x16_t v_dup = vld1q_u8(dup_hi);
    const uint8x16_t v_bit = vld1q_u8(bit_of);

    const int n_words = (144*rate + 31)/32;
    const int lead    = (rate & 1) ? 16 : 0;
    const uint32_t * prev = tile + 32*(n_words - 1); // первые шаги заходят на конец плитки: она замкнута в кольцо
    const uint32_t * cur  = tile;
    int k = 0;

    for (int t = 0; t < 144; ++t, w += 128) {
        const int end = lead + (t + 1)*rate;
        if (end > 32*(k + 1)) {
            ++k;
            prev = cur;
            cur  = tile + 32*k;
        }
        const int       sh = 32*(k + 1) - end;
        const int32x4_t vr = vdupq_n_s32(-sh);
        const int32x4_t vl = vdupq_n_s32(32 - sh); // сдвиг на 32 даёт 0, это и нужно

        for (int r = 0; r < 32; r += 8) {
            const uint32x4_t a = vorrq_u32(vshlq_u32(vld1q_u32(cur + r),     vr), vshlq_u32(vld1q_u32(prev + r),     vl));
            const uint32x4_t b = vorrq_u32(vshlq_u32(vld1q_u32(cur + r + 4), vr), vshlq_u32(vld1q_u32(prev + r + 4), vl));
            uint16x8_t m = vuzp1q_u16(vreinterpretq_u16_u32(a), vreinterpretq_u16_u32(b)); // младшие 16 бит: состояния
            m = veorq_u16(m, vshrq_n_u16(m, 8));
            m = vmulq_n_u16(m, 0x88B5);
            m = veorq_u16(m, vshrq_n_u16(m, 7));
            m = vmulq_n_u16(m, 0xDB2D);
            m = veorq_u16(m, vshrq_n_u16(m, 9));

            // номер в таблице: 10 бит записи и 2 бита поворота. Достаём через обычные регистры: в NEON нет выборки по индексу
            const uint16x8_t idx = vsriq_n_u16(vshlq_n_u16(vshrq_n_u16(m, 14), 10), vshlq_n_u16(m, 6), 6);
            const uint64_t i0 = vgetq_lane_u64(vreinterpretq_u64_u16(idx), 0);
            const uint64_t i1 = vgetq_lane_u64(vreinterpretq_u64_u16(idx), 1);
            const uint64_t q0 = table[i0 & 0xFFF]         | (uint64_t) table[(i0 >> 16) & 0xFFF] << 32;
            const uint64_t q1 = table[(i0 >> 32) & 0xFFF] | (uint64_t) table[(i0 >> 48)]         << 32;
            const uint64_t q2 = table[i1 & 0xFFF]         | (uint64_t) table[(i1 >> 16) & 0xFFF] << 32;
            const uint64_t q3 = table[(i1 >> 32) & 0xFFF] | (uint64_t) table[(i1 >> 48)]         << 32;
            const int8x16_t va = vreinterpretq_s8_u64(vcombine_u64(vcreate_u64(q0), vcreate_u64(q1)));
            const int8x16_t vb = vreinterpretq_s8_u64(vcombine_u64(vcreate_u64(q2), vcreate_u64(q3)));

            // биты 10-13 меняют знак каждого из 4 весов
            const uint8x16_t ma = vreinterpretq_u8_u16(vzip1q_u16(m, m));
            const uint8x16_t mb = vreinterpretq_u8_u16(vzip2q_u16(m, m));
            const int8x16_t  sa = vreinterpretq_s8_u8(vtstq_u8(vqtbl1q_u8(ma, v_dup), v_bit));
            const int8x16_t  sb = vreinterpretq_s8_u8(vtstq_u8(vqtbl1q_u8(mb, v_dup), v_bit));
            vst1q_s8(w + 4*r,      vsubq_s8(veorq_s8(va, sa), sa));
            vst1q_s8(w + 4*r + 16, vsubq_s8(veorq_s8(vb, sb), sb));
        }
    }
}

// Полная таблица: состояние (16 бит) -> готовые 4 веса со знаками. 256 КБ, помещается в кэш L2 каждого ядра.
// Заменяет перемешивание битов, поворот и смену знаков одним чтением из памяти
static inline void n2_make_full_table(const int8_t * codebook, uint32_t * table) {
    for (uint32_t state = 0; state < 65536; ++state) {
        uint32_t m = state;
        m ^= m >> 8;
        m  = (m*0x88B5) & 0xFFFF;
        m ^= m >> 7;
        m  = (m*0xDB2D) & 0xFFFF;
        m ^= m >> 9;
        int8_t v[4];
        for (int i = 0; i < 4; ++i) {
            const int8_t e = codebook[4*(m & 1023) + ((i + (m >> 14)) & 3)];
            v[i] = (m >> (10 + i)) & 1 ? -e : e;
        }
        memcpy(table + state, v, 4);
    }
}

// Проходит плитку сразу для 32 строк по полной таблице и отдаёт каждую порцию (шаг, номер регистра 0..7, 4 строки x 4 веса)
template <typename F>
N2_INLINE void n2_walk_tile32(const uint32_t * tile, int rate, const uint32_t * table, F && emit) {
    const int n_words = (144*rate + 31)/32;
    const int lead    = (rate & 1) ? 16 : 0;
    const uint32_t * prev = tile + 32*(n_words - 1);
    const uint32_t * cur  = tile;
    int k = 0;

    for (int t = 0; t < 144; ++t) {
        const int end = lead + (t + 1)*rate;
        if (end > 32*(k + 1)) {
            ++k;
            prev = cur;
            cur  = tile + 32*k;
        }
        const int       sh = 32*(k + 1) - end;
        const bool      in = sh <= 16; // все 16 бит состояния лежат в одном слове
        const int32x4_t vr = vdupq_n_s32(-sh);
        const int32x4_t vl = vdupq_n_s32(32 - sh);

        for (int r = 0; r < 32; r += 8) {
            uint32x4_t a = vshlq_u32(vld1q_u32(cur + r),     vr);
            uint32x4_t b = vshlq_u32(vld1q_u32(cur + r + 4), vr);
            if (!in) {
                a = vorrq_u32(a, vshlq_u32(vld1q_u32(prev + r),     vl));
                b = vorrq_u32(b, vshlq_u32(vld1q_u32(prev + r + 4), vl));
            }
            const uint64x2_t m  = vreinterpretq_u64_u16(vuzp1q_u16(vreinterpretq_u16_u32(a), vreinterpretq_u16_u32(b)));
            const uint64_t   i0 = vgetq_lane_u64(m, 0);
            const uint64_t   i1 = vgetq_lane_u64(m, 1);
            uint32x4_t va = vld1q_lane_u32(table + (i0 & 0xFFFF),         vdupq_n_u32(0), 0);
            uint32x4_t vb = vld1q_lane_u32(table + (i1 & 0xFFFF),         vdupq_n_u32(0), 0);
            va = vld1q_lane_u32(table + ((i0 >> 16) & 0xFFFF), va, 1);
            vb = vld1q_lane_u32(table + ((i1 >> 16) & 0xFFFF), vb, 1);
            va = vld1q_lane_u32(table + ((i0 >> 32) & 0xFFFF), va, 2);
            vb = vld1q_lane_u32(table + ((i1 >> 32) & 0xFFFF), vb, 2);
            va = vld1q_lane_u32(table + (i0 >> 48),            va, 3);
            vb = vld1q_lane_u32(table + (i1 >> 48),            vb, 3);
            emit(t, r/4,     vreinterpretq_s8_u32(va));
            emit(t, r/4 + 1, vreinterpretq_s8_u32(vb));
        }
    }
}

// Распаковать в память: нужно, когда один эксперт работает сразу с несколькими векторами
static inline void n2_decode_tile32_full(const uint32_t * tile, int rate, const uint32_t * table, int8_t * w) {
    n2_walk_tile32(tile, rate, table, [&](int t, int i, int8x16_t v) __attribute__((always_inline)) {
        vst1q_s8(w + 128*t + 16*i, v);
    });
}

// Распаковать и сразу умножить на один вектор, без записи в память
static inline void n2_tile32_dot(const uint32_t * tile, int rate, const uint32_t * table, const int8_t * x, int32_t * sums) {
    int32x4_t s[8];
    for (int i = 0; i < 8; ++i) {
        s[i] = vdupq_n_s32(0);
    }
    n2_walk_tile32(tile, rate, table, [&](int t, int i, int8x16_t v) __attribute__((always_inline)) {
        s[i] = vdotq_s32(s[i], v, vreinterpretq_s8_s32(vld1q_dup_s32((const int32_t *) (x + 4*t))));
    });
    for (int i = 0; i < 8; ++i) {
        vst1q_s32(sums + 4*i, s[i]);
    }
}

// ---- внимание: 3-5 бит на вес -----------------------------------------------------------------------------------

template <int BITS>
N2_INLINE void n2_nf_group32(const uint32_t * codes, const int8x16x2_t cent, const int8_t * x, int group, int32_t * sums) {
    const uint32x4_t m0 = vdupq_n_u32((1u << BITS) - 1);
    const uint32x4_t m1 = vshlq_n_u32(m0, 8);
    const uint32x4_t m2 = vshlq_n_u32(m0, 16);
    const uint32x4_t m3 = vshlq_n_u32(m0, 24);
    int32x4_t s[8];
    for (int i = 0; i < 8; ++i) {
        s[i] = vdupq_n_s32(0);
    }
    for (int c = 0; c < group; c += 4) {
        // четыре соседних столбца лежат в одинаковых битах у всех 32 строк
        const int        pos  = c*BITS;
        const int        sh   = pos & 31;
        const uint32_t * lo   = codes + (pos >> 5)*32;
        const bool       two  = sh + 4*BITS > 32;
        const int32x4_t  vr   = vdupq_n_s32(-sh);
        const int32x4_t  vl   = vdupq_n_s32(32 - sh);
        const int8x16_t  v    = vreinterpretq_s8_s32(vld1q_dup_s32((const int32_t *) (x + c)));
        for (int i = 0; i < 8; ++i) {
            uint32x4_t b = vshlq_u32(vld1q_u32(lo + 4*i), vr);
            if (two) {
                b = vorrq_u32(b, vshlq_u32(vld1q_u32(lo + 32 + 4*i), vl));
            }
            // разносим 4 кода по 4 байтам и заменяем их весами из таблицы
            const uint32x4_t e = vorrq_u32(
                vorrq_u32(vandq_u32(b, m0),                          vandq_u32(vshlq_n_u32(b, 8 - BITS), m1)),
                vorrq_u32(vandq_u32(vshlq_n_u32(b, 2*(8 - BITS)), m2), vandq_u32(vshlq_n_u32(b, 3*(8 - BITS)), m3)));
            const int8x16_t  w = BITS == 5 ? vqtbl2q_s8(cent, vreinterpretq_u8_u32(e)) : vqtbl1q_s8(cent.val[0], vreinterpretq_u8_u32(e));
            s[i] = vdotq_s32(s[i], w, v);
        }
    }
    for (int i = 0; i < 8; ++i) {
        vst1q_s32(sums + 4*i, s[i]);
    }
}

// table: значения пар кодов из файла; младший байт пары - вес первого кода
static inline int8x16x2_t n2_centroids(const uint32_t * table, int bits) {
    int8_t c[32] = { 0 };
    for (int i = 0; i < (1 << bits); ++i) {
        c[i] = (int8_t) (table[i] & 0xFF);
    }
    return { { vld1q_s8(c), vld1q_s8(c + 16) } };
}

static inline void n2_nf_group32(int bits, const uint32_t * codes, const int8x16x2_t cent, const int8_t * x, int group, int32_t * sums) {
    switch (bits) {
        case 3: n2_nf_group32<3>(codes, cent, x, group, sums); break;
        case 4: n2_nf_group32<4>(codes, cent, x, group, sums); break;
        case 5: n2_nf_group32<5>(codes, cent, x, group, sums); break;
    }
}

#endif // __ARM_NEON && __ARM_FEATURE_DOTPROD
