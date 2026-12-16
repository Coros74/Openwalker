package org.openwalker.app;

/** Rules shared by the Activity and the hardware-step service. A completed
 * local transfer is history, not ownership of the current wireless walk. */
final class WalkLifecycle {
    static final int IDLE=0, PREPARED=1, ACTIVE=2, FROZEN=3, DAMAGED=4, RECOVERY=5;
    static boolean wirelessOwnsWalker(int state) {
        return state==ACTIVE||state==FROZEN;
    }
    static boolean hubAfterLocalCompletion(int state,boolean settings) {
        // The retained receipt must not bounce a newly activated wireless
        // session back to the hub as soon as the walker opens.
        return !wirelessOwnsWalker(state)&&!settings;
    }
    static boolean canTrack(String localPhase,int wireless) {
        if(wireless==ACTIVE)
            return "none".equals(localPhase)||"complete".equals(localPhase);
        if(wireless!=IDLE)return false;
        return "none".equals(localPhase)||"walking".equals(localPhase);
    }
    private WalkLifecycle(){}
}
