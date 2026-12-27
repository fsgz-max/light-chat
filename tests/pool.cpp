// Нагрузочная проверка потоков: каждое задание выполнено ровно один раз, последний счёт виден главному потоку
#include "pool.h"
#include <cstdio>
#include <cstdlib>
int main(int argc, char ** argv) {
    const double limit = argc > 1 ? atof(argv[1]) : 5;
    uint64_t rounds = 0, bad = 0, x = 88172645463325252ull;
    const auto rnd = [&](int n) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return (int) (x % n); };
    for (int threads : { 2, 4, 6 }) {
        Pool p;
        p.start(threads, {});
        p.pin_all();
        std::vector<int> hits(300);        // не атомарные нарочно: гонку поймает проверка потоков
        std::vector<int> by(threads*32);   // у каждого потока своя ячейка
        const double t0 = now_s();
        while (now_s() - t0 < limit/3) {
            const int jobs = 1 + rnd(300), work = rnd(200);
            std::fill(hits.begin(), hits.end(), 0);
            p.run(jobs, [&](int j, int th) { ++hits[j]; ++by[th*32]; for (volatile int i = 0; i < work; i = i + 1) {} });
            for (int j = 0; j < 300; ++j) { bad += hits[j] != (j < jobs); }
            ++rounds;
            const int kind = rnd(8);
            if (kind == 0) { nap(1e-6*rnd(300)); } else if (kind == 1) { nap(1e-6*rnd(120)); p.stir(); nap(1e-6*rnd(60)); } else if (kind == 2) { p.stir(); } else if (kind == 3) { p.pin_all(); } else if (kind == 4) { p.use(std::vector<int>(1 + rnd(threads), -1)); }
        }
        printf("потоков %d: по потокам", threads);
        for (int t = 0; t < threads; ++t) { printf(" %d", by[t*32]); }
        printf("\n");
    }
    printf("раундов %llu, ошибок %llu\n", (unsigned long long) rounds, (unsigned long long) bad);
    return bad != 0;
}
