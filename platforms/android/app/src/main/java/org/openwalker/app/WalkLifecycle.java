package org.openwalker.app;

/** Rules shared by the Activity and the hardware-step service. A completed
 * local transfer is history, not ownership of the current wireless walk. */
final class WalkLifecycle {
    static final int IDLE=0, PREPARED=1, ACTIVE=2, FROZEN=3, DAMAGED=4, RECOVERY=5, REGISTERED=6, REGISTERED_FROZEN=7;
    static boolean canTrack(String localPhase,int wireless) {return canTrack(localPhase,wireless,false);}
    static boolean canTrack(String localPhase,int wireless,boolean localRegistered) {
        if(wireless==ACTIVE||wireless==REGISTERED)
            return "none".equals(localPhase)||"complete".equals(localPhase);
        if(wireless!=IDLE)return false;
        return "none".equals(localPhase)||"walking".equals(localPhase)||(localRegistered&&"complete".equals(localPhase));
    }
    private WalkLifecycle(){}
}
