// Чтение таблиц и списков статьи: page - проверка на маленьких примерах; page файл.html - чтение страницы и её испорченных копий
#include "page.h"
#include "words.h"
#include <cstdio>
#include <fstream>
#include <random>
#include <sstream>

static int bad = 0;
static void same(const char * what, const std::string & got, const std::string & want) { if (got != want) { ++bad; printf("%s\n  вышло: %s\n  нужно: %s\n", what, got.c_str(), want.c_str()); } }

// Все строки таблиц и списков вместе с номерами: «2) Реландер | 1925»
static std::string rows(const std::string & html) {
    std::string out;
    for (const Piece & p : pieces("<body>" + html)) {
        if (!p.rows) { continue; }
        size_t a = 0;
        for (const int n : p.places) { const size_t b = std::min(p.text.find('\n', a), p.text.size()); out += std::to_string(n) + ") " + p.text.substr(a, b - a) + "; "; a = b + 1; }
    }
    return out;
}

int main(int argc, char ** argv) {
    if (argc > 1) {
        std::stringstream s;
        s << std::ifstream(argv[1]).rdbuf();
        const std::string html = s.str();
        std::mt19937 random(1);
        size_t all = pieces(html).size();
        for (int i = 0; i < 40; ++i) { // обрыв, вырезанный кусок и лишние скобки
            std::string h = html.substr(0, random() % (html.size() + 1));
            if (!h.empty()) { h.erase(random() % h.size(), random() % 300); }
            for (int k = 0; k < 50 && !h.empty(); ++k) { h[random() % h.size()] = "<>/\"'&= 9"[random() % 9]; }
            all += pieces(h).size();
        }
        printf("кусков %zu\n", all);
        return 0;
    }
    same("общая ячейка", rows("<table><tr><th>Год</th><th>Лауреат</th></tr><tr><td rowspan=\"2\">1965</td><td>Швингер</td></tr><tr><td>Фейнман</td></tr><tr><td>1966</td><td>Кастлер</td></tr></table>"),
        "1) 1965 | Швингер; 1) 1965 | Фейнман; 2) 1966 | Кастлер; ");
    same("свои номера, пустой столбец портретов", rows("<table><tr><th>№</th><th>Фото</th><th>Президент</th></tr><tr><td>1</td><td></td><td>Стольберг</td></tr><tr><td>2</td><td></td><td>Реландер</td></tr></table>"), "1) 1 | Стольберг; 2) 2 | Реландер; ");
    same("временные не в счёт", rows("<table><tr><th>Name</th><th>Term</th></tr><tr><td>Nehru</td><td>1947</td></tr><tr><td>Nanda (acting)</td><td>1964</td></tr><tr><td>Shastri</td><td>1964</td></tr></table>"),
        "1) Nehru | 1947; 0) Nanda (acting) | 1964; 2) Shastri | 1964; ");
    same("таблица не по времени", rows("<table><tr><th>Chart</th><th>Peak</th></tr><tr><td>Austria</td><td>2</td></tr><tr><td>Brazil</td><td>4</td></tr></table>"), "0) Austria | 2; 0) Brazil | 4; ");
    same("карточка", rows("<table class=\"infobox\"><tr><th>Длина</th><td>3530 км</td></tr></table>"), "0) Длина: 3530 км; ");
    same("нумерованный список", rows("<ol><li>Кравчук</li><li>Кучма</li></ol>"), "1) 1. Кравчук; 2) 2. Кучма; ");
    same("список по годам", rows("<ul><li>45 (1982)</li><li>46 (1983)</li><li>Ночь (1986)</li></ul>"), "1) 45 (1982); 2) 46 (1983); 3) Ночь (1986); ");
    same("список без порядка", rows("<ul><li>соль</li><li>вода</li><li>мука</li></ul>"), "0) соль; 0) вода; 0) мука; ");
    const auto number = [](const char * s, Tongue t) { return std::to_string(ordinal(split(s)[0], t)); };
    same("вторая", number("вторая", Tongue::RUSSIAN), "2");
    same("третьего", number("третьего", Tongue::RUSSIAN), "3");
    same("Шестнадцатый", number("Шестнадцатый", Tongue::RUSSIAN), "16");
    same("пятно", number("пятно", Tongue::RUSSIAN), "0");
    same("21st", number("21st", Tongue::ENGLISH), "21");
    same("seconds", number("seconds", Tongue::ENGLISH), "0");
    puts(bad ? "таблицы: есть ошибки" : "таблицы: всё верно");
    return bad != 0;
}
