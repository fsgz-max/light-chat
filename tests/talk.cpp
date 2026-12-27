// Разговор в терминале. Строка на входе - вопрос. Команды:
//   /new - новый разговор      /think 20|45|80, /fast - думать перед ответом (и сколько) или нет      /greedy - без случайности, для сравнений
//   /undo - забыть последний вопрос с ответом      /save файл, /load файл - состояние разговора
//   /set имя число - настройка: temperature, top_k, top_p, min_p, repeat, frequency, presence, window, seed, most, endless
//   /type текст - прочитать вопрос, будто его набирают      /file файл - вопрос из файла
//   /q текст, /say текст - напомнить прошлый вопрос и прошлый ответ
// LIMIT=n обрывает ответы после n кусков текста, PRELOAD=1 сразу занимает всю память экспертами, EFFORT=4:1:600 - беречь телефон:
// сколько ядер, засыпать ли без работы, темп видеоядра. CTX=4096 - сколько слов разговора помнить
#include "chat.h"
#include <cstdio>
#include <iostream>

int main(int argc, char ** argv) {
    if (argc < 7) {
        puts("Запуск: talk модель.gguf папка экспертов_МБ видеоядро(0/1) ядра(765432) температура(0.6)");
        return 1;
    }
    Config c;
    c.ctx = getenv("CTX") ? atoi(getenv("CTX")) : 16384;
    c.ring = 2048;
    c.budget = (size_t) atoi(argv[3]) << 20;
    c.gpu = atoi(argv[4]);
    for (const char * p = argv[5]; *p; ++p) {
        c.cores.push_back(*p - 48);
    }
    c.threads = c.cores.size();
    c.io_cores = {0, 1};
    try {
        Model m;
        double t = now_s();
        m.load(argv[1], c);
        Vocab v;
        v.load(m.file);
        Chat chat(m, v);
        if (getenv("PRELOAD")) {
            std::vector<int> all;
            for (int i = 0; i < 3072; ++i) {
                all.push_back(i * 1579 % 3072);
            }
            m.store.preload(all);
        }
        if (const char * e = getenv("EFFORT")) {
            int cores = 0, calm = 0, pace = 0;
            sscanf(e, "%d:%d:%d", &cores, &calm, &pace);
            m.effort({cores, calm != 0, pace});
        }
        Chat::Settings s;
        s.taste.temperature = atof(argv[6]);
        fprintf(stderr, "загрузка %.2f с\n", now_s() - t);
        t = now_s();
        chat.start("", false, argv[2]);
        fprintf(stderr, "начало %.3f с, слов %d\n", now_s() - t, chat.length());
        for (std::string q; std::getline(std::cin, q);) {
            if (q == "/new") {
                chat.start("", s.think, argv[2]);
                continue;
            }
            if (q.rfind("/think", 0) == 0) {
                s.think = q.size() > 7 ? atoi(q.c_str() + 7) : 45;
                continue;
            }
            if (q == "/fast") {
                s.think = 0;
                continue;
            }
            if (q == "/undo") {
                fprintf(stderr, "[отмена: %s, слов %d]\n", chat.undo() ? "да" : "НЕТ", chat.length());
                continue;
            }
            if (q.rfind("/save ", 0) == 0) {
                t = now_s();
                const bool ok = chat.save(q.substr(6));
                fprintf(stderr, "[запись: %s, %.0f мс]\n", ok ? "да" : "НЕТ", (now_s() - t) * 1e3);
                continue;
            }
            if (q.rfind("/load ", 0) == 0) {
                t = now_s();
                const bool ok = chat.load(q.substr(6));
                fprintf(stderr, "[чтение: %s, слов %d, %.0f мс]\n", ok ? "да" : "НЕТ", chat.length(), (now_s() - t) * 1e3);
                continue;
            }
            if (q == "/greedy") {
                s.taste.temperature = 0;
                continue;
            }
            if (q.rfind("/set ", 0) == 0) {
                char name[32];
                double x = 0;
                sscanf(q.c_str() + 5, "%31s %lf", name, &x);
                const std::string n = name;
                Taste & a = s.taste;
                if (n == "temperature") { a.temperature = x; }
                else if (n == "top_k") { a.top_k = x; }
                else if (n == "top_p") { a.top_p = x; }
                else if (n == "min_p") { a.min_p = x; }
                else if (n == "repeat") { a.repeat = x; }
                else if (n == "frequency") { a.frequency = x; }
                else if (n == "presence") { a.presence = x; }
                else if (n == "window") { a.window = x; }
                else if (n == "seed") { a.seed = x; }
                else if (n == "most") { s.most = x; }
                else if (n == "endless") { s.endless = x != 0; }
                else { fprintf(stderr, "[нет такой настройки: %s]\n", name); }
                continue;
            }
            if (q.rfind("/type ", 0) == 0) {
                const std::string x = q.substr(6);
                int calls = 0;
                t = now_s();
                for (size_t i = 1; i <= x.size(); ++i) {
                    if ((x[i] & 0xC0) == 0x80) {
                        continue;
                    }
                    if (x[i - 1] != ' ' && i != x.size()) {
                        continue;
                    }
                    while (chat.draft(x.substr(0, i), s)) {
                        ++calls;
                    }
                    ++calls;
                }
                fprintf(stderr, "[набрано: %.0f мс, вызовов %d, слов %d]\n", (now_s() - t) * 1e3, calls, chat.length());
                continue;
            }
            if (q.rfind("/say ", 0) == 0) {
                chat.add(false, q.substr(5));
                continue;
            }
            if (q.rfind("/q ", 0) == 0) {
                chat.add(true, q.substr(3));
                continue;
            }
            if (q.rfind("/file ", 0) == 0) {
                FILE * f = fopen(q.substr(6).c_str(), "rb");
                std::string b(1 << 20, 0);
                b.resize(fread(b.data(), 1, b.size(), f));
                fclose(f);
                q = b;
            } else {
                printf("\n>>> %s\n", q.c_str());
            }
            int limit = getenv("LIMIT") ? atoi(getenv("LIMIT")) : 1 << 30, n = 0;
            int last = -1;
            m.take_cores();
            const Chat::Result r = chat.ask(q, s, [&](Chat::Kind k, const std::string & x) {
                if (k != last && k != Chat::PROGRESS) {
                    printf(k == Chat::THOUGHT ? "\n[мысли] " : "\n[ответ] ");
                }
                last = k;
                if (k == Chat::PROGRESS) {
                    fprintf(stderr, "прочитано %s%%\n", x.c_str());
                } else {
                    fputs(x.c_str(), stdout);
                    fflush(stdout);
                }
                return ++n < limit;
            });
            static const char * how[] = {"закончил", "остановлен", "нет места", "зациклился", "заданная длина"};
            printf("\n");
            fflush(stdout);
            fprintf(stderr, "[%s: прочитано %d, первое слово через %.2f с, слов %d, %.2f слов/с, всего %d]\n", how[r.end], r.read, r.first, r.words,
                    r.words / r.seconds, chat.length());
        }
    } catch (const std::exception & e) {
        printf("ошибка: %s\n", e.what());
        return 1;
    }
}
