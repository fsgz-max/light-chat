// Поисковый индекс внутри файла ZIM: база Xapian формата Glass, только чтение.
// Это деревья с упорядоченными ключами. Здесь нужны два: слова (в каких статьях какое слово есть) и пути статей
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct File {
    int fd = -1;
    void read(uint64_t at, void * to, size_t n) const; // не прочиталось - исключение
};

class Glass {
public:
    enum { POSTS, DATA };
    uint32_t docs = 0;        // сколько документов
    double   usual = 1;       // сколько слов в документе обычно

    Glass(const File & f, uint64_t at);

    // Место в дереве. Записи идут по порядку ключей
    class Cursor {
    public:
        Cursor(const Glass & g, int table) : g(&g), table(table) {}
        bool seek(const std::string & key); // последняя запись, которая не больше ключа; false - такой нет
        bool step(int to = 1);              // следующая или предыдущая
        std::string key() const;
        std::string tag();                  // содержимое. Длинное лежит в нескольких записях подряд
    private:
        struct Level { uint32_t n = ~0u; std::vector<uint8_t> b; int i = 0; }; // от корня к листьям
        const Glass * g;
        int table;
        std::vector<Level> path;
        void load(Level & l, uint32_t n) const;
        int  compare(const Level & l, int i, const std::string & key) const;
    };

    // Документы, в которых есть слово, по возрастанию номера
    class Posts {
    public:
        uint32_t total = 0, doc = 0, count = 0; // в скольких документах; нынешний документ и сколько раз слово в нём
        Posts(const Glass & g, const std::string & word);
        bool next();                            // false - больше нет
    private:
        Cursor c;
        std::string head, chunk;
        size_t at = 0;
        bool last = true, fresh = false;
        void open(size_t from, uint32_t first);
    };

    // Сведения о документах. Спрашивать лучше по возрастанию номера
    class Facts {
    public:
        explicit Facts(const Glass & g) : lens(g, POSTS), names(g, POSTS), paths(g, DATA) {}
        uint32_t    length(uint32_t doc);
        std::string name(uint32_t doc);  // заголовок
        std::string path(uint32_t doc);
    private:
        Cursor lens, names, paths;
        std::string chunk;
        uint32_t doc = 0, len = 0;
        size_t at = 0;
    };

private:
    const File & f;
    uint64_t at;
    struct Table { uint32_t root, size; int level; } tables[2];
};
