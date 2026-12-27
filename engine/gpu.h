// Видеоядро Adreno через OpenCL: считает экспертов и редкие слова словаря.
// Задания на целое слово ставятся в очередь заранее; видеоядро ждёт сигнала в общей памяти, это в сто раз быстрее обычного запуска
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

// Общая память процессора и видеоядра
struct Shared {
    static constexpr int TAIL = 101696; // редкие слова словаря: их оценки тоже делим с видеоядром
    struct Expert { uint64_t at; int64_t rate; }; // адрес весов и плотность кода
    alignas(256) int8_t xg[2304];       // вход экспертов
    alignas(256) int8_t xd[8][1152];    // вход вторых матриц, у каждого эксперта свой
    alignas(256) int8_t xt[2304];       // вход словаря
    alignas(256) float  vg[4];          // множители
    alignas(256) float  vd[8][2];
    alignas(256) float  vt[4];
    alignas(256) Expert eg[8];
    alignas(256) Expert ed[8];
    alignas(256) Expert et[1];
    alignas(256) float  gu[8][2304];    // результаты
    alignas(256) float  dn[8][2304];
    alignas(256) float  tail[TAIL];
};

class Gpu {
public:
    enum Phase { ENTER, LEAVE, WORDS };  // вход экспертов, выход экспертов, словарь
    static std::unique_ptr<Gpu> create(); // nullptr, если видеоядро не подходит
    virtual ~Gpu() = default;
    virtual std::string name() const = 0;
    virtual void * alloc(size_t bytes) = 0; // общая память
    // Таблицы кода, 1024 четвёрки весов: для экспертов и для словаря
    virtual bool setup(const int8_t * book, const int8_t * tail_book, Shared * shared) = 0;

    virtual bool begin(bool more) = 0;    // начать слово; more - почти наверняка будет следующее, можно готовить его заранее
    virtual void go() = 0;                // данные следующей части готовы, считай
    virtual void skip() = 0;              // словарь этому слову не нужен, а дальше сразу следующее
    virtual bool done() const = 0;        // начатая часть готова
    virtual void rest() = 0;              // поспать, пока видеоядро считает: возвращается незадолго до конца
    virtual bool wait() = 0;              // дождаться; false - видеоядро отняли, его часть нужно посчитать процессором
    virtual void idle() = 0;              // ответ окончен: освободить видеоядро для экрана
};
