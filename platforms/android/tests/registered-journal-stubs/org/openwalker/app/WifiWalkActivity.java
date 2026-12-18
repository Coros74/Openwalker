package org.openwalker.app;

import android.content.Context;

/** This fixture exercises local transfers without a running wireless worker. */
final class WifiWalkActivity {
    static final int REGISTERED=6;
    static int state(Context context){return 0;}
    static byte[] nativeApproveLocalTarget(String path,String session,String token){
        throw new AssertionError("Local-only fixture unexpectedly started wireless activation.");
    }
    static boolean nativeFinishLocalTarget(String path,String session){
        throw new AssertionError("Local-only fixture unexpectedly retired wireless registration.");
    }
}
