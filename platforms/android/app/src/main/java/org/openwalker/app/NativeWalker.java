package org.openwalker.app;

/** Device layer only. All calls are serialized on Android's main looper. */
final class NativeWalker {
    static { System.loadLibrary("openwalker"); }
    static native String init(String filesDir);
    // Route bound walks and damaged existing state to the walker; no fresh profile is created.
    static native boolean launchWalker(String filesDir);
    static native boolean activeWalk();
    static native boolean registeredWalk();
    static native boolean cleanRegistered();
    static native boolean emptyRegistration();
    static native boolean registeredCompanion();
    static native int returnDestination();
    static native void setReceiveAvailable(boolean available);
    static native boolean receiveRequested();
    static native String peerName();
    static native boolean remoteWalk();
    static native boolean refreshRemoteWalk();
    static native String localReturnResult();
    // 32x24 ARGB pixels, transparent edges: companion, encounter, item or trainer gift.
    static native int[] journalArt(int kind,int encounter,int frame);
    static native boolean finishLocalWalk(String walkId);
    static native boolean retainLocalSuccessor(String filesDir,String walkId,int completedSequence,String frozenResult);
    static native boolean cleanLocalRegistration(String filesDir);
    static native String localReplacementResult(String filesDir);
    static native boolean hasRemoteRegistration(String filesDir);
    static native boolean save();
    static native String theme(byte[] document, boolean apply);
    static native String soundTheme(byte[] document, boolean apply);
    static native boolean canImportDemoArt();
    static native int demoBackgroundId();
    static native String demoRouteArt(byte[] data, boolean apply);
    static native String demoArt(byte[] data, boolean apply);
    // Three quads: species, form, gender, shiny; exact current demo session.
    static native int[] demoEncounterKeys();
    static native String demoEncounterArt(byte[] data, boolean apply);
    static native boolean canSetDemoNoSleep();
    static native boolean demoNoSleep(boolean enabled);
    static native boolean noSleep();
    static native void resumeNoSleep(int awayMs);
    static native String trackingProfile();
    static native boolean resetCounter();
    static native boolean sample(long total);
    static native boolean press(int button);
    static native boolean frame(int elapsedMs, boolean held, int[] pixels);
    static native int takeSound();
    static native short[] tone(int sound);
    static native void battery(int level);
    static native boolean awake();
    private NativeWalker() {}
}
