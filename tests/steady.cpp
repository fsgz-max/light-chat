// Долгая непрерывная работа: слова готового текста по одному, каждые 10 секунд - сколько успели и что с частотой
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

static int num(const char * p) {
    FILE * f = fopen(p, "r");
    int v = 0;
    if (f) {
        if (fscanf(f, "%d", &v) != 1) {
            v = 0;
        }
        fclose(f);
    }
    return v;
}

int main(int argc, char ** a) {
    if (argc < 7) {
        puts("Запуск: steady модель.gguf слова.bin секунд экспертов_МБ ядра(765432) бережно(0, 1 или секунд до перехода)");
        return 1;
    }
    FILE * f = fopen(a[2], "rb");
    int n;
    if (!f || fread(&n, 4, 1, f) != 1) {
        return 1;
    }
    std::vector<int32_t> tok(n);
    if (fread(tok.data(), 4, n, f) != (size_t) n) {
        return 1;
    }
    fclose(f);
    const double limit = atof(a[3]), after = atof(a[6]);
    Config c;
    c.ctx = 4096;
    c.budget = (size_t) atoi(a[4]) << 20;
    c.gpu = 1;
    for (const char * p = a[5]; *p; ++p) {
        c.cores.push_back(*p - 48);
    }
    c.threads = c.cores.size();
    c.io_cores = {0, 1};
    try {
        Model m;
        m.load(a[1], c);
        m.calm(after == 1);
        m.eval(tok.data(), 60, true);
        m.more = true;
        const double t0 = now_s();
        double t1 = t0, c1 = cpu_s();
        int done = 0, last = 0;
        long mhz = 0;
        int k = 0;
        uint64_t miss = m.store.stats.miss;
        for (int i = 60; i < n; ++i) {
            m.eval(&tok[i], 1, true);
            ++done;
            if (done % 8 == 0) {
                mhz += num("/sys/class/kgsl/kgsl-3d0/clock_mhz");
                ++k;
            }
            const double t = now_s();
            if (after > 1 && t - t0 > after) {
                m.calm(true);
            }
            if (t - t1 >= 10) {
                const double cs = cpu_s();
                printf("%3.0f с: %4d слов, %5.1f мс на слово, процессор %3.0f мс, видео %ld, большие ядра %d/%d/%d, промахов %.0f\n", t - t0, done,
                       (t - t1) / (done - last) * 1e3, (cs - c1) / (done - last) * 1e3, k ? mhz / k : 0,
                       num("/sys/devices/system/cpu/cpufreq/policy7/scaling_max_freq") / 1000,
                       num("/sys/devices/system/cpu/cpufreq/policy5/scaling_max_freq") / 1000,
                       num("/sys/devices/system/cpu/cpufreq/policy2/scaling_max_freq") / 1000, (double)(m.store.stats.miss - miss) / (done - last));
                fflush(stdout);
                t1 = t;
                c1 = cs;
                last = done;
                mhz = k = 0;
                miss = m.store.stats.miss;
            }
            if (t - t0 > limit) {
                break;
            }
        }
        printf("всего %d слов за %.0f с\n", done, now_s() - t0);
    } catch (const std::exception & e) {
        printf("ошибка: %s\n", e.what());
        return 1;
    }
}
