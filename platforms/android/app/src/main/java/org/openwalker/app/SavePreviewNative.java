package org.openwalker.app;

/** Read-only adapter; independent of the active walker and its checkpoint. */
final class SavePreviewNative {
    private SavePreviewNative() {}
    static { System.loadLibrary("openwalker"); }
    static native String previewHgssSave(byte[] data);
}
