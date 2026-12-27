// Замер: вопрос, затем N слов ответа (жадный выбор). Печатает этапы и потери на чтение
#include "model.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/resource.h>

static double cpu_s() {
    rusage u;
    getrusage(RUSAGE_SELF, &u);
    return u.ru_utime.tv_sec + u.ru_stime.tv_sec + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) * 1e-6;
}

static long rss(const char * key) {
    FILE * f = fopen("/proc/self/smaps_rollup", "r");
    if (!f) {
        return 0;
    }
    char l[200];
    long v = 0;
    while (fgets(l, 200, f)) {
        if (!strncmp(l, key, strlen(key))) {
            v = atol(l + strlen(key));
        }
    }
    fclose(f);
    return v / 1024;
}

int main(int argc, char ** argv) {
    if (argc < 8) {
        puts("Запуск: bench модель.gguf слова.bin сколько_дописать экспертов_МБ пачка(256) видеоядро(0/1) ядра(765432) [повторов]");
        return 1;
    }
    FILE * f = fopen(argv[2], "rb");
    int n;
    if (!f || fread(&n, 4, 1, f) != 1) {
        return 1;
    }
    std::vector<int32_t> tok(n);
    if (fread(tok.data(), 4, n, f) != (size_t) n) {
        return 1;
    }
    fclose(f);
    const int gen = atoi(argv[3]);
    Config c;
    c.ctx = 4096;
    c.budget = (size_t) atoi(argv[4]) << 20;
    c.batch = atoi(argv[5]);
    c.gpu = atoi(argv[6]);
    for (const char * p = argv[7]; *p; ++p) {
        c.cores.push_back(*p - 48);
    }
    c.threads = c.cores.size();
    c.io_cores = {0, 1};
    const int reps = argc > 8 ? atoi(argv[8]) : 1;
    try {
        Model m;
        double t = now_s();
        m.load(argv[1], c);
        printf("загрузка %.2f с, %s\n", now_s() - t, m.gpu_name().c_str());
        for (int rep = 0; rep < reps; ++rep) {
            m.clear();
            m.store.stats = {};
            t = now_s();
            for (double & x : m.times) {
                x = 0;
            }
            const float * l = m.eval(tok.data(), n, true);
            const double tp = now_s() - t;
            printf("вопрос: %d слов за %.2f с = %.1f слов/с, прочитано %.0f МБ |", n, tp, n / tp, m.store.stats.bytes / 1e6);
            for (int i = 0; i < 12; ++i) {
                printf(" %s %.0f", Model::time_names[i], m.times[i] * 1e3);
            }
            puts("");
            m.more = true;
            std::vector<double> ms;
            double sum = 0;
            int cnt = 0;
            uint64_t miss0 = 0, guess0 = 0, drop0 = 0;
            double cpu0 = 0;
            for (int g = 0; g < gen; ++g) {
                int32_t b = 0;
                for (int i = 1; i < n2::VOCAB; ++i) {
                    if (l[i] > l[b]) {
                        b = i;
                    }
                }
                if (g == gen / 4) {
                    cpu0 = cpu_s();
                    for (double & x : m.times) {
                        x = 0;
                    }
                    sum = cnt = 0;
                    miss0 = m.store.stats.miss;
                    guess0 = m.store.stats.guessed;
                    drop0 = m.store.stats.dropped;
                }
                if (FILE * w = getenv("WORDS") ? fopen(getenv("WORDS"), g ? "ab" : "wb") : nullptr) {
                    fwrite(&b, 4, 1, w);
                    fclose(w);
                }
                if (b == 200006) {
                    ms.push_back(0);
                    break;
                }
                t = now_s();
                l = m.eval(&b, 1, true);
                const double d = now_s() - t;
                ms.push_back(d * 1e3);
                sum += d;
                ++cnt;
            }
            const double cpu1 = cpu_s();
            m.more = false;
            m.rest_gpu();
            printf("ответ: %.1f мс на слово, процессор %.0f мс = %.2f слов/с, промахов на слово %.1f, угадано %.1f, отменено %.1f |", sum / cnt * 1e3,
                   (cpu1 - cpu0) / cnt * 1e3, cnt / sum, (double)(m.store.stats.miss - miss0) / cnt, (double)(m.store.stats.guessed - guess0) / cnt,
                   (double)(m.store.stats.dropped - drop0) / cnt);
            for (int i = 0; i < 12; ++i) {
                printf(" %s %.2f", Model::time_names[i], m.times[i] / cnt * 1e3);
            }
            puts("");
            printf("по словам, мс:");
            for (size_t i = 0; i < ms.size(); i += std::max<size_t>(1, ms.size() / 16)) {
                printf(" %.0f", ms[i]);
            }
            printf("\nпамять: %ld МБ своя, %ld МБ всего\n", rss("Pss_Anon:"), rss("Pss:"));
        }
    } catch (const std::exception & e) {
        printf("ошибка: %s\n", e.what());
        return 1;
    }
}
