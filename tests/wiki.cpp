// Поиск в файле Википедии из терминала: wiki файл.zim - запросы на входе; «? запрос» показывает и оценки статей
//   wiki файл.zim stem - основы слов: совпадают ли наши с теми, что лежат в индексе заголовков
#include "wiki.h"
#include "words.h"
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <iostream>

static double now() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

static int check(int fd, int step) {
    Zim zim(fd);
    Zim::Entry e;
    if (!zim.find('X', "title/xapian", e)) { return 1; }
    const Glass g(zim.file(), zim.place(e));
    Glass::Cursor c(g, Glass::POSTS);
    const std::string l = zim.meta("Language");
    const Tongue t = l == "rus" ? Tongue::RUSSIAN : l == "eng" ? Tongue::ENGLISH : Tongue::OTHER;
    int all = 0, bad = 0, n = 0;
    for (c.seek("a"); c.step(); ) {
        const std::string k = c.key();
        if (k.find('\0') != std::string::npos || k[0] == 'Z' || ++n % step) { continue; }
        const std::vector<std::u32string> w = split(k);
        if (w.size() != 1 || k.size() < 3) { continue; }
        ++all;
        const std::string s = spellings(w[0], t)[0];
        if (Glass::Posts(g, "Z" + s).total == 0) { if (bad++ < 40) { printf("%s -> %s\n", k.c_str(), s.c_str()); } }
    }
    printf("слов проверено %d, основы нет в индексе у %d\n", all, bad);
    return 0;
}

int main(int argc, char ** argv) {
    if (argc < 2) { puts("Запуск: wiki файл.zim"); return 1; }
    const int fd = open(argv[1], O_RDONLY | O_CLOEXEC);
    if (fd < 0) { perror(argv[1]); return 1; }
    try {
        if (argc > 2 && std::string(argv[2]) == "stem") { return check(fd, argc > 3 ? atoi(argv[3]) : 50); }
        double t = now();
        const Wiki w(fd);
        printf("%s, %s, %s: статей %u, открыто за %.0f мс\n", w.title.c_str(), w.language.c_str(), w.date.c_str(), w.articles, now() - t);
        const size_t most = argc > 2 ? atoi(argv[2]) : 3000;
        for (std::string q; std::getline(std::cin, q);) {
            const bool why = q.rfind("? ", 0) == 0;
            if (why) { q.erase(0, 2); }
            t = now();
            if (why) { for (const auto & f : w.search(w.words(q), 8)) { printf("  %.3f = текст %.3f, заголовок %.3f, величина %.1f  %s\n", f.score, f.text, f.name, f.size, f.page.path.c_str()); } }
            const double t1 = now();
            const std::string s = w.find(q, most);
            printf("=== %s (%.0f мс, %zu байт)\n%s\n", q.c_str(), now() - t1, s.size(), s.c_str());
            fflush(stdout);
        }
    } catch (const std::exception & e) { printf("%s\n", e.what()); return 1; }
}
