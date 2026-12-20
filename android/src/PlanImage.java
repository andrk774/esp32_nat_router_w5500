package dev.routerbox.s3;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.util.AtomicFile;
import java.io.*;

/** Store a small local copy without source metadata or a persistent URI grant. */
final class PlanImage {
    private static final int MAX_BYTES = 8 * 1024 * 1024;
    private final AtomicFile file;
    PlanImage(Context context) {
        file = new AtomicFile(new File(context.getFilesDir(),"site-plan.png"));
    }

    Bitmap load() throws IOException {
        if (!file.getBaseFile().exists()) return null;
        try (FileInputStream input = file.openRead()) {
            return BitmapFactory.decodeStream(input);
        }
    }

    void clear() { file.delete(); }

    Bitmap replace(Context context, Uri uri) throws IOException {
        if (uri == null || !"content".equals(uri.getScheme())) throw new IOException();
        File tmp = File.createTempFile("plan",".tmp",context.getCacheDir());
        Bitmap bitmap;
        try {
            try (InputStream input = context.getContentResolver().openInputStream(uri);
                 OutputStream output = new FileOutputStream(tmp)) {
                if (input == null) throw new IOException();
                byte[] buffer = new byte[16384];
                int size = 0;
                for (int count; (count = input.read(buffer)) != -1;) {
                    size += count;
                    if (size > MAX_BYTES || Thread.currentThread().isInterrupted()) throw new IOException();
                    output.write(buffer,0,count);
                }
            }
            BitmapFactory.Options options = new BitmapFactory.Options();
            options.inJustDecodeBounds = true;
            BitmapFactory.decodeFile(tmp.getPath(),options);
            int side = Math.max(options.outWidth,options.outHeight);
            if (options.outWidth < 1 || options.outHeight < 1 || side > 8192 ||
                !("image/png".equals(options.outMimeType) || "image/jpeg".equals(options.outMimeType)))
                throw new IOException();
            options.inJustDecodeBounds = false;
            options.inSampleSize = 1;
            while (side > 1024 * options.inSampleSize) options.inSampleSize *= 2;
            bitmap = BitmapFactory.decodeFile(tmp.getPath(),options);
            if (bitmap == null) throw new IOException();
        } finally {
            tmp.delete();
        }
        FileOutputStream target = file.startWrite();
        try {
            if (!bitmap.compress(Bitmap.CompressFormat.PNG,100,target)) throw new IOException();
            file.finishWrite(target);
        } catch (IOException | RuntimeException e) {
            file.failWrite(target);
            throw e;
        }
        return bitmap;
    }
}
