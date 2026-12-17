package org.luna.runtime;

import java.io.File;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Set;
import java.util.stream.Collectors;

public final class ExternalGamesTest {
    public static void main(String[] args) throws Exception {
        Path root = Files.createTempDirectory("luna-external-test");
        try {
            Files.copy(Path.of(args[0]), root.resolve("game.luna"));
            Files.copy(Path.of(args[0]), root.resolve("UPPER.LUNA"));
            Files.copy(Path.of(args[1]), root.resolve("resources.luna"));
            Files.write(root.resolve("invalid.luna"), new byte[] {4});
            Files.write(root.resolve(".hidden.luna"), new byte[0]);
            Files.write(root.resolve("notes.txt"), new byte[0]);
            Files.createDirectory(root.resolve("loose"));
            Files.write(root.resolve("loose/main.lua"), new byte[0]);
            Files.createDirectory(root.resolve("manifest"));
            Files.write(root.resolve("manifest/game.json"), new byte[0]);
            Files.write(root.resolve("manifest/assets.luna"), new byte[0]);
            Files.createDirectory(root.resolve("empty"));
            Files.createSymbolicLink(root.resolve("link.luna"), root.resolve("game.luna"));
            Set<String> names = ExternalGames.scan(root.toFile()).stream().map(File::getName).collect(Collectors.toSet());
            if (!names.equals(Set.of("game.luna", "UPPER.LUNA"))) throw new AssertionError(names);
            if (!ExternalGames.scan(null).isEmpty()) throw new AssertionError("unavailable storage");
            if (!ExternalGames.scan(root.resolve("missing").toFile()).isEmpty()) throw new AssertionError("missing storage");
            Files.delete(root.resolve("game.luna"));
            if (ExternalGames.scan(root.toFile()).stream().anyMatch(f -> f.getName().equals("game.luna"))) throw new AssertionError("stale entry");
            if (Files.readAllBytes(root.resolve("UPPER.LUNA"))[0] != 76) throw new AssertionError();
            System.out.println("External game scan tests passed");
        } finally {
            try (var paths = Files.walk(root)) {
                for (Path path : paths.sorted(java.util.Comparator.reverseOrder()).collect(Collectors.toList())) Files.delete(path);
            }
        }
    }
}
