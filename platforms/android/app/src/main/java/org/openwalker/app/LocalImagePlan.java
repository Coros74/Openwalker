package org.openwalker.app;

import java.io.IOException;
import java.util.Arrays;

/** A staged HGSS transaction changes only the inactive sector's two chunks. */
final class LocalImagePlan {
    static final int SIZE=0x80000, SECTOR=0x40000, GENERAL=0xf628, STORAGE=0xf700, STORAGE_SIZE=0x12310, FOOTER=16;
    final byte[] before,after;
    final int target;
    LocalImagePlan(byte[] before,byte[] after)throws IOException{
        if(before.length!=SIZE||after.length!=SIZE)throw new IOException("Invalid raw game save size.");
        this.before=before;this.after=after;
        int sector=-1;
        for(int i=0;i<SIZE;i++)if(before[i]!=after[i]){
            int s=i/SECTOR,offset=i%SECTOR;
            if((sector>=0&&sector!=s)||!(offset<GENERAL||(offset>=STORAGE&&offset<STORAGE+STORAGE_SIZE)))
                throw new IOException("Staged save touched unrelated data.");
            sector=s;
        }
        if(sector<0)throw new IOException("No native save transaction was staged.");
        target=sector*SECTOR;
    }
    boolean committed(byte[] current){return Arrays.equals(after,current);}
    // Exact original, exact committed image, or an interrupted write of only
    // the staged bytes. Never overwrite changes from the emulator/other tool.
    boolean canResume(byte[] current){
        if(current.length!=SIZE)return false;
        for(int i=0;i<SIZE;i++)if(current[i]!=before[i]&&current[i]!=after[i])return false;
        return true;
    }
    int[][] ranges(){
        return new int[][]{
            {target,GENERAL-FOOTER},{target+STORAGE,STORAGE_SIZE-FOOTER},
            {target+GENERAL-FOOTER,FOOTER},{target+STORAGE+STORAGE_SIZE-FOOTER,FOOTER}
        };
    }
}
