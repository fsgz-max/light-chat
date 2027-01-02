package io.github.fsgzmax.lightchat;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.IBinder;

/** Пока пишется ответ, система не должна замораживать свёрнутое приложение: об этом ей говорит эта служба */
public final class Keeper extends Service {
    private static Keeper live; // служба, которая уже показала уведомление
    private int last;           // номер последнего запуска, о котором она знает

    static void start(Context c) {
        try {
            c.startForegroundService(new Intent(c, Keeper.class));
        } catch (RuntimeException e) { // приложение уже свёрнуто: ответ допишется, когда его откроют
        }
    }

    /** Ответ закончен. Службу, которая ещё только запускается, трогать нельзя: система закрыла бы приложение. Она сама увидит, что писать нечего */
    static void stop() { if (live != null) live.leave(); }

    /** Если за это время службу запустили снова, система по номеру поймёт, что останавливать её рано */
    private void leave() { if (!Engine.get(this).busy()) stopSelf(last); }

    /** Модель ждёт разрешения, а приложение свёрнуто: позвать хозяина. Вызывается при каждой перемене и сама убирает ненужное уведомление */
    static void say(Context c) {
        NotificationManager n = c.getSystemService(NotificationManager.class);
        if (!Engine.get(c).agent.asks() || Engine.get(c).shown()) { n.cancel(2); return; }
        n.createNotificationChannel(new NotificationChannel("ask", "Нужно ваше разрешение", NotificationManager.IMPORTANCE_HIGH));
        PendingIntent open = PendingIntent.getActivity(c, 0, new Intent(c, MainActivity.class), PendingIntent.FLAG_IMMUTABLE);
        n.notify(2, new Notification.Builder(c, "ask").setSmallIcon(R.drawable.note).setContentTitle("Нужно ваше разрешение").setContentText("Модель хочет сделать что-то на телефоне")
                .setContentIntent(open).setAutoCancel(true).build());
    }

    @Override public int onStartCommand(Intent i, int flags, int id) {
        NotificationManager n = getSystemService(NotificationManager.class);
        n.createNotificationChannel(new NotificationChannel("answer", "Ответ пишется", NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class), PendingIntent.FLAG_IMMUTABLE);
        startForeground(1, new Notification.Builder(this, "answer").setSmallIcon(R.drawable.note).setContentTitle("Пишется ответ")
                .setContentIntent(open).setOngoing(true).build(), ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
        live = this;
        last = id;
        leave(); // ответ мог закончиться раньше, чем служба запустилась
        return START_NOT_STICKY;
    }

    /** Приложение смахнули из недавних, пока писался ответ */
    @Override public void onTaskRemoved(Intent i) { Engine.get(this).quit(); }

    @Override public void onDestroy() { if (live == this) live = null; }

    @Override public IBinder onBind(Intent i) { return null; }
}
