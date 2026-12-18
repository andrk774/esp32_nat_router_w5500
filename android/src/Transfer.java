package dev.routerbox.s3;

import android.os.Handler;
import android.os.Looper;

/** Main-thread-only hand-off between two independent admin logins. */
final class Transfer {
    private static final Handler timer = new Handler(Looper.getMainLooper());
    private static RouterApi.Copy waiting;

    static void keep(RouterApi.Copy copy) {
        erase();
        waiting = copy;
        timer.postDelayed(Transfer::erase, 600000);
    }
    static RouterApi.Copy current() {
        if (waiting != null && !waiting.available()) erase();
        return waiting;
    }
    static void erase() {
        timer.removeCallbacksAndMessages(null);
        if (waiting != null) waiting.clear();
        waiting = null;
    }
}
