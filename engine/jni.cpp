// Мост между приложением и движком. Все вызовы, кроме stop, идут из одного потока приложения
#include "chat.h"
#include "wiki.h"
#include <asm/hwcap.h>
#include <jni.h>
#include <sys/auxv.h>

struct Session {
    Model model;
    Vocab vocab;
    std::unique_ptr<Chat> chat;
    Chat::Settings set;
    std::string cache;            // папка для начала разговора и списка нужных экспертов
    std::atomic<bool> stop { false };

    std::string hot() const { return cache + "/experts.bin"; }

    // Кто был нужен в этот раз: при следующем запуске они прочитаются сразу
    void remember() const {
        const std::vector<int> keys = model.store.recent();
        if (keys.empty()) { return; }
        if (FILE * f = fopen(hot().c_str(), "wb")) { fwrite(keys.data(), 4, keys.size(), f); fclose(f); }
    }

    void warm_up() {
        std::vector<int> keys(n2::LAYERS*n2::EXPERTS);
        FILE * f = fopen(hot().c_str(), "rb");
        if (!f) { return; }
        keys.resize(fread(keys.data(), 4, keys.size(), f));
        fclose(f);
        model.store.preload(keys);
    }
};

static std::string text(JNIEnv * env, jbyteArray a) {
    std::string s(a ? env->GetArrayLength(a) : 0, 0);
    if (!s.empty()) { env->GetByteArrayRegion(a, 0, s.size(), (jbyte *) s.data()); }
    return s;
}

static std::string path(JNIEnv * env, jstring j) {
    const char * c = env->GetStringUTFChars(j, nullptr);
    const std::string s = c;
    env->ReleaseStringUTFChars(j, c);
    return s;
}

// Ошибка движка становится исключением приложения
template <typename F> static auto guard(JNIEnv * env, F && f) -> decltype(f()) {
    try {
        return f();
    } catch (const std::exception & e) {
        // сообщение русское, а JNI ждёт особую запись UTF-8: в пределах обычных букв она совпадает с настоящей
        env->ThrowNew(env->FindClass("java/io/IOException"), e.what());
    }
    return decltype(f())();
}

// Без этих команд процессора движок не работает, а приложение закрылось бы без объяснений
static void check_cpu() {
    const unsigned long a = getauxval(AT_HWCAP);
    if (!(a & HWCAP_ASIMDDP) || !(a & HWCAP_ASIMDHP)) {
        throw std::runtime_error("Процессор этого телефона слишком старый для модели: у него нет команд dotprod или fp16");
    }
}

#define FN(type, name) extern "C" JNIEXPORT type JNICALL Java_io_github_fsgzmax_lightchat_Core_##name

FN(jlong, open)(JNIEnv * env, jclass, jstring model, jstring cache, jint ctx, jint megabytes, jintArray cores, jboolean gpu) {
    return guard(env, [&]() -> jlong {
        check_cpu();
        Config c;
        c.ctx      = ctx;
        c.ring     = 2048;
        c.budget   = (size_t) megabytes << 20;
        c.gpu      = gpu;
        c.cores.resize(env->GetArrayLength(cores));
        env->GetIntArrayRegion(cores, 0, c.cores.size(), c.cores.data());
        c.threads  = c.cores.size();
        c.io_cores = { 0, 1 };
        auto s = std::make_unique<Session>();
        s->cache = path(env, cache);
        s->model.load(path(env, model), c);
        s->vocab.load(s->model.file);
        s->chat = std::make_unique<Chat>(s->model, s->vocab);
        s->warm_up();
        return (jlong) s.release();
    });
}

FN(void, close)(JNIEnv *, jclass, jlong h) {
    std::unique_ptr<Session> s((Session *) h);
    s->remember();
}

FN(void, start)(JNIEnv * env, jclass, jlong h, jbyteArray system, jint think, jbyteArray tools) {
    Session & s = *(Session *) h;
    guard(env, [&] { s.model.take_cores(); s.chat->start(text(env, system), think, s.cache, text(env, tools)); });
}

FN(void, add)(JNIEnv * env, jclass, jlong h, jboolean user, jbyteArray t) { ((Session *) h)->chat->add(user, text(env, t)); }

FN(void, step)(JNIEnv * env, jclass, jlong h, jbyteArray name, jbyteArray call, jbyteArray result) {
    ((Session *) h)->chat->step(text(env, name), text(env, call), text(env, result));
}

FN(void, result)(JNIEnv * env, jclass, jlong h, jbyteArray name, jbyteArray t) { ((Session *) h)->chat->result(text(env, name), text(env, t)); }

// Как писать следующие ответы (что значит каждое число, сказано в chat.h и pick.h)
FN(void, tune)(JNIEnv *, jclass, jlong h, jfloat temperature, jint top_k, jfloat top_p, jfloat min_p,
               jfloat repeat, jfloat frequency, jfloat presence, jint window, jlong seed, jint most, jboolean endless) {
    Chat::Settings & s = ((Session *) h)->set;
    s.taste   = { temperature, top_k, top_p, min_p, repeat, frequency, presence, window, (uint64_t) seed };
    s.most    = most;
    s.endless = endless;
}

// Ответ: { чем кончилось, прочитано слов, написано слов, мс до первого слова, мс на ответ }. Без вопроса - продолжить после вызова инструментов
FN(jintArray, ask)(JNIEnv * env, jclass, jlong h, jbyteArray question, jint think, jbyteArray now, jbyteArray tool, jobject sink) {
    Session & s = *(Session *) h;
    const jmethodID put = env->GetMethodID(env->GetObjectClass(sink), "put", "(I[B)V");
    return guard(env, [&]() -> jintArray {
        s.stop = false;
        s.model.take_cores();
        s.set.think = think;
        s.set.now = text(env, now);
        s.set.quick = tool;
        s.set.tool = text(env, tool);
        const Chat::Listener on = [&](Chat::Kind kind, const std::string & t) {
            jbyteArray a = env->NewByteArray(t.size());
            env->SetByteArrayRegion(a, 0, t.size(), (const jbyte *) t.data());
            env->CallVoidMethod(sink, put, (jint) kind, a);
            env->DeleteLocalRef(a);
            return !s.stop && !env->ExceptionCheck();
        };
        const Chat::Result r = question ? s.chat->ask(text(env, question), s.set, on) : s.chat->proceed(s.set, on);
        const jint v[5] = { r.end, r.read, r.words, (jint) (r.first*1000), (jint) (r.seconds*1000) };
        jintArray out = env->NewIntArray(5);
        env->SetIntArrayRegion(out, 0, 5, v);
        return out;
    });
}

// Прочитать начало вопроса, который ещё набирают. true - осталось что читать
FN(jboolean, draft)(JNIEnv * env, jclass, jlong h, jbyteArray t, jint think, jbyteArray now) {
    Session & s = *(Session *) h;
    return guard(env, [&]() -> jboolean {
        s.model.take_cores();
        s.set.think = think;
        s.set.now = text(env, now);
        return s.chat->draft(text(env, t), s.set);
    });
}

// Сколько сил тратить: ядер (0 - все), засыпать ли без работы, темп видеоядра в микросекундах (0 - как можно быстрее). Можно менять посреди ответа
FN(void, effort)(JNIEnv *, jclass, jlong h, jint cores, jboolean calm, jint pace) { ((Session *) h)->model.effort({ cores, (bool) calm, pace }); }

FN(void, stop)(JNIEnv *, jclass, jlong h) { ((Session *) h)->stop = true; }
FN(jboolean, undo)(JNIEnv *, jclass, jlong h) { return ((Session *) h)->chat->undo(); }
FN(jint, length)(JNIEnv *, jclass, jlong h) { return ((Session *) h)->chat->length(); }
FN(jboolean, save)(JNIEnv * env, jclass, jlong h, jstring file) { return ((Session *) h)->chat->save(path(env, file)); }
FN(jboolean, load)(JNIEnv * env, jclass, jlong h, jstring file) { return ((Session *) h)->chat->load(path(env, file)); }
FN(jstring, gpu)(JNIEnv * env, jclass, jlong h) { return env->NewStringUTF(((Session *) h)->model.gpu_name().c_str()); }

// ---- Википедия: файл открывает и закрывает приложение ----

static jbyteArray bytes(JNIEnv * env, const std::string & s) {
    jbyteArray a = env->NewByteArray(s.size());
    if (a) { env->SetByteArrayRegion(a, 0, s.size(), (const jbyte *) s.data()); }
    return a;
}

FN(jbyteArray, find)(JNIEnv * env, jclass, jint fd, jbyteArray query, jint most) {
    return guard(env, [&] { return bytes(env, Wiki(fd).find(text(env, query), most)); });
}

FN(jbyteArray, about)(JNIEnv * env, jclass, jint fd) {
    return guard(env, [&] {
        const Wiki w(fd);
        return bytes(env, w.language + "\n" + w.date + "\n" + std::to_string(w.articles) + "\n" + w.title);
    });
}
