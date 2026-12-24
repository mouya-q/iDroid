// SPDX-License-Identifier: GPL-3.0-or-later
package dev.idroid.panel;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.util.Log;
import android.widget.Toast;

import java.io.BufferedReader;
import java.io.File;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

/**
 * Optional root-assisted scheduler priority for iDroid's frame-critical Linux threads.
 * The helper changes only thread nice values; it never changes cpufreq, devfreq, governors,
 * scheduler classes, thermal limits, or the UID of ikernel and its children.
 */
final class RootPerformance {
    private static final String TAG = "iDroidRootPerf";
    private static final String PREFS = "panel";
    private static final String ENABLED = "root_performance";

    private static final Object LOCK = new Object();
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static java.lang.Process helper;
    private static boolean starting;
    private static volatile boolean stopRequested;

    private RootPerformance() { }

    static boolean enabled(Context c) {
        return c.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getBoolean(ENABLED, false);
    }

    static void setEnabled(Context c, boolean enabled) {
        c.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
                .putBoolean(ENABLED, enabled).apply();
        if (enabled) start(c.getApplicationContext());
        else stop();
    }

    /** Called at each boot and reattach; a root helper may already be running. */
    static void sync(Context c) {
        if (enabled(c)) start(c.getApplicationContext());
        else stop();
    }

    private static String quote(String value) {
        return "'" + value.replace("'", "'\\''") + "'";
    }

    private static void start(Context app) {
        synchronized (LOCK) {
            if (starting || (helper != null && helper.isAlive())) return;
            starting = true;
            stopRequested = false;
        }

        new Thread(() -> {
            java.lang.Process child = null;
            try {
                String nativeDir = app.getApplicationInfo().nativeLibraryDir;
                String executable = nativeDir + "/libidroidrootperf.so";
                String ikernel = nativeDir + "/libikernel.so";
                String gpuHost = new File(nativeDir, "libgpuhost.so").isFile()
                        ? nativeDir + "/libgpuhost.so" : "";
                if (!new File(executable).isFile()) {
                    failed(app, "Root helper is missing from this build");
                    return;
                }

                String command = "exec " + quote(executable) + " --run "
                        + Process.myUid() + " " + Process.myPid() + " "
                        + quote(ikernel) + " " + quote(gpuHost);
                child = new ProcessBuilder("su", "-c", command)
                        .redirectErrorStream(true).start();
                synchronized (LOCK) {
                    starting = false;
                    helper = child;
                    if (stopRequested) sendStop(child);
                }
                Log.i(TAG, "started the root helper request");

                boolean ready = false;
                boolean errorReported = false;
                try (BufferedReader reader = new BufferedReader(new InputStreamReader(
                        child.getInputStream(), StandardCharsets.UTF_8))) {
                    for (String line; (line = reader.readLine()) != null; ) {
                        Log.i(TAG, line);
                        if (line.startsWith("ROOTPERF READY")) ready = true;
                        if (line.startsWith("ROOTPERF ERROR")) {
                            failed(app, line);
                            errorReported = true;
                            break;
                        }
                    }
                }
                int exit = child.waitFor();
                synchronized (LOCK) {
                    if (helper == child) helper = null;
                }
                if (!ready && enabled(app) && !stopRequested && !errorReported) {
                    failed(app, "Root authorization was not granted (exit " + exit + ")");
                } else if (exit != 0 && enabled(app) && !stopRequested && !errorReported) {
                    failed(app, "Root scheduler helper exited with status " + exit);
                } else if (ready && exit == 0 && enabled(app) && !stopRequested) {
                    failed(app, "Root scheduler helper stopped unexpectedly");
                }
            } catch (IOException e) {
                failed(app, "Cannot start su: " + e.getMessage());
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                Log.w(TAG, "root helper wait interrupted", e);
            } finally {
                synchronized (LOCK) {
                    if (helper == child) helper = null;
                    starting = false;
                }
            }
        }, "root-performance").start();
    }

    private static void sendStop(java.lang.Process process) {
        try {
            OutputStream out = process.getOutputStream();
            out.write("STOP\n".getBytes(StandardCharsets.US_ASCII));
            out.flush();
        } catch (IOException e) {
            Log.w(TAG, "cannot send STOP to the root helper", e);
        }
    }

    static void stop() {
        final java.lang.Process running;
        synchronized (LOCK) {
            stopRequested = true;
            running = helper;
            if (running != null) sendStop(running);
        }
        if (running != null) {
            new Thread(() -> {
                try {
                    if (!running.waitFor(2, java.util.concurrent.TimeUnit.SECONDS)) {
                        running.destroy();
                        if (!running.waitFor(1, java.util.concurrent.TimeUnit.SECONDS))
                            running.destroyForcibly();
                    }
                } catch (InterruptedException e) {
                    Thread.currentThread().interrupt();
                    running.destroy();
                }
            }, "root-performance-stop").start();
        }
    }

    private static void failed(Context app, String reason) {
        Log.w(TAG, reason);
        app.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit()
                .putBoolean(ENABLED, false).apply();
        MAIN.post(() -> Toast.makeText(app,
                app.getString(R.string.settings_root_performance_failed, reason),
                Toast.LENGTH_LONG).show());
    }
}
