package org.openwalker.app;

import java.util.Arrays;
import java.util.List;

/** Real JNI, native renderer and checkpoint, with generated art only. */
public final class EncounterArtSmoke {
    static void check(boolean condition,String why){
        if(!condition)throw new AssertionError(why);
    }
    static void press(int... keys){for(int key:keys)check(NativeWalker.press(key),"native key");}
    static void frame(int elapsed,int[] pixels){check(NativeWalker.frame(elapsed,false,pixels),"native render");}
    static void uniform(int[] pixels,int x,int y,int shade,String why){
        for(int j=0;j<24;++j)for(int i=0;i<32;++i)
            check(pixels[(y+j)*96+x+i]==shade,why+" at "+i+","+j);
    }
    public static void main(String[] args) throws Exception {
        check(NativeWalker.init(args[0])==null,"prepared demo profile");
        int[] keys=NativeWalker.demoEncounterKeys();
        check(keys!=null && keys.length==12 && keys[8]==16,"current saved group C is Pidgey");
        List<SpeciesArt.Entry> pack=List.of(
                new SpeciesArt.Entry(16,-1,-1,-1,new String[]{"arc-606-0","arc-606-1"},null));
        byte[] art=SpeciesArt.encounterFrames(pack,keys,(path,w,h)->{
            byte[] result=new byte[w*h];Arrays.fill(result,(byte)'3');return result;
        });
        check(art[0]==4 && art.length==1537,"selected only Pidgey's two small frames");
        check(NativeWalker.demoEncounterArt(art,false)==null,"JNI validates presence mask");
        int[] pixels=new int[96*64];
        press(0,0,1,2); // inventory; select Pidgey caught before import
        frame(0,pixels);
        int[] before=pixels.clone();
        check(NativeWalker.demoEncounterArt(art,false)==null,"validation does not change view");
        frame(0,pixels);
        check(Arrays.equals(before,pixels),"validate does not apply pixels");
        check(NativeWalker.demoEncounterArt(art,true)==null,"apply Pidgey art");
        frame(0,pixels);
        uniform(pixels,60,24,0xff273027,"previous catch shows Pidgey art");
        byte[] invalid=art.clone();invalid[1]='x';
        check(NativeWalker.demoEncounterArt(invalid,true)!=null,"invalid pixel rejected");
        check(NativeWalker.demoEncounterArt(new byte[]{4},true)!=null,"truncated pair rejected");
        check(NativeWalker.demoEncounterArt(new byte[]{16},true)!=null,"unknown flag rejected");
        frame(0,pixels);
        uniform(pixels,60,24,0xff273027,"rejected imports keep existing art");
        check(NativeWalker.demoEncounterArt(null,true)==null,"restore encounter defaults");
        frame(0,pixels);
        check(Arrays.equals(before,pixels),"default artwork restored");
        check(NativeWalker.demoEncounterArt(art,true)==null,"reapply species art");
        press(1); // inventory -> home
        press(2,1); // radar
        frame(157,pixels);
        press(2,1); // RNG seed nine selects patch one
        frame(500,pixels);
        frame(3250,pixels);
        uniform(pixels,8,0,0xff273027,"wild Pidgey shows imported frame in actual battle");
        press(1,1); // acknowledge encounter and throw
        frame(2250,pixels);
        press(1); // accept catch
        press(0,0,1,2,2); // inventory, second caught Pidgey
        frame(0,pixels);
        uniform(pixels,60,24,0xff273027,"new catch shows same species art");
        check(NativeWalker.save(),"persist actual catch and original profile");
        System.out.println("Native Pidgey encounter, existing catch and new capture art verified");
    }
}
