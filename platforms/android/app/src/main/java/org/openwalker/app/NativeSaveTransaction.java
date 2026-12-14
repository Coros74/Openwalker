package org.openwalker.app;

/** Pure native save-image transformations; local journal owns publication. */
final class NativeSaveTransaction {
    static { System.loadLibrary("openwalker"); }
    private NativeSaveTransaction(){}
    // [staged save, opaque binding, selected-session UTF-8 JSON]
    static native byte[][] depart(byte[] source,int box,int slot,int course,int seed);
    static native byte[] recover(byte[] source,byte[] binding);
    static native byte[] returnWalk(byte[] source,byte[] binding,int steps,int watts,
        int[] items,int[] gifts,int[] captures,boolean uncappedXp,int friendshipRolls,
        int seed,int[] natureStarts,int year,int month,int day);
    static native boolean validSession(byte[] json);
}
