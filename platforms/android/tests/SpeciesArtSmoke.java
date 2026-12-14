package org.openwalker.app;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.List;

public final class SpeciesArtSmoke {
    private static void check(boolean condition,String why){
        if(!condition)throw new AssertionError(why);
    }
    private static String[] pair(String name){return new String[]{name+"0",name+"1"};}
    private static byte[] frame(String path,int width,int height){
        byte[] pixels=new byte[width*height];
        Arrays.fill(pixels,(byte)path.charAt(path.length()-2));
        return pixels;
    }
    private static SpeciesArt.Entry entry(int species,int form,int gender,int shiny,String[] small,String[] large){
        return new SpeciesArt.Entry(species,form,gender,shiny,small,large);
    }
    public static void main(String[] args) throws Exception {
        // Paths intentionally bear no relationship to the National ID.
        int[] keys={161,0,0,0, 201,4,1,0, 16,0,0,0};
        List<SpeciesArt.Entry> pack=List.of(
                entry(16,-1,-1,-1,pair("arc/member-607-3"),pair("arc/member-712-1")),
                entry(161,-1,-1,-1,pair("1"),null),
                entry(201,-1,-1,-1,pair("1"),null),
                entry(201,4,-1,-1,pair("2"),null),
                entry(201,4,1,-1,pair("3"),null),
                entry(201,4,1,1,pair("0"),null));
        byte[] frames=SpeciesArt.encounterFrames(pack,keys,SpeciesArtSmoke::frame);
        check(frames.length==1+3*1536+6144 && frames[0]==15,"all required pairs present");
        check(frames[1]=='1',"Sentret uses its manifest selector");
        check(frames[1+1536]=='3',"form+gender specificity beats base and nonmatching shiny");
        check(frames[1+3072]=='3',"Pidgey maps to archive member, not species filename");
        check(frames[1+4608]=='1',"Pidgey's large art uses independent pair for joining");
        check(SpeciesArt.encounterFrames(List.of(),keys,SpeciesArtSmoke::frame)[0]==0,"absent species fall back");
        byte[] partial=SpeciesArt.encounterFrames(List.of(pack.get(0)),keys,SpeciesArtSmoke::frame);
        check(partial[0]==12 && partial.length==1+1536+6144,"partial pack flags only matched group C");
        try{SpeciesArt.encounterFrames(List.of(pack.get(0),pack.get(0)),keys,SpeciesArtSmoke::frame);
            throw new AssertionError("ambiguous mapping accepted");
        }catch(IOException expected){}
        try{SpeciesArt.encounterFrames(pack,keys,(path,w,h)->new byte[]{'3'});
            throw new AssertionError("invalid frame size accepted");
        }catch(IOException expected){}
        List<SpeciesArt.Entry> picker=List.of(
            new SpeciesArt.Entry(16,-1,-1,-1,pair("small1"),null,pair("box1")),
            new SpeciesArt.Entry(16,-1,0,-1,null,null,pair("box2")));
        check(Arrays.equals(SpeciesArt.select(picker,keys,8,SpeciesArt.Size.BOX),pair("box2")),
              "picker uses exact variant box icon");
        check(Arrays.equals(SpeciesArt.select(picker,keys,8,SpeciesArt.Size.SMALL),pair("small1")),
              "picker fallback uses independent small icon selector");
        check(SpeciesArt.select(List.of(picker.get(0)),keys,0,SpeciesArt.Size.BOX)==null,
              "absent box icon does not map unrelated species");
        byte[] indexed=SpeciesArt.indexedText("012.\r\n3.20\r\n".getBytes(StandardCharsets.US_ASCII),"sample.txt",4,2);
        check(Arrays.equals(indexed,"012.3.20".getBytes(StandardCharsets.US_ASCII)),"indexed frame preserves shades and mask");
        try{SpeciesArt.indexedText("012x\n3.20\n".getBytes(StandardCharsets.US_ASCII),"bad.txt",4,2);
            throw new AssertionError("invalid pixel accepted");
        }catch(IOException expected){}
        System.out.println("Manifest species, variant, partial pack and frame selection passed");
    }
}
