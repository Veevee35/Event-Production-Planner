package android.os;

import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

/** Main-thread stand-in for exercising CrewSession on a desktop JVM. */
public final class Handler {
    public static final ScheduledExecutorService main = Executors.newSingleThreadScheduledExecutor();
    public static final AtomicReference<Throwable> fault = new AtomicReference<>();
    private volatile int generation;
    public Handler(Looper looper) {}
    public void removeCallbacksAndMessages(Object all) { generation++; }
    public boolean post(Runnable operation) { return postDelayed(operation,0); }
    public boolean postDelayed(Runnable operation, long delay) {
        final int first = generation;
        main.schedule(() -> {
            try { if (generation == first) operation.run(); }
            catch (Throwable t) { fault.compareAndSet(null,t); }
        },delay,TimeUnit.MILLISECONDS);
        return true;
    }
}
