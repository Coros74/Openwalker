package org.openwalker.app;

/** Keep a persisted sensor baseline only when Android restarts the same tracking session. */
final class StepTrackingRestart {
    private StepTrackingRestart() {}
    static boolean keepBaseline(boolean systemRestart, int boot, int savedBoot,
                                String profile, String savedProfile) {
        return systemRestart && boot >= 0 && boot == savedBoot &&
                profile != null && profile.equals(savedProfile);
    }
}
