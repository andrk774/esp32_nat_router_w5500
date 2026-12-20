package dev.routerbox.s3;

import com.google.zxing.BinaryBitmap;
import com.google.zxing.PlanarYUVLuminanceSource;
import com.google.zxing.ReaderException;
import com.google.zxing.common.HybridBinarizer;
import com.google.zxing.qrcode.QRCodeReader;

/** Read the Y plane directly. The preview buffer stays in memory only during decoding. */
final class QrFrame {
    static String decode(byte[] frame, int w, int h) {
        if (frame == null || w < 32 || h < 32 || (long)w*h > Math.min(2073600,frame.length)) return null;
        try {
            PlanarYUVLuminanceSource y = new PlanarYUVLuminanceSource(frame,w,h,0,0,w,h,false);
            return new QRCodeReader().decode(new BinaryBitmap(new HybridBinarizer(y))).getText();
        } catch (ReaderException | RuntimeException unreadable) { return null; }
    }
}
