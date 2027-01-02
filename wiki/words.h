// Слова текста в том виде, в каком они лежат в индексе: маленькие буквы без надстрочных знаков, от слова - только основа
#pragma once
#include <string>
#include <string_view>
#include <vector>

// Буква -> маленькая, без ударения и точек: «Ё» -> «е», «É» -> «e». «й» остаётся. 0 - знак, который просто пропадает
char32_t fold(char32_t c);
// Следующий знак UTF-8; негодные байты читаются по одному
char32_t next(std::string_view s, size_t & at);
void put(std::string & s, char32_t c);

// Язык файла. Русская Википедия обрезает только русские слова, английская - только английские
enum class Tongue { OTHER, RUSSIAN, ENGLISH };

// Основа слова по правилам Snowball: «спутников» -> «спутник». Слово уже прошло через fold
std::u32string stem(std::u32string word, Tongue t);

// Слова текста по порядку и их основы
std::vector<std::u32string> split(std::string_view text);
std::vector<std::string> stems(std::string_view text, Tongue t);

// Как это слово и другие его формы могут быть записаны в индексе. Буквы «й» там нет, вместо неё «и», и правила режут такие
// окончания по-своему: «битва» и «битвы» лежат под «битв», а «битвой» - под «битво»
std::vector<std::string> spellings(const std::u32string & word, Tongue t);

// Порядковое число: «второй» -> 2, «16th» -> 16; 0 - слово не о том. Десятки перед ним - отдельное слово: «двадцать первый»
int ordinal(const std::u32string & word, Tongue t);
int tens(const std::u32string & word, Tongue t);
