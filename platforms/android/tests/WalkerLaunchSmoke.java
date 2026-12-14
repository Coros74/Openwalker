package org.openwalker.app;

import java.nio.file.Files;
import java.nio.file.Path;

/** Native launcher policy exercised in a fresh process for each storage state. */
public final class WalkerLaunchSmoke {
    private static void check(boolean result) {
        if (!result) throw new AssertionError("Unexpected walker launch state");
    }

    public static void main(String[] args) throws Exception {
        String dir = args[0], mode = args[1];
        switch (mode) {
            case "fresh":
                check(!NativeWalker.launchWalker(dir));
                try (java.util.stream.Stream<Path> files = Files.list(Path.of(dir))) {
                    check(files.findAny().isEmpty());
                }
                check(NativeWalker.init(dir) == null);
                check(!NativeWalker.activeWalk() && !NativeWalker.launchWalker(dir));
                break;
            case "demo":
                check(!NativeWalker.launchWalker(dir));
                check(!NativeWalker.activeWalk());
                break;
            case "bound":
                check(NativeWalker.launchWalker(dir));
                check(NativeWalker.activeWalk() && NativeWalker.init(dir) == null);
                break;
            case "bad":
                Path damaged = Path.of(dir, "walker.a");
                byte[] original = {1, 2, 3, 4};
                Files.write(damaged, original);
                check(NativeWalker.launchWalker(dir));
                check(NativeWalker.init(dir) != null);
                check(java.util.Arrays.equals(original, Files.readAllBytes(damaged)));
                check(!Files.exists(Path.of(dir, "walker.session.json")));
                break;
            default: throw new AssertionError(mode);
        }
    }
}
