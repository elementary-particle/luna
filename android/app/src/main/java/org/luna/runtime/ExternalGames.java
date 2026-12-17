package org.luna.runtime;

import java.io.File;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/** Only immediate bundle files are listed; loose directories are never game entries. */
final class ExternalGames {
    static List<File> scan(File directory) {
        List<File> games = new ArrayList<>();
        File[] children = directory == null ? null : directory.listFiles();
        if (children == null) return games;
        for (File child : children) {
            if (child.getName().startsWith(".") || Files.isSymbolicLink(child.toPath())) continue;
            if (child.isFile() && child.getName().toLowerCase(Locale.ROOT).endsWith(".luna")) {
                if (BundleIndex.hasManifest(child)) games.add(child);
            }
        }
        return games;
    }
}
