package org.luna.runtime;

import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import org.json.JSONObject;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.*;
import java.util.function.Consumer;

/** Imports SAF documents into native-readable storage, publishing only complete copies. */
final class GameLibrary {
    static final class Game {
        final File directory, root;
        final String name, kind;
        final boolean external;
        Uri document;
        Game(File directory, String name, String kind) {
            this(directory, name, kind, false);
        }
        Game(File directory, String name, String kind, boolean external) {
            this.external = external;
            this.directory = directory;
            this.name = name;
            this.kind = kind;
            root = external ? directory : new File(directory, "game.luna");
        }
    }

    private final Context context;
    private final File home;
    String folderError = "";
    GameLibrary(Context context) {
        this.context = context.getApplicationContext();
        home = new File(context.getNoBackupFilesDir(), "games");
    }

    List<Game> list() throws Exception {
        List<Game> games = new ArrayList<>();
        File[] entries = home.listFiles();
        if (entries == null) entries = new File[0];
        for (File entry : entries) {
            // An interrupted import is never a library entry; reclaim it on restart.
            if (entry.getName().startsWith(".import-")) { remove(entry); continue; }
            if (entry.getName().startsWith(".")) continue;
            File metadata = new File(entry, "game-info.json");
            if (!metadata.isFile()) continue;
            JSONObject info = new JSONObject(new String(Files.readAllBytes(metadata.toPath()), StandardCharsets.UTF_8));
            if (!"archive".equals(info.getString("kind"))) continue;
            Game game = new Game(entry, info.getString("name"), "archive");
            if (game.root.exists()) games.add(game);
        }
        for (File root : ExternalGames.scan(externalDirectory())) {
            games.add(new Game(root, root.getName(), "archive", true));
        }
        listLinkedPackages(games);
        games.sort(Comparator.comparing(g -> g.name.toLowerCase(Locale.ROOT)));
        return games;
    }

    String linkedFolder() {
        return context.getSharedPreferences("library", 0).getString("folder", null);
    }

    void linkFolder(Uri uri, int flags) throws IOException {
        String previous = linkedFolder();
        context.getContentResolver().takePersistableUriPermission(uri,
                flags & android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION);
        if (!context.getSharedPreferences("library", 0).edit().putString("folder", uri.toString()).commit()) {
            throw new IOException(context.getString(R.string.cannot_save_folder));
        }
        if (previous != null && !previous.equals(uri.toString())) releaseFolder(previous);
    }

    void unlinkFolder() throws IOException {
        String previous = linkedFolder();
        if (!context.getSharedPreferences("library", 0).edit().remove("folder").commit()) {
            throw new IOException(context.getString(R.string.cannot_forget_folder));
        }
        if (previous != null) releaseFolder(previous);
    }

    private void releaseFolder(String uri) {
        try { context.getContentResolver().releasePersistableUriPermission(Uri.parse(uri),
                android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION); }
        catch (SecurityException ignored) { /* Already revoked by the provider. */ }
    }

    private void listLinkedPackages(List<Game> games) {
        folderError = "";
        String selected = linkedFolder();
        if (selected == null) return;
        try {
            Uri tree = Uri.parse(selected);
            Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree,
                    DocumentsContract.getTreeDocumentId(tree));
            String[] columns = { DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                    DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_MIME_TYPE };
            try (Cursor cursor = context.getContentResolver().query(children, columns, null, null, null)) {
                if (cursor == null) throw new IOException(context.getString(R.string.cannot_read_folder));
                while (cursor.moveToNext()) {
                    String name = cursor.getString(1);
                    if (name == null || !name.toLowerCase(Locale.ROOT).endsWith(".luna") ||
                            DocumentsContract.Document.MIME_TYPE_DIR.equals(cursor.getString(2))) continue;
                    Game game = new Game(null, name, "archive", true);
                    game.document = DocumentsContract.buildDocumentUriUsingTree(tree, cursor.getString(0));
                    games.add(game);
                }
            }
        } catch (Exception error) {
            folderError = context.getString(R.string.linked_folder_unavailable);
        }
    }

    File externalDirectory() {
        File base = context.getExternalFilesDir(null);
        if (base == null) return null;
        String state = android.os.Environment.getExternalStorageState(base);
        if (!android.os.Environment.MEDIA_MOUNTED.equals(state) &&
                !android.os.Environment.MEDIA_MOUNTED_READ_ONLY.equals(state)) return null;
        File directory = new File(base, "games");
        if (!directory.isDirectory() && !directory.mkdirs()) return null;
        return directory;
    }

    Game importGame(Uri uri, Consumer<String> progress) throws Exception {
        mkdir(home);
        File staging = new File(home, ".import-" + UUID.randomUUID());
        mkdir(staging);
        try {
            String name = displayName(uri);
            Game game = new Game(staging, name, "archive");
            progress.accept(name);
            try (InputStream input = context.getContentResolver().openInputStream(uri)) {
                if (input == null) throw new IOException(context.getString(R.string.cannot_open_bundle));
                byte[] header = new byte[8];
                try { new DataInputStream(input).readFully(header); }
                catch (EOFException error) { throw new IOException(context.getString(R.string.invalid_bundle)); }
                if (!Arrays.equals(header, "LUNAPACK".getBytes(StandardCharsets.US_ASCII))) {
                    throw new IOException(context.getString(R.string.choose_luna_bundle));
                }
                try (OutputStream output = new FileOutputStream(game.root)) {
                    output.write(header);
                    copy(input, output);
                }
            }
            JSONObject info = new JSONObject().put("name", name).put("kind", "archive");
            Files.write(new File(staging, "game-info.json").toPath(), info.toString().getBytes(StandardCharsets.UTF_8));
            File destination = new File(home, UUID.randomUUID().toString());
            if (!staging.renameTo(destination)) throw new IOException(context.getString(R.string.cannot_finish_import));
            return new Game(destination, name, "archive");
        } finally {
            remove(staging);
        }
    }

    File prepareDemo() throws IOException {
        File bundle = new File(context.getFilesDir(), "bundled-demo.luna");
        try (InputStream input = context.getAssets().open("demo.luna");
             OutputStream output = new FileOutputStream(bundle)) { copy(input, output); }
        return bundle;
    }

    private String displayName(Uri uri) {
        try (Cursor cursor = context.getContentResolver().query(uri,
                new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (cursor != null && cursor.moveToFirst() && !cursor.isNull(0)) return cursor.getString(0);
        }
        return context.getString(R.string.untitled_game);
    }

    private void copy(InputStream input, OutputStream output) throws IOException {
        byte[] buffer = new byte[128 * 1024];
        int count;
        while ((count = input.read(buffer)) != -1) {
            if (Thread.currentThread().isInterrupted()) throw new InterruptedIOException(context.getString(R.string.import_canceled));
            output.write(buffer, 0, count);
        }
    }

    private void mkdir(File file) throws IOException {
        if (!file.mkdirs() && !file.isDirectory()) throw new IOException(context.getString(R.string.cannot_create_storage));
    }

    void remove(File path) throws IOException {
        if (!path.exists()) return;
        File[] children = path.listFiles();
        if (children != null) for (File child : children) remove(child);
        if (!path.delete()) throw new IOException(context.getString(R.string.cannot_remove_file, path.getName()));
    }
}
