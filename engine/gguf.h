// Чтение файла модели GGUF: заголовок и таблица матриц. Сами данные не копируются
#pragma once
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <stdexcept>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>

struct Gguf {
    enum Type { F32 = 0, F16 = 1, Q8_0 = 8, I32 = 26 };
    struct Tensor {
        uint32_t type = 0;
        uint64_t ne[4] = { 1, 1, 1, 1 };
        uint64_t off = 0, bytes = 0; // место в файле
    };
    struct Array { const uint8_t * p = nullptr; uint32_t type = 0; uint64_t n = 0; };

    int             fd = -1;
    size_t          size = 0;
    const uint8_t * map = nullptr;
    std::unordered_map<std::string, Tensor> tensors;
    std::unordered_map<std::string, double> numbers;
    std::unordered_map<std::string, Array>  arrays;

    ~Gguf() {
        if (map) { munmap((void *) map, size); }
        if (fd >= 0) { close(fd); }
    }

    void open(const std::string & path) {
        fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
        struct stat st;
        if (fd < 0 || fstat(fd, &st) != 0) { throw std::runtime_error("не открывается файл модели: " + path); }
        size = st.st_size;
        void * m = mmap(nullptr, size, PROT_READ, MAP_SHARED, fd, 0);
        if (m == MAP_FAILED) { throw std::runtime_error("файл модели не отображается в память"); }
        map = (const uint8_t *) m;
        madvise(m, size, MADV_RANDOM);

        if (get<uint32_t>() != 0x46554747 || get<uint32_t>() != 3) { throw std::runtime_error("это не файл GGUF версии 3"); }
        const uint64_t n_tensors = get<uint64_t>(), n_kv = get<uint64_t>();
        if (n_tensors > 100000 || n_kv > 100000) { throw std::runtime_error("повреждён заголовок модели"); }
        for (uint64_t i = 0; i < n_kv; ++i) {
            const std::string key  = str();
            const uint32_t    type = get<uint32_t>();
            if (type == 8) {
                skip(get<uint64_t>());
            } else if (type == 9) {
                Array a;
                a.type = get<uint32_t>();
                a.n    = get<uint64_t>();
                a.p    = map + pos;
                if (a.type == 8) {
                    for (uint64_t j = 0; j < a.n; ++j) { skip(get<uint64_t>()); }
                } else {
                    skip(a.n*width(a.type));
                }
                arrays[key] = a;
            } else {
                numbers[key] = number(type);
            }
        }
        for (uint64_t i = 0; i < n_tensors; ++i) {
            const std::string name = str();
            Tensor t;
            const uint32_t nd = get<uint32_t>();
            if (nd > 4) { throw std::runtime_error("повреждено описание матрицы " + name); }
            uint64_t n = 1;
            for (uint32_t d = 0; d < nd; ++d) { t.ne[d] = get<uint64_t>(); n *= t.ne[d]; }
            t.type = get<uint32_t>();
            t.off  = get<uint64_t>();
            switch (t.type) {
                case F32: case I32: t.bytes = n*4;     break;
                case F16:           t.bytes = n*2;     break;
                case Q8_0:          t.bytes = n/32*34; break;
                default: throw std::runtime_error("неизвестный вид чисел в матрице " + name);
            }
            tensors[name] = t;
        }
        const uint64_t align = numbers.count("general.alignment") ? (uint64_t) numbers["general.alignment"] : 32;
        const uint64_t base  = (pos + align - 1)/align*align;
        for (auto & [name, t] : tensors) {
            t.off += base;
            if (t.off > size || t.bytes > size - t.off) { throw std::runtime_error("файл модели обрезан: не хватает данных для " + name); }
        }
    }

    const Tensor * find(const std::string & name) const {
        const auto it = tensors.find(name);
        return it == tensors.end() ? nullptr : &it->second;
    }
    const Tensor & at(const std::string & name) const {
        const Tensor * t = find(name);
        if (!t) { throw std::runtime_error("в файле модели нет матрицы " + name); }
        return *t;
    }
    double number(const std::string & key) const {
        const auto it = numbers.find(key);
        if (it == numbers.end()) { throw std::runtime_error("в файле модели нет настройки " + key); }
        return it->second;
    }

private:
    size_t pos = 0;

    void skip(uint64_t n) {
        if (n > size - pos) { throw std::runtime_error("файл модели обрезан"); }
        pos += n;
    }
    template <typename T> T get() {
        T v;
        const size_t p = pos;
        skip(sizeof(T));
        memcpy(&v, map + p, sizeof(T));
        return v;
    }
    std::string str() {
        const uint64_t n = get<uint64_t>();
        const size_t   p = pos;
        skip(n);
        return std::string((const char *) map + p, n);
    }
    static size_t width(uint32_t type) {
        switch (type) {
            case 0: case 1: case 7: return 1;
            case 2: case 3:         return 2;
            case 4: case 5: case 6: return 4;
            default:                return 8;
        }
    }
    double number(uint32_t type) {
        switch (type) {
            case 0: return get<uint8_t>();   case 1: return get<int8_t>();
            case 2: return get<uint16_t>();  case 3: return get<int16_t>();
            case 4: return get<uint32_t>();  case 5: return get<int32_t>();
            case 6: return get<float>();     case 7: return get<uint8_t>();
            case 10: return (double) get<uint64_t>(); case 11: return (double) get<int64_t>();
            default: return get<double>();
        }
    }
};
