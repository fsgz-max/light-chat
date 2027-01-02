// Поиск ответа в файле Википедии: статьи по индексу, а из них - отрывки, где сказано о том, что спрашивают
#pragma once
#include "page.h"
#include "words.h"
#include "zim.h"
#include <memory>

class Wiki {
public:
    std::string language, title, date; // rus, Википедия, 2026-02-15
    uint32_t    articles = 0;

    explicit Wiki(int fd);
    // Отрывки из самых подходящих статей, вместе не длиннее most байт; пусто - ничего не нашлось
    std::string find(const std::string & query, size_t most) const;

    struct Found { Zim::Entry page; double score, text, name, size; }; // общая оценка; сколько дали слова статьи, слова заголовка и величина статьи
    // основа; как она записана в индексе; чем реже слово, тем оно важнее; важность для выбора отрывка; «второй» - ещё и номер строки в таблице
    struct Word { std::string stem; std::vector<std::string> terms; double weight, need; int number; bool ordinal; };
    std::vector<Word>  words(const std::string & query) const;
    std::vector<Found> search(const std::vector<Word> & words, size_t most) const; // для проверок отдельно

private:
    Zim zim;
    Tongue tongue;
    bool list(const std::string & path, const std::vector<Word> & words) const;
    std::string card(const std::vector<Piece> & all, const std::vector<Word> & words, const std::string & title, size_t most) const;
    std::unique_ptr<Glass> full, names; // по тексту статей и по заголовкам, считая перенаправления
};
