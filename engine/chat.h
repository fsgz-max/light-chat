// Разговор с моделью: собирает из сообщений слова для неё, а из её слов - текст ответа
#pragma once
#include "model.h"
#include "pick.h"
#include "vocab.h"
#include <functional>

class Chat {
public:
    enum Kind { ANSWER, THOUGHT, PROGRESS, CALL }; // PROGRESS: text - сколько процентов прочитано; CALL: вызовы инструментов в JSON, каждый на своей строке
    enum End  { DONE, STOPPED, FULL, LOOP, LONG }; // сам закончил; остановили; кончилась память разговора; зациклился; дошёл до заданной длины
    struct Settings {
        int   think   = 0;    // сколько размышлять перед ответом, в сотых: 0 - отвечать сразу; уровни создателей модели - 20, 45 и 80, у каждого свой предел
        int   most    = 0;    // самый длинный ответ, слов; 0 - любой
        std::string now;      // не пусто - в разговоре есть инструменты, и перед вопросом модели говорят это: который час
        bool  quick = false;  // с инструментами: не размышлять, а сразу вызвать tool или отвечать. Без инструментов об этом говорит think = 0
        std::string tool;     // для quick: имя поиска; пусто - больше не искать, только отвечать
        bool  endless = true; // когда память разговора кончится, забывать его начало; иначе остановиться
        Taste taste;          // как выбирать слова
    };
    struct Result   { End end = DONE; int read = 0, words = 0; double first = 0, seconds = 0; }; // first - секунд до первого слова
    // Получает текст целыми знаками UTF-8. Вернуть false - остановить
    using Listener = std::function<bool(Kind kind, const std::string & text)>;

    Chat(Model & model, const Vocab & vocab);

    // Новый разговор. Начало у всех разговоров одно и то же: прочитанное однажды берётся из файла в папке cache
    // tools - описание инструментов в JSON, если они есть
    void start(const std::string & system, int think, const std::string & cache, const std::string & tools = "");
    // Прошлое сообщение: для разговоров, чьё состояние не сохранилось
    void add(bool user, const std::string & text);
    // Прошлый вызов инструмента и что он вернул
    void step(const std::string & name, const std::string & call, const std::string & result);
    Result ask(const std::string & question, const Settings & s, const Listener & on);
    // Ответ кончился вызовом инструментов: сказать, что вернул каждый, и продолжить
    void result(const std::string & name, const std::string & text);
    Result proceed(const Settings & s, const Listener & on);
    // Вопрос ещё набирают: прочитать его готовое начало, чтобы после отправки ответ пошёл почти сразу.
    // За один вызов читает немного; true - осталось что читать
    bool draft(const std::string & text, const Settings & s);
    bool undo();              // забыть последний вопрос и ответ на него
    bool save(const std::string & file);
    bool load(const std::string & file);
    int  length() const { return m.length() + (int) todo.size(); }

private:
    Model       & m;
    const Vocab & v;
    std::vector<int32_t> todo;  // что модель ещё не прочла
    int  mode = -1;             // какой уровень размышлений ей назван последним
    struct Mark { int length = -1, mode = -1; std::vector<int32_t> todo; std::vector<float> conv; }; // место разговора, куда можно вернуться
    Mark mark;                  // перед последним вопросом
    Mark base;                  // перед вопросом, который набирают
    std::vector<int32_t> ahead; // что от него уже прочитано
    Picker picker;

    void    say(int32_t who, const std::string & text);
    void    effort(int think);
    Mark    here() const { return { m.length(), mode, todo, m.conv_state() }; }
    bool    back(const Mark & to);
    std::vector<int32_t> question(const Mark & from, const std::string & text, const Settings & s, bool whole);
    Result  speak(const Settings & s, const Listener & on, int asked, bool again = false);
    Kind    decide(const float * l, const std::string & tool, bool again);
    void    forget();           // забыть недописанный вопрос
    int     room(const Settings & s) const; // сколько слов ещё можно прочесть и написать
    void    shorten(int most);
    const float * read(const Listener & on, bool & go); // прочесть накопленное
};
