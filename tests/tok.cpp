// Текст в слова модели: файл для bench, same и steady
#include "gguf.h"
#include "vocab.h"
#include <cstdio>

int main(int argc, char ** a) {
    if (argc < 4) {
        puts("Запуск: tok модель.gguf текст.txt слова.bin [сколько слов]");
        return 1;
    }
    Gguf g;
    g.open(a[1]);
    Vocab v;
    v.load(g);
    FILE * f = fopen(a[2], "rb");
    std::string s(1 << 22, 0);
    s.resize(fread(s.data(), 1, s.size(), f));
    fclose(f);
    std::vector<int32_t> t;
    v.encode(s, t);
    int n = t.size();
    if (a[4]) {
        n = std::min(n, atoi(a[4]));
    }
    f = fopen(a[3], "wb");
    fwrite(&n, 4, 1, f);
    fwrite(t.data(), 4, n, f);
    fclose(f);
    printf("%d\n", n);
}
