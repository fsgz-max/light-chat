#!/usr/bin/env bash
# Программы проверки: tests/build.sh имя -> tests/out/имя (Mac с процессором Apple, без видеоядра) и tests/out/имя-phone (телефон, через adb shell)
#   kern, unpack - вычислительные функции против простых циклов      pool   - потоки не теряют и не повторяют работу
#   same  - пачкой, по одному, видеоядром и процессором: одно и то же до последнего знака
#   talk  - разговор в терминале      bench - скорость и память      steady - долгая работа и нагрев
#   heat  - во сколько тепла обходится слово в разных режимах
#   slide - разговор длиннее памяти: новое ложится на место забытого, а ответ до бита тот же
#   pick  - выбор слова: каждая настройка против счёта по определению
#   tok   - текст в слова модели: нужен для bench, same, steady и heat
#   wiki  - поиск по файлу Википедии: wiki файл.zim < запросы
#   page  - чтение таблиц и списков статьи, страницы бывают испорчены: page файл.html
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT="$PWD"; . tests/tools.sh
NAME="$1"; mkdir -p tests/out
SRC=(engine/forward.cpp engine/load.cpp engine/moe.cpp engine/chat.cpp wiki/*.cpp)
if [ "$(uname -sm)" = "Darwin arm64" ]; then clang++ -std=c++20 -O3 -mcpu=apple-m2 -Iengine -Iwiki "tests/$NAME.cpp" "${SRC[@]}" engine/gpu-none.cpp -lz -o "tests/out/$NAME"; fi
"$PHONE_CXX" "${PHONE_FLAGS[@]}" -Iwiki -static-libstdc++ "tests/$NAME.cpp" "${SRC[@]}" engine/gpu.cpp -ldl -lz -o "tests/out/$NAME-phone"
