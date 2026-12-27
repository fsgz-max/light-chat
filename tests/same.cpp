// Ответ не должен зависеть от того, как его считали: пачкой, по одному слову, видеоядром или процессором. Везде должно быть «отличие 0».
// KL - расхождение вероятностей, если отличие всё-таки есть. С переменной SHORT=1 только две главные проверки
#include "model.h"
#include <cstdio>
#include <cmath>
#include <cstdlib>
static std::vector<int32_t> t;

static double diff(const std::vector<float> & a, const std::vector<float> & b) {
    double w = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        w = std::max<double>(w, fabs(a[i] - b[i]));
    }
    return w;
}

static double kl(const std::vector<float> & a, const std::vector<float> & b) {
    double za = 0, zb = 0, pa = -1e9, pb = -1e9, k = 0;
    for (float x : a) {
        pa = std::max<double>(pa, x);
    }
    for (float x : b) {
        pb = std::max<double>(pb, x);
    }
    for (float x : a) {
        za += exp(x - pa);
    }
    for (float x : b) {
        zb += exp(x - pb);
    }
    for (size_t i = 0; i < a.size(); ++i) {
        const double la = a[i] - pa - log(za), lb = b[i] - pb - log(zb);
        k += exp(la) * (la - lb);
    }
    return k;
}

int main(int argc, char ** a) {
    if (argc < 6) {
        puts("Запуск: same модель.gguf слова.bin ядра(765432) экспертов_МБ видеоядро(0/1)");
        return 1;
    }
    FILE * f = fopen(a[2], "rb");
    int n;
    if (!f || fread(&n, 4, 1, f) != 1) {
        return 1;
    }
    if (n < 46) {
        puts("Слишком короткий текст: нужно не меньше 46 слов");
        return 1;
    }
    t.resize(n);
    if (fread(t.data(), 4, n, f) != (size_t) n) {
        return 1;
    }
    fclose(f);
    Config c;
    c.budget = (size_t) atoi(a[4]) << 20;
    c.gpu = atoi(a[5]);
    for (const char * p = a[3]; *p; ++p) {
        c.cores.push_back(*p - 48);
    }
    c.threads = c.cores.size();
    if (c.cores[0] > 3) {
        c.io_cores = {0, 1};
    }
    Model m;
    m.load(a[1], c);
    const auto run = [&](int batch, int step) { // первые 40 слов пачкой или по одному, остальные шесть - порциями по step
        m.clear();
        const float * l = nullptr;
        if (batch) {
            m.eval(t.data(), 40, false);
        } else {
            for (int i = 0; i < 40; i += step) {
                m.eval(&t[i], std::min(step, 40 - i), false);
            }
        }
        for (int i = 40; i < 46; i += step) {
            l = m.eval(&t[i], std::min(step, 46 - i), i + step >= 46);
        }
        return std::vector<float>(l, l + n2::VOCAB);
    };
    const auto show = [&](const char * what, const std::vector<float> & x, const std::vector<float> & y) {
        printf("%s: наибольшее отличие %.3g, KL %.2e\n", what, diff(x, y), kl(x, y));
    };
    if (getenv("SHORT")) {
        const auto p = run(1, 1), s = run(0, 1);
        show("пачкой и по одному", p, s);
        if (c.gpu) {
            m.effort({4, true, 700}); // меньше ядер, видеоядро в темпе
            const auto q = run(0, 1);
            show("быстро и в темпе", s, q);
            m.use_gpu = false;
            const auto z = run(0, 1);
            show("видеоядро и процессор", s, z);
        }
        return 0;
    }
    const auto p1 = run(1, 1), p2 = run(1, 1), p6 = run(1, 6);
    show("пачка и по одному, дважды", p1, p2);
    show("пачка, затем шесть вместе", p1, p6);
    const auto s1 = run(0, 1), s2 = run(0, 1), s6 = run(0, 6);
    show("всё по одному, дважды", s1, s2);
    show("всё по одному и всё по шесть", s1, s6);
    show("пачкой и по одному", p1, s1);
    m.effort({3, true, 900}); // меньше ядер, видеоядро в темпе
    const auto q1 = run(0, 1), q2 = run(1, 6);
    show("быстро и в темпе", s1, q1);
    show("быстро и в темпе, пачкой", s1, q2);
}
