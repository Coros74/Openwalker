package org.openwalker.app;

public final class WalkLifecycleSmoke {
    private static void check(boolean ok) {
        if(!ok)throw new AssertionError("Walk lifecycle policy failed");
    }
    public static void main(String[] args) {
        check(WalkLifecycle.canTrack("complete",WalkLifecycle.ACTIVE));
        check(WalkLifecycle.canTrack("none",WalkLifecycle.ACTIVE));
        check(WalkLifecycle.canTrack("complete",WalkLifecycle.REGISTERED));
        check(WalkLifecycle.canTrack("none",WalkLifecycle.REGISTERED));
        check(WalkLifecycle.canTrack("walking",WalkLifecycle.IDLE));
        check(!WalkLifecycle.canTrack("complete",WalkLifecycle.IDLE));
        check(WalkLifecycle.canTrack("complete",WalkLifecycle.IDLE,true));
        check(!WalkLifecycle.canTrack("returning",WalkLifecycle.IDLE,true));
        check(!WalkLifecycle.canTrack("walking",WalkLifecycle.ACTIVE));
        for(int state: new int[]{WalkLifecycle.PREPARED,WalkLifecycle.FROZEN,WalkLifecycle.DAMAGED,WalkLifecycle.RECOVERY,WalkLifecycle.REGISTERED_FROZEN})
            for(String phase:new String[]{"walking","complete","none","returning","departing"})
                check(!WalkLifecycle.canTrack(phase,state));
        for(String phase:new String[]{"returning","departing"}){
            check(!WalkLifecycle.canTrack(phase,WalkLifecycle.IDLE));
            check(!WalkLifecycle.canTrack(phase,WalkLifecycle.ACTIVE));
            check(!WalkLifecycle.canTrack(phase,WalkLifecycle.REGISTERED));
        }
        for(int state:new int[]{WalkLifecycle.IDLE,WalkLifecycle.REGISTERED}){
            check(WalkLifecycle.sendStatus(true,state,false,false)==WalkLifecycle.SendStatus.READY);
            check(WalkLifecycle.sendStatus(true,state,true,false)==WalkLifecycle.SendStatus.WALKING);
            check(WalkLifecycle.sendStatus(true,state,false,true)==WalkLifecycle.SendStatus.OUTGOING);
            check(WalkLifecycle.sendStatus(false,state,false,false)==WalkLifecycle.SendStatus.UNAVAILABLE);
        }
        check(WalkLifecycle.SendStatus.READY.canOpen());
        check(WalkLifecycle.SendStatus.OUTGOING.canOpen()); // Opens recovery, never starts a second send.
        check(!WalkLifecycle.SendStatus.WALKING.canOpen());
        check(!WalkLifecycle.SendStatus.UNAVAILABLE.canOpen());
        check(!WalkLifecycle.SendStatus.RECOVERY.canOpen());
        check(WalkLifecycle.sendStatus(true,WalkLifecycle.ACTIVE,false,false)==WalkLifecycle.SendStatus.WALKING);
        for(int state:new int[]{WalkLifecycle.PREPARED,WalkLifecycle.FROZEN,WalkLifecycle.DAMAGED,
                WalkLifecycle.RECOVERY,WalkLifecycle.REGISTERED_FROZEN})
            check(WalkLifecycle.sendStatus(true,state,false,true)==WalkLifecycle.SendStatus.RECOVERY);
        System.out.println("Walk tracking, empty-walker sends and interrupted-transfer guards passed.");
    }
}
