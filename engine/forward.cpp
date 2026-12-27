// Проход по слоям: смеси, внимание, свёртки. Эксперты и словарь - в moe.cpp
#include "mixing.h"

using namespace n2;

static constexpr float QK_CLIP = 22.627416610717773f, REL_CLIP = 8.0f;
static constexpr int FEW = 8; // столько слов видеоядро прочтёт по одному быстрее, чем процессор пачкой

void Model::alloc_work() {
    const size_t B = cfg.batch;
    // всё одним куском: страницы, которых не коснулись, памяти не занимают
    size_t n = 0, n8 = 0;
    std::vector<std::pair<float **, size_t>>  want;
    std::vector<std::pair<int8_t **, size_t>> want8;
    const auto f = [&](float *& p, size_t k) { want.push_back({ &p, k }); n += (k + 31)/16*16; };
    for (State * s : { &x0, &x6, &x18, &x12[0], &x12[1], &cur, &tmp }) { f(s->d, B*N); f(s->inv, B); }
    float * in_all = nullptr, * scales = nullptr;
    int8_t * values = nullptr;
    f(in_all, 3*B*N); f(scales, 4*B*32);
    f(Q, B*QD); f(K, B*KD); f(V, B*KD); f(G, B*QD); f(R, B*REL*HEADS); f(sinks, B*HEADS); f(qb, B*32); f(ob, B*KV*32); f(taps, B*2*32);
    f(att, B*QD); f(raw, B*N); f(ffn, B*N);
    want8.push_back({ &values, 2*B*(3*N + QD) }); n8 = want8[0].second + 64;
    float * mem = nullptr;
    const size_t bytes = n*4 + n8 + 256;
    mem = (float *) mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (mem == MAP_FAILED) { throw std::runtime_error("не хватает рабочей памяти"); }
    chunks.push_back((uint8_t *) mem); chunk_bytes.push_back(bytes);
    for (auto & [p, k] : want) { *p = mem; mem += (k + 31)/16*16; }
    values = (int8_t *) mem;
    for (int j = 0; j < 3; ++j) {
        in[j] = in_all + j*B*N;
        rots[j].resize(B);
        for (size_t t = 0; t < B; ++t) { rots[j][t] = { values, values + N, scales }; values += 2*N; scales += 32; }
        rot[j] = rots[j].data();
    }
    rot_out.resize(B);
    for (size_t t = 0; t < B; ++t) { rot_out[t] = { values, values + QD, scales }; values += 2*QD; scales += 32; }
    router_w.resize(B*PICK); picks.resize(B*PICK);
    scratch.resize(pool.size());
    logits.resize(VOCAB); logit_rows.resize(VOCAB + 64);
}

void Model::set_inv(State & s, int T) {
    if (T == 1) { s.inv[0] = inv_rms(s.d, N, EPS); return; }
    pool.run(T, [&](int t, int) { s.inv[t] = inv_rms(s.d + (size_t) t*N, N, EPS); });
}

static void rotate_attention(const float * x, const float * sign, const float * q, int n_q, int n_h, const RotVec & v) {
    float y[QD];
    n2_rotate(x, sign, q, n_q, n_h, y);
    rot_quant(y, n_q*n_h, v);
}

void Model::inputs(const Layer & L, int ip, int pass, int T, std::vector<State *> & blocks, const State & x, const State * const * msg) {
    const int nj = L.swa && !pass ? 1 : 3; // сколько разных входов у запросов, ключей и значений
    for (int j = 0; j < 3; ++j) { rot[j] = rots[nj == 1 ? 0 : j].data(); }
    float * dst[3] = { in[0], in[nj == 1 ? 0 : 1], in[nj == 1 ? 0 : 2] };
    const State * states[8];
    int ns = 0;
    for (State * b : blocks) { states[ns++] = b; }
    states[ns++] = &x;

    if (!pass) {
        const auto one = [&](int t, int) {
            for (int j = 0; j < nj; ++j) {
                float * d = dst[j] + (size_t) t*N;
                if (ip == 0) { memcpy(d, x.d + (size_t) t*N, N*4); } else { mix(states, ns, L.res_query + j*N, t, d); }
                scale_mul(d, d, inv_rms(d, N, EPS), L.norm[j], N);
                rotate_attention(d, L.in_sign, L.in_q, 9, 256, rot[j][t]);
            }
        };
        pool.run(T, one);
        return;
    }

    if (T > 1) {
        pool.run(T, [&](int t, int) {
            float c[N], m[N], a[64];
            for (int j = 0; j < 3; ++j) {
                float * d = dst[j] + (size_t) t*N;
                if (!L.swa || j == 0) { mix(states, ns, L.res_query + (L.swa ? 0 : j)*N, t, c); }
                mix(msg, 2, L.msg_query + j*N, t, m);
                const Control & ctl = L.ctl[j];
                ctl_down(ctl, c, m, inv_rms(c, N, EPS), inv_rms(m, N, EPS), 0, 64, a);
                const float sq = ctl_gate_all(ctl, c, m, a, d);
                scale_mul(d, d, 1.0f/sqrtf(sq/N + EPS), L.norm[j], N);
                rotate_attention(d, L.in_sign, L.in_q, 9, 256, rot[j][t]);
            }
        });
        return;
    }

    // одно слово: каждую из трёх матриц делим между ядрами
    static float c[3][N], m[3][N], a[3][64], sq[3][8];
    float ic[3], im[3];
    for (int j = 0; j < 3; ++j) {
        if (!L.swa || j == 0) { mix(states, ns, L.res_query + (L.swa ? 0 : j)*N, 0, c[j]); ic[j] = inv_rms(c[j], N, EPS); }
        mix(msg, 2, L.msg_query + j*N, 0, m[j]);
        im[j] = inv_rms(m[j], N, EPS);
    }
    const auto src = [&](int j) { return L.swa ? 0 : j; };
    pool.run(3*8, [&](int job, int) {
        const int j = job % 3, r = job/3*8;
        ctl_down(L.ctl[j], c[src(j)], m[j], ic[src(j)], im[j], r, r + 8, a[j]);
    });
    pool.run(3*8, [&](int job, int) {
        const int j = job % 3, r = job/3;
        sq[j][r] = ctl_gate(L.ctl[j], c[src(j)], m[j], a[j], r*(N/8), (r + 1)*(N/8), dst[j]);
    });
    pool.run(3, [&](int j, int) {
        float s = 0;
        for (float v : sq[j]) { s += v; }
        scale_mul(dst[j], dst[j], 1.0f/sqrtf(s/N + EPS), L.norm[j], N);
        rotate_attention(dst[j], L.in_sign, L.in_q, 9, 256, rot[j][0]);
    });
}

// ---- свёртка по времени: текущее слово и три прошлых ----------------------------------------------------------------------

// y = (x + сумма w*прошлые)*scale + res; h[0] - текущее слово, h[1..3] - прошлые; tap - добавки к весам (на все каналы сразу)
static void conv(const float * const * h, const float * w, const float * tap, float scale, const float * res, int n, float * y) {
    for (int i = 0; i < n; i += 4) {
        const float32x4x4_t c = vld4q_f32(w + 4*i);
        const v4f x = vld1q_f32(h[0] + i);
        v4f s = x;
        for (int lag = 0; lag < 4; ++lag) {
            const v4f k = tap ? vaddq_f32(c.val[3 - lag], vdupq_n_f32(tap[lag])) : c.val[3 - lag];
            s = vfmaq_f32(s, k, vld1q_f32(h[lag] + i));
        }
        s = vmulq_n_f32(s, scale);
        vst1q_f32(y + i, res ? vaddq_f32(s, vld1q_f32(res + i)) : s);
    }
}

// Указатели на текущее и три прошлых слова: из этой пачки или из памяти слоя
static void history(const float * raw, int width, const float * state, int offset, int t, int c0, const float ** h) {
    for (int lag = 0; lag < 4; ++lag) {
        h[lag] = t >= lag ? raw + (size_t) (t - lag)*width + c0 : state + (size_t) (3 + t - lag)*CONV + offset + c0;
    }
}

static void keep(float * state, int offset, const float * raw, int width, int T) {
    for (int i = 0; i < 3; ++i) {
        const int t = T - 3 + i;
        memcpy(state + (size_t) i*CONV + offset, t >= 0 ? raw + (size_t) t*width : state + (size_t) (T + i)*CONV + offset, width*4);
    }
}

// ---- внимание -----------------------------------------------------------------------------------------------------------

static constexpr float CONV_SCALE = 0.4472135954999579f; // 1/sqrt(5)

void Model::store_kv(const Layer & L, const Slot & S, int h, int T) {
    for (int t = 0; t < T; ++t) {
        const float * hist[4];
        float k[HD], v[HD];
        const float * tap = L.swa ? nullptr : taps + (size_t) t*64 + 4*h;
        history(K, KD, S.conv, 0, t, h*HD, hist);
        conv(hist, L.k_conv + h*HD*4, tap, tap ? 1.0f/3 : CONV_SCALE, nullptr, HD, k);
        history(V, KD, S.conv, KD, t, h*HD, hist);
        conv(hist, L.v_conv + h*HD*4, tap ? tap + 32 : nullptr, tap ? 1.0f/3 : CONV_SCALE, nullptr, HD, v);
        const size_t at = (size_t) h*S.cap + cell(S, n_past + t, L.swa ? 0 : pinned);
        S.ks[at] = n2_quantize(k, S.k + at*HD, HD)*QK_CLIP/std::max(sqrtf(dot_f32(k, k, HD)), QK_CLIP);
        S.vs[at] = n2_quantize(v, S.v + at*HD, HD)*inv_rms(v, HD, EPS);
    }
}

// Скалярные произведения одного запроса с n ключами подряд
static void dots(const int8_t * q, const int8_t * k, const float * ks, float scale, int n, float * s) {
    int8x16_t v[8];
    for (int i = 0; i < 8; ++i) { v[i] = vld1q_s8(q + 16*i); }
    const auto one = [&](const int8_t * r) __attribute__((always_inline)) {
        int32x4_t a = vdupq_n_s32(0), b = a;
        for (int i = 0; i < 8; i += 2) {
            a = vdotq_s32(a, v[i],     vld1q_s8(r + 16*i));
            b = vdotq_s32(b, v[i + 1], vld1q_s8(r + 16*i + 16));
        }
        return vaddq_s32(a, b);
    };
    int p = 0;
    for (; p + 4 <= n; p += 4, k += 4*HD) {
        const int32x4_t a = vpaddq_s32(one(k), one(k + HD)), b = vpaddq_s32(one(k + 2*HD), one(k + 3*HD));
        vst1q_f32(s + p, vmulq_f32(vcvtq_f32_s32(vpaddq_s32(a, b)), vmulq_n_f32(vld1q_f32(ks + p), scale)));
    }
    for (; p < n; ++p, k += HD) { s[p] = (float) vaddvq_s32(one(k))*(ks[p]*scale); } // порядок умножений тот же, что выше: итог не зависит от того, как слова разбились на куски
}

void Model::attend(const Layer & L, const Slot & S, int h, int t, std::vector<float> & buf) {
    // какие слова видно: первые fixed и все от lo до нынешнего
    const int pos = n_past + t, fixed = L.swa ? 0 : pinned;
    const int lo = L.swa ? std::max(0, pos - WINDOW + 1) : std::max(since, pos + 1 - (cfg.ctx - pinned)), n = fixed + pos - lo + 1;
    const auto place = [&](int i, int & c) { // где лежит i-е из них и сколько следующих лежат подряд
        c = cell(S, i < fixed ? i : lo + i - fixed, fixed);
        return std::min({ 64, n - i, (i < fixed && lo > fixed ? fixed : S.cap) - c });
    };
    const float tau = L.swa ? 1.0f : 1.0f + 0.1f*logf(std::max(1.0f, n/8192.0f));
    if (buf.size() < (size_t) 3*(n + 8)) { buf.resize(3*(n + 1032)); }
    float  * s[3];
    int8_t   q8[3][HD];
    float    qs[3], out[3][HD], peak[3], total[3];

    for (int j = 0; j < 3; ++j) {
        const int hq = 3*h + j;
        float q[HD], r[REL];
        for (int i = 0; i < HD; ++i) {
            const float corr = L.qa ? dot_f16(L.qa + (size_t) (hq*HD + i)*32, qb + t*32, 32) : 0.0f;
            q[i] = (Q[(size_t) t*QD + hq*HD + i] + corr)*L.q_clip[hq*HD + i];
        }
        qs[j] = n2_quantize(q, q8[j], HD)*QK_CLIP/std::max(sqrtf(dot_f32(q, q, HD)), QK_CLIP)*tau/11.313708498984761f; // sqrt(128)
        for (int i = 0; i < REL; ++i) { r[i] = R[(size_t) t*REL*HEADS + hq*REL + i]*L.rel_clip[hq*REL + i]; }
        const float f = REL_CLIP/std::max(sqrtf(dot_f32(r, r, REL)), REL_CLIP)*tau;
        for (float & v : r) { v *= f; }

        // смещение по расстоянию минус порог «ни на что не смотреть»
        s[j] = buf.data() + (size_t) j*((n + 7)/4*4);
        const float sink = sinks[t*HEADS + hq];
        const int far = std::max(0, n - 1024);
        for (int i = 0; i < far; ++i) { s[j][i] = -sink; }
        const float * b = L.rel_bias.data() + 1024 - n + far; // расстояние 0 - последний столбец
        for (int i = far, c = 0; i < n; i += 4, c += 4) {
            const int m = std::min(4, n - i);
            v4f v = vdupq_n_f32(-sink);
            if (m == 4) {
                for (int k = 0; k < REL; ++k) { v = vfmaq_n_f32(v, vld1q_f32(b + k*1024 + c), r[k]); }
                vst1q_f32(s[j] + i, v);
            } else {
                for (int e = 0; e < m; ++e) { float x = -sink; for (int k = 0; k < REL; ++k) { x += r[k]*b[k*1024 + c + e]; } s[j][i + e] = x; }
            }
        }
        peak[j] = 0.0f; // порог сам участвует в softmax с нулевой оценкой
        for (float & v : out[j]) { v = 0.0f; }
    }

    // порциями, чтобы ключи и значения перечитывались из кэша, а не из памяти
    float part[64];
    for (int i = 0, c; i < n; ) {
        const int m = place(i, c);
        const size_t at = (size_t) h*S.cap + c;
        for (int j = 0; j < 3; ++j) {
            dots(q8[j], S.k + at*HD, S.ks + at, qs[j], m, part);
            for (int e = 0; e < m; ++e) { s[j][i + e] += part[e]; peak[j] = std::max(peak[j], s[j][i + e]); }
        }
        i += m;
    }
    for (int j = 0; j < 3; ++j) {
        total[j] = expf(-peak[j]);
        const v4f p = vdupq_n_f32(peak[j]);
        v4f sum = vdupq_n_f32(0.0f);
        int i = 0;
        for (; i + 4 <= n; i += 4) { const v4f w = v_exp(vsubq_f32(vld1q_f32(s[j] + i), p)); vst1q_f32(s[j] + i, w); sum = vaddq_f32(sum, w); }
        for (; i < n; ++i) { total[j] += s[j][i] = expf(s[j][i] - peak[j]); }
        total[j] += vaddvq_f32(sum);
    }
    for (int i = 0, c; i < n; ) {
        const int m = place(i, c);
        const size_t at = (size_t) h*S.cap + c;
        for (int j = 0; j < 3; ++j) {
            for (int e = 0; e < m; ++e) {
                const float w = s[j][i + e];
                if (w < 3e-7f) { continue; } // такой вклад ничего не меняет
                const float    f = w*S.vs[at + e];
                const int8_t * v = S.v + (at + e)*HD;
                for (int x = 0; x < HD; x += 16) {
                    const int8x16_t b = vld1q_s8(v + x);
                    const int16x8_t l = vmovl_s8(vget_low_s8(b)), g = vmovl_high_s8(b);
                    float * o = out[j] + x;
                    vst1q_f32(o,      vfmaq_n_f32(vld1q_f32(o),      vcvtq_f32_s32(vmovl_s16(vget_low_s16(l))), f));
                    vst1q_f32(o + 4,  vfmaq_n_f32(vld1q_f32(o + 4),  vcvtq_f32_s32(vmovl_high_s16(l)),          f));
                    vst1q_f32(o + 8,  vfmaq_n_f32(vld1q_f32(o + 8),  vcvtq_f32_s32(vmovl_s16(vget_low_s16(g))), f));
                    vst1q_f32(o + 12, vfmaq_n_f32(vld1q_f32(o + 12), vcvtq_f32_s32(vmovl_high_s16(g)),          f));
                }
            }
        }
        i += m;
    }
    float * corr = ob + ((size_t) t*KV + h)*32;
    for (int r = 0; r < 32; ++r) { corr[r] = 0.0f; }
    for (int j = 0; j < 3; ++j) {
        const int hq = 3*h + j;
        float       * y = att + (size_t) t*QD + hq*HD;
        const float * g = G   + (size_t) t*QD + hq*HD;
        for (int i = 0; i < HD; i += 4) { vst1q_f32(y + i, vmulq_f32(vmulq_n_f32(vld1q_f32(out[j] + i), 1.0f/total[j]), v_sigmoid(vld1q_f32(g + i)))); }
        if (L.ob) { for (int r = 0; r < 32; ++r) { corr[r] += dot_f16(L.ob + (size_t) r*QD + hq*HD, y, HD); } }
    }
}

void Model::attention(const Layer & L, const Slot & S, int T) {
    {
        Clock c { times[1] };
        // список матриц: блоками по 32 строки; отдельно мелкие произведения строк
        struct Mat { const Nf * m; const RotVec * x; float * out; int width; } mats[5] = {
            { &L.k, rot[1], K, KD }, { &L.v, rot[2], V, KD }, { &L.q, rot[0], Q, QD }, { &L.gate, rot[0], G, QD }, { &L.rel, rot[0], R, REL*HEADS } };
        struct Rows { const float * w; const float16_t * h; int n; const float * x; float * out; int width; } rows[8];
        const float * in1 = L.swa && rot[1] == rot[0] ? in[0] : in[1], * in2 = L.swa && rot[2] == rot[0] ? in[0] : in[2];
        int nr = 0;
        for (int i = 0; i < 24; i += 12) { rows[nr++] = { L.sink + (size_t) i*N, nullptr, 12, in[0], sinks + i, HEADS }; }
        if (L.qb)  { for (int i = 0; i < 32; i += 16) { rows[nr++] = { nullptr, L.qb + (size_t) i*N, 16, in[0], qb + i, 32 }; } }
        if (!L.swa) { for (int i = 0; i < 32; i += 16) { rows[nr++] = { L.proj[0] + (size_t) i*N, nullptr, 16, in1, taps + i, 64 }; rows[nr++] = { L.proj[1] + (size_t) i*N, nullptr, 16, in2, taps + 32 + i, 64 }; } }
        int total = 0;
        for (const Mat & m : mats) { total += m.m->rows/32; }
        pool.run(nr + total, [&](int job, int) {
            if (job < nr) {
                const Rows & r = rows[job];
                for (int t = 0; t < T; ++t) { for (int i = 0; i < r.n; ++i) {
                    r.out[(size_t) t*r.width + i] = r.w ? dot_f32(r.w + (size_t) i*N, r.x + (size_t) t*N, N) : dot_f16(r.h + (size_t) i*N, r.x + (size_t) t*N, N);
                } }
                return;
            }
            int blk = job - nr;
            const Mat * m = mats;
            while (blk >= m->m->rows/32) { blk -= m->m->rows/32; ++m; }
            if (T == 1) { nf_block1(*m->m, blk, nf_tab, m->x[0], m->out + 32*blk); return; }
            float * out[512];
            for (int t = 0; t < T; ++t) { out[t] = m->out + (size_t) t*m->width + 32*blk; }
            nf_block_n(*m->m, blk, nf_tab, m->x, T, out);
        });
    }
    Clock c { times[2] };
    if (T == 1) {
        pool.run(KV, [&](int h, int th) { store_kv(L, S, h, 1); attend(L, S, h, 0, scratch[th]); });
    } else {
        pool.run(KV, [&](int h, int) { store_kv(L, S, h, T); });
        const int part = 8, np = (T + part - 1)/part;
        pool.run(KV*np, [&](int job, int th) { for (int t = job/KV*part; t < std::min(T, (job/KV + 1)*part); ++t) { attend(L, S, job % KV, t, scratch[th]); } });
    }
    keep(S.conv, 0,  K, KD, T);
    keep(S.conv, KD, V, KD, T);
}

void Model::layer(int slot, int ip, int pass, int T, std::vector<State *> & blocks, State & x, const State * const * msg) {
    const Layer & L = layers[ip];
    const Slot  & S = slots[slot];
    const bool fresh = ip % 6 == 0; // первый слой блока начинает новый поток, старый уходит в смесь
    { Clock c { times[0] }; inputs(L, ip, pass, T, blocks, x, msg); }
    if (gpu_on) { gpu->soon(); } // пока считается внимание, видеоядро успеет проснуться
    attention(L, S, T);
    {
        Clock c { times[3] };
        pool.run(T, [&](int t, int) {
            rotate_attention(att + (size_t) t*QD, L.out_sign, L.out_q, 3, 1024, rot_out[t]);
            float * b = ob + (size_t) t*KV*32;
            for (int h = 1; h < KV; ++h) { for (int r = 0; r < 32; ++r) { b[r] += b[h*32 + r]; } }
        });
        pool.run(N/32, [&](int blk, int) {
            float * out[512];
            for (int t = 0; t < T; ++t) { out[t] = raw + (size_t) t*N + 32*blk; }
            if (T == 1) { nf_block1(L.out, blk, nf_tab, rot_out[0], out[0]); } else { nf_block_n(L.out, blk, nf_tab, rot_out.data(), T, out); }
            for (int t = 0; t < T; ++t) {
                if (L.oa) { for (int i = 0; i < 32; ++i) { out[t][i] += dot_f16(L.oa + (size_t) (32*blk + i)*32, ob + (size_t) t*KV*32, 32); } }
                const float * h[4];
                history(raw, N, S.conv, 2*KD, t, 32*blk, h);
                conv(h, L.a_conv + (size_t) blk*128, nullptr, CONV_SCALE, fresh ? nullptr : x.d + (size_t) t*N + 32*blk, 32, cur.d + (size_t) t*N + 32*blk);
            }
        });
        keep(S.conv, 2*KD, raw, N, T);
        set_inv(cur, T);
    }
    if (fresh) { blocks.push_back(&x); }

    // вход экспертов: смесь, а в повторных проходах ещё и сообщение; по нему выбираются восемь экспертов
    View v { pass, 0, {}, { msg[0], msg[1] } };
    for (State * b : blocks) { v.states[v.n++] = b; }
    v.states[v.n++] = &cur;
    {
        Clock c { times[4] };
        if (T == 1) {
            float probs[EXPERTS];
            ffn_input(L, v, in[0]);
            pool.run(8, [&](int j, int) { route(L, in[0], j*16, j*16 + 16, probs); });
            pick(L, probs, picks.data(), router_w.data());
        } else {
            pool.run(T, [&](int t, int) {
                float * d = in[0] + (size_t) t*N, x[N], m[N], a[64], p[EXPERTS];
                float s;
                if (pass) {
                    mix(v.states, v.n, L.ffn_query, t, x);
                    mix(msg, 2, L.msg_query + 3*N, t, m);
                    ctl_down(L.ctl[3], x, m, inv_rms(x, N, EPS), inv_rms(m, N, EPS), 0, 64, a);
                    s = 1.0f/sqrtf(ctl_gate_all(L.ctl[3], x, m, a, d)/N + EPS);
                } else {
                    mix(v.states, v.n, L.ffn_query, t, d);
                    s = inv_rms(d, N, EPS);
                }
                scale_mul(d, d, s, L.ffn_norm, N);
                route(L, d, 0, EXPERTS, p);
                pick(L, p, picks.data() + t*PICK, router_w.data() + t*PICK);
            });
        }
    }
    // кто будет нужен дальше, видно уже по этому же состоянию. После слоя 17 - новый круг, а в конце последнего круга сообщений больше нет
    const bool again = ip == 17 && pass < 2;
    if (again) { v = { pass + 1, 2, { blocks[0], blocks[1] }, { blocks[2], &cur } }; } else if (ip == 17) { v.pass = 0; }
    const int next = again ? 6 : ip + 1;
    if (T == 1) { moe_one(ip, L, next, v); } else { moe_batch(ip, L, T); }
    Clock c { times[9] };
    pool.run(T == 1 ? 1 : N/64, [&](int j, int) {
        const int n = T == 1 ? N : 64, c0 = j*n;
        for (int t = 0; t < T; ++t) {
            const float * h[4];
            history(ffn, N, S.conv, 2*KD + N, t, c0, h);
            conv(h, L.f_conv + (size_t) c0*4, nullptr, CONV_SCALE, cur.d + (size_t) t*N + c0, n, cur.d + (size_t) t*N + c0);
        }
    });
    keep(S.conv, 2*KD + N, ffn, N, T);
    set_inv(cur, T);
}

const float * Model::eval(const int32_t * tokens, int n, bool need_logits) {
    const float * result = nullptr;
    const bool few = use_gpu && n <= FEW;
    while (n > 0) {
        const int T = few ? 1 : std::min(n, cfg.batch);
        obey();
        gpu_on = use_gpu && T == 1 && gpu->begin(more || n > 1);
        pool.run(T, [&](int t, int) {
            float * d = x0.d + (size_t) t*N;
            row_q8(emb + (size_t) tokens[t]*(N/32*34), d, N);
            scale_mul(d, d, inv_rms(d, N, EPS), emb_norm, N);
        });
        set_inv(x0, T);
        std::vector<State *> blocks;
        const State * none[2] = { nullptr, nullptr };
        for (int ip = 0; ip < 6; ++ip) { layer(ip, ip, 0, T, blocks, ip ? cur : x0, none); }
        std::swap(cur, x6); // выход первых слоёв: с него начинается каждый из трёх проходов
        for (int pass = 0; pass < 3; ++pass) {
            const State * msg[2] = { &x12[(pass + 1) % 2], &tmp }; // сообщение прошлого прохода: его середина и конец
            if (pass) { std::swap(cur, tmp); }
            blocks.assign(1, &x0);
            for (int ip = 6; ip < 18; ++ip) {
                if (ip == 12) { std::swap(cur, x12[pass % 2]); }
                layer(pass ? LAYERS + (pass - 1)*12 + ip - 6 : ip, ip, pass, T, blocks, ip == 6 ? x6 : ip == 12 ? x12[pass % 2] : cur, msg);
            }
        }
        std::swap(cur, x18);
        for (int ip = 18; ip < LAYERS; ++ip) { layer(ip, ip, 0, T, blocks, ip == 18 ? x18 : cur, none); }
        n_past += T;
        ring_from = std::max(ring_from, n_past - cfg.ring);
        since     = std::max(since, n_past - (cfg.ctx + spare() - pinned)); // более давние уже стёрты новыми
        tokens += T; n -= T;
        if (need_logits && !n) { // оценки нужны только для последнего слова
            if (gpu_on) { gpu->soon(); }
            const State * states[8];
            int ns = 0;
            for (State * b : blocks) { states[ns++] = b; }
            states[ns++] = &cur;
            float x[N];
            mix(states, ns, out_query, T - 1, x);
            scale_mul(x, x, inv_rms(x, N, EPS), out_norm, N);
            result = output(x);
        }
        if (gpu_on && !result) { if (n) { gpu->skip(); } else { gpu->idle(); } } // словарь не понадобился
    }
    store.check();
    return result;
}
