package io.github.fsgzmax.lightchat;

import java.io.IOException;

/** Движок на C++ (engine/jni.cpp). Всё, кроме stop и effort, вызывается из потока {@link Engine} */
final class Core {
    static { System.loadLibrary("engine"); }

    /** Куда движок отдаёт куски текста. Вызывается из потока движка */
    interface Sink { void put(int kind, byte[] text); }
    static final int ANSWER = 0, THOUGHT = 1, PROGRESS = 2, CALL = 3; // CALL - модель вызывает инструменты: JSON, каждый вызов на своей строке
    static final int DONE = 0, STOPPED = 1, FULL = 2, LOOP = 3, LONG = 4;

    static native long open(String model, String cache, int ctx, int megabytes, int[] cores, boolean gpu) throws IOException;
    static native void close(long h);
    /** Новый разговор. think - сколько размышлять перед ответом, в сотых: 0 - отвечать сразу, уровни модели - 20, 45 и 80.
     * tools - описание инструментов в JSON или null */
    static native void start(long h, byte[] system, int think, byte[] tools) throws IOException;
    /** Напомнить прошлое сообщение */
    static native void add(long h, boolean user, byte[] text);
    /** Напомнить прошлый вызов инструмента и что он вернул */
    static native void step(long h, byte[] name, byte[] call, byte[] result);
    /** Что вернул инструмент, который модель только что вызвала. После этого - ask без вопроса */
    static native void result(long h, byte[] name, byte[] text);
    /** Как писать следующие ответы. Что значит каждое число, сказано в {@link Knob} и {@link Tuning}; endless - забывать начало, когда память кончится */
    static native void tune(long h, float temperature, int topK, float topP, float minP, float repeat, float frequency, float presence, int window, long seed, int most, boolean endless);
    /** { чем кончилось, прочитано слов, написано слов, мс до первого слова, мс на ответ }. question null - продолжить после вызова инструментов;
     * now - который час: это говорят модели, если у неё есть инструменты, иначе null; tool - не размышлять, а сразу вызвать этот инструмент или отвечать
     * (пустое имя - только отвечать), null - модель решает сама */
    static native int[] ask(long h, byte[] question, int think, byte[] now, byte[] tool, Sink sink) throws IOException;
    static native void stop(long h);
    /** Сколько сил тратить: ядер (0 - все), засыпать ли им без работы, темп видеоядра в микросекундах (0 - как можно быстрее). Можно менять посреди ответа */
    static native void effort(long h, int cores, boolean calm, int pace);
    /** Прочитать начало вопроса, который ещё набирают. true - осталось что читать */
    static native boolean draft(long h, byte[] text, int think, byte[] now) throws IOException;
    /** Забыть последний вопрос вместе с ответом. false - уже нельзя, разговор нужно читать заново */
    static native boolean undo(long h);
    static native int length(long h);
    static native boolean save(long h, String file);
    static native boolean load(long h, String file);
    static native String gpu(long h);

    // Википедия. Модель для этого не нужна, вызывать можно из любого потока
    /** Отрывки из статей файла, открытого под номером fd, вместе не длиннее most байт; пусто - ничего не нашлось */
    static native byte[] find(int fd, byte[] query, int most) throws IOException;
    /** Что это за файл: язык, дата, число статей и название, каждое на своей строке */
    static native byte[] about(int fd) throws IOException;

    private Core() {}
}
