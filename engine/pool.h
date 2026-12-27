// Потоки вычислений. Каждый закреплён за своим ядром, набор ядер можно менять на ходу. Работа делится на мелкие задания: кто свободен,
// берёт следующее.
// Без работы поток ждёт одним из двух способов. Быстро: крутится вхолостую, и система держит ядрам высокую частоту.
// Бережно (calm): почти сразу засыпает, пока считает видеоядро, процессор отдыхает и греется меньше, но частоты ниже
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <ctime>
#include <thread>
#include <vector>
#ifdef __linux__
#include <linux/futex.h>
#include <sched.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

inline double now_s() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

inline void cpu_relax() { __asm__ volatile("yield"); }

inline void nap(double seconds) {
    const timespec t = { 0, (long) (seconds*1e9) };
    nanosleep(&t, nullptr);
}

class Pool {
public:
    static constexpr int MAX = 8;

    // cores: номера ядер; первый - для главного потока. Пустой список: без закрепления
    void start(int n_threads, const std::vector<int> & cores) {
        n = std::clamp(n_threads, 1, MAX);
        for (int i = 0; i < MAX; ++i) { core[i] = i < (int) cores.size() ? cores[i] : -1; }
        crew = n;
        for (int i = 1; i < n; ++i) {
            threads.emplace_back([this, i] { loop(i); });
        }
    }

    // Работать дальше на этих ядрах, их не больше, чем потоков. Лишние потоки спят и не просыпаются. Вызывать между работами
    void use(const std::vector<int> & cores) {
        const int k = std::clamp((int) cores.size(), 1, n);
        for (int i = 0; i < k && i < (int) cores.size(); ++i) { core[i] = cores[i]; }
        crew.store(k, std::memory_order_seq_cst);
        pin_all();
        changes.fetch_add(1, std::memory_order_seq_cst);
        wake(changes);
    }

    ~Pool() {
        stop = true;
        stir();
        changes.fetch_add(1, std::memory_order_seq_cst);
        wake(changes);
        for (auto & t : threads) { t.join(); }
    }

    int size() const { return n; } // сколько всего потоков: у каждого своя рабочая память
    std::atomic<bool> calm { false };

    // Закрепить все потоки заново, начиная с вызвавшего
    void pin_all() {
        pin(0);
#ifdef __linux__
        prctl(PR_SET_TIMERSLACK, 1, 0, 0, 0); // просыпаться точно в срок, а не плюс 50 мкс
#endif
        pins.fetch_add(1); // остальные увидят это, когда проснутся
        stir();
    }

    // Скоро будет работа: разбудить потоки заранее
    void stir() {
        const uint32_t g = ++number;
        state.store((uint64_t) g << 32 | CLOSED, std::memory_order_release);
        call_up(g);
    }

    // Выполнить f(номер задания, номер потока) для всех заданий и дождаться конца
    template <typename F> void run(int n_jobs, F && f) {
        if (crew.load(std::memory_order_relaxed) == 1 || n_jobs <= 1) {
            for (int j = 0; j < n_jobs; ++j) { f(j, 0); }
            return;
        }
        ctx  = (void *) &f;
        call = [](void * c, int job, int th) { (*(std::remove_reference_t<F> *) c)(job, th); };
        jobs = n_jobs;
        next.store(0, std::memory_order_relaxed);
        const uint32_t g = ++number;
        state.store((uint64_t) g << 32, std::memory_order_release);
        call_up(g);
        work(0);
        state.fetch_or(CLOSED, std::memory_order_acq_rel); // кто ещё не проснулся, тот пропустит: ждать его незачем
        while (state.load(std::memory_order_acquire) & INSIDE) { cpu_relax(); }
    }

private:
    static constexpr uint64_t CLOSED = 1u << 31, INSIDE = CLOSED - 1;
    // Сколько ждать следующую работу не засыпая: быстро; бережно; бережно, но разбудили заранее
    static constexpr double EAGER = 2e-3, CALM = 40e-6, STIRRED = 400e-6;

    int n = 1;
    std::atomic<int> crew { 1 };          // сколько потоков сейчас работает: с нулевого (главного) по crew - 1
    std::atomic<int> core[MAX];           // за каким ядром закреплён каждый, -1 - ни за каким
    std::atomic<uint32_t> changes { 0 };  // сколько раз менялся состав: за этим числом следят лишние потоки
    std::vector<std::thread> threads;
    void  * ctx = nullptr;
    void (* call)(void *, int, int) = nullptr;
    int      jobs   = 0;
    uint32_t number = 0;
    alignas(128) std::atomic<uint64_t> state { CLOSED }; // номер работы, признак «вход закрыт», сколько потоков внутри
    alignas(128) std::atomic<uint32_t> gen { 0 };        // номер работы: за ним следят спящие
    alignas(128) std::atomic<int> next { 0 };
    alignas(128) std::atomic<int> asleep { 0 };
    std::atomic<uint32_t> pins { 0 };
    std::atomic<bool> stop { false };

    // Закрепить вызвавший поток за ядром потока i
    void pin(int i) const {
#ifdef __linux__
        if (const int c = core[i]; c >= 0) {
            cpu_set_t set;
            CPU_ZERO(&set);
            CPU_SET(c, &set);
            sched_setaffinity(0, sizeof(set), &set); // нельзя - не страшно, просто медленнее
        }
#endif
    }

    // Уснуть, пока число равно seen, и разбудить уснувших. Напрямую через систему: в библиотеке перед сном ещё 64 мкс холостого ожидания
    static void doze(std::atomic<uint32_t> & what, uint32_t seen) {
#ifdef __linux__
        syscall(SYS_futex, &what, FUTEX_WAIT_PRIVATE, seen, nullptr, nullptr, 0);
#else
        what.wait(seen, std::memory_order_seq_cst);
#endif
    }

    static void wake(std::atomic<uint32_t> & what) {
#ifdef __linux__
        syscall(SYS_futex, &what, FUTEX_WAKE_PRIVATE, MAX, nullptr, nullptr, 0);
#else
        what.notify_all();
#endif
    }

    // Спящие проснутся, как только сменится номер работы
    void call_up(uint32_t g) {
        gen.store(g, std::memory_order_seq_cst);
        if (asleep.load(std::memory_order_seq_cst)) { wake(gen); }
    }

    void sleep(uint32_t seen) {
        asleep.fetch_add(1, std::memory_order_seq_cst);
        doze(gen, seen);
        asleep.fetch_sub(1, std::memory_order_seq_cst);
    }

    void work(int th) {
        for (int j; (j = next.fetch_add(1, std::memory_order_relaxed)) < jobs; ) { call(ctx, j, th); }
    }

    // Войти в работу номер g, если её ещё не закончили
    bool enter(uint32_t g) {
        uint64_t s = state.load(std::memory_order_acquire);
        while (s >> 32 == g && !(s & CLOSED)) {
            if (state.compare_exchange_weak(s, s + 1, std::memory_order_acq_rel, std::memory_order_acquire)) { return true; }
        }
        return false;
    }

    void loop(int i) {
        pin(i);
#ifdef __linux__
        setpriority(PRIO_PROCESS, 0, -10); // как у потоков рисования; если не разрешено, остаётся обычный
#endif
        uint32_t seen = 0, pinned = 0;
        double patience = EAGER;
        while (true) {
            while (i >= crew.load(std::memory_order_seq_cst) && !stop) { // этот поток сейчас лишний
                const uint32_t c = changes.load(std::memory_order_seq_cst);
                if (i >= crew.load(std::memory_order_seq_cst) && !stop) { doze(changes, c); }
            }
            double limit = 0;
            for (int spins = 1; gen.load(std::memory_order_acquire) == seen; ++spins) {
                cpu_relax();
                if (spins % 64) { continue; }
                const double t = now_s();
                if (limit == 0) { limit = t + patience; }
                if (t > limit) { sleep(seen); }
            }
            seen = gen.load(std::memory_order_acquire);
            if (stop) { return; }
            if (const uint32_t p = pins.load(std::memory_order_relaxed); p != pinned) { pinned = p; pin(i); }
            const bool in = enter(seen);
            if (in) {
                work(i);
                state.fetch_sub(1, std::memory_order_release);
            }
            patience = !calm.load(std::memory_order_relaxed) ? EAGER : in ? CALM : STIRRED;
        }
    }
};
