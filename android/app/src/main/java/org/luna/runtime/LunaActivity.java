package org.luna.runtime;

import org.libsdl.app.SDLActivity;
import android.os.Bundle;
import android.os.Build;
import android.view.KeyEvent;
import android.window.OnBackInvokedDispatcher;

/** SDL owns the surface, input, audio and pause/resume lifecycle. */
public final class LunaActivity extends SDLActivity {
    private android.os.ParcelFileDescriptor packageFile;
    static final String EXTRA_RENDERER = "org.luna.runtime.RENDERER";
    static final String EXTRA_PACKAGE_URI = "org.luna.runtime.PACKAGE_URI";
    static final String EXTRA_GAME_ROOT = "org.luna.runtime.GAME_ROOT";
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::finish);
        }
    }

    // SDL consumes key events; keep the system Back action available to the launcher.
    @android.annotation.SuppressLint("GestureBackNavigation") // SDL consumes physical Back keys; gestures use the callback above.
    @Override public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK) {
            if (event.getAction() == KeyEvent.ACTION_UP) finish();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override protected void onDestroy() {
        super.onDestroy();
        if (packageFile != null) {
            try { packageFile.close(); } catch (java.io.IOException ignored) { }
            packageFile = null;
        }
        // SDL does not support restarting main in the same process. The launcher
        // runs in its own process, so exiting this game leaves the library alive.
        if (isFinishing()) android.os.Process.killProcess(android.os.Process.myPid());
    }

    @Override protected String[] getLibraries() {
        return new String[] { "SDL3", "main" };
    }

    @Override protected String[] getArguments() {
        // SDL loads the native libraries before calling getArguments. Pass the
        // selection explicitly because games run in a separate process.
        String renderer = getIntent().getStringExtra(EXTRA_RENDERER);
        nativeSetenv("LUNA_BACKEND", "skia".equals(renderer) ? "skia" : "blend2d");
        String document = getIntent().getStringExtra(EXTRA_PACKAGE_URI);
        if (document != null) {
            try {
                packageFile = getContentResolver().openFileDescriptor(android.net.Uri.parse(document), "r");
                if (packageFile == null) throw new java.io.IOException(getString(R.string.cannot_open_bundle));
                android.system.Os.lseek(packageFile.getFileDescriptor(), 0, android.system.OsConstants.SEEK_SET);
                return new String[] { "--package-fd", Integer.toString(packageFile.getFd()) };
            } catch (Exception error) {
                return new String[] { "--error", getString(R.string.direct_open_failed, error.getMessage()) };
            }
        }
        String root = getIntent().getStringExtra(EXTRA_GAME_ROOT);
        return root == null ? new String[0] : new String[] { root };
    }
}
