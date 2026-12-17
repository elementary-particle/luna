package org.luna.runtime;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.os.Bundle;
import android.view.View;
import android.view.WindowInsets;
import android.widget.*;
import java.io.File;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** A persistent library; all provider and filesystem work runs off the UI thread. */
public final class LauncherActivity extends Activity {
    private static final int ARCHIVE = 2, LINK_FOLDER = 3;
    private static final int BG = 0xFF141920, CARD = 0xFF202833, INK = 0xFFF2F5F8,
            MUTED = 0xFFAAB7C7, ACCENT = 0xFF79D9C2;
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private GameLibrary library;
    private LinearLayout content, games, actions;
    private TextView status;
    private ProgressBar progress;
    private Button rendererButton;
    private boolean busy;
    private long lastProgress;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        library = new GameLibrary(this);
        // The library keeps the system bars visible; only the game activity goes
        // immersive. Draw behind the bars so API 35's edge-to-edge enforcement and
        // older versions pad the content through the insets listener below.
        if (Build.VERSION.SDK_INT >= 30) getWindow().setDecorFitsSystemWindows(false);
        else getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        getWindow().setStatusBarColor(BG);
        getWindow().setNavigationBarColor(BG);
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(BG);
        content = column();
        content.setPadding(dp(24), dp(28), dp(24), dp(24));
        scroll.addView(content);
        scroll.setOnApplyWindowInsetsListener((view, insets) -> {
            int top, bottom;
            if (android.os.Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets bars = insets.getInsets(
                        WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                top = bars.top; bottom = bars.bottom;
            } else {
                top = insets.getSystemWindowInsetTop(); bottom = insets.getSystemWindowInsetBottom();
            }
            content.setPadding(dp(24), top + dp(28), dp(24), bottom + dp(24));
            return insets;
        });
        setContentView(scroll);
        TextView eyebrow = text(getString(R.string.runtime_title), 12, ACCENT);
        eyebrow.setLetterSpacing(0.18f);
        content.addView(eyebrow);
        TextView title = text(getString(R.string.your_games), 34, INK);
        title.setTypeface(null, Typeface.BOLD);
        content.addView(title);
        content.addView(text(getString(R.string.library_intro), 16, MUTED));
        actions = column();
        rendererButton = button(rendererLabel(), this::chooseRenderer);
        actions.addView(rendererButton);
        actions.addView(button(getString(R.string.import_bundle), this::pickArchive));
        LinearLayout external = new LinearLayout(this);
        external.addView(button(getString(R.string.bundle_folders), this::showExternalFolder), new LinearLayout.LayoutParams(0, dp(56), 1));
        external.addView(button(getString(R.string.refresh), this::refresh), new LinearLayout.LayoutParams(0, dp(56), 1));
        actions.addView(external);
        actions.addView(button(getString(R.string.try_demo), () -> runWork(getString(R.string.preparing_demo), () -> {
            File root = library.prepareDemo();
            ui(() -> play(root));
        })));
        LinearLayout.LayoutParams spacing = new LinearLayout.LayoutParams(-1, -2);
        spacing.topMargin = dp(20);
        content.addView(actions, spacing);
        content.addView(text(getString(R.string.storage_hint), 13, MUTED));
        progress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        progress.setIndeterminate(true);
        progress.setVisibility(View.GONE);
        content.addView(progress, new LinearLayout.LayoutParams(-1, dp(12)));
        status = text("", 14, ACCENT);
        status.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        content.addView(status);
        games = column();
        content.addView(games);
        refresh();
    }

    @Override protected void onResume() {
        super.onResume();
        if (games != null && !busy) refresh();
    }

    private void showExternalFolder() {
        runWork(getString(R.string.locating_folder), () -> {
            File directory = library.externalDirectory();
            ui(() -> {
                status.setText("");
                String path = directory == null ? getString(R.string.storage_unavailable) : directory.getAbsolutePath();
                TextView message = text(getString(R.string.folder_details,
                        getString(library.linkedFolder() == null ? R.string.folder_not_linked : R.string.folder_linked), path), 15, INK);
                message.setTextIsSelectable(true);
                message.setPadding(dp(24), dp(16), dp(24), dp(16));
                new AlertDialog.Builder(this).setTitle(getString(R.string.bundle_folders)).setView(message)
                    .setPositiveButton(getString(R.string.choose_folder), (dialog, which) -> {
                        Intent picker = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
                        picker.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
                        try { startActivityForResult(picker, LINK_FOLDER); }
                        catch (ActivityNotFoundException error) { showError(getString(R.string.no_file_picker)); }
                    })
                    .setNegativeButton(getString(R.string.done), null)
                    .setNeutralButton(library.linkedFolder() == null ? getString(R.string.copy_path) : getString(R.string.unlink), (dialog, which) -> {
                        if (library.linkedFolder() != null) {
                            runWork(getString(R.string.unlinking_folder), () -> {
                                library.unlinkFolder();
                                List<GameLibrary.Game> entries = library.list();
                                ui(() -> { render(entries); status.setText(getString(R.string.folder_unlinked)); });
                            });
                            return;
                        }
                        android.content.ClipboardManager clipboard = (android.content.ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
                        clipboard.setPrimaryClip(android.content.ClipData.newPlainText(getString(R.string.clipboard_folder), path));
                        Toast.makeText(this, getString(R.string.path_copied), Toast.LENGTH_SHORT).show();
                    }).show();
            });
        });
    }

    private void pickArchive() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        intent.setType("*/*");
        intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        try { startActivityForResult(intent, ARCHIVE); }
        catch (ActivityNotFoundException error) { showError(getString(R.string.no_file_picker)); }
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == LINK_FOLDER) {
            if (result == RESULT_OK && data != null && data.getData() != null) {
                runWork(getString(R.string.linking_folder), () -> {
                    library.linkFolder(data.getData(), data.getFlags());
                    List<GameLibrary.Game> entries = library.list();
                    ui(() -> { render(entries); status.setText(library.folderError.isEmpty() ? getString(R.string.folder_linked_success) : library.folderError); });
                });
            }
            return;
        }
        if (request != ARCHIVE || result != RESULT_OK || data == null) return;
        java.util.ArrayList<android.net.Uri> selected = new java.util.ArrayList<>();
        if (data.getClipData() != null) {
            for (int i = 0; i < data.getClipData().getItemCount(); i++) selected.add(data.getClipData().getItemAt(i).getUri());
        } else if (data.getData() != null) selected.add(data.getData());
        if (selected.isEmpty()) return;
        runWork(getString(R.string.importing_game), () -> {
            GameLibrary.Game game = library.importGame(selected, name -> {
                long now = android.os.SystemClock.uptimeMillis();
                if (now - lastProgress > 250) {
                    lastProgress = now;
                    ui(() -> status.setText(getString(R.string.copying_game, name)));
                }
            });
            List<GameLibrary.Game> entries = library.list();
            ui(() -> { render(entries); status.setText(getString(R.string.game_ready, game.name)); });
        });
    }

    private void refresh() {
        runWork(getString(R.string.loading_library), () -> {
            List<GameLibrary.Game> entries = library.list();
            ui(() -> { render(entries); status.setText(library.folderError); });
        });
    }

    private void render(List<GameLibrary.Game> entries) {
        games.removeAllViews();
        if (entries.isEmpty()) {
            LinearLayout empty = panel();
            empty.addView(text(getString(R.string.empty_title), 20, INK));
            empty.addView(text(getString(R.string.empty_description), 15, MUTED));
            games.addView(empty);
        }
        for (GameLibrary.Game game : entries) {
            LinearLayout card = panel();
            TextView name = text(game.name, 22, INK);
            name.setTypeface(null, Typeface.BOLD);
            card.addView(name);
            card.addView(text(getString(game.document != null ? R.string.bundle_linked :
                    game.external ? R.string.bundle_external : R.string.bundle_imported), 12, ACCENT));
            LinearLayout row = new LinearLayout(this);
            row.addView(button(getString(R.string.play), () -> {
                if (game.document == null) play(game.root);
                else startActivity(gameIntent().putExtra(LunaActivity.EXTRA_PACKAGE_URI, game.document.toString())
                        .putStringArrayListExtra(LunaActivity.EXTRA_COMPANION_NAMES, game.companionNames)
                        .putStringArrayListExtra(LunaActivity.EXTRA_COMPANION_URIS, game.companionUris));
            }), new LinearLayout.LayoutParams(0, dp(52), 1));
            if (!game.external) row.addView(button(getString(R.string.remove), () -> new AlertDialog.Builder(this)
                .setTitle(getString(R.string.remove_title, game.name))
                .setMessage(getString(R.string.remove_description))
                .setNegativeButton(getString(R.string.cancel), null)
                .setPositiveButton(getString(R.string.remove), (dialog, which) -> runWork(getString(R.string.removing_game), () -> {
                    library.remove(game.directory);
                    List<GameLibrary.Game> remaining = library.list();
                    ui(() -> { render(remaining); status.setText(getString(R.string.game_removed)); });
                })).show()), new LinearLayout.LayoutParams(0, dp(52), 1));
            card.addView(row);
            games.addView(card);
        }
    }

    private String renderer() {
        return getSharedPreferences("settings", MODE_PRIVATE).getString("renderer", "skia");
    }

    private String rendererLabel() {
        return getString(R.string.renderer_label, getString("skia".equals(renderer())
                ? R.string.renderer_skia : R.string.renderer_blend2d));
    }

    private void chooseRenderer() {
        String[] names = {getString(R.string.renderer_blend2d), getString(R.string.renderer_skia)};
        new AlertDialog.Builder(this).setTitle(R.string.choose_renderer)
                .setSingleChoiceItems(names, "skia".equals(renderer()) ? 1 : 0, (dialog, which) -> {
                    getSharedPreferences("settings", MODE_PRIVATE).edit()
                            .putString("renderer", which == 1 ? "skia" : "blend2d").apply();
                    rendererButton.setText(rendererLabel());
                    dialog.dismiss();
                }).setNegativeButton(R.string.cancel, null).show();
    }

    private Intent gameIntent() {
        return new Intent(this, LunaActivity.class).putExtra(LunaActivity.EXTRA_RENDERER, renderer());
    }

    private void play(File root) {
        startActivity(gameIntent()
                .putExtra(LunaActivity.EXTRA_GAME_ROOT, root.getAbsolutePath()));
    }

    private interface Work { void run() throws Exception; }
    private void runWork(String message, Work work) {
        if (busy) return;
        busy = true;
        setControls(false);
        progress.setVisibility(View.VISIBLE);
        status.setText(message);
        worker.execute(() -> {
            try { work.run(); }
            catch (Exception error) { ui(() -> { status.setText(getString(R.string.action_failed)); showError(error.getMessage()); }); }
            finally { ui(() -> { busy = false; setControls(true); progress.setVisibility(View.GONE); }); }
        });
    }

    private void setControls(boolean enabled) { enable(actions, enabled); enable(games, enabled); }
    private void enable(View view, boolean enabled) {
        view.setEnabled(enabled);
        if (view instanceof android.view.ViewGroup) {
            android.view.ViewGroup group = (android.view.ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) enable(group.getChildAt(i), enabled);
        }
    }
    private void ui(Runnable work) { runOnUiThread(() -> { if (!isFinishing() && !isDestroyed()) work.run(); }); }
    private void showError(String message) {
        new AlertDialog.Builder(this).setTitle(R.string.app_name).setMessage(message == null ? getString(R.string.unreadable_game) : message)
                .setPositiveButton(getString(R.string.ok), null).show();
    }
    @Override protected void onDestroy() { worker.shutdownNow(); super.onDestroy(); }
    private int dp(int value) { return Math.round(value * getResources().getDisplayMetrics().density); }
    private LinearLayout column() { LinearLayout view = new LinearLayout(this); view.setOrientation(LinearLayout.VERTICAL); return view; }
    private LinearLayout panel() {
        LinearLayout panel = column(); panel.setPadding(dp(18), dp(18), dp(18), dp(18));
        GradientDrawable background = new GradientDrawable(); background.setColor(CARD); background.setCornerRadius(dp(18));
        panel.setBackground(background);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2); params.topMargin = dp(16);
        panel.setLayoutParams(params); return panel;
    }
    private TextView text(String value, int size, int color) {
        TextView view = new TextView(this); view.setText(value); view.setTextSize(size); view.setTextColor(color);
        view.setPadding(0, dp(6), 0, dp(6)); return view;
    }
    private Button button(String title, Runnable action) {
        Button button = new Button(this); button.setText(title); button.setAllCaps(false);
        button.setTextColor(Color.BLACK); button.setBackgroundTintList(android.content.res.ColorStateList.valueOf(ACCENT));
        button.setOnClickListener(view -> { if (!busy) action.run(); }); return button;
    }
}
