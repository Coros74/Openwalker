package org.openwalker.app;
public final class StepTrackingRestartSmoke {
    private static void check(boolean condition) {
        if (!condition) throw new AssertionError("step tracking restart policy");
    }
    public static void main(String[] args) {
        check(StepTrackingRestart.keepBaseline(true, 9, 9, "walk-a", "walk-a"));
        check(!StepTrackingRestart.keepBaseline(false, 9, 9, "walk-a", "walk-a"));
        check(!StepTrackingRestart.keepBaseline(true, 10, 9, "walk-a", "walk-a"));
        check(!StepTrackingRestart.keepBaseline(true, -1, -1, "walk-a", "walk-a"));
        check(!StepTrackingRestart.keepBaseline(true, 9, 9, "walk-b", "walk-a"));
        check(!StepTrackingRestart.keepBaseline(true, 9, 9, "walk-a", null));
    }
}
