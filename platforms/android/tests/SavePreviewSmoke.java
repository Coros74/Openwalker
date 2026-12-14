package org.openwalker.app;

import java.nio.file.Files;
import java.nio.file.Path;

/** The fixture driver compares this actual JNI response with the Python adapter. */
public final class SavePreviewSmoke {
    public static void main(String[] args) throws Exception {
        if (args.length == 0) {
            String error = SavePreviewNative.previewHgssSave(null);
            if (error == null || !error.contains("\"ok\":false")) throw new AssertionError("null save");
            return;
        }
        for (String file : args) {
            byte[] data = Files.readAllBytes(Path.of(file));
            byte[] original = data.clone();
            String json = SavePreviewNative.previewHgssSave(data);
            if (!java.util.Arrays.equals(original, data)) throw new AssertionError("preview mutated save");
            if (json == null) throw new AssertionError("missing preview");
            System.out.println(json);
        }
    }
}
