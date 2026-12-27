// Выбор следующего слова: модель даёт оценку каждому слову словаря, а здесь из них выбирается одно
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

struct Taste {
    float temperature = 0.6f;  // 0 - всегда самое вероятное слово; чем больше, тем смелее выбор
    int   top_k = 0;           // выбирать из стольких самых вероятных слов, 0 - из любых
    float top_p = 0.95f;       // из самых вероятных, которые вместе набирают такую долю
    float min_p = 0;           // не брать слова, чья вероятность меньше такой доли от лучшего
    float repeat = 1;          // во сколько раз ослабить оценку слова, которое уже было
    float frequency = 0;       // сколько вычесть из неё за каждый прошлый раз
    float presence = 0;        // и сколько за то, что слово вообще было
    int   window = 256;        // уже было - значит среди стольких последних слов, 0 - где угодно в ответе
    uint64_t seed = 0;         // 0 - каждый ответ случаен; иначе тот же вопрос с теми же настройками даёт тот же ответ
    bool  picky() const { return repeat != 1 || frequency != 0 || presence != 0; }
};

class Picker {
public:
    explicit Picker(uint64_t start) : random(scatter(start)) {}

    void begin(const Taste & s) { if (s.seed) { random = scatter(s.seed); } }

    // l - оценки n слов, said - уже сказанные слова этого ответа
    int32_t pick(const float * l, int n, const Taste & s, const std::vector<int32_t> & said) {
        if (s.picky() && !said.empty()) {
            fixed.assign(l, l + n);
            punish(s, said);
            l = fixed.data();
        }
        const int best = std::max_element(l, l + n) - l;
        if (s.temperature <= 0 || s.top_k == 1) { return best; }

        // менее вероятных в e^12 раз не рассматриваем никогда
        const float t = s.temperature, peak = l[best], low = peak - 12*t;
        c.clear();
        for (int i = 0; i < n; ++i) { if (l[i] >= low) { c.push_back({ l[i], i }); } }
        // по порядку нужны только самые вероятные; если их не хватит до top_p, упорядочим всех
        const auto better = [](const auto & a, const auto & b) { return a.first > b.first || (a.first == b.first && a.second < b.second); };
        const auto order = [&](size_t k) {
            if (k*4 > c.size()) { std::sort(c.begin(), c.end(), better); } else { std::partial_sort(c.begin(), c.begin() + k, c.end(), better); }
        };
        const size_t most = s.top_k > 0 ? std::min<size_t>(s.top_k, c.size()) : c.size();
        size_t ready = s.top_k > 0 ? most : std::min<size_t>(most, 1000), k = 0;
        order(ready);
        const auto weight = [&](size_t i) { return expf((c[i].first - peak)/t); };
        float total = 0, sum = 0;
        for (size_t i = 0; i < most; ++i) { total += weight(i); }
        while (k < most && sum < s.top_p*total) {
            if (k == ready) { order(ready = most); }
            const float w = weight(k);
            if (w < s.min_p) { break; }
            sum += w;
            ++k;
        }
        float r = next()*sum;
        for (size_t i = 0; i < k; ++i) { if ((r -= weight(i)) < 0) { return c[i].second; } }
        return best;
    }

private:
    uint64_t random;
    std::vector<float> fixed;                      // оценки с поправкой за повторы
    std::vector<std::pair<float, int32_t>> c;      // из кого выбираем

    static uint64_t scatter(uint64_t x) { // из соседних чисел получаются непохожие
        x += 0x9E3779B97F4A7C15u;
        x = (x ^ x >> 30)*0xBF58476D1CE4E5B9u;
        x = (x ^ x >> 27)*0x94D049BB133111EBu;
        return (x ^ x >> 31) | 1;
    }

    float next() { // случайное число от 0 до 1
        random ^= random << 13; random ^= random >> 7; random ^= random << 17;
        return (random >> 40)/(float) (1 << 24);
    }

    void punish(const Taste & s, const std::vector<int32_t> & said) {
        std::unordered_map<int32_t, int> times;
        for (size_t i = s.window > 0 && said.size() > (size_t) s.window ? said.size() - s.window : 0; i < said.size(); ++i) { ++times[said[i]]; }
        for (const auto & [id, n] : times) {
            float & x = fixed[id];
            x = (x > 0 ? x/s.repeat : x*s.repeat) - n*s.frequency - s.presence;
        }
    }
};
