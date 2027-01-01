// Статья Википедии (HTML) -> текст по кускам: абзац, несколько строк списка или таблицы
#pragma once
#include <string>
#include <string_view>
#include <vector>

struct Piece {
    std::string head; // раздел, в котором кусок стоит; у вступления пусто
    std::string text;
    bool rows;        // строки списка или таблицы, а не связный текст
};
std::vector<Piece> pieces(std::string_view html);

// Начало текста не длиннее most байт, по возможности целыми предложениями
std::string_view shorten(std::string_view s, size_t most);
