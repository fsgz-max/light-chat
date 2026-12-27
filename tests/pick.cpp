// Выбор слова: каждая настройка против простого счёта по определению, частоты выбора против вероятностей, и сколько это занимает
#include "pool.h"
#include "pick.h"
#include <cstdio>
#include <random>
#include <set>

static int bad = 0;
static void check(bool ok, const char * what) {
    printf("%s: %s\n", what, ok ? "да" : "НЕТ");
    bad += !ok;
}

// Кого можно выбрать, прямо по определениям: температура, затем top-k, top-p, min-p
static std::vector<std::pair<double, int>> allowed(std::vector<float> l, const Taste & s) {
    std::vector<std::pair<double, int>> v;
    const double peak = *std::max_element(l.begin(), l.end());
    for (size_t i = 0; i < l.size(); ++i) { v.push_back({ exp((l[i] - peak)/s.temperature), (int) i }); }
    std::sort(v.begin(), v.end(), [](auto a, auto b) { return a.first > b.first || (a.first == b.first && a.second < b.second); });
    if (s.top_k) { v.resize(std::min<size_t>(v.size(), s.top_k)); }
    double total = 0, sum = 0;
    for (auto & p : v) { total += p.first; }
    size_t n = 0;
    while (n < v.size() && sum < s.top_p*total) { sum += v[n++].first; }
    v.resize(n);
    while (!v.empty() && v.back().first < s.min_p) { v.pop_back(); }
    total = 0;
    for (auto & p : v) { total += p.first; }
    for (auto & p : v) { p.first /= total; }
    return v;
}

int main() {
    std::mt19937 g(7);
    std::normal_distribution<float> noise(0, 2.2f);
    std::vector<float> l(300);
    for (float & x : l) { x = noise(g); }
    Picker p(1);
    const struct { const char * name; Taste s; } all[] = {
        { "обычные настройки",       { .temperature = 0.6f, .top_p = 0.95f } },
        { "температура 1,5",         { .temperature = 1.5f, .top_p = 1 } },
        { "top-k 7",                 { .temperature = 1.2f, .top_k = 7, .top_p = 1 } },
        { "top-p 0,5",               { .temperature = 1, .top_p = 0.5f } },
        { "min-p 0,2",               { .temperature = 2, .top_p = 1, .min_p = 0.2f } },
        { "top-k, top-p и min-p",    { .temperature = 1.3f, .top_k = 40, .top_p = 0.8f, .min_p = 0.05f } },
    };
    for (const auto & a : all) {
        const auto want = allowed(l, a.s);
        const int N = 400000;
        std::vector<int> times(l.size());
        for (int i = 0; i < N; ++i) { ++times[p.pick(l.data(), l.size(), a.s, {})]; }
        double worst = 0;
        int inside = 0;
        for (auto & w : want) { // отклонение частоты от вероятности в долях разброса, который даёт сам случай
            worst = std::max(worst, fabs(times[w.second] - N*w.first)/sqrt(N*w.first*(1 - w.first) + 1));
            inside += times[w.second];
        }
        printf("%s: из %zu слов, лишних %d, наибольшее отклонение %.1f сигм\n", a.name, want.size(), N - inside, worst);
        bad += (N - inside > N/20000) + (worst > 5);
    }
    Taste s;
    s.temperature = 0;
    const int best = std::max_element(l.begin(), l.end()) - l.begin();
    check(p.pick(l.data(), l.size(), s, {}) == best, "температура 0 даёт лучшее слово");
    s.frequency = 100;
    check(p.pick(l.data(), l.size(), s, { best }) != best, "штраф за частоту отучает от него");
    s = {}; s.temperature = 0; s.presence = 100;
    check(p.pick(l.data(), l.size(), s, { best }) != best, "штраф за присутствие тоже");
    s = {}; s.temperature = 0; s.repeat = 50;
    check(p.pick(l.data(), l.size(), s, { best }) != best, "штраф за повтор тоже");
    s.window = 2;
    check(p.pick(l.data(), l.size(), s, { best, 1, 2 }) == best, "а за пределами окна слово не штрафуется");
    const auto line = [&](uint64_t seed) {
        Taste t; t.temperature = 1; t.seed = seed;
        p.begin(t);
        std::vector<int> v;
        for (int i = 0; i < 50; ++i) { v.push_back(p.pick(l.data(), l.size(), t, {})); }
        return v;
    };
    check(line(5) == line(5), "одно зерно - один ответ");
    check(line(5) != line(6), "разные зёрна - разные ответы");
    check(line(0) != line(0), "без зерна ответы случайны");

    // время на настоящем размере словаря
    std::vector<float> big(200058);
    std::normal_distribution<float> tail(-8, 3);
    for (float & x : big) { x = tail(g); }
    for (int i = 0; i < 30; ++i) { big[i*6000] = 14 - i*0.7f; }
    std::vector<int32_t> said;
    for (int i = 0; i < 2000; ++i) { said.push_back(g() % big.size()); }
    for (float t : { 0.6f, 1.0f, 1.5f, 2.0f }) {
        for (bool picky : { false, true }) {
            Taste q; q.temperature = t; q.frequency = picky ? 0.5f : 0; q.window = 0;
            const double t0 = now_s();
            for (int i = 0; i < 40; ++i) { p.pick(big.data(), big.size(), q, said); }
            printf("температура %.1f%s: %.2f мс на слово\n", t, picky ? " и штраф" : "", (now_s() - t0)*1000/40);
        }
    }
    printf("ошибок %d\n", bad);
    return bad != 0;
}
