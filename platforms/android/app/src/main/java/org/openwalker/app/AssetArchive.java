package org.openwalker.app;

import java.io.*;
import java.nio.file.*;
import java.util.*;
import java.util.zip.*;

/** Copy ZIP members as regular files into an empty private staging directory. */
final class AssetArchive {
    static final long MAX_BYTES = 128L * 1024 * 1024;
    static final String THEME = "walker.theme.json", SOUND = "native-sound-scores.json",
            SPRITES = "manifest.json", ROUTES = "route-backgrounds.json", MUSIC = "music/pokewalker-menu.wav",
            MUSIC_ROOT = "pokewalker-menu.wav", MUSIC_MP3 = "music/pokewalker-menu.mp3",
            MP3_ROOT = "pokewalker-menu.mp3";

    static String path(String value) throws IOException {
        if (value.length() > 240) throw new IOException("Archive path too long.");
        for (String part : value.split("/", -1))
            if (!part.matches("[ -~]+") || part.chars().anyMatch(c -> "\\:<>|?*\"".indexOf(c)>=0) ||
                    part.endsWith(".") || part.endsWith(" ") ||
                    part.split("\\.",2)[0].toUpperCase(Locale.ROOT).matches("CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9]"))
                throw new IOException("Invalid asset path: " + value);
        return value;
    }

    static File unpack(InputStream source, File staging) throws IOException {
        File zip = new File(staging, "source.zip");
        File out = new File(staging, "assets");
        Files.createDirectory(out.toPath());
        byte[] buf = new byte[16384];
        try {
            try (OutputStream target = Files.newOutputStream(zip.toPath())) {
                copy(source, target, buf, MAX_BYTES);
            }
            try (ZipFile archive = new ZipFile(zip)) {
                if (archive.size() > 20000) throw new IOException("Too many archive entries.");
                Set<String> seen = new HashSet<>();
                Map<String,String> spellings = new HashMap<>();
                long total = 0;
                Enumeration<? extends ZipEntry> entries = archive.entries();
                while (entries.hasMoreElements()) {
                    ZipEntry entry = entries.nextElement();
                    String name = entry.getName();
                    // Common macOS archiver metadata is not an asset.
                    if (name.startsWith("__MACOSX/")) continue;
                    name = path(entry.isDirectory() ? name.substring(0, name.length() - 1) : name);
                    if (!seen.add(name.toLowerCase(Locale.ROOT)))
                        throw new IOException("Duplicate asset path: " + name);
                    for (String prefix=name;;) {
                        String old=spellings.putIfAbsent(prefix.toLowerCase(Locale.ROOT),prefix);
                        if(old!=null && !old.equals(prefix))throw new IOException("Case-conflicting archive path.");
                        int slash=prefix.lastIndexOf('/');
                        if(slash<0)break;
                        prefix=prefix.substring(0,slash);
                    }
                    File file = new File(out, name);
                    if (entry.isDirectory()) {
                        Files.createDirectories(file.toPath());
                        continue;
                    }
                    if (entry.getSize() < 0 || entry.getSize() > MAX_BYTES - total ||
                            entry.getSize() > (name.endsWith("/"+MUSIC_ROOT) || name.equals(MUSIC_ROOT) ||
                                name.endsWith("/"+MP3_ROOT) || name.equals(MP3_ROOT) ? 64L : 2L)*1024*1024)
                        throw new IOException("Asset pack exceeds size limit.");
                    // Never honor ZIP permission bits or create a link, even if the
                    // archive advertises a link. Each entry is a new regular file.
                    Files.createDirectories(file.getParentFile().toPath());
                    CRC32 crc = new CRC32();
                    long length;
                    try (InputStream in = new CheckedInputStream(archive.getInputStream(entry), crc);
                         OutputStream stream = Files.newOutputStream(file.toPath(), StandardOpenOption.CREATE_NEW, StandardOpenOption.WRITE)) {
                        length = copy(in, stream, buf, entry.getSize());
                    }
                    if (length != entry.getSize() || crc.getValue() != entry.getCrc())
                        throw new IOException("Corrupt archive member: " + name);
                    total += length;
                }
                return componentRoot(out);
            }
        } finally {
            Files.deleteIfExists(zip.toPath());
        }
    }

    private static boolean hasComponent(File root) {
        for(String name:new String[]{THEME,SOUND,SPRITES,ROUTES,MUSIC,MUSIC_ROOT,MUSIC_MP3,MP3_ROOT})
            if(new File(root,name).isFile())return true;
        return false;
    }

    private static File componentRoot(File out) throws IOException {
        Set<File> roots=new HashSet<>();
        if(hasComponent(out))roots.add(out);
        File[] entries=out.listFiles();
        if(entries==null)throw new IOException("Unable to inspect ZIP.");
        for(File entry:entries)if(entry.isDirectory() && hasComponent(entry))roots.add(entry);
        File musicFolder=new File(out,"music");
        if(roots.contains(out) && roots.contains(musicFolder) &&
                !new File(musicFolder,THEME).isFile() && !new File(musicFolder,SOUND).isFile() &&
                !new File(musicFolder,SPRITES).isFile() && !new File(musicFolder,ROUTES).isFile())roots.remove(musicFolder);
        if(roots.size()!=1)throw new IOException(roots.isEmpty()
                ?"No supported OpenWalker assets found.":"ZIP contains multiple asset pack folders.");
        File root=roots.iterator().next();
        if(!root.equals(out))for(File entry:entries)if(!entry.equals(root))remove(entry);
        return root;
    }

    static long copy(InputStream source, OutputStream target, byte[] buffer, long max) throws IOException {
        long total = 0;
        for (int n; (n = source.read(buffer)) != -1;) {
            if (n > max - total) throw new IOException("Asset pack exceeds size limit.");
            target.write(buffer, 0, n);
            total += n;
        }
        return total;
    }

    static byte[] read(File file, int max) throws IOException {
        try (InputStream source = new FileInputStream(file); ByteArrayOutputStream buffer = new ByteArrayOutputStream()) {
            copy(source, buffer, new byte[4096], max);
            return buffer.toByteArray();
        }
    }

    static void remove(File f) {
        File[] children = f.listFiles();
        if (children != null) for (File child : children) remove(child);
        f.delete();
    }
}
