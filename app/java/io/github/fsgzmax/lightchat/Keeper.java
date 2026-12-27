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
    static void start(Context c) {
        try {
            c.startForegroundService(new Intent(c, Keeper.class));
        } catch (RuntimeException e) { // приложение уже свёрнуто: ответ допишется, когда его откроют
        }
    }

    static void stop(Context c) { c.stopService(new Intent(c, Keeper.class)); }

    @Override public int onStartCommand(Intent i, int flags, int id) {
        NotificationManager n = getSystemService(NotificationManager.class);
        n.createNotificationChannel(new NotificationChannel("answer", "Ответ пишется", NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class), PendingIntent.FLAG_IMMUTABLE);
        startForeground(1, new Notification.Builder(this, "answer").setSmallIcon(R.drawable.note).setContentTitle("Пишется ответ")
                .setContentIntent(open).setOngoing(true).build(), ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
        if (!Engine.get(this).busy()) stopSelf(); // ответ успел закончиться раньше, чем служба запустилась
        return START_NOT_STICKY;
    }

    @Override public IBinder onBind(Intent i) { return null; }
}
