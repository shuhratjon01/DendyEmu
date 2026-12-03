package com.dendyemu.app;

import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import android.util.Log;
import android.widget.Toast;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * Activity эмулятора. Добавляет к SDLActivity:
 *  - системный выбор файла (ACTION_OPEN_DOCUMENT) с копированием в приватную папку приложения,
 *    чтобы C++ код мог открывать файл обычным fopen/ifstream;
 */
public class DendyActivity extends SDLActivity {
    private static final String TAG = "DendyEmu";
    private static final int REQ_ROM = 1001;
    private static final int REQ_IMAGE = 1002;

    // implemented in Platform.cpp (libmain.so)
    private static native void nativeOnFilePicked(int kind, String path);

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "main" };
    }

    /** Вызывается из C++ (Platform.cpp) через JNI. kind: 0 = ROM, 1 = картинка. */
    public void pickFile(final int kind) {
        runOnUiThread(new Runnable() {
            @Override
            public void run() {
                try {
                    Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                    intent.addCategory(Intent.CATEGORY_OPENABLE);
                    // у .nes нет MIME-типа, поэтому для ROM разрешаем любые файлы
                    intent.setType(kind == 0 ? "*/*" : "image/*");
                    startActivityForResult(intent, kind == 0 ? REQ_ROM : REQ_IMAGE);
                } catch (Throwable t) {
                    Log.e(TAG, "pickFile failed", t);
                    Toast.makeText(DendyActivity.this, "Не удалось открыть выбор файла", Toast.LENGTH_LONG).show();
                }
            }
        });
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if ((requestCode != REQ_ROM && requestCode != REQ_IMAGE) || resultCode != RESULT_OK || data == null) {
            return;
        }
        final Uri uri = data.getData();
        if (uri == null) return;
        final int kind = (requestCode == REQ_ROM) ? 0 : 1;

        new Thread(new Runnable() {
            @Override
            public void run() {
                String path = copyToPrivateStorage(uri, kind);
                if (path != null) {
                    nativeOnFilePicked(kind, path);
                } else {
                    runOnUiThread(new Runnable() {
                        @Override public void run() {
                            Toast.makeText(DendyActivity.this, "Не удалось прочитать файл", Toast.LENGTH_LONG).show();
                        }
                    });
                }
            }
        }, "dendy-copy").start();
    }

    private String queryDisplayName(Uri uri) {
        Cursor c = null;
        try {
            c = getContentResolver().query(uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null);
            if (c != null && c.moveToFirst()) {
                String n = c.getString(0);
                if (n != null && !n.isEmpty()) return n;
            }
        } catch (Throwable ignored) {
        } finally {
            if (c != null) c.close();
        }
        String last = uri.getLastPathSegment();
        return last != null ? last : "file";
    }

    private String copyToPrivateStorage(Uri uri, int kind) {
        try {
            String name = queryDisplayName(uri).replaceAll("[\\\\/:*?\"<>|]", "_");
            File dir = new File(getFilesDir(), kind == 0 ? "roms" : "covers");
            if (!dir.exists() && !dir.mkdirs()) return null;

            if (kind == 0) {
                if (!name.toLowerCase().endsWith(".nes")) name = name + ".nes";
            } else {
                // обложки с одинаковыми именами ("cover.png") не должны перезаписывать друг друга
                name = System.currentTimeMillis() + "_" + name;
            }

            File out = new File(dir, name);
            InputStream in = getContentResolver().openInputStream(uri);
            if (in == null) return null;
            try {
                OutputStream os = new FileOutputStream(out);
                try {
                    byte[] buf = new byte[64 * 1024];
                    int n;
                    while ((n = in.read(buf)) > 0) os.write(buf, 0, n);
                } finally {
                    os.close();
                }
            } finally {
                in.close();
            }
            return out.getAbsolutePath();
        } catch (Throwable t) {
            Log.e(TAG, "copyToPrivateStorage failed", t);
            return null;
        }
    }
}
