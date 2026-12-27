// Загрузка модели и состояние разговора
#include "model.h"
#include <cstdio>

using namespace n2;

const char * Model::time_names[12] = { "входы", "матрицы", "внимание", "выход вн.", "выбор", "чтение", "эксп. вх", "между", "эксп. вых", "сумма", "словарь", "видео" };

static uint8_t * map_memory(size_t bytes) {
    void * p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) { return nullptr; }
#ifdef MADV_HUGEPAGE
    madvise(p, bytes, MADV_HUGEPAGE);
#endif
    return (uint8_t *) p;
}

Model::Model()  = default;
Model::~Model() {
    store.stop();
    gpu.reset();
    for (size_t i = 0; i < chunks.size(); ++i) { munmap(chunks[i], chunk_bytes[i]); }
}

std::string Model::gpu_name() const { return use_gpu ? gpu->name() : ""; }

void Model::obey() {
    const uint32_t w = wish;
    if (w == obeyed) { return; }
    obeyed = w;
    const std::vector<int> & all = cfg.cores;
    const size_t k = w & 15;
    if (!all.empty()) { pool.use(k && k < all.size() ? std::vector<int>(all.begin() + 1, all.begin() + 1 + k) : all); }
    pool.calm = w >> 4 & 1;
    if (use_gpu) { gpu->pace(w >> 8); }
}

void Model::rest_gpu() { if (use_gpu) { gpu->idle(); } }

static int layer_of(int slot) { return slot < LAYERS ? slot : 6 + (slot - LAYERS) % 12; }

void Model::load(const std::string & path, const Config & c) {
    cfg = c;
    file.open(path);
    const std::string arch = "inkling2_loop.";
    const auto need = [&](const char * key, double value) {
        if (file.number(arch + key) != value) { throw std::runtime_error(std::string("это другая модель: не совпадает ") + key); }
    };
    need("embedding_length", N); need("block_count", LAYERS); need("expert_count", EXPERTS); need("expert_used_count", PICK);
    need("feed_forward_length", FF); need("attention.sliding_window", WINDOW); need("vocab_size", VOCAB);
    need("loop.start", 6); need("loop.end", 18); need("loop.count", 3); need("attn_res.block_size", 6);

    pool.start(cfg.threads, cfg.cores);
    pool.pin_all();
    if (cfg.gpu) { gpu = Gpu::create(); }
    use_gpu = gpu != nullptr;

    // эксперты: где лежит каждый в файле
    std::vector<Store::Part> parts;
    for (int il = 0; il < LAYERS; ++il) {
        const std::string blk = "blk." + std::to_string(il) + ".ffn_";
        const Gguf::Tensor * data[2] = { &file.at(blk + "gate_up_exps.tb_data"),  &file.at(blk + "down_exps.tb_data") };
        const Gguf::Tensor * idx[2]  = { &file.at(blk + "gate_up_exps.tb_index"), &file.at(blk + "down_exps.tb_index") };
        for (int e = 0; e < EXPERTS; ++e) {
            for (int p = 0; p < 2; ++p) {
                const int32_t * at = (const int32_t *) (file.map + idx[p]->off) + 2*e;
                const uint64_t  words = 72*(p ? 2 : 4)*32*(uint64_t) ((144*at[1] + 31)/32);
                if (at[0] < 0 || at[1] < 4 || at[1] > 8 || (at[0] + words)*4 > data[p]->bytes) { throw std::runtime_error("повреждена таблица экспертов"); }
                parts.push_back({ data[p]->off + (uint64_t) at[0]*4, (uint32_t) words*4 });
            }
        }
    }
    store.start(path, parts, cfg.budget, [&](size_t n) { return gpu ? gpu->alloc(n) : (void *) map_memory(n); }, 4, cfg.io_cores);

    // остальные матрицы целиком в память одним куском
    struct Job { uint64_t off; size_t len; uint8_t * dst; };
    std::vector<Job> jobs;
    size_t total = 0;
    for (const auto & [name, t] : file.tensors) {
        if (name != "token_embd.weight" && name.find("exps.tb_data") == std::string::npos) { total += t.bytes + 2*Store::PAGE; }
    }
    uint8_t * top = map_memory(total);
    if (!top) { throw std::runtime_error("не хватает памяти для модели"); }
    chunks.push_back(top); chunk_bytes.push_back(total);
    const auto get = [&](const std::string & name) -> const uint8_t * {
        const Gguf::Tensor & t = file.at(name);
        uint8_t * p;
        if (gpu && name == "output.nf_tail") { // эту матрицу читает и видеоядро
            p = (uint8_t *) gpu->alloc(t.bytes + 3*Store::PAGE);
            if (!p) { throw std::runtime_error("не хватает памяти для модели"); }
            p = (uint8_t *) (((uintptr_t) p + Store::PAGE - 1)/Store::PAGE*Store::PAGE) + t.off % Store::PAGE;
        } else if (t.bytes >= 65536) { // читаем мимо системного кэша, поэтому сдвиг внутри страницы такой же, как в файле
            p   = (uint8_t *) (((uintptr_t) top + Store::PAGE - 1)/Store::PAGE*Store::PAGE) + t.off % Store::PAGE;
            top = (uint8_t *) (((uintptr_t) p + t.bytes + Store::PAGE - 1)/Store::PAGE*Store::PAGE);
        } else {
            p   = (uint8_t *) (((uintptr_t) top + 63)/64*64);
            top = p + t.bytes;
        }
        jobs.push_back({ t.off, t.bytes, p });
        return p;
    };
    const auto f32   = [&](const std::string & name) { return (const float *) get(name); };
    const auto maybe = [&](const std::string & name) { return file.find(name) ? get(name) : nullptr; };
    const auto nf    = [&](const std::string & name, int cols) {
        const Gguf::Tensor & t = file.at(name);
        Nf m;
        m.data = (const uint32_t *) get(name);
        m.cols = cols; m.rows = t.ne[2]*32; m.group = cols/t.ne[1]; m.bits = (t.ne[0] - 16)/m.group;
        if (m.bits < 3 || m.bits > 5 || m.group != (m.bits == 5 ? 64 : 128)) { throw std::runtime_error("неизвестная упаковка матрицы " + name); }
        return m;
    };

    layers.resize(LAYERS);
    std::vector<const float *> rel(LAYERS);
    for (int il = 0; il < LAYERS; ++il) {
        Layer & L = layers[il];
        const std::string b = "blk." + std::to_string(il) + ".";
        L.swa  = !file.find(b + "attn_q_inp_norm.weight");
        L.q    = nf(b + "attn_q.nf_data",      N);
        L.k    = nf(b + "attn_k.nf_data",      N);
        L.v    = nf(b + "attn_v.nf_data",      N);
        L.gate = nf(b + "attn_gate.nf_data",   N);
        L.rel  = nf(b + "attn_rel.nf_data",    N);
        L.out  = nf(b + "attn_output.nf_data", QD);
        L.in_sign  = f32(b + "attn_q.nf_rot_sign");      L.in_q  = f32(b + "attn_q.nf_rot_q");
        L.out_sign = f32(b + "attn_output.nf_rot_sign"); L.out_q = f32(b + "attn_output.nf_rot_q");
        L.qa = (const float16_t *) maybe(b + "attn_q.corr_a");      L.qb = (const float16_t *) maybe(b + "attn_q.corr_b");
        L.oa = (const float16_t *) maybe(b + "attn_output.corr_a"); L.ob = (const float16_t *) maybe(b + "attn_output.corr_b");
        L.q_clip = f32(b + "attn_q_clip.weight"); L.rel_clip = f32(b + "attn_rel_clip.weight"); L.sink = f32(b + "attn_sink_proj.weight");
        L.k_conv = f32(b + "attn_k_conv.weight"); L.v_conv = f32(b + "attn_v_conv.weight");
        L.a_conv = f32(b + "attn_post_conv.weight"); L.f_conv = f32(b + "ffn_post_conv.weight");
        if (L.swa) {
            L.norm[0] = L.norm[1] = L.norm[2] = f32(b + "attn_norm.weight");
            L.proj[0] = L.proj[1] = nullptr;
        } else {
            L.norm[0] = f32(b + "attn_q_inp_norm.weight"); L.norm[1] = f32(b + "attn_k_inp_norm.weight"); L.norm[2] = f32(b + "attn_v_inp_norm.weight");
            L.proj[0] = f32(b + "attn_k_conv_proj.weight"); L.proj[1] = f32(b + "attn_v_conv_proj.weight");
        }
        L.res_query = (const float *) maybe(b + "attn_res_query.weight");
        L.ffn_query = f32(b + "ffn_res_query.weight"); L.ffn_norm = f32(b + "ffn_norm.weight");
        rel[il]     = f32(b + "attn_rel_bias.weight");
        L.router    = get(b + "ffn_gate_inp.weight"); L.router_bias = f32(b + "exp_probs_b.bias");
        for (int p = 0; p < 2; ++p) {
            const std::string x = b + (p ? "ffn_down_exps." : "ffn_gate_up_exps.");
            (p ? L.dn : L.gu) = { (const int32_t *) get(x + "tb_index"), f32(x + "tb_scale"), f32(x + "tb_rot_sign"), f32(x + "tb_rot_q") };
        }
        L.msg_query = nullptr;
        if (il >= 6 && il < 18) {
            L.msg_query = f32(b + "loop_msg_query.weight");
            const char * who[4] = { "q", "k", "v", "ffn" };
            for (int j = 0; j < 4; ++j) {
                const std::string c = b + "loop_" + who[j] + "_ctrl_";
                L.ctl[j] = { get(c + "down.weight"), get(c + "gain.weight"), get(c + "forget.weight") };
            }
        }
    }
    out4 = nf("output.nf_q4", N); out3 = nf("output.nf_q3", N);
    tail = (const uint32_t *) get("output.nf_tail"); tail_scale = f32("output.nf_tail_scale"); tail_rows = file.at("output.nf_tail_scale").ne[0];
    const int32_t * tail_index = (const int32_t *) get("output.nf_tail_index");
    rest = f32("output.rest"); rest_rows = file.at("output.rest").ne[1];
    out_pos = (const int32_t *) get("output.nf_pos"); out_sign = f32("output.nf_rot_sign"); out_q = f32("output.nf_rot_q");
    out_norm = f32("output_norm.weight"); out_query = f32("output_res_query.weight"); emb_norm = f32("token_embd_norm.weight");
    emb = file.map + file.at("token_embd.weight").off;
    const uint32_t * nft = (const uint32_t *) get("nf_table");
    const int8_t * book  = (const int8_t *) get("trellis_codebook"), * tail_book = (const int8_t *) get("output.nf_tail_codebook");

    std::sort(jobs.begin(), jobs.end(), [](const Job & a, const Job & b) { return a.len > b.len; });
    std::atomic<bool> bad { false };
    pool.run(jobs.size(), [&](int j, int) {
        if (jobs[j].len < 65536) { memcpy(jobs[j].dst, file.map + jobs[j].off, jobs[j].len); return; }
        try { store.read_at(jobs[j].off, jobs[j].len, jobs[j].dst); } catch (...) { bad = true; }
    });
    if (bad) { throw std::runtime_error("ошибка чтения модели с накопителя"); }

    // таблицы
    const int first[6] = { 0, 0, 0, 0, 64, 320 };
    for (int b = 3; b <= 5; ++b) {
        nf_tab.c[b]    = n2_centroids(nft + first[b], b);
        nf_tab.norm[b] = ((const float *) nft)[1344 + b - 3];
    }
    tail_rate = tail_index[1];
    table.resize(65536); n2_make_full_table(book, table.data());
    tail_table.resize(65536); n2_make_full_table(tail_book, tail_table.data());
    for (int il = 0; il < LAYERS; ++il) { // смещения по расстоянию: удобнее по столбцам и от дальних к ближним
        layers[il].rel_bias.resize(REL*1024);
        for (int d = 0; d < 1024; ++d) { for (int r = 0; r < REL; ++r) { layers[il].rel_bias[r*1024 + 1023 - d] = rel[il][d*REL + r]; } }
    }
    if (tail_rows != Shared::TAIL) { throw std::runtime_error("неизвестный размер словаря"); }
    sh = (Shared *) (gpu ? gpu->alloc(sizeof(Shared)) : nullptr);
    if (sh) {
        use_gpu = gpu->setup(book, tail_book, sh);
    } else {
        use_gpu = false;
        sh = (Shared *) map_memory(sizeof(Shared));
        if (!sh) { throw std::runtime_error("не хватает рабочей памяти"); }
        chunks.push_back((uint8_t *) sh); chunk_bytes.push_back(sizeof(Shared));
    }

    slots.resize(SLOTS);
    for (int s = 0; s < SLOTS; ++s) {
        Slot & S = slots[s];
        S.cap = layers[layer_of(s)].swa ? cfg.ring : cfg.ctx + spare();
        const size_t kv = (size_t) KV*S.cap*HD, sc = (size_t) KV*S.cap*4, cs = 3*CONV*4;
        const size_t n  = 2*kv + 2*sc + cs + 256;
        uint8_t * p = map_memory(n); // память занимается по мере роста разговора
        if (!p) { throw std::runtime_error("не хватает памяти для разговора"); }
        chunks.push_back(p); chunk_bytes.push_back(n);
        S.k = (int8_t *) p; S.v = S.k + kv; S.ks = (float *) (S.v + kv); S.vs = S.ks + sc/4; S.conv = S.vs + sc/4;
    }
    alloc_work();
}

// ---- состояние разговора --------------------------------------------------------------------------------------------

void Model::clear() {
    for (Slot & S : slots) { memset(S.conv, 0, 3*CONV*4); } // иначе первые слова увидят хвост прошлого разговора
    n_past = ring_from = pinned = since = 0;
}

std::vector<float> Model::conv_state() const {
    std::vector<float> v((size_t) SLOTS*3*CONV);
    for (int s = 0; s < SLOTS; ++s) { memcpy(v.data() + (size_t) s*3*CONV, slots[s].conv, 3*CONV*4); }
    return v;
}

bool Model::rewind(int length, const std::vector<float> & conv) {
    if (length > n_past || length < 0 || (length && conv.size() != (size_t) SLOTS*3*CONV)) { return false; }
    // слои с окном помнят последние ring слов: всё окно до места возврата должно быть ещё цело. А остальные помнят больше, но и они не всё
    if (length && std::max(0, length - WINDOW + 1) < ring_from) { return false; }
    if (length && (length < pinned || (since > pinned && length - since < WINDOW))) { return false; }
    if (!length) { clear(); return true; }
    for (int s = 0; s < SLOTS; ++s) { memcpy(slots[s].conv, conv.data() + (size_t) s*3*CONV, 3*CONV*4); }
    n_past = length;
    return true;
}

static constexpr uint32_t STATE_MAGIC = 0x4B32534E, STATE_VERSION = 2; // «N2SK»

// Память одной головы о словах от from до to в том порядке, в каком она лежит в файле: ключи, значения и их множители.
// f получает куски, идущие подряд. Перед from в файле могут быть ещё skip слов, которые здесь не нужны: о них f узнаёт по пустому адресу
template <typename F> bool Model::walk(const Slot & S, int h, int fixed, int skip, int from, int to, F && f) const {
    const auto all = [&](void * base, size_t size) {
        if (skip && !f(nullptr, skip*size)) { return false; }
        for (int p = from; p < to; ) {
            const int c = cell(S, p, fixed), n = std::min(to - p, (p < fixed ? fixed : S.cap) - c);
            if (!f((char *) base + ((size_t) h*S.cap + c)*size, n*size)) { return false; }
            p += n;
        }
        return true;
    };
    return all(S.k, HD) && all(S.v, HD) && all(S.ks, 4) && all(S.vs, 4);
}

bool Model::save(const std::string & name, const std::vector<int32_t> & note) const {
    const std::string tmp_name = name + ".tmp";
    FILE * f = fopen(tmp_name.c_str(), "wb");
    if (!f) { return false; }
    std::vector<char> buf(1 << 20);
    setvbuf(f, buf.data(), _IOFBF, buf.size());
    const int from = std::max(since, n_past - (cfg.ctx - pinned)); // более давнее уже не понадобится
    const uint32_t head[6] = { STATE_MAGIC, STATE_VERSION, (uint32_t) n_past, (uint32_t) note.size(), (uint32_t) pinned, (uint32_t) from };
    const auto put = [&](const void * p, size_t n) { return fwrite(p, 1, n, f) == n; };
    bool ok = put(head, sizeof(head)) && put(note.data(), 4*note.size());
    for (int s = 0; s < SLOTS && ok; ++s) {
        const Slot & S = slots[s];
        ok &= put(S.conv, 3*CONV*4);
        for (int h = 0; h < KV && ok; ++h) {
            if (layers[layer_of(s)].swa) { ok = walk(S, h, 0, 0, std::max(0, n_past - WINDOW), n_past, put); continue; }
            ok = walk(S, h, pinned, 0, 0, pinned, put) && walk(S, h, pinned, 0, from, n_past, put);
        }
    }
    ok &= fclose(f) == 0;
    return (ok && rename(tmp_name.c_str(), name.c_str()) == 0) || (unlink(tmp_name.c_str()), false);
}

bool Model::restore(const std::string & name, std::vector<int32_t> & note) {
    FILE * f = fopen(name.c_str(), "rb");
    if (!f) { return false; }
    std::vector<char> buf(1 << 20);
    setvbuf(f, buf.data(), _IOFBF, buf.size());
    const auto get = [&](void * p, size_t n) { return p ? fread(p, 1, n, f) == n : fseeko(f, n, SEEK_CUR) == 0; };
    uint32_t head[6] = { 0 };
    bool ok = get(head, 16) && head[0] == STATE_MAGIC && head[2] < (1u << 30) && head[3] < 1000000;
    const bool old = head[1] == 1; // версия 1 помнила разговор целиком, а память слоёв с окном записывала по кускам кольца
    ok = ok && (old || (head[1] == STATE_VERSION && get(head + 4, 8)));
    const int len = ok ? (int) head[2] : 0, keep = ok ? (int) head[4] : 0, was = ok ? (int) head[5] : 0;
    ok = ok && keep <= was && was <= len && keep <= cfg.ctx/2;
    const int from = std::max(was, len - (cfg.ctx - keep)); // разговор вели с большей памятью, чем теперь: берём сколько поместится
    note.resize(ok ? head[3] : 0);
    ok = ok && get(note.data(), 4*note.size());
    for (int s = 0; s < SLOTS && ok; ++s) {
        const Slot & S = slots[s];
        ok &= get(S.conv, 3*CONV*4);
        for (int h = 0; h < KV && ok; ++h) {
            if (!layers[layer_of(s)].swa) { ok = walk(S, h, keep, 0, 0, keep, get) && walk(S, h, keep, from - was, from, len, get); continue; }
            for (int p = std::max(0, len - WINDOW), n; p < len && ok; p += n) {
                n  = old ? std::min(len - p, 2048 - p % 2048) : len - p;
                ok = walk(S, h, 0, 0, p, p + n, get);
            }
        }
    }
    fclose(f);
    if (!ok) { clear(); return false; }
    n_past    = len;
    ring_from = std::max(0, len - WINDOW);
    pinned    = keep;
    since     = from;
    return true;
}
