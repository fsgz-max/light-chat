package io.github.fsgzmax.lightchat;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.speech.RecognitionListener;
import android.speech.RecognizerIntent;
import android.speech.SpeechRecognizer;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/** Голос: вопрос можно продиктовать, а ответ послушать. Распознаёт и читает сам телефон, без интернета */
final class Voice {
    interface Ear {
        void heard(String text);       // что расслышано на эту минуту; каждый раз целиком
        void ended(String trouble);    // перестал слушать; trouble - почему не вышло, или null
    }

    private static final Locale RU = Locale.forLanguageTag("ru-RU");

    private final Activity a;
    private final Runnable changed;    // начали или кончили читать вслух
    private SpeechRecognizer ears;
    private TextToSpeech mouth;
    private boolean ready;
    private long reads;                // какое сообщение читается, или 0
    private String next;               // что прочесть, когда голос загрузится

    Voice(Activity a, Runnable changed) { this.a = a; this.changed = changed; }

    // ---- диктовка ----

    static boolean hears(Activity a) { return SpeechRecognizer.isOnDeviceRecognitionAvailable(a); }

    boolean listening() { return ears != null; }

    void listen(Ear ear) {
        quiet();
        Intent i = new Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH).putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL, RecognizerIntent.LANGUAGE_MODEL_FREE_FORM)
                .putExtra(RecognizerIntent.EXTRA_LANGUAGE, language()).putExtra(RecognizerIntent.EXTRA_PARTIAL_RESULTS, true)
                .putExtra(RecognizerIntent.EXTRA_ENABLE_FORMATTING, RecognizerIntent.FORMATTING_OPTIMIZE_QUALITY);
        SpeechRecognizer r = ears = SpeechRecognizer.createOnDeviceSpeechRecognizer(a);
        r.setRecognitionListener(new RecognitionListener() {
            @Override public void onPartialResults(Bundle b) { put(b); }
            @Override public void onResults(Bundle b) { put(b); end(null); }
            @Override public void onError(int e) {
                if (e == SpeechRecognizer.ERROR_LANGUAGE_UNAVAILABLE) { r.triggerModelDownload(i); end("Телефон скачивает язык для диктовки. Попробуйте через минуту"); return; }
                end(e == SpeechRecognizer.ERROR_LANGUAGE_NOT_SUPPORTED ? "Диктовать на этом языке телефон без интернета не умеет"
                        : e == SpeechRecognizer.ERROR_NO_MATCH || e == SpeechRecognizer.ERROR_SPEECH_TIMEOUT ? "Ничего не расслышал" : e == SpeechRecognizer.ERROR_INSUFFICIENT_PERMISSIONS ? "Нет доступа к микрофону" : "Диктовка не сработала, ошибка " + e);
            }
            private void put(Bundle b) {
                List<String> s = b.getStringArrayList(SpeechRecognizer.RESULTS_RECOGNITION);
                if (ears == r && s != null && !s.isEmpty() && !s.get(0).isEmpty()) ear.heard(s.get(0));
            }
            private void end(String trouble) {
                if (ears != r) return;
                ears = null;
                r.destroy();
                ear.ended(trouble);
            }
            @Override public void onReadyForSpeech(Bundle b) {}
            @Override public void onBeginningOfSpeech() {}
            @Override public void onRmsChanged(float db) {}
            @Override public void onBufferReceived(byte[] b) {}
            @Override public void onEndOfSpeech() {}
            @Override public void onEvent(int type, Bundle b) {}
        });
        r.startListening(i);
    }

    /** Договорили: то, что уже расслышано, придёт обычным путём */
    void heard() { if (ears != null) ears.stopListening(); }

    private static String language() {
        Locale l = Locale.getDefault();
        return l.getCountry().isEmpty() ? l.getLanguage().equals("ru") ? RU.toLanguageTag() : l.getLanguage() : Locale.forLanguageTag(l.getLanguage() + "-" + l.getCountry()).toLanguageTag();
    }

    // ---- чтение вслух ----

    long reads() { return reads; }

    void read(long id, String text) {
        quiet();
        reads = id;
        changed.run();
        next = plain(text);
        if (ready) speak();
        else if (mouth == null) mouth = new TextToSpeech(a, status -> a.runOnUiThread(() -> {
            ready = status == TextToSpeech.SUCCESS;
            if (!ready) { mouth = null; done("В телефоне нет синтезатора речи"); } else if (next != null) speak();
        }));
    }

    private void speak() {
        String s = next;
        next = null;
        int ru = 0, all = 0;
        for (int i = 0; i < s.length(); i++) if (Character.isLetter(s.charAt(i))) { all++; if (Character.UnicodeBlock.of(s.charAt(i)) == Character.UnicodeBlock.CYRILLIC) ru++; }
        Locale l = ru * 3 >= all ? RU : Locale.US;
        if (mouth.setLanguage(l) < TextToSpeech.LANG_AVAILABLE) { done(l == RU ? "В телефоне нет русского голоса. Его можно скачать в настройках телефона: «Синтез речи»" : "В телефоне нет английского голоса"); return; }
        if (!local(l)) { done("Этот голос работает только через интернет, а ответы телефон не покидают. Выберите другой в настройках телефона"); return; }
        List<String> parts = parts(s);
        if (parts.isEmpty()) { done("Читать нечего"); return; }
        long id = reads;
        mouth.setOnUtteranceProgressListener(new UtteranceProgressListener() {
            @Override public void onStart(String u) {}
            @Override public void onDone(String u) { if (u.equals(id + " " + (parts.size() - 1))) a.runOnUiThread(() -> { if (reads == id) done(null); }); }
            @Override public void onError(String u) { a.runOnUiThread(() -> { if (reads == id) done(null); }); }
        });
        for (int i = 0; i < parts.size(); i++) mouth.speak(parts.get(i), i == 0 ? TextToSpeech.QUEUE_FLUSH : TextToSpeech.QUEUE_ADD, null, id + " " + i);
    }

    /** Голос, которому не нужен интернет: иначе текст ответа ушёл бы на чужой сервер */
    private boolean local(Locale l) {
        android.speech.tts.Voice now = mouth.getVoice();
        if (now == null || !now.isNetworkConnectionRequired()) return true;
        Set<android.speech.tts.Voice> all = mouth.getVoices();
        if (all != null) for (android.speech.tts.Voice v : all)
            if (!v.isNetworkConnectionRequired() && v.getLocale().getLanguage().equals(l.getLanguage()) && !v.getFeatures().contains(TextToSpeech.Engine.KEY_FEATURE_NOT_INSTALLED))
                return mouth.setVoice(v) == TextToSpeech.SUCCESS;
        return false;
    }

    private void done(String trouble) {
        reads = 0;
        next = null;
        if (trouble != null) android.widget.Toast.makeText(a, trouble, android.widget.Toast.LENGTH_LONG).show();
        changed.run();
    }

    /** Замолчать и не слушать */
    void quiet() {
        if (ears != null) { SpeechRecognizer r = ears; ears = null; r.destroy(); }
        if (reads == 0) return;
        if (mouth != null && ready) mouth.stop();
        done(null);
    }

    void close() {
        quiet();
        if (mouth != null) mouth.shutdown();
        mouth = null;
        ready = false;
    }

    /** Ответ без разметки: звёздочки, решётки и код вслух ни к чему */
    static String plain(String s) {
        return s.replaceAll("(?s)```.*?(```|$)", " Дальше код. ").replaceAll("(?m)^\\s*\\|?[\\s:|-]*-{3,}[\\s:|-]*$", "").replaceAll("\\[([^\\]]*)\\]\\([^)]*\\)", "$1")
                .replaceAll("(?m)^\\s*#{1,6}\\s*", "").replaceAll("(?m)^\\s*[*•-]\\s+", "").replaceAll("(?m)^\\s*>\\s?", "").replace("|", ", ").replaceAll("[*`$]|__|~~", "").trim();
    }

    /** Синтезатор принимает не больше четырёх тысяч знаков за раз: режем по строкам и предложениям */
    static List<String> parts(String s) {
        List<String> all = new ArrayList<>();
        StringBuilder now = new StringBuilder();
        for (String x : s.split("(?<=[.!?…])\\s+|\\n+")) {
            for (; x.length() > 3000; x = x.substring(3000)) { if (now.length() > 0) all.add(now.toString()); now.setLength(0); all.add(x.substring(0, 3000)); }
            if (now.length() + x.length() > 600) { all.add(now.toString()); now.setLength(0); }
            if (!x.isBlank()) now.append(x).append('\n');
        }
        if (now.length() > 0) all.add(now.toString());
        all.removeIf(String::isBlank);
        return all;
    }
}
