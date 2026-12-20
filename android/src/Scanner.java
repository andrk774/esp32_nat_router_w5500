package dev.routerbox.s3;

import android.content.Intent;
import android.graphics.*;
import android.hardware.Camera;
import android.os.*;
import android.view.*;
import android.widget.*;
import java.util.List;

/** Offline scanner. Camera open, preview callbacks and decoding share one worker and one frame at a time. */
@SuppressWarnings("deprecation")
public final class Scanner extends Page implements TextureView.SurfaceTextureListener {
    private final HandlerThread thread = new HandlerThread("routerbox-qr");
    private Handler worker;
    private TextureView preview;
    private Camera camera;
    private volatile int epoch;
    private boolean resumed;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        thread.start();
        worker = new Handler(thread.getLooper());
        title(tr("Сканировать QR-код","Scan QR code"),R.drawable.qr);
        add(label(tr("Поместите весь код в центр кадра.","Center the entire code in the preview."),15,GRAY,false),12);
        preview = add(new TextureView(this),12);
        preview.getLayoutParams().height = dp(Math.max(200,Math.min(500,getResources().getConfiguration().screenHeightDp - 240)));
        preview.setSurfaceTextureListener(this);
        button(tr("Назад","Back"),false,v -> finish());
    }

    private void start() {
        if (!resumed || !preview.isAvailable()) return;
        int request = ++epoch;
        SurfaceTexture surface = preview.getSurfaceTexture();
        int rotation = getWindowManager().getDefaultDisplay().getRotation() * 90;
        worker.post(() -> {
            close();
            if (request != epoch) return;
            try {
                int id = 0;
                Camera.CameraInfo info = new Camera.CameraInfo();
                for (int i=0; i<Camera.getNumberOfCameras(); i++) {
                    Camera.getCameraInfo(i,info);
                    if (info.facing == Camera.CameraInfo.CAMERA_FACING_BACK) { id = i; break; }
                }
                Camera.getCameraInfo(id,info);
                int angle = info.facing == Camera.CameraInfo.CAMERA_FACING_FRONT ?
                    (360 - (info.orientation + rotation) % 360) % 360 : (info.orientation - rotation + 360) % 360;
                camera = Camera.open(id);
                camera.setErrorCallback((error,source) -> fail(request));
                camera.setDisplayOrientation(angle);
                Camera.Parameters params = camera.getParameters();
                Camera.Size best = null;
                for (Camera.Size size : params.getSupportedPreviewSizes()) {
                    int pixels = size.width * size.height;
                    if (pixels <= 2073600 && (best == null ||
                            Math.abs(pixels - 921600) < Math.abs(best.width * best.height - 921600))) best = size;
                }
                if (best == null) { fail(request); return; }
                int w = best.width, h = best.height;
                params.setPreviewSize(w,h);
                params.setPreviewFormat(ImageFormat.NV21);
                List<String> modes = params.getSupportedFocusModes();
                if (modes.contains(Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE))
                    params.setFocusMode(Camera.Parameters.FOCUS_MODE_CONTINUOUS_PICTURE);
                else if (modes.contains(Camera.Parameters.FOCUS_MODE_CONTINUOUS_VIDEO))
                    params.setFocusMode(Camera.Parameters.FOCUS_MODE_CONTINUOUS_VIDEO);
                camera.setParameters(params);
                camera.setPreviewTexture(surface);
                if (request != epoch) { close(); return; }
                camera.startPreview();
                runOnUiThread(() -> {
                    if (request != epoch) return;
                    float aspect = angle % 180 == 0 ? (float)w/h : (float)h/w;
                    float ratio = aspect * preview.getHeight() / preview.getWidth();
                    Matrix crop = new Matrix();
                    crop.setScale(Math.max(1,ratio),Math.max(1,1/ratio),preview.getWidth()/2f,preview.getHeight()/2f);
                    preview.setTransform(crop);
                });
                capture(request,w,h);
            } catch (Exception unavailable) { fail(request); }
        });
    }

    private void capture(int request, int w, int h) {
        if (request != epoch || camera == null) return;
        try {
            camera.setOneShotPreviewCallback((bytes,source) -> {
                if (request != epoch || camera != source) return;
                String text = QrFrame.decode(bytes,w,h);
                if (text == null) worker.postDelayed(() -> capture(request,w,h),150);
                else runOnUiThread(() -> {
                    if (request != epoch) return;
                    setResult(RESULT_OK,new Intent().putExtra("SCAN_RESULT",text));
                    finish();
                });
            });
        } catch (RuntimeException unavailable) { fail(request); }
    }

    private void fail(int request) {
        if (request != epoch) return;
        close();
        runOnUiThread(() -> {
            if (request != epoch) return;
            toast(tr("Камера недоступна. Введите адрес вручную.","Camera unavailable. Enter the address manually."));
            finish();
        });
    }
    private void close() {
        if (camera == null) return;
        try { camera.release(); } catch (RuntimeException ignored) { }
        camera = null;
    }

    @Override public void onSurfaceTextureAvailable(SurfaceTexture s, int w, int h) { start(); }
    @Override public void onSurfaceTextureSizeChanged(SurfaceTexture s, int w, int h) { start(); }
    @Override public void onSurfaceTextureUpdated(SurfaceTexture s) {}
    @Override public boolean onSurfaceTextureDestroyed(SurfaceTexture s) {
        epoch++;
        return !worker.post(() -> { close(); s.release(); });
    }
    @Override protected void onResume() {
        super.onResume();
        resumed = true;
        start();
    }
    @Override protected void onPause() {
        resumed = false;
        epoch++;
        worker.post(this::close);
        super.onPause();
    }
    @Override protected void onDestroy() {
        thread.quitSafely();
        super.onDestroy();
    }
}
