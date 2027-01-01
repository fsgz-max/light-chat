package io.github.fsgzmax.lightchat;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import java.io.File;
import java.io.FileNotFoundException;

/** Место, куда приложение «Камера» кладёт снимок: сама она в нашу папку писать не может. Другим приложениям закрыто */
public final class Shots extends ContentProvider {
    static Uri place(Context c) { return Uri.parse("content://" + c.getPackageName() + ".shots/shot.jpg"); }
    static File file(Context c) { return new File(c.getCacheDir(), "shot.jpg"); }

    @Override public boolean onCreate() { return true; }
    @Override public String getType(Uri u) { return "image/jpeg"; }
    @Override public ParcelFileDescriptor openFile(Uri u, String mode) throws FileNotFoundException { return ParcelFileDescriptor.open(file(getContext()), ParcelFileDescriptor.parseMode(mode)); }
    @Override public Cursor query(Uri u, String[] a, String b, String[] c, String d) { return null; }
    @Override public Uri insert(Uri u, ContentValues v) { return null; }
    @Override public int delete(Uri u, String a, String[] b) { return 0; }
    @Override public int update(Uri u, ContentValues v, String a, String[] b) { return 0; }
}
