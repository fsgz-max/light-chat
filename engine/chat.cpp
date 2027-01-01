#include "chat.h"
#include <algorithm>
#include <cstdio>
#include <random>

static constexpr int RESERVE = 64; // столько слов разговора оставляем на ответ, иначе вопрос не берём
static constexpr int AHEAD = 900, SIP = 64; // сколько слов недописанного вопроса читать заранее (больше нельзя будет отменить) и сколько за раз

static uint64_t dice() {
    std::random_device d;
    return (uint64_t) d() << 32 | d();
}

Chat::Chat(Model & model, const Vocab & vocab) : m(model), v(vocab), picker(dice()) {}

// ---- сборка разговора ----

void Chat::say(int32_t who, const std::string & text) {
    todo.push_back(who);
    todo.push_back(Vocab::TEXT);
    v.encode(text, todo);
    todo.push_back(Vocab::END);
}

void Chat::effort(int think) {
    if (mode == think) { return; }
    char s[40];
    snprintf(s, sizeof(s), "Thinking effort level: %.2g", think/100.0);
    say(Vocab::SYSTEM, s);
    mode = think;
}

void Chat::start(const std::string & system, int think, const std::string & cache, const std::string & tools) {
    static const std::string who = "You are Neutrino-2, an AI assistant by Fermion Research.";
    m.clear();
    todo.clear();
    mode = -1;
    mark = {};
    base = {};
    if (!tools.empty()) {
        todo.push_back(Vocab::SYSTEM);
        v.encode("tool_declare", todo);
        todo.push_back(Vocab::TOOLS);
        v.encode(tools, todo);
        todo.push_back(Vocab::END);
    }
    say(Vocab::SYSTEM, system.empty() ? who : who + "\n\n" + system);
    effort(think);
    if (cache.empty()) { return; }
    uint64_t h = 1469598103934665603u;
    for (int32_t id : todo) { h = (h ^ (uint32_t) id)*1099511628211u; }
    char name[40];
    snprintf(name, sizeof(name), "/start-%016llx.kv", (unsigned long long) h);
    std::vector<int32_t> note;
    const bool known = m.restore(cache + name, note);
    if (!known) { m.eval(todo.data(), todo.size(), false); }
    todo.clear();
    m.pin(); // указания не забываются, каким бы длинным ни стал разговор
    if (!known) { m.save(cache + name, {}); }
}

void Chat::add(bool user, const std::string & text) {
    if (user) { say(Vocab::USER, text); return; }
    say(Vocab::MODEL, text);
    todo.push_back(Vocab::STOP);
}

void Chat::result(const std::string & name, const std::string & text) {
    todo.push_back(Vocab::TOOL);
    v.encode(name, todo);
    todo.push_back(Vocab::TEXT);
    v.encode(text, todo);
    todo.push_back(Vocab::END);
}

void Chat::step(const std::string & name, const std::string & call, const std::string & text) {
    todo.push_back(Vocab::MODEL);
    v.encode(name, todo);
    todo.push_back(Vocab::CALL);
    v.encode(call, todo);
    todo.push_back(Vocab::END);
    todo.push_back(Vocab::STOP);
    result(name, text);
}

bool Chat::back(const Mark & to) {
    if (to.length < 0 || !m.rewind(to.length, to.conv)) { return false; }
    todo = to.todo;
    mode = to.mode;
    return true;
}

bool Chat::undo() {
    if (!back(mark)) { return false; }
    mark = {};
    base = {};
    return true;
}

void Chat::forget() {
    back(base);
    base = {};
}

bool Chat::save(const std::string & file) {
    forget();
    std::vector<int32_t> note = { mode };
    note.insert(note.end(), todo.begin(), todo.end());
    return m.save(file, note);
}

bool Chat::load(const std::string & file) {
    std::vector<int32_t> note;
    mark = {};
    base = {};
    todo.clear();
    mode = -1;
    if (!m.restore(file, note) || note.empty()) { m.clear(); return false; }
    mode = note[0] == 1 ? 45 : note[0]; // версия 1.0 записывала 0 или 1
    todo.assign(note.begin() + 1, note.end());
    return true;
}

// ---- вопрос ----

// Вопрос словами модели, считая от места from. Недописанный - без конца
std::vector<int32_t> Chat::question(const Mark & from, const std::string & text, const Settings & s, bool whole) {
    const int was = mode;
    std::vector<int32_t> out = from.todo;
    std::swap(out, todo);
    mode = from.mode;
    effort(s.think);
    if (!s.now.empty()) { say(Vocab::SYSTEM, s.now); }
    todo.push_back(Vocab::USER);
    todo.push_back(Vocab::TEXT);
    v.encode(text, todo);
    if (whole) {
        todo.push_back(Vocab::END);
        // с инструментами модель сама решает, отвечать или действовать, и сперва коротко думает: иначе говорит, что сделала, а сама не делает
        if (!s.now.empty()) { todo.push_back(Vocab::MODEL); } else if (!s.think) { todo.push_back(Vocab::MODEL); todo.push_back(Vocab::TEXT); }
    }
    std::swap(out, todo);
    mode = was;
    return out;
}

static bool begins(const std::vector<int32_t> & a, const std::vector<int32_t> & with) {
    return a.size() >= with.size() && std::equal(with.begin(), with.end(), a.begin());
}

int Chat::room(const Settings & s) const { return m.limit() - (s.endless ? m.kept() : m.length()); }

// Перечитываем разговор, который весь в память уже не поместится: читать то, что сразу забудется, незачем.
// Начинаем с того вопроса, от которого до конца останется не больше most слов
void Chat::shorten(int most) {
    if ((int) todo.size() <= most) { return; }
    auto from = std::find(todo.end() - most, todo.end(), (int32_t) Vocab::USER);
    if (from == todo.end()) { // последний ответ сам длиннее: остаётся его конец
        from = todo.end() - most;
        from[0] = Vocab::MODEL;
        from[1] = Vocab::TEXT;
    }
    todo.erase(todo.begin(), from);
}

bool Chat::draft(const std::string & text, const Settings & s) {
    if (base.length < 0) {
        if (s.endless && (int) todo.size() + AHEAD > room(s)) { shorten(room(s)/2); }
        if (todo.size() > 8) { // разговор приходится перечитывать: сначала он сам
            const int k = std::min<int>(SIP, todo.size());
            if ((int) todo.size() + RESERVE > room(s)) { return false; }
            m.eval(todo.data(), k, false);
            todo.erase(todo.begin(), todo.begin() + k);
            return true;
        }
        base = here();
        ahead.clear();
    }
    // последнее слово ещё могут дописать или исправить
    size_t n = text.find_last_of(" \n");
    while (n != std::string::npos && n > 0 && (text[n - 1] == ' ' || text[n - 1] == '\n')) { --n; }
    const std::vector<int32_t> want = question(base, n == std::string::npos ? "" : text.substr(0, n), s, false);
    if (!begins(want, ahead)) {
        if (begins(ahead, want)) { return false; } // стёрли последние слова: возможно, наберут их снова
        if (!m.rewind(base.length, base.conv)) { return false; }
        ahead.clear();
    }
    const int left = std::min<int>(want.size(), AHEAD) - (int) ahead.size(), k = std::min(left, SIP);
    if (k <= 0 || left + RESERVE > room(s)) { return false; }
    m.eval(want.data() + ahead.size(), k, false);
    ahead.insert(ahead.end(), want.begin() + ahead.size(), want.begin() + ahead.size() + k);
    return left > k;
}

// ---- ответ ----

// Порциями: чтение длинного разговора можно остановить и видно, сколько осталось
const float * Chat::read(const Listener & on, bool & go) {
    const int n = todo.size(), step = 256;
    const float * l = nullptr;
    int i = 0;
    for (; i < n && go; i += step) {
        const int k = std::min(step, n - i);
        l = m.eval(todo.data() + i, k, i + k == n);
        if (n > step) { go = on(PROGRESS, std::to_string((i + k)*100/n)); }
    }
    todo.erase(todo.begin(), todo.begin() + std::min(i, n));
    return go ? l : nullptr;
}

// Хвост ответа повторяет сам себя: один и тот же отрывок до 60 слов не меньше четырёх раз подряд, всего от 160 слов
static bool looping(const std::vector<int32_t> & w) {
    const int n = w.size();
    for (int p = 1; p <= 60; ++p) {
        const int need = std::max(160, 4*p);
        if (n < need + p) { continue; }
        int same = 0;
        while (same < need && w[n - 1 - same] == w[n - 1 - same - p]) { ++same; }
        if (same == need) { return true; }
    }
    return false;
}

// Сколько байт в начале строки составляют целые знаки: последний может быть ещё не дописан
static size_t whole(const std::string & s) {
    const size_t n = s.size();
    for (size_t k = 1; k <= 3 && k <= n; ++k) {
        const uint8_t c = s[n - k];
        if ((c & 0xC0) == 0x80) { continue; }
        const size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        return len > k ? n - k : n;
    }
    return n;
}

// Сколько слов позволить размышлениям. Одних уровней мало: над трудным вопросом модель и на низшем может думать десять минут.
// Но и ответу должно остаться место: не меньше половины памяти разговора
static int patience(int think, int left) { return std::min(think <= 20 ? 500 : think <= 45 ? 4000 : 8000, left/2); }

Chat::Result Chat::ask(const std::string & text, const Settings & s, const Listener & on) {
    Result r;
    const bool fresh = base.length < 0;
    if (fresh) { base = here(); ahead.clear(); }
    std::vector<int32_t> want = question(base, text, s, true);
    if (fresh && s.endless && (int) want.size() + RESERVE > room(s)) {
        shorten(room(s)/2);
        base.todo = todo;
        want = question(base, text, s, true);
    }
    r.read = want.size();
    if (r.read + RESERVE > m.limit() - (s.endless ? m.kept() : base.length)) {
        forget();
        r.end = FULL;
        return r;
    }
    if (begins(want, ahead)) { // начало вопроса уже прочитано, пока его набирали
        want.erase(want.begin(), want.begin() + ahead.size());
    } else {
        m.rewind(base.length, base.conv);
    }
    todo = std::move(want);
    mode = s.think;
    mark = std::move(base);
    base = {};
    return speak(s, on, r.read);
}

Chat::Result Chat::proceed(const Settings & s, const Listener & on) {
    todo.push_back(Vocab::MODEL);
    if ((int) todo.size() + RESERVE > m.limit() - (s.endless ? m.kept() : m.length())) {
        Result r;
        r.end = FULL;
        return r;
    }
    const Result r = speak(s, on, todo.size(), true);
    if (r.end == STOPPED && !r.words) { todo.insert(todo.end(), { Vocab::TEXT, Vocab::END, Vocab::STOP }); } // не начатое сообщение тоже нужно закончить
    return r;
}

// Без размышлений модель с инструментами теряется: рассуждает прямо в ответе и вызывает их невпопад. Поэтому мысль начинаем за неё,
// а она лишь отвечает, да или нет. Это почти ничего не стоит, и уверена она в этом ответе гораздо больше, чем в первом слове без мысли
static const char * const SEARCH = "Should I look this up in Wikipedia?", * const ENOUGH = "Do these excerpts answer the question?";

// l - чем модель продолжит мысль. Дописать в todo её ответ и начало сообщения: вызов поиска или текст
Chat::Kind Chat::decide(const float * l, const std::string & tool, bool again) {
    std::vector<int32_t> yes, no;
    v.encode(" Yes", yes);
    v.encode(" No", no);
    const bool agree = l[yes[0]] > l[no[0]], look = agree != again;
    todo.push_back(agree ? yes[0] : no[0]);
    todo.push_back(Vocab::END);
    todo.push_back(Vocab::MODEL);
    if (look) { v.encode(tool, todo); }
    todo.push_back(look ? Vocab::CALL : Vocab::TEXT);
    return look ? CALL : ANSWER;
}

// Прочесть накопленное и говорить, пока модель не закончит. asked - сколько слов из накопленного забыть нельзя; again - поиск уже что-то вернул
Chat::Result Chat::speak(const Settings & s, const Listener & on, int asked, bool again) {
    Result r;
    r.read = asked;
    const double t0 = now_s();
    const bool quick = s.quick && !s.now.empty(), choose = quick && !s.tool.empty();
    const size_t before = todo.size();
    if (choose) { todo.push_back(Vocab::THINK); v.encode(again ? ENOUGH : SEARCH, todo); } else if (quick) { todo.push_back(Vocab::TEXT); }
    const size_t mine = todo.size() - before;
    bool go = true;
    const float * l = read(on, go);
    if (!l) { // остановили ещё на чтении: вопрос останется в разговоре без ответа
        if (todo.size() >= mine) { todo.resize(todo.size() - mine); } else { todo = { Vocab::END, Vocab::MODEL }; }
        r.end = STOPPED;
        return r;
    }
    Kind kind = ANSWER;
    if (choose) { kind = decide(l, s.tool, again); l = m.eval(todo.data(), todo.size(), true); todo.clear(); }
    r.first = now_s() - t0;

    const double t1 = now_s();
    bool head = !s.now.empty() && !quick; // идёт заголовок сообщения - имя инструмента: оно повторится в самом вызове
    int tired = 0;
    std::string piece;
    std::vector<int32_t> words;
    // Сколько слов поместится в ответ. Начало разговора забыть можно, а вопрос, на который отвечаем, - нет
    const int left = room(s) - (s.endless ? r.read : 0), enough = patience(s.think, left);
    picker.begin(s.taste);
    m.more = true;
    const auto flush = [&](bool all) {
        const size_t n = all ? piece.size() : whole(piece);
        if (!n) { return true; }
        const bool ok = on(kind, piece.substr(0, n));
        piece.erase(0, n);
        return ok;
    };
    while (true) {
        const int32_t id = picker.pick(l, n2::VOCAB, s.taste, words);
        if (id == Vocab::STOP) { todo = { id }; break; }
        ++r.words;
        if (id >= Vocab::WORDS) { // служебный знак: началась или кончилась часть ответа
            go = flush(true);
            const Kind was = kind;
            if (id == Vocab::END && was == CALL && !head) { go = go && on(CALL, "\n"); }
            if (id == Vocab::THINK) { kind = THOUGHT; } else if (id == Vocab::TEXT) { kind = ANSWER; } else if (id == Vocab::CALL) { kind = CALL; }
            head = id == Vocab::MODEL;
            if (kind != was) { words.clear(); } // ответ волен повторять слова размышлений
        } else if (!head) {
            v.append(id, piece);
            words.push_back(id);
            go = flush(false);
        }
        const bool loop = words.size() % 16 == 0 && looping(words);
        if (go && kind == THOUGHT && !(tired && !s.now.empty()) && (loop || (int) words.size() >= enough) && left - r.words > 100) {
            // Хватит думать или мысль пошла по кругу: просим подвести итог теми же словами, что и программа создателей модели
            piece.resize(whole(piece));
            piece += "…";
            go = flush(true);
            if (go) {
                std::vector<int32_t> sum = { id };
                v.encode("\n\nTime to summarize and give the final answer.", sum);
                sum.insert(sum.end(), { Vocab::END, Vocab::MODEL });
                head = !s.now.empty(); // с инструментами ответом может быть и вызов
                if (!head) { sum.push_back(Vocab::TEXT); }
                l = m.eval(sum.data(), sum.size(), true);
                kind = ANSWER;
                words.clear();
                ++tired;
                continue;
            }
        }
        if (!go)                                                { r.end = STOPPED; }
        else if (r.words + 20 > left)                           { r.end = FULL; } // ещё место для просьбы подвести итог и для конца сообщения
        else if (loop || (tired && kind == THOUGHT && (int) words.size() >= enough)) { r.end = LOOP; }
        else if (s.most && kind == ANSWER && (int) words.size() >= s.most) { r.end = LONG; }
        if (r.end != DONE || (quick && id == Vocab::END)) { // обрываем сами: дописываем конец сообщения, чтобы следующий вопрос начался правильно
            todo = { id };
            if (id != Vocab::END) { todo.push_back(Vocab::END); }
            todo.push_back(Vocab::STOP);
            break;
        }
        l = m.eval(&id, 1, true);
    }
    flush(true);
    m.more = false;
    m.rest_gpu();
    r.seconds = now_s() - t1;
    return r;
}
