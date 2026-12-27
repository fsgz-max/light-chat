// Разговор длиннее памяти: модель помнит указания в начале и последние слова. Ответ не должен зависеть от того, ходит ли память по кругу,
// читали пачкой или по одному, возвращались ли назад, сохраняли ли разговор в файл. Везде должно быть «отличие 0»
// PART=1 - только разговор длиннее памяти, PART=2 - только файл, записанный с большей памятью, чем теперь
#include <cstdio>
#include <cstdlib>
#define private public // чтобы уменьшить память модели на ходу: снаружи это делать незачем
#include "model.h"
#undef private

static double diff(const std::vector<float> & a, const std::vector<float> & b) {
    double w = 0;
    for (size_t i = 0; i < a.size(); ++i) { w = std::max<double>(w, fabs(a[i] - b[i])); }
    return w;
}

int main(int argc, char ** a) {
    if (argc < 6) {
        puts("Запуск: slide модель.gguf слова.bin ядра(765432) экспертов_МБ видеоядро(0/1) [файл для сохранения]");
        return 1;
    }
    const std::string kept = argc > 6 ? a[6] : "/tmp/slide.kv";
    std::vector<int32_t> t(1);
    FILE * f = fopen(a[2], "rb");
    if (!f || fread(t.data(), 4, 1, f) != 1) { puts("нет слов"); return 1; }
    t.resize(t[0]);
    t.resize(fread(t.data(), 4, t.size(), f));
    fclose(f);
    const int P = 40, CTX = 1100, N = 1240, BACK = 50; // указания, память, весь разговор: 140 слов забудутся; на сколько вернёмся назад
    if ((int) t.size() < N) { printf("нужно не меньше %d слов\n", N); return 1; }
    Config c;
    c.ctx    = CTX;
    c.batch  = 64;
    c.budget = (size_t) atoi(a[4]) << 20;
    c.gpu    = atoi(a[5]);
    for (const char * p = a[3]; *p; ++p) { c.cores.push_back(*p - 48); }
    c.threads = c.cores.size();
    if (c.cores[0] > 3) { c.io_cores = { 0, 1 }; }
    const auto copy = [](const float * l) { return std::vector<float>(l, l + n2::VOCAB); };
    const auto show = [](const char * what, const std::vector<float> & x, const std::vector<float> & y) { printf("%s: отличие %.3g\n", what, diff(x, y)); fflush(stdout); };
    const auto begin = [&](Model & m) { m.clear(); m.eval(t.data(), P, false); m.pin(); };
    std::vector<float> whole, tight;
    std::vector<int32_t> note;
    const int part = getenv("PART") ? atoi(getenv("PART")) : 0;
    const double t0 = now_s();
    if (part != 1) { // из файла возьмётся только то, что помещается: указания и последние слова
        const int LONG = 400, NOW = 260;
        std::vector<float> cut;
        c.ctx  = 300;
        c.ring = n2::WINDOW + 64;
        {
            Model m;
            m.load(a[1], c);
            begin(m);
            m.eval(&t[P], LONG - P, false);
            if (!m.save(kept, { 1 })) { puts("НЕ удалось сохранить"); }
            m.cfg.ctx = NOW; // с этого места помнит меньше: так же должна ответить и та, что прочтёт файл
            cut = copy(m.eval(&t[LONG], BACK, true));
        }
        c.ctx = NOW;
        Model m;
        m.load(a[1], c);
        if (!m.restore(kept, note) || m.length() != LONG || m.kept() != P) { puts("НЕ удалось прочитать"); }
        show("файл от большей памяти", cut, copy(m.eval(&t[LONG], BACK, true)));
        remove(kept.c_str());
        c.ctx = CTX;
    }
    if (part == 2) { return 0; }
    {
        c.ring = 4096; // запас такой, что круг не замыкается
        Model m;
        m.load(a[1], c);
        begin(m);
        whole = copy(m.eval(&t[P], N - P, true));
        printf("образец готов, %.0f с\n", now_s() - t0); fflush(stdout);
    }
    c.ring = n2::WINDOW + 64; // а здесь слова ложатся на место забытых
    Model m;
    m.load(a[1], c);
    begin(m);
    m.eval(&t[P], N - BACK - P, false);
    const std::vector<float> conv = m.conv_state();
    tight = copy(m.eval(&t[N - BACK], BACK, true));
    show("память по кругу", whole, tight);
    if (!m.rewind(N - BACK, conv)) { puts("НЕ удалось вернуться назад"); }
    std::vector<float> one;
    m.eval(&t[N - BACK], BACK - 10, false);
    for (int i = N - 10; i < N; ++i) { one = copy(m.eval(&t[i], 1, true)); }
    show("назад и по одному слову", tight, one);
    if (!m.rewind(N - BACK, conv) || !m.save(kept, { 1, 2, 3 })) { puts("НЕ удалось сохранить"); }
    begin(m);
    if (!m.restore(kept, note) || note != std::vector<int32_t>({ 1, 2, 3 }) || m.length() != N - BACK || m.kept() != P) { puts("НЕ удалось прочитать"); }
    show("через файл", tight, copy(m.eval(&t[N - BACK], BACK, true)));
    remove(kept.c_str());
    printf("заняло %.0f с\n", now_s() - t0);
}
