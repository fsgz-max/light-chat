// Сравнение режимов по нагреву. Внутри процессора, видеоядра и памяти есть датчики. Через секунду после остановки они остывают на
// величину, пропорциональную мощности: она не зависит от того, насколько уже прогрелся корпус. Умноженная на время одного слова,
// она показывает, во сколько тепла обходится слово. Режимы идут по очереди в одной программе, перед каждым - отдых
#include "model.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <sys/resource.h>

static double cpu_s() {
    rusage u;
    getrusage(RUSAGE_SELF, &u);
    return u.ru_utime.tv_sec + u.ru_stime.tv_sec + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) * 1e-6;
}

static void sleep_s(double s) {
    for (const double t = now_s(); now_s() - t < s;) {
        nap(0.05);
    }
}

// Датчики десять раз в секунду, с отдельного потока на экономичном ядре
class Meter {
public:
    enum { CORES, GPU, MEMORY, F2, F5, F7, MHZ, KINDS };
    struct Sample {
        double at, v[KINDS];
    };

    void start() {
        for (int i = 0; i < 90; ++i) {
            char path[80], type[64] = {0};
            snprintf(path, sizeof(path), "/sys/class/thermal/thermal_zone%d/type", i);
            if (FILE * f = fopen(path, "r")) {
                if (fscanf(f, "%63s", type) != 1) {
                    type[0] = 0;
                }
                fclose(f);
            }
            const int kind = !strncmp(type, "cpu-", 4) ? CORES : !strncmp(type, "gpuss-", 6) ? GPU : !strcmp(type, "ddr") ? MEMORY : KINDS;
            snprintf(path, sizeof(path), "/sys/class/thermal/thermal_zone%d/temp", i);
            if (kind != KINDS) {
                add(path, kind, 1e-3);
            }
        }
        add("/sys/devices/system/cpu/cpufreq/policy2/scaling_cur_freq", F2, 1e-3);
        add("/sys/devices/system/cpu/cpufreq/policy5/scaling_cur_freq", F5, 1e-3);
        add("/sys/devices/system/cpu/cpufreq/policy7/scaling_cur_freq", F7, 1e-3);
        add("/sys/class/kgsl/kgsl-3d0/clock_mhz", MHZ, 1);
        thread = std::thread([this] { loop(); });
    }
    ~Meter() {
        stop = true;
        thread.join();
    }
    // среднее за промежуток времени
    Sample mean(double from, double to) {
        std::lock_guard<std::mutex> l(mutex);
        Sample m = {};
        int n = 0;
        for (const Sample & s : all) {
            if (s.at >= from && s.at <= to) {
                ++n;
                for (int k = 0; k < KINDS; ++k) {
                    m.v[k] += s.v[k];
                }
            }
        }
        for (double & v : m.v) {
            v /= std::max(n, 1);
        }
        return m;
    }

private:
    struct Source {
        int file, kind;
        double scale;
    };
    std::vector<Source> sources;
    std::vector<Sample> all;
    std::mutex mutex;
    std::thread thread;
    std::atomic<bool> stop{false};

    void add(const char * path, int kind, double scale) {
        if (const int f = open(path, O_RDONLY); f >= 0) {
            sources.push_back({f, kind, scale});
        }
    }
    void loop() {
#ifdef __linux__
        cpu_set_t set;
        CPU_ZERO(&set);
        CPU_SET(0, &set);
        sched_setaffinity(0, sizeof(set), &set);
#endif
        while (!stop) {
            Sample s = {};
            int n[KINDS] = {0};
            s.at = now_s();
            for (const Source & x : sources) {
                char b[32] = {0};
                if (pread(x.file, b, sizeof(b) - 1, 0) > 0) {
                    s.v[x.kind] += atof(b) * x.scale;
                    ++n[x.kind];
                }
            }
            for (int k = 0; k < KINDS; ++k) {
                s.v[k] /= std::max(n[k], 1);
            }
            {
                std::lock_guard<std::mutex> l(mutex);
                all.push_back(s);
            }
            nap(0.1);
        }
    }
};

int main(int argc, char ** a) {
    if (argc < 7) {
        puts("Запуск: heat модель.gguf слова.bin экспертов_МБ секунд отдых режим...\n"
             "режим - ядер:бережно:темп. 0:0:0 - все ядра и видеоядро на полную, 4:1:700 - четыре ядра, вход экспертов 700 мкс");
        return 1;
    }
    FILE * f = fopen(a[2], "rb");
    int n;
    if (!f || fread(&n, 4, 1, f) != 1) {
        return 1;
    }
    std::vector<int32_t> tok(n);
    if (fread(tok.data(), 4, n, f) != (size_t)n) {
        return 1;
    }
    fclose(f);
    const double length = atof(a[4]), pause = atof(a[5]);
    Config c;
    c.ctx = 8192;
    c.budget = (size_t)atoi(a[3]) << 20;
    c.cores = {7, 4, 3, 2, 6, 5};
    c.threads = c.cores.size();
    c.io_cores = {0, 1};
    try {
        Meter meter;
        Model m;
        m.load(a[1], c);
        meter.start();
        int at = n;
        const auto word = [&] {
            if (at >= n) { // текст кончился: сначала
                m.clear();
                m.eval(tok.data(), at = 60, true);
            }
            m.eval(&tok[at++], 1, true);
        };
        m.more = true;
        for (int i = 0; i < 40; ++i) { // чтобы в памяти оказались нужные эксперты
            word();
        }
        m.rest_gpu();
        puts("режим       мс  слов/с  проц.мс | мощность: ядра  видео  память | тепло слова: ядра  видео  память |  МГц: ядра 2-4   5-6     7  видео | видео, градусов");
        for (int i = 6; i < argc; ++i) {
            int cores = 0, calm = 0, pace = 0;
            sscanf(a[i], "%d:%d:%d", &cores, &calm, &pace);
            sleep_s(pause);
            m.effort({cores, calm != 0, pace});
            const double t0 = now_s();
            double from = 0, cpu = 0;
            int words = 0;
            while (now_s() - t0 < length) {
                if (!from && now_s() - t0 > std::min(2.0, length / 3)) { // начало не считаем: частоты ещё устанавливаются
                    from = now_s();
                    cpu = cpu_s();
                    words = 0;
                }
                word();
                ++words;
            }
            const double to = now_s(), used = cpu_s() - cpu, s = (to - from) / words;
            m.rest_gpu();
            sleep_s(1.5);
            const auto mean = meter.mean(from, to), hot = meter.mean(to - 1, to), cold = meter.mean(to + 0.7, to + 1.4);
            double w[3];
            for (int k = 0; k < 3; ++k) {
                w[k] = hot.v[k] - cold.v[k];
            }
            printf("%-10s %5.1f %6.2f %7.0f  | %14.1f %6.1f %7.1f | %17.2f %6.2f %7.2f | %14.0f %5.0f %5.0f %6.0f | %.0f\n", a[i], s * 1e3, 1 / s, used / words * 1e3, w[0],
                   w[1], w[2], w[0] * s, w[1] * s, w[2] * s, mean.v[Meter::F2], mean.v[Meter::F5], mean.v[Meter::F7], mean.v[Meter::MHZ], hot.v[Meter::GPU]);
            fflush(stdout);
        }
    } catch (const std::exception & e) {
        printf("ошибка: %s\n", e.what());
        return 1;
    }
}
