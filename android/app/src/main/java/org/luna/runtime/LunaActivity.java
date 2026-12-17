package org.luna.runtime;

import org.libsdl.app.SDLActivity;
import android.os.Bundle;
import android.os.Build;
import android.view.KeyEvent;
import android.window.OnBackInvokedDispatcher;

/** SDL owns the surface, input, audio and pause/resume lifecycle. */
public final class LunaActivity extends SDLActivity {
    private final java.util.ArrayList<android.os.ParcelFileDescriptor> packageFiles = new java.util.ArrayList<>();
    static final String EXTRA_COMPANION_NAMES = "org.luna.runtime.COMPANION_NAMES";
    static final String EXTRA_COMPANION_URIS = "org.luna.runtime.COMPANION_URIS";
    static final String EXTRA_RENDERER = "org.luna.runtime.RENDERER";
    static final String EXTRA_PACKAGE_URI = "org.luna.runtime.PACKAGE_URI";
    static final String EXTRA_GAME_ROOT = "org.luna.runtime.GAME_ROOT";
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        StatusBar.hide(this);
        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                    OnBackInvokedDispatcher.PRIORITY_DEFAULT, this::finish);
        }
    }

    @Override public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) StatusBar.hide(this);
    }

    @Override protected boolean sendCommand(int command, Object data) {
        boolean sent = super.sendCommand(command, data);
        // SDL's windowed style shows the status bar after activity creation.
        // Queue our default after that style change, including calls on the UI thread.
        if (command == COMMAND_CHANGE_WINDOW_STYLE) getWindow().getDecorView().post(() -> StatusBar.hide(this));
        return sent;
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
        for (android.os.ParcelFileDescriptor packageFile : packageFiles) {
            try { packageFile.close(); } catch (java.io.IOException ignored) { }

        }
        packageFiles.clear();
        // SDL does not support restarting main in the same process. The launcher
        // runs in its own process, so exiting this game leaves the library alive.
        if (isFinishing()) android.os.Process.killProcess(android.os.Process.myPid());
    }

    @Override protected String[] getLibraries() {
        return new String[] { "SDL3", "main" };
    }

    private String openBundle(String uri) throws Exception {
        android.os.ParcelFileDescriptor fd = getContentResolver().openFileDescriptor(android.net.Uri.parse(uri), "r");
        if (fd == null) throw new java.io.IOException(getString(R.string.cannot_open_bundle));
        packageFiles.add(fd);
        android.system.Os.lseek(fd.getFileDescriptor(), 0, android.system.OsConstants.SEEK_SET);
        return Integer.toString(fd.getFd());
    }

    @Override protected String[] getArguments() {
        // SDL loads the native libraries before calling getArguments. Pass the
        // selection explicitly because games run in a separate process.
        String renderer = getIntent().getStringExtra(EXTRA_RENDERER);
        nativeSetenv("LUNA_BACKEND", "blend2d".equals(renderer) ? "blend2d" : "skia");
        String document = getIntent().getStringExtra(EXTRA_PACKAGE_URI);
        if (document != null) {
            try {
                java.util.ArrayList<String> args = new java.util.ArrayList<>();
                args.add("--package-fd");
                args.add(openBundle(document));
                java.util.ArrayList<String> names = getIntent().getStringArrayListExtra(EXTRA_COMPANION_NAMES);
                java.util.ArrayList<String> uris = getIntent().getStringArrayListExtra(EXTRA_COMPANION_URIS);
                if (names != null) {
                    if (uris == null || names.size() != uris.size()) throw new java.io.IOException("Invalid companions");
                    for (int i = 0; i < names.size(); i++) {
                        args.add(names.get(i));
                        args.add(openBundle(uris.get(i)));
                    }
                }
                return args.toArray(new String[0]);
            } catch (Exception error) {
                return new String[] { "--error", getString(R.string.direct_open_failed, error.getMessage()) };
            }
        }
        String root = getIntent().getStringExtra(EXTRA_GAME_ROOT);
        return root == null ? new String[0] : new String[] { root };
    }
}
