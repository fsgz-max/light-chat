// Запас экспертов: в памяти лежат только нужные, остальные читаются с накопителя мимо системного кэша.
// Эксперт - два куска файла (вход и выход), в памяти они лежат подряд. Место освобождают те, кто дольше всех не нужен
#pragma once
#include "pool.h"
#include <algorithm>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <fcntl.h>
#include <unistd.h>

class Store {
public:
    static constexpr size_t PAGE = 4096;
    struct Part  { uint64_t off = 0; uint32_t len = 0; };
    struct Piece { uint8_t * base = nullptr; size_t pages = 0; std::map<uint32_t, int> used; }; // занятые места: страница -> эксперт
    struct Stats { uint64_t hit = 0, miss = 0, bytes = 0, guessed = 0, dropped = 0; };

    Stats stats;

    ~Store() { stop(); }

    void stop() {
        {
            std::lock_guard<std::mutex> l(mutex);
            quit = true;
        }
        wake.notify_all();
        for (auto & t : threads) { t.join(); }
        threads.clear();
        if (fd >= 0) { close(fd); fd = -1; }
    }

    // parts[2*k], parts[2*k + 1]: куски эксперта k. alloc выделяет куски памяти (на телефоне - общие с видеоядром)
    void start(const std::string & path, std::vector<Part> parts_, size_t budget, const std::function<void *(size_t)> & alloc, int n_io, std::vector<int> cores) {
        parts = std::move(parts_);
        entries = std::vector<Entry>(parts.size()/2);
        for (size_t k = 0; k < entries.size(); ++k) {
            entries[k].pages = pages(parts[2*k]) + pages(parts[2*k + 1]);
        }
        const size_t step = 512u << 20;
        for (size_t left = budget; left >= (64u << 20); ) {
            const size_t n = std::min(left, step);
            Piece p;
            p.base  = (uint8_t *) alloc(n);
            p.pages = n/PAGE;
            if (!p.base) { break; } // памяти меньше, чем просили: работаем с тем, что есть
            pieces.push_back(std::move(p));
            left -= n;
        }
        if (pieces.empty()) { throw std::runtime_error("не хватает памяти для экспертов"); }
#ifdef __linux__
        fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_DIRECT);
        direct = fd >= 0;
#endif
        if (fd < 0) { fd = open(path.c_str(), O_RDONLY | O_CLOEXEC); }
#ifdef __APPLE__
        fcntl(fd, F_NOCACHE, 1);
#endif
        if (fd < 0) { throw std::runtime_error("не открывается файл модели: " + path); }
        for (int i = 0; i < n_io; ++i) {
            threads.emplace_back([this, cores] {
#ifdef __linux__
                cpu_set_t set;
                CPU_ZERO(&set);
                for (int c : cores) { CPU_SET(c, &set); }
                if (!cores.empty()) { sched_setaffinity(0, sizeof(set), &set); }
#endif
                reader();
            });
        }
    }

    // Эксперты нужны сейчас: кого нет в памяти, того начинаем читать. Живут минимум до следующего вызова
    void want(const int * keys, int n) {
        ++clock;
        settle(keys, n);
        for (int i = 0; i < n; ++i) { entries[keys[i]].used = clock; }
        for (int i = 0; i < n; ++i) {
            Entry & e = entries[keys[i]];
            if (e.piece >= 0) { ++stats.hit; continue; }
            ++stats.miss;
            if (!make_room(keys[i])) { throw std::runtime_error("запас экспертов слишком мал для одного прохода"); }
            queue(keys[i], urgent);
        }
    }

    // Наверное понадобятся в следующем слое: читать, когда накопитель свободен от нужных сейчас
    void guess(const int * keys, int n) {
        for (int i = 0; i < n; ++i) {
            Entry & e = entries[keys[i]];
            if (e.piece >= 0) { continue; }
            e.used = clock;
            if (!place(keys[i], true)) { return; }
            ++stats.guessed;
            queue(keys[i], early);
        }
    }

    // При запуске: прочитать в свободное место тех, кто был нужен в прошлый раз, от самых нужных
    void preload(const std::vector<int> & keys) {
        clock = std::max<uint64_t>(clock, keys.size() + 1);
        uint64_t rank = keys.size();
        for (int key : keys) {
            const uint64_t used = rank--; // вытеснять начнём с наименее нужных
            if (key < 0 || key >= (int) entries.size() || entries[key].piece >= 0) { continue; }
            if (!place(key, false)) { return; }
            entries[key].used = used;
            queue(key, later);
        }
    }

    // part: 0 - вход, 1 - выход; без него - оба
    bool ready(int key, int part) const { return !(entries[key].left.load(std::memory_order_acquire) & (1 << part)); }
    bool ready(int key)           const { return !entries[key].left.load(std::memory_order_acquire); }
    void wait(int key, int part)  const {
        for (int i = 0; !ready(key, part); ++i) { if (i < 200) { cpu_relax(); } else { nap(30e-6); } } // чтение длится около миллисекунды
    }
    void check() const { if (failed) { throw std::runtime_error("ошибка чтения модели с накопителя"); } }

    // Часть 0 - вход (gate и up), часть 1 - выход (down)
    const uint32_t * data(int key, int part) const { return (const uint32_t *) (pieces[entries[key].piece].base + offset(key, part)); }
    int    piece (int key) const { return entries[key].piece; }
    size_t offset(int key, int part) const {
        const Entry & e = entries[key];
        const size_t at = (size_t) e.page*PAGE;
        return part == 0 ? at + parts[2*key].off % PAGE : at + pages(parts[2*key])*PAGE + parts[2*key + 1].off % PAGE;
    }
    const std::vector<Piece> & memory() const { return pieces; }

    // Кто сейчас в памяти, от самых нужных: список сохраняется и при следующем запуске читается заранее
    std::vector<int> recent() const {
        std::vector<int> v;
        for (size_t k = 0; k < entries.size(); ++k) { if (entries[k].piece >= 0) { v.push_back(k); } }
        std::sort(v.begin(), v.end(), [&](int a, int b) { return entries[a].used > entries[b].used; });
        return v;
    }

    // Чтение произвольного куска файла теми же правилами: адрес должен отставать от начала страницы на столько же, на сколько место в файле
    void read_at(uint64_t off, size_t len, uint8_t * dst) { if (!read_range(off, len, dst)) { throw std::runtime_error("ошибка чтения модели с накопителя"); } }

private:
    struct Entry {
        std::atomic<int> left { 0 }; // какие куски ещё читаются: 1 - вход, 2 - выход
        int      piece = -1;
        uint32_t page  = 0;
        size_t   pages = 0;
        uint64_t used  = 0;
        Entry() = default;
        Entry(const Entry & o) : piece(o.piece), page(o.page), pages(o.pages), used(o.used) {}
    };
    std::vector<Part>  parts;
    std::vector<Entry> entries;
    std::vector<Piece> pieces;
    uint64_t clock = 0;
    int  fd = -1;
    bool direct = false;

    std::vector<std::thread> threads;
    std::mutex               mutex;
    std::condition_variable  wake;
    struct Queue { std::vector<int> jobs; size_t head = 0; bool empty() const { return head == jobs.size(); } };
    Queue                    urgent, early, later; // номера кусков: нужные сейчас, угаданные, про запас
    bool                     quit = false;
    std::atomic<bool>        failed { false };

    static size_t pages(const Part & p) { return (p.off % PAGE + p.len + PAGE - 1)/PAGE; }

    // Найти место: непрерывный участок, где самый свежий из вытесняемых экспертов не нужен дольше всех
    bool place(int key, bool evict) {
        const size_t need = entries[key].pages;
        uint64_t best = UINT64_MAX;
        int      best_piece = -1;
        uint32_t best_page  = 0;
        for (size_t p = 0; p < pieces.size() && best; ++p) {
            const auto & used = pieces[p].used;
            auto it = used.begin();
            for (uint32_t start = 0; start + need <= pieces[p].pages; ) {
                uint64_t cost = 0;
                for (auto j = it; j != used.end() && j->first < start + need && cost < best; ++j) {
                    const Entry & e = entries[j->second];
                    cost = !evict || e.used == clock || e.left.load(std::memory_order_acquire) ? UINT64_MAX : std::max(cost, e.used);
                }
                if (cost < best) {
                    best = cost; best_piece = p; best_page = start;
                    if (!best) { break; }
                }
                if (it == used.end()) { break; }
                start = it->first + entries[it->second].pages;
                ++it;
            }
        }
        if (best_piece < 0) { return false; }
        auto & used = pieces[best_piece].used;
        for (auto j = used.lower_bound(best_page); j != used.end() && j->first < best_page + need; j = used.erase(j)) {
            entries[j->second].piece = -1;
        }
        entries[key].piece = best_piece;
        entries[key].page  = best_page;
        used[best_page] = key;
        return true;
    }

    // То же, но наверняка: если всё занято ещё не прочитанным запасом, запас отменяется
    bool make_room(int key) {
        if (place(key, true)) { return true; }
        {
            std::lock_guard<std::mutex> l(mutex);
            cancel(later, nullptr, 0);
        }
        for (int i = 0; i < 1000; ++i) { // мешают только чтения, которые уже идут: каждое длится около миллисекунды
            if (place(key, true)) { return true; }
            usleep(200);
        }
        return false;
    }

    // Очистить очередь: нужных читаем в первую очередь, остальных, если ещё не начали, не читаем вовсе
    void cancel(Queue & from, const int * keys, int n) {
        std::vector<int> & q = from.jobs;
        for (size_t i = from.head; i < q.size(); ) {
            if (q[i] < 0) { ++i; continue; }
            const int  key   = q[i]/2;
            const bool whole = i + 1 < q.size() && q[i + 1] >= 0 && q[i + 1]/2 == key;
            if (!whole || std::find(keys, keys + n, key) != keys + n) {
                urgent.jobs.push_back(q[i]);
                if (whole) { urgent.jobs.push_back(q[i + 1]); }
            } else {
                Entry & e = entries[key];
                pieces[e.piece].used.erase(e.page);
                e.piece = -1;
                e.left.store(0, std::memory_order_relaxed);
                stats.bytes -= e.pages*PAGE;
                ++stats.dropped;
            }
            i += whole ? 2 : 1;
        }
        q.clear();
        from.head = 0;
    }

    // Известно, кто нужен на самом деле: угаданных напрасно не читаем
    void settle(const int * keys, int n) {
        std::lock_guard<std::mutex> l(mutex);
        cancel(early, keys, n);
        // кто-то из нужных может ещё стоять в длинной очереди про запас
        for (size_t i = later.head; i < later.jobs.size(); ++i) {
            int & job = later.jobs[i];
            if (job >= 0 && std::find(keys, keys + n, job/2) != keys + n) { urgent.jobs.push_back(job); job = -1; }
        }
    }

    void queue(int key, Queue & to) {
        Entry & e = entries[key];
        e.left.store(3, std::memory_order_relaxed);
        stats.bytes += e.pages*PAGE;
        {
            std::lock_guard<std::mutex> l(mutex);
            to.jobs.push_back(2*key);
            to.jobs.push_back(2*key + 1);
        }
        wake.notify_all();
    }

    void reader() {
        while (true) {
            int job;
            {
                std::unique_lock<std::mutex> l(mutex);
                wake.wait(l, [&] { return quit || !urgent.empty() || !early.empty() || !later.empty(); });
                if (quit) { return; }
                Queue & q = !urgent.empty() ? urgent : !early.empty() ? early : later;
                job = q.jobs[q.head++];
                if (q.empty()) { q.jobs.clear(); q.head = 0; }
            }
            if (job < 0) { continue; }
            const Part & p = parts[job];
            if (!read_range(p.off, p.len, (uint8_t *) data(job/2, job % 2))) { failed = true; }
            entries[job/2].left.fetch_and(~(1 << job % 2), std::memory_order_release);
        }
    }

    bool read_range(uint64_t off, size_t len, uint8_t * dst) {
        if (direct) { // накопитель читает только целыми страницами: захватываем края
            const size_t lead = off % PAGE;
            off -= lead; dst -= lead; len = (len + lead + PAGE - 1)/PAGE*PAGE;
        }
        while (len) {
            const ssize_t r = pread(fd, dst, len, off);
            if (r <= 0) { return direct && r == 0; } // конец файла: последняя страница неполная
            if ((size_t) r >= len) { return true; }
            off += r; dst += r; len -= r;
        }
        return true;
    }
};
