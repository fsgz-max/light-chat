// Файл ZIM (https://wiki.openzim.org/wiki/ZIM_file_format): статьи сжаты кусками по паре мегабайт, оглавление упорядочено по путям
#pragma once
#include "glass.h"
#include <string>

class Zim {
public:
    struct Entry { uint32_t cluster = 0, blob = 0; std::string path; };

    explicit Zim(int fd);
    bool        find(char space, const std::string & path, Entry & e) const; // перенаправления пройдены
    std::string content(const Entry & e) const;
    uint64_t    length(const Entry & e) const;                               // сколько байт в содержимом: для этого хватает начала куска
    uint64_t    place(const Entry & e) const;                                // где в файле лежит несжатое содержимое
    std::string meta(const std::string & name) const;                        // сведения о файле: Title, Language, Date
    const File & file() const { return f; }

private:
    File f;
    uint64_t size = 0, paths = 0, clusters = 0;
    uint32_t entries = 0, parts = 0;

    struct Record { char space; uint32_t cluster, blob, redirect; std::string path; };
    Record record(uint32_t i) const;
    template <typename F> auto open(const Entry & e, uint64_t most, F && use) const;
    void   bounds(uint32_t cluster, uint64_t & from, uint64_t & to) const;
};
