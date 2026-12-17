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
        System.out.println("Completed local history does not block an active wireless walker or step tracking.");
    }
}
