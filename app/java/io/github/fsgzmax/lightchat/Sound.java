package io.github.fsgzmax.lightchat;

import android.content.Context;
import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.MediaCodec;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import android.media.MediaRecorder;
import android.net.Uri;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Звук для модели: одна дорожка, 16 кГц, не длиннее полуминуты. Записывается с микрофона или берётся из файла */
final class Sound {
    static final int MOST = 30;                  // секунд: длиннее модель не слушает
    private static final int RATE = 16000;

    private final ByteArrayOutputStream pcm = new ByteArrayOutputStream();
    private volatile boolean going = true;
    private Thread thread;

    /** Начать запись. full вызывается из её потока, если время вышло */
    void start(Runnable full) throws IOException {
        int size = Math.max(AudioRecord.getMinBufferSize(RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT), RATE / 2);
        AudioRecord r;
        try {
            r = new AudioRecord(MediaRecorder.AudioSource.MIC, RATE, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT, size);
            if (r.getState() != AudioRecord.STATE_INITIALIZED) throw new IOException("Микрофон занят другим приложением");
            r.startRecording();
        } catch (SecurityException | IllegalStateException e) {
            throw new IOException("Микрофон недоступен");
        }
        thread = new Thread(() -> {
            byte[] b = new byte[RATE / 5];
            while (going && pcm.size() < MOST * RATE * 2) {
                int n = r.read(b, 0, b.length);
                if (n <= 0) break;
                pcm.write(b, 0, n);
            }
            r.stop();
            r.release();
            if (going) full.run();
        }, "record");
        thread.start();
    }

    /** Закончить и получить запись; null - она слишком короткая */
    byte[] stop() {
        going = false;
        try { thread.join(1000); } catch (InterruptedException ignored) { }
        byte[] b = pcm.toByteArray();
        return b.length < RATE ? null : wav(b); // полсекунды
    }

    static int seconds(byte[] wav) { return Math.max(1, Math.round((wav.length - 44) / (RATE * 2f))); }

    private static byte[] wav(byte[] pcm) {
        ByteBuffer b = ByteBuffer.allocate(44 + pcm.length).order(ByteOrder.LITTLE_ENDIAN);
        b.put("RIFF".getBytes()).putInt(36 + pcm.length).put("WAVEfmt ".getBytes()).putInt(16).putShort((short) 1).putShort((short) 1).putInt(RATE).putInt(RATE * 2).putShort((short) 2).putShort((short) 16);
        return b.put("data".getBytes()).putInt(pcm.length).put(pcm).array();
    }

    /** Первые полминуты из любого файла, который умеет открывать телефон: музыка, диктофон, голосовое сообщение */
    static byte[] read(Context c, Uri from) throws IOException {
        MediaExtractor in = new MediaExtractor();
        MediaCodec codec = null;
        try {
            in.setDataSource(c, from, null);
            MediaFormat f = null;
            for (int i = 0; i < in.getTrackCount() && f == null; i++) {
                String type = in.getTrackFormat(i).getString(MediaFormat.KEY_MIME);
                if (type != null && type.startsWith("audio/")) { f = in.getTrackFormat(i); in.selectTrack(i); }
            }
            if (f == null) throw new IOException("В файле нет звука");
            codec = MediaCodec.createDecoderByType(f.getString(MediaFormat.KEY_MIME));
            codec.configure(f, null, null, 0);
            codec.start();
            int rate = f.getInteger(MediaFormat.KEY_SAMPLE_RATE), ways = f.getInteger(MediaFormat.KEY_CHANNEL_COUNT);
            boolean floats = false, fed = false;
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
            double at = 0;       // до какого места исходного звука дошли, в его отсчётах
            long past = 0;       // сколько отсчётов было в прошлых кусках
            for (int idle = 0; out.size() < MOST * RATE * 2 && idle < 500; idle++) {
                int i = fed ? -1 : codec.dequeueInputBuffer(10_000);
                if (i >= 0) {
                    int n = in.readSampleData(codec.getInputBuffer(i), 0);
                    fed = n < 0;
                    codec.queueInputBuffer(i, 0, Math.max(0, n), fed ? 0 : in.getSampleTime(), fed ? MediaCodec.BUFFER_FLAG_END_OF_STREAM : 0);
                    in.advance();
                }
                int o = codec.dequeueOutputBuffer(info, 10_000);
                if (o == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    MediaFormat g = codec.getOutputFormat();
                    rate = g.getInteger(MediaFormat.KEY_SAMPLE_RATE);
                    ways = g.getInteger(MediaFormat.KEY_CHANNEL_COUNT);
                    floats = g.getInteger(MediaFormat.KEY_PCM_ENCODING, AudioFormat.ENCODING_PCM_16BIT) == AudioFormat.ENCODING_PCM_FLOAT;
                }
                if (o < 0) continue;
                idle = 0;
                ByteBuffer b = codec.getOutputBuffer(o).order(ByteOrder.LITTLE_ENDIAN);
                int wide = (floats ? 4 : 2) * ways, count = info.size / wide;
                double step = (double) rate / RATE;
                for (; at < past + count; at += step) { // каждый новый отсчёт - среднее исходных, которые на него пришлись
                    int k = (int) (at - past), to = Math.min(count, Math.max(k + 1, (int) (at + step - past)));
                    float sum = 0;
                    for (int x = k; x < to; x++) for (int w = 0; w < ways; w++) sum += floats ? b.getFloat(info.offset + x * wide + w * 4) * 32767 : b.getShort(info.offset + x * wide + w * 2);
                    int v = Math.round(Math.max(-32768, Math.min(32767, sum / (ways * (to - k)))));
                    out.write(v);
                    out.write(v >> 8);
                }
                past += count;
                codec.releaseOutputBuffer(o, false);
                if ((info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) break;
            }
            if (out.size() < RATE) throw new IOException("Запись слишком короткая");
            return wav(out.toByteArray());
        } catch (RuntimeException e) {
            throw new IOException("Телефон не смог открыть этот звук");
        } finally {
            if (codec != null) codec.release();
            in.release();
        }
    }
}
