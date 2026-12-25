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
    enum SendStatus {
        READY, UNAVAILABLE, OUTGOING, WALKING, RECOVERY;
        boolean canOpen() { return this==READY||this==OUTGOING; }
    }

    enum DepartureStatus {
        READY, OUTGOING, BLOCKED;
        boolean canOpen(){return this!=BLOCKED;}
    }
    // The shared picker is available if either destination is valid. A
    // pending outgoing transfer always takes precedence over a fresh pick.
    static DepartureStatus departureStatus(boolean localAvailable,SendStatus remote){
        if(remote==SendStatus.OUTGOING)return DepartureStatus.OUTGOING;
        if(remote==SendStatus.RECOVERY)return DepartureStatus.BLOCKED;
        return localAvailable||remote==SendStatus.READY?DepartureStatus.READY:DepartureStatus.BLOCKED;
    }

    // Sending hosts a separate walk; it does not replace this device's walker
    // registration. Its steps, Watts, catches and items are not blockers.
    static SendStatus sendStatus(boolean enabled,int wireless,boolean registeredCompanion,boolean outgoing) {
        if(!enabled)return SendStatus.UNAVAILABLE;
        if(wireless==ACTIVE)return SendStatus.WALKING;
        if(wireless!=IDLE&&wireless!=REGISTERED)return SendStatus.RECOVERY;
        if(outgoing)return SendStatus.OUTGOING;
        return registeredCompanion?SendStatus.WALKING:SendStatus.READY;
    }
    private WalkLifecycle(){}
}
