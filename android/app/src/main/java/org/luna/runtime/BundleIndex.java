package org.luna.runtime;

import java.io.*;
import java.nio.*;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.util.zip.CRC32;

/** Bounded index-only discovery; the native reader validates members at launch. */
final class BundleIndex {
    static boolean hasManifest(File file) {
        try (FileInputStream input = new FileInputStream(file)) {
            return hasManifest(input.getChannel());
        } catch (IOException | RuntimeException error) { return false; }
    }

    static boolean hasManifest(FileChannel channel) throws IOException {
        long size = channel.size();
        if (size < 80) return false;
        ByteBuffer header = read(channel, 0, 32), footer = read(channel, size - 48, 48);
        if (!magic(header, "LUNAPACK") || header.getInt(8) != 2 || header.getInt(12) != 262144 ||
                crc(header, 28) != header.getInt(28) || !magic(footer, "LUNAEND2") ||
                crc(footer, 44) != footer.getInt(44) || footer.getInt(40) != header.getInt(28)) return false;
        long offset = footer.getLong(8), length = footer.getLong(16);
        int count = footer.getInt(32);
        if (offset < 32 || offset > size - 48 || length != size - 48 - offset ||
                length > 64 * 1024 * 1024 || footer.getLong(24) != size || count < 0 || count > length / 17) return false;
        ByteBuffer index = read(channel, offset, (int) length);
        if (crc(index, (int) length) != footer.getInt(36)) return false;
        boolean found = false;
        for (int i = 0; i < count; i++) {
            if (index.remaining() < 16) return false;
            int len = index.getInt(), chunks = index.getInt();
            long raw = index.getLong();
            if (len < 1 || len > 4096 || chunks < 0 || raw < 0 ||
                    chunks != raw / 262144 + (raw % 262144 == 0 ? 0 : 1) ||
                    len + 32L * chunks > index.remaining()) return false;
            byte[] name = new byte[len];
            index.get(name);
            found |= "game.json".equals(new String(name, StandardCharsets.UTF_8));
            index.position(index.position() + chunks * 32);
        }
        return found && !index.hasRemaining();
    }
    private static ByteBuffer read(FileChannel channel, long offset, int length) throws IOException {
        ByteBuffer bytes = ByteBuffer.allocate(length).order(ByteOrder.LITTLE_ENDIAN);
        while (bytes.hasRemaining()) {
            int n = channel.read(bytes, offset + bytes.position());
            if (n <= 0) throw new EOFException("Cannot read bundle index");
        }
        bytes.flip();
        return bytes;
    }
    private static boolean magic(ByteBuffer bytes, String value) {
        for (int i = 0; i < value.length(); i++) if (bytes.get(i) != value.charAt(i)) return false;
        return true;
    }
    private static int crc(ByteBuffer bytes, int length) {
        CRC32 crc = new CRC32();
        crc.update(bytes.array(), 0, length);
        return (int) crc.getValue();
    }
}
