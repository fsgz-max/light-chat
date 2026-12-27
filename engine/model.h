// Модель Neutrino-2: 24 слоя, слои 6-17 проходятся трижды (48 проходов на слово), в каждом 8 экспертов из 128
#pragma once
#include "gguf.h"
#include "gpu.h"
#include "kern.h"
#include "pool.h"
#include "store.h"
#include <memory>

namespace n2 {
constexpr int N = 2304, HEADS = 24, KV = 8, HD = 128, QD = HEADS*HD, KD = KV*HD, REL = 16;
constexpr int FF = 1152, EXPERTS = 128, PICK = 8, LAYERS = 24, SLOTS = 48, WINDOW = 1024, VOCAB = 200058;
constexpr int CONV = 2*KD + 2*N; // K, V, выход внимания, выход экспертов: у каждого память на 3 слова назад
}

struct Clock { // копит время этапа
    double & to;
    double   t = now_s();
    ~Clock() { to += now_s() - t; }
};

struct Config {
    int    ctx     = 4096;       // сколько слов разговора модель помнит
    int    batch   = 256;        // сколько слов вопроса читать за раз
    int    ring    = 1536;       // память слоёв с окном 1024: запас позволяет отменить последний ответ. Такой же запас у остальных слоёв сверх ctx
    int    threads = 6;
    std::vector<int> cores;      // ядра для вычислений
    std::vector<int> io_cores;   // ядра для чтения с накопителя
    size_t budget  = (size_t) 2 << 30; // память под экспертов
    bool   gpu     = true;
};

class Model {
public:
    Model();
    ~Model();
    void load(const std::string & path, const Config & cfg);

    // Прочитать n слов вслед за уже прочитанными. Возвращает оценки следующего слова (по номерам слов) или nullptr, если они не нужны
    const float * eval(const int32_t * tokens, int n, bool need_logits);

    int  length() const { return n_past; }  // сколько слов прочитано с начала разговора
    int  limit()  const { return cfg.ctx; } // сколько из них модель помнит: в более длинном разговоре забываются самые давние...
    int  kept()   const { return pinned; }  // ...кроме первых: тех, что были прочитаны до вызова pin
    void pin() { if (!since) { pinned = since = std::min(n_past, cfg.ctx/2); } }
    void clear();                // начать с пустого места

    // Состояние разговора: запись в файл и чтение обратно. note - любые числа, которые хранятся вместе с ним
    bool save(const std::string & file, const std::vector<int32_t> & note) const;
    bool restore(const std::string & file, std::vector<int32_t> & note);
    // Память свёрток нужна, чтобы вернуться к более раннему месту разговора
    std::vector<float> conv_state() const;
    bool rewind(int length, const std::vector<float> & conv);

    Store store;
    Gguf  file;
    std::string gpu_name() const;
    bool   use_gpu = false;
    bool   more    = false;       // идёт ответ: следующее слово понадобится почти наверняка, видеоядру можно готовить его заранее
    void   rest_gpu();            // ответ окончен: отпустить видеоядро
    // Сколько сил тратить. Можно менять из другого потока посреди ответа: вступит в силу со следующего слова
    struct Effort {
        int  cores = 0;           // на скольких ядрах считать, 0 - на всех. Если не на всех, то без самого быстрого: оно греет сильнее прочих
        bool calm  = false;       // без работы сразу засыпать, а не ждать её вхолостую
        int  pace  = 0;           // темп видеоядра (см. gpu.h), 0 - как можно быстрее
    };
    void   effort(const Effort & e) { wish = (uint32_t) e.pace << 8 | (uint32_t) e.calm << 4 | (uint32_t) e.cores; }
    void   take_cores() { pool.pin_all(); } // система забирает быстрые ядра у свёрнутого приложения: перед ответом занимаем их снова
    double times[12] = { 0 };     // куда ушло время, для замеров
    static const char * time_names[12];

    struct Control { const uint8_t * down, * gain, * forget; };
    struct State { float * d; float * inv; }; // промежуточный выход и его нормировка по каждому слову

private:
    struct Experts { const int32_t * index; const float * scale, * sign, * q; };
    struct Layer {
        bool  swa;
        Nf    q, k, v, gate, rel, out;
        const float * in_sign, * in_q, * out_sign, * out_q;
        const float16_t * qa, * qb, * oa, * ob; // поправки малого ранга, есть не везде
        const float * q_clip, * rel_clip, * sink, * k_conv, * v_conv, * a_conv, * f_conv;
        const float * norm[3], * proj[2];
        const float * res_query, * ffn_query, * ffn_norm;
        std::vector<float> rel_bias; // [16][1024], расстояния в обратном порядке
        const uint8_t * router;
        const float   * router_bias;
        Experts gu, dn;
        const float * msg_query;
        Control ctl[4];
    };
    struct Slot { // память одного прохода слоя
        int      cap;
        int8_t * k, * v;    // [голова][место][128]
        float  * ks, * vs;  // множители
        float  * conv;      // [3][CONV]
    };
    struct View { int pass, n; const State * states[8], * msg[2]; }; // из чего складывается вход экспертов

    Config cfg;
    Pool   pool;
    std::atomic<uint32_t> wish { 0 }; // сколько сил просили тратить
    uint32_t obeyed = 0;              // и сколько тратим
    void     obey();
    std::unique_ptr<Gpu> gpu;
    std::vector<Layer> layers;
    std::vector<Slot>  slots;
    std::vector<uint8_t *> chunks;  // память под матрицы
    std::vector<size_t>    chunk_bytes;
    int n_past = 0;
    int ring_from = 0; // с какого места слои с окном ещё помнят разговор
    int pinned = 0, since = 0; // остальные помнят первые pinned слов и все от since
    int spare() const { return cfg.ring - n2::WINDOW; }
    // Где лежит слово p: первые fixed слов - каждое на своём месте, остальные по кругу
    static int cell(const Slot & S, int p, int fixed) { return p < fixed ? p : fixed + (p - fixed) % (S.cap - fixed); }
    template <typename F> bool walk(const Slot & S, int h, int fixed, int skip, int from, int to, F && f) const;

    NfTable  nf_tab;
    std::vector<uint32_t> table, tail_table; // полные таблицы решётчатого кода
    Shared * sh = nullptr;                   // общая с видеоядром рабочая память
    bool     gpu_on = false;                 // видеоядро участвует в этом слове
    // выходная матрица: частые слова 4 бита, реже 3 бита, редкие решётчатым кодом
    Nf  out4, out3;
    const uint32_t * tail; const float * tail_scale; int tail_rows, tail_rate;
    const float * rest; int rest_rows;
    const int32_t * out_pos;
    const float * out_sign, * out_q, * out_norm, * out_query, * emb_norm;
    const uint8_t * emb;

    // рабочая память одного вызова
    std::vector<float> work;
    std::vector<int8_t> work8;
    std::vector<std::vector<float>> scratch; // своя у каждого потока
    std::vector<float> logits, logit_rows;
    float  * in[3];
    RotVec * rot[3];
    std::vector<RotVec> rots[3], rot_out;
    float * Q, * K, * V, * G, * R, * sinks, * qb, * ob, * taps, * att, * raw, * ffn;
    State x0, x6, x18, x12[2], cur, tmp;
    std::vector<float> router_w; std::vector<int32_t> picks;

    void alloc_work();
    void set_inv(State & s, int T);
    void layer(int slot, int ip, int pass, int T, std::vector<State *> & blocks, State & x, const State * const * msg);
    void inputs(const Layer & L, int ip, int pass, int T, std::vector<State *> & blocks, const State & x, const State * const * msg);
    void attention(const Layer & L, const Slot & S, int T);
    void ffn_input(const Layer & L, const View & v, float * d);
    void guess(int next, const View & v);
    void moe_one(int il, const Layer & L, int next, const View & v);
    void moe_batch(int il, const Layer & L, int T);
    void route(const Layer & L, const float * x, int r0, int r1, float * p);
    void pick(const Layer & L, const float * p, int * id, float * w);
    const float * output(const float * x);
    void store_kv(const Layer & L, const Slot & S, int h, int T);
    void attend(const Layer & L, const Slot & S, int h, int t, std::vector<float> & buf);
};
