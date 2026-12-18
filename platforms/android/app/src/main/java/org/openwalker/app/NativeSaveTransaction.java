package org.openwalker.app;

/** Pure native save-image transformations; local journal owns publication. */
final class NativeSaveTransaction {
    static { System.loadLibrary("openwalker"); }
    private NativeSaveTransaction(){}
    // [staged save, opaque binding, selected-session UTF-8 JSON]
    static native byte[][] depart(byte[] source,int box,int slot,int course,int seed);
    static native byte[] recover(byte[] source,byte[] binding);
    static byte[] returnWalk(byte[] source,byte[] binding,int steps,int watts,
        int[] items,int[] gifts,int[] captures,boolean uncappedXp,int friendshipRolls,
        int seed,int[] natureStarts,int year,int month,int day){
        return stageReturn(source,binding,steps,watts,items,gifts,captures,uncappedXp,
            friendshipRolls,seed,natureStarts,year,month,day,null);
    }
    // summary: Watts actually credited, original/new levels, three species ID slots, XP actually credited.
    static byte[] stageReturn(byte[] source,byte[] binding,int steps,int watts,
        int[] items,int[] gifts,int[] captures,boolean uncappedXp,int friendshipRolls,
        int seed,int[] natureStarts,int year,int month,int day,int[] summary) {
        return stageReturnWithTrainer(source,binding,steps,watts,items,gifts,captures,uncappedXp,
            friendshipRolls,seed,natureStarts,year,month,day,summary,null);
    }
    static native byte[] stageReturnWithTrainer(byte[] source,byte[] binding,int steps,int watts,
        int[] items,int[] gifts,int[] captures,boolean uncappedXp,int friendshipRolls,
        int seed,int[] natureStarts,int year,int month,int day,int[] summary,byte[] supplement);
    static native byte[] stagePortableReturn(byte[] source,byte[] binding,int steps,int watts,
        int[] items,int[] gifts,int[] captures,boolean uncappedXp,int friendshipRolls,
        int seed,int[] natureStarts,int year,int month,int day,int[] summary,byte[] supplement,String verifiedTag);
    static native byte[] stageReturnWithCarry(byte[] source,byte[] binding,int steps,int watts,
        int[] items,int[] gifts,int[] captures,boolean uncappedXp,int friendshipRolls,
        int seed,int[] natureStarts,int year,int month,int day,int[] summary,byte[] supplement,
        byte[] priorBinding,int priorSteps,int priorWatts,int[] priorItems,int[] priorGifts,byte[] priorSupplement);
    static native byte[] attachPortableTrainerCards(byte[] carried,byte[] occupiedCards);
    static native int compareRegisteredSave(byte[] priorBinding,byte[] selectedBinding);
    // Empty registered interval, with no native outgoing slot. Summary
    // retains the original layout plus a fourth species at index 7.
    static byte[] stageEmptyReturn(byte[] source,byte[] previousBinding,int steps,int watts,
        int[] items,int[] gifts,int[] captures,boolean joined,int encounterSeed,int[] natureStarts,
        int joiningNatureStart,int captureSeed,int year,int month,int day,int[] summary){
        return stageEmptyReturnWithTrainer(source,previousBinding,steps,watts,items,gifts,captures,
            joined,encounterSeed,natureStarts,joiningNatureStart,captureSeed,year,month,day,summary,null);
    }
    static native byte[] stageEmptyReturnWithTrainer(byte[] source,byte[] previousBinding,int steps,int watts,
        int[] items,int[] gifts,int[] captures,boolean joined,int encounterSeed,int[] natureStarts,
        int joiningNatureStart,int captureSeed,int year,int month,int day,int[] summary,byte[] supplement);
    static native boolean validSession(byte[] json);
}
