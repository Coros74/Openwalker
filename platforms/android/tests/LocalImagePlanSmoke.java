package org.openwalker.app;

import java.io.IOException;
import java.util.Arrays;
public final class LocalImagePlanSmoke {
    static void check(boolean value){if(!value)throw new AssertionError("invalid image-plan behavior");}
    public static void main(String[] args)throws Exception{
        byte[] before=new byte[LocalImagePlan.SIZE],after=before.clone();
        after[0x40000+10]=7;after[0x40000+LocalImagePlan.STORAGE+64]=8;
        after[0x40000+LocalImagePlan.GENERAL-1]=9;
        LocalImagePlan p=new LocalImagePlan(before,after);
        check(p.target==0x40000&&p.canResume(before)&&p.canResume(after)&&p.committed(after)&&!p.committed(before));
        byte[] interrupted=before.clone();interrupted[0x40000+10]=7;check(p.canResume(interrupted));
        interrupted[10]=4;check(!p.canResume(interrupted));
        interrupted[10]=0;interrupted[0x40000+10]=6;check(!p.canResume(interrupted));
        int[][] ranges=p.ranges();byte[] written=before.clone();
        for(int[] r:ranges)System.arraycopy(after,r[0],written,r[0],r[1]);
        check(Arrays.equals(written,after)&&ranges[2][1]==16&&ranges[3][1]==16);
        after[4]=1;
        try{new LocalImagePlan(before,after);throw new AssertionError("cross-sector edit accepted");}
        catch(IOException expected){}
        after[4]=0;after[0x40000+0x23000]=1;
        try{new LocalImagePlan(before,after);throw new AssertionError("unrelated record edit accepted");}
        catch(IOException expected){}
        System.out.println("Local save publication: inactive chunk ranges, partial retry and conflict rejection passed.");
    }
}
