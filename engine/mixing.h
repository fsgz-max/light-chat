// Формулы, общие для слоёв и для выбора экспертов
#pragma once
#include "model.h"

namespace n2 {

static constexpr float EPS = 1e-6f;

// Внимание по глубине: смесь прежних выходов с весами softmax(скалярное произведение с запросом)
static void mix(const Model::State * const * s, int n, const float * query, int t, float * out) {
    float w[8], peak = -INFINITY, total = 0;
    for (int k = 0; k < n; ++k) {
        w[k] = dot_f32(s[k]->d + (size_t) t*N, query, N)*s[k]->inv[t]/48.0f; // 48 = sqrt(2304)
        peak = std::max(peak, w[k]);
    }
    for (int k = 0; k < n; ++k) { total += w[k] = expf(w[k] - peak); }
    const float a = w[0]*s[0]->inv[t]/total;
    const float * d = s[0]->d + (size_t) t*N;
    for (int i = 0; i < N; i += 4) { vst1q_f32(out + i, vmulq_n_f32(vld1q_f32(d + i), a)); }
    for (int k = 1; k < n; ++k) { axpy(out, s[k]->d + (size_t) t*N, w[k]*s[k]->inv[t]/total, N); }
}

// ---- управление повторными проходами: подмешать сообщение прошлого прохода ------------------------------------------------

static void ctl_down(const Model::Control & c, const float * x, const float * m, float ix, float im, int r0, int r1, float * a) {
    constexpr size_t half = N/32*34;
    for (int r = r0; r < r1; ++r) {
        a[r] = dot_q8(c.down + 2*half*r, x, N)*ix + dot_q8(c.down + 2*half*r + half, m, N)*im;
    }
}

// d = (1 - tanh(forget*a))*x + tanh(gain*a)*m для каналов i0..i1; возвращает сумму квадратов
static float ctl_gate(const Model::Control & c, const float * x, const float * m, const float * a, int i0, int i1, float * d) {
    v4f sum = vdupq_n_f32(0.0f);
    for (int i = i0; i < i1; i += 4) {
        float g[4], f[4];
        for (int k = 0; k < 4; ++k) {
            g[k] = dot_q8(c.gain   + (size_t) (i + k)*68, a, 64);
            f[k] = dot_q8(c.forget + (size_t) (i + k)*68, a, 64);
        }
        const v4f y = vfmaq_f32(vmulq_f32(vsubq_f32(vdupq_n_f32(1.0f), v_tanh(vld1q_f32(f))), vld1q_f32(x + i)), v_tanh(vld1q_f32(g)), vld1q_f32(m + i));
        vst1q_f32(d + i, y);
        sum = vfmaq_f32(sum, y, y);
    }
    return vaddvq_f32(sum);
}

// То же для всех каналов. Восемью частями, как их делят между собой ядра на одном слове: сумма должна сойтись до последнего знака
static inline float ctl_gate_all(const Model::Control & c, const float * x, const float * m, const float * a, float * d) {
    float s = 0;
    for (int j = 0; j < 8; ++j) { s += ctl_gate(c, x, m, a, j*(N/8), (j + 1)*(N/8), d); }
    return s;
}

}
