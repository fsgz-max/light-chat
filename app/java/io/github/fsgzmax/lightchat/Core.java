package io.github.fsgzmax.lightchat;

import java.io.IOException;

/** Движок на C++ (engine/jni.cpp). Всё, кроме stop, вызывается из потока {@link Engine} */
final class Core {
    static { System.loadLibrary("engine"); }

    /** Куда движок отдаёт куски текста. Вызывается из потока движка */
    interface Sink { void put(int kind, byte[] text); }
    static final int ANSWER = 0, THOUGHT = 1, PROGRESS = 2;
    static final int DONE = 0, STOPPED = 1, FULL = 2, LOOP = 3;

    static native long open(String model, String cache, int ctx, int megabytes, int[] cores, boolean gpu) throws IOException;
    static native void close(long h);
    /** Новый разговор */
    static native void start(long h, byte[] system, boolean think) throws IOException;
    /** Напомнить прошлое сообщение */
    static native void add(long h, boolean user, byte[] text);
    /** { чем кончилось, прочитано слов, написано слов, мс до первого слова, мс на ответ } */
    static native int[] ask(long h, byte[] question, boolean think, float temperature, Sink sink) throws IOException;
    static native void stop(long h);
    /** Беречь энергию: ответ чуть медленнее, но телефон греется меньше. Можно менять посреди ответа */
    static native void calm(long h, boolean on);
    /** Прочитать начало вопроса, который ещё набирают. true - осталось что читать */
    static native boolean draft(long h, byte[] text, boolean think) throws IOException;
    /** Забыть последний вопрос вместе с ответом. false - уже нельзя, разговор нужно читать заново */
    static native boolean undo(long h);
    static native int length(long h);
    static native boolean save(long h, String file);
    static native boolean load(long h, String file);
    static native String gpu(long h);

    private Core() {}
}
