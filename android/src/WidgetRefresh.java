package dev.routerbox.s3;

import android.app.job.*;
import android.content.*;
import java.util.Set;
import java.util.concurrent.*;

/** Keep network work outside the app-widget receiver deadline. Android controls job timing. */
public final class WidgetRefresh extends JobService {
    private static final int JOB = 185;
    private ExecutorService worker;
    private int pending;

    static void schedule(Context context) {
        JobScheduler jobs = context.getSystemService(JobScheduler.class);
        if (jobs != null) jobs.schedule(new JobInfo.Builder(JOB,new ComponentName(context,WidgetRefresh.class))
            .setOverrideDeadline(0).build());
    }

    @Override public boolean onStartJob(JobParameters job) {
        Set<String> origins = StatusWidget.groups(this).keySet();
        if (origins.isEmpty()) return false;
        pending = origins.size();
        ExecutorService batch = worker = Executors.newFixedThreadPool(2);
        android.os.Handler main = new android.os.Handler(getMainLooper());
        for (String origin : origins) batch.execute(() -> {
            Snapshot current;
            try { current = Net.refresh(this,origin); }
            catch (Exception unavailable) { current = null; }
            Snapshot result = current;
            main.post(() -> {
                if (batch != worker) return;
                StatusWidget.display(this,origin,result);
                if (--pending == 0) {
                    worker = null;
                    jobFinished(job,false);
                }
            });
        });
        batch.shutdown();
        return true;
    }

    @Override public boolean onStopJob(JobParameters job) {
        if (worker != null) worker.shutdownNow();
        worker = null;
        return false;
    }
}
