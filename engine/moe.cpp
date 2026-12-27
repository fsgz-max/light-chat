// Эксперты: выбор восьми лучших, вход, выход; и словарь - оценки всех 200 тысяч слов
#include "mixing.h"

using namespace n2;

static constexpr int GUESS = 7; // скольких экспертов следующего слоя читать наугад
static constexpr int TILE = 576, BLOCKS = N/32; // плитка: 576 столбцов на 32 строки; у каждой матрицы эксперта 72 ряда плиток

static size_t tile_words(int rate) { return 32*(size_t) ((144*rate + 31)/32); }

void Model::route(const Layer & L, const float * x, int r0, int r1, float * p) {
    for (int r = r0; r < r1; ++r) {
        p[r] = 1.0f/(1.0f + expf(-dot_q8(L.router + (size_t) r*(N/32*34), x, N)));
    }
}

void Model::pick(const Layer & L, const float * p, int * id, float * w) {
    float key[EXPERTS], total = 0;
    for (int e = 0; e < EXPERTS; ++e) { key[e] = p[e] + L.router_bias[e]; }
    for (int k = 0; k < PICK; ++k) {
        int best = 0;
        for (int e = 1; e < EXPERTS; ++e) { if (key[e] > key[best]) { best = e; } }
        id[k]  = best;
        total += w[k] = p[best];
        key[best] = -INFINITY;
    }
    for (int k = 0; k < PICK; ++k) { w[k] *= 8.0f/total; }
}

// Вход экспертов для одного слова
void Model::ffn_input(const Layer & L, const View & v, float * d) {
    if (!v.pass) {
        mix(v.states, v.n, L.ffn_query, 0, d);
        scale_mul(d, d, inv_rms(d, N, EPS), L.ffn_norm, N);
        return;
    }
    static float x[N], m[N], a[64], sq[8];
    mix(v.states, v.n, L.ffn_query, 0, x);
    mix(v.msg, 2, L.msg_query + 3*N, 0, m);
    const float ix = inv_rms(x, N, EPS), im = inv_rms(m, N, EPS);
    const Control & ctl = L.ctl[3];
    pool.run(8, [&](int j, int) { ctl_down(ctl, x, m, ix, im, 8*j, 8*j + 8, a); });
    pool.run(8, [&](int j, int) { sq[j] = ctl_gate(ctl, x, m, a, j*(N/8), (j + 1)*(N/8), d); });
    float s = 0;
    for (float q : sq) { s += q; }
    scale_mul(d, d, 1.0f/sqrtf(s/N + EPS), L.ffn_norm, N);
}

// Пока видеоядро занято, угадать экспертов следующего слоя по нынешнему состоянию и начать читать тех, кого нет в памяти.
// Угадываются примерно две трети недостающих, чтение получает больше миллисекунды форы
void Model::guess(int next, const View & v) {
    if (next >= LAYERS) { return; }
    const Layer & L = layers[next];
    float d[N], p[EXPERTS], w[PICK];
    int   id[PICK];
    ffn_input(L, v, d);
    pool.run(8, [&](int j, int) { route(L, d, j*16, j*16 + 16, p); });
    pick(L, p, id, w);
    for (int k = 0; k < GUESS; ++k) { id[k] += next*EXPERTS; }
    store.guess(id, GUESS);
}

// 32 строки матрицы эксперта на один вектор. x - int8, s - его множители на каждые 576 чисел
static void rows_one(const uint32_t * w, int rate, const uint32_t * table, int tiles, const int8_t * x, const float * s, int blk, float * out) {
    const size_t step = tile_words(rate);
    w += blk*tiles*step;
    memset(out, 0, 32*sizeof(float));
    for (int j = 0; j < tiles; ++j, w += step) {
        int32_t sums[32];
        n2_tile32_dot(w, rate, table, x + j*TILE, sums);
        n2_add_scaled(out, sums, s[j]);
    }
}

// Вентиль и значение эксперта -> его выход до второй матрицы, сразу повёрнутый и сжатый
static void activate(const float * gu, const float * scale, float weight, const float * sign, const float * q, int8_t * x, float * s) {
    float h[FF], y[FF];
    const v4f quarter = vdupq_n_f32(0.25f), small = vdupq_n_f32(1.0f/25), k = vdupq_n_f32(100.0f*weight);
    for (int i = 0; i < FF; i += 4) {
        const v4f g = vmulq_f32(vld1q_f32(gu + i),      vld1q_f32(scale + i));
        const v4f u = vmulq_f32(vld1q_f32(gu + FF + i), vld1q_f32(scale + FF + i));
        const v4f a = vmulq_f32(v_tanh(vmulq_f32(g, quarter)), v_sigmoid(g));
        vst1q_f32(h + i, vmulq_f32(vmulq_f32(a, v_tanh(vmulq_f32(u, small))), k));
    }
    n2_rotate(h, sign, q, 9, 128, y);
    for (int j = 0; j < FF/TILE; ++j) { s[j] = n2_quantize(y + j*TILE, x + j*TILE, TILE); }
}

// Сумма выходов восьми экспертов, у каждого свои множители строк
static void add_up(const float * scale, const int * id, const float * from, float * y) {
    memset(y, 0, N*sizeof(float));
    for (int k = 0; k < PICK; ++k) {
        const float * w = scale + (size_t) id[k]*N, * x = from + (size_t) k*N;
        for (int i = 0; i < N; i += 4) { vst1q_f32(y + i, vfmaq_f32(vld1q_f32(y + i), vld1q_f32(x + i), vld1q_f32(w + i))); }
    }
}

// Одно слово. Экспертов считает видеоядро; если его нет или его отняли - процессор
void Model::moe_one(int il, const Layer & L, int next, const View & v) {
    int keys[PICK], order[PICK], n = 0;
    for (int k = 0; k < PICK; ++k) { keys[k] = il*EXPERTS + picks[k]; }
    store.want(keys, PICK);
    // первыми считаем тех, кто уже в памяти: остальные за это время дочитаются
    for (int late = 0; late < 2; ++late) { for (int k = 0; k < PICK; ++k) { if (!store.ready(keys[k]) == late) { order[n++] = k; } } }
    Shared & s = *sh;

    // p = 0: вход (вентиль и значение), p = 1: выход
    const auto phase = [&](int p) {
        const Experts & X = p ? L.dn : L.gu;
        if (gpu_on) {
            for (int k = 0; k < PICK; ++k) {
                store.wait(keys[k], p);
                (p ? s.ed : s.eg)[k] = { (uint64_t) (uintptr_t) store.data(keys[k], p), X.index[2*picks[k] + 1] };
            }
            gpu->go();
            if (!p) { guess(next, v); }
            Clock c { times[11] };
            if (pool.calm) { gpu->rest(); pool.stir(); } // проснуться чуть раньше, чем видеоядро закончит
            if (gpu->wait()) { return; }
            gpu_on = false; // видеоядро отняли: доделываем слово сами
        }
        pool.run(PICK*BLOCKS, [&](int job, int) {
            const int k = order[job/BLOCKS], blk = job % BLOCKS, rate = X.index[2*picks[k] + 1];
            store.wait(keys[k], p);
            const uint32_t * w = store.data(keys[k], p);
            if (p) { rows_one(w, rate, table.data(), 2, s.xd[k], s.vd[k], blk, s.dn[k] + 32*blk); } else { rows_one(w, rate, table.data(), 4, s.xg, s.vg, blk, s.gu[k] + 32*blk); }
        });
    };

    {
        Clock c { times[4] };
        float y[N];
        n2_rotate(in[0], L.gu.sign, L.gu.q, 9, 256, y);
        for (int j = 0; j < 4; ++j) { s.vg[j] = n2_quantize(y + j*TILE, s.xg + j*TILE, TILE); }
    }
    { Clock c { times[6] }; phase(0); }
    {
        Clock c { times[7] };
        pool.run(PICK, [&](int k, int) { activate(s.gu[k], L.gu.scale + (size_t) picks[k]*N, router_w[k], L.dn.sign, L.dn.q, s.xd[k], s.vd[k]); });
    }
    { Clock c { times[8] }; phase(1); }
    Clock c { times[9] };
    add_up(L.dn.scale, picks.data(), s.dn[0], ffn);
}

// 32 строки матрицы эксперта на n векторов: плитка распаковывается один раз
static void rows_many(const uint32_t * w, int rate, const uint32_t * table, int tiles, const int8_t * const * x, const float * const * s, int n, int blk, float * const * out) {
    alignas(64) int8_t buf[TILE*32];
    const size_t step = tile_words(rate);
    w += blk*tiles*step;
    for (int i = 0; i < n; ++i) { memset(out[i], 0, 32*sizeof(float)); }
    for (int j = 0; j < tiles; ++j, w += step) {
        tile_unpack(w, rate, table, buf);
        for (int i = 0; i < n; i += 2) {
            const int u = i + 1 < n ? i + 1 : i;
            int32_t a[32], b[32];
            mm32x2(buf, x[i] + j*TILE, x[u] + j*TILE, TILE/8, a, b);
            n2_add_scaled(out[i], a, s[i][j]);
            if (u != i) { n2_add_scaled(out[u], b, s[u][j]); }
        }
    }
}

// Пачка слов: каждый поток берёт эксперта целиком и считает его для всех слов, которые его выбрали
void Model::moe_batch(int il, const Layer & L, int T) {
    std::vector<int> start(EXPERTS + 1), list(T*PICK), keys, order;
    for (int i = 0; i < T*PICK; ++i) { ++start[picks[i] + 1]; }
    for (int e = 0; e < EXPERTS; ++e) {
        if (start[e + 1]) { keys.push_back(il*EXPERTS + e); }
        start[e + 1] += start[e];
    }
    std::vector<int> fill(start.begin(), start.end() - 1);
    for (int i = 0; i < T*PICK; ++i) { list[fill[picks[i]]++] = i; }
    store.want(keys.data(), keys.size());
    order = keys;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { // готовые вперёд, среди них крупные вперёд
        const bool ra = store.ready(a), rb = store.ready(b);
        if (ra != rb) { return ra; }
        a -= il*EXPERTS; b -= il*EXPERTS;
        return ra && start[a + 1] - start[a] > start[b + 1] - start[b];
    });

    if (work8.size() < (size_t) T*N) { work8.resize((size_t) T*N); }
    std::vector<float> sx((size_t) T*4);
    {
        Clock c { times[4] };
        pool.run(T, [&](int t, int) {
            float y[N];
            n2_rotate(in[0] + (size_t) t*N, L.gu.sign, L.gu.q, 9, 256, y);
            for (int j = 0; j < 4; ++j) { sx[t*4 + j] = n2_quantize(y + j*TILE, work8.data() + (size_t) t*N + j*TILE, TILE); }
        });
    }
    // выходы экспертов складываем в конце и всегда в одном порядке: ответ не должен зависеть от того, какое ядро успело первым
    if (work.size() < (size_t) T*PICK*N) { work.resize((size_t) T*PICK*N); }
    Clock c { times[6] };
    pool.run(order.size(), [&](int job, int th) {
        const int key = order[job], e = key - il*EXPERTS, n = start[e + 1] - start[e];
        const int * who = list.data() + start[e];
        std::vector<float> & buf = scratch[th];
        const size_t need = (size_t) n*(N + FF/4 + 2);
        if (buf.size() < need) { buf.resize(need); }
        float  * gu = buf.data(), * sh = gu + (size_t) n*N;
        int8_t * h  = (int8_t *) (sh + 2*n);
        std::vector<const int8_t *> x(n);
        std::vector<const float *>  s(n);
        std::vector<float *>        o(n);

        store.wait(key, 0);
        for (int i = 0; i < n; ++i) { const int t = who[i]/PICK; x[i] = work8.data() + (size_t) t*N; s[i] = sx.data() + t*4; }
        for (int blk = 0; blk < BLOCKS; ++blk) {
            for (int i = 0; i < n; ++i) { o[i] = gu + (size_t) i*N + 32*blk; }
            rows_many(store.data(key, 0), L.gu.index[2*e + 1], table.data(), 4, x.data(), s.data(), n, blk, o.data());
        }
        for (int i = 0; i < n; ++i) {
            activate(gu + (size_t) i*N, L.gu.scale + (size_t) e*N, router_w[who[i]], L.dn.sign, L.dn.q, h + (size_t) i*FF, sh + 2*i);
            x[i] = h + (size_t) i*FF; s[i] = sh + 2*i;
        }
        store.wait(key, 1);
        for (int blk = 0; blk < BLOCKS; ++blk) {
            for (int i = 0; i < n; ++i) { o[i] = work.data() + (size_t) who[i]*N + 32*blk; }
            rows_many(store.data(key, 1), L.dn.index[2*e + 1], table.data(), 2, x.data(), s.data(), n, blk, o.data());
        }
    });
    pool.run(T, [&](int t, int) { add_up(L.dn.scale, picks.data() + t*PICK, work.data() + (size_t) t*PICK*N, ffn + (size_t) t*N); });
}

// Оценки всех слов словаря
const float * Model::output(const float * x) {
    Clock c { times[10] };
    alignas(64) int8_t q[N], p[N];
    float s[N/128], y[N];
    const RotVec v = { q, p, s };
    n2_rotate(x, out_sign, out_q, 9, 256, y);
    rot_quant(y, N, v);
    for (int j = 0; j < 4; ++j) { sh->vt[j] = n2_quantize(y + j*TILE, sh->xt + j*TILE, TILE); }
    if (gpu_on) { // редкие слова - видеоядру, частые - процессору
        sh->et[0] = { (uint64_t) (uintptr_t) tail, tail_rate };
        gpu->go();
    }

    const int n4 = out4.rows/32, n3 = out3.rows/32, nt = tail_rows/32;
    float * rows = logit_rows.data();
    constexpr int STEP = 8;
    const int j4 = (n4 + STEP - 1)/STEP, j3 = (n3 + STEP - 1)/STEP;
    const auto rare = [&](int blk) { rows_one(tail, tail_rate, tail_table.data(), 4, sh->xt, sh->vt, blk, sh->tail + 32*blk); };
    pool.run(j4 + j3 + (gpu_on ? 0 : nt), [&](int job, int) {
        if (job < j4 + j3) {
            const bool four = job < j4;
            const Nf & m = four ? out4 : out3;
            const int from = (four ? job : job - j4)*STEP, to = std::min(from + STEP, m.rows/32);
            for (int blk = from; blk < to; ++blk) { nf_block1(m, blk, nf_tab, v, rows + (four ? 0 : out4.rows) + 32*blk); }
            return;
        }
        rare(job - j4 - j3);
    });
    if (gpu_on && !gpu->wait()) { pool.run(nt, [&](int blk, int) { rare(blk); }); }
    float * last = rows + out4.rows + out3.rows;
    pool.run(8, [&](int job, int) {
        for (int r = tail_rows/8*job; r < tail_rows/8*(job + 1); r += 4) { vst1q_f32(last + r, vmulq_f32(vld1q_f32(sh->tail + r), vld1q_f32(tail_scale + r))); }
    });
    for (int r = 0; r < rest_rows; ++r) { rows[out4.rows + out3.rows + tail_rows + r] = dot_f32(rest + (size_t) r*N, x, N); }
    constexpr int PART = 16;
    pool.run(PART, [&](int job, int) {
        const int from = VOCAB/PART*job/4*4, to = job + 1 == PART ? VOCAB : VOCAB/PART*(job + 1)/4*4;
        for (int i = from; i < to; i += 4) {
            float a[4];
            const int m = std::min(4, to - i);
            for (int k = 0; k < 4; ++k) { a[k] = k < m ? rows[out_pos[i + k]] : 0.0f; }
            vst1q_f32(a, vmulq_n_f32(v_tanh(vmulq_n_f32(vld1q_f32(a), 1.0f/30)), 30.0f));
            memcpy(logits.data() + i, a, m*sizeof(float));
        }
    });
    return logits.data();
}
