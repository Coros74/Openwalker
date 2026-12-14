package org.openwalker.app;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.List;

/** Select two frames independently per size, using the host sprite pack's
 * species/form/gender/shiny specificity rules. No ROM or gameplay logic. */
final class SpeciesArt {
    static final class Entry {
        final int species, form, gender, shiny; // -1 means wildcard (except species)
        final String[] small, large, box;
        Entry(int species,int form,int gender,int shiny,String[] small,String[] large){
            this(species,form,gender,shiny,small,large,null);
        }
        Entry(int species,int form,int gender,int shiny,String[] small,String[] large,String[] box){
            this.species=species;this.form=form;this.gender=gender;this.shiny=shiny;
            this.small=small;this.large=large;this.box=box;
        }
        int specificity(){
            return (form<0?0:1)+(gender<0?0:1)+(shiny<0?0:1);
        }
        boolean matches(int[] keys,int offset){
            return species==keys[offset] &&
                    (form<0 || form==keys[offset+1]) &&
                    (gender<0 || gender==keys[offset+2]) &&
                    (shiny<0 || shiny==keys[offset+3]);
        }
    }

    enum Size { SMALL,LARGE,BOX }

    static String[] select(List<Entry> entries,int[] keys,int offset,Size size) throws IOException {
        String[] best=null;
        int score=-1;
        boolean tied=false;
        for(Entry entry:entries){
            String[] pair=size==Size.BOX?entry.box:size==Size.LARGE?entry.large:entry.small;
            if(pair==null || !entry.matches(keys,offset))continue;
            int specificity=entry.specificity();
            if(specificity>score){best=pair;score=specificity;tied=false;}
            else if(specificity==score)tied=true;
        }
        if(tied)throw new IOException("Ambiguous "+size.name().toLowerCase(java.util.Locale.ROOT)+" sprite for species "+keys[offset]);
        return best;
    }

    interface FrameReader {
        byte[] read(String path,int width,int height) throws IOException;
    }

    /** Native layout: presence bits for group A/B/C small, then C large;
     * each present pair contains two row-major, indexed frames. */
    static byte[] encounterFrames(List<Entry> entries,int[] keys,FrameReader reader) throws IOException {
        if(keys==null || keys.length!=12)throw new IOException("Invalid encounter identity list.");
        byte[][] pairs=new byte[4][];
        int flags=0;
        for(int i=0;i<4;i++){
            boolean large=i==3;
            String[] paths=select(entries,keys,Math.min(i,2)*4,large?Size.LARGE:Size.SMALL);
            if(paths==null)continue;
            int w=large?64:32,h=large?48:24;
            if(paths.length!=2)throw new IOException("Expected exactly two sprite frames.");
            ByteArrayOutputStream pair=new ByteArrayOutputStream(w*h*2);
            for(String path:paths){
                byte[] pixels=reader.read(path,w,h);
                if(pixels.length!=w*h)throw new IOException("Incorrect sprite frame size.");
                for(byte c:pixels)if(c!='.' && (c<'0'||c>'3'))throw new IOException("Invalid indexed pixel.");
                pair.write(pixels);
            }
            flags|=1<<i;
            pairs[i]=pair.toByteArray();
        }
        ByteArrayOutputStream output=new ByteArrayOutputStream();
        output.write(flags);
        for(byte[] pair:pairs)if(pair!=null)output.write(pair);
        return output.toByteArray();
    }

    static byte[] indexedText(byte[] bytes,String path,int width,int height) throws IOException {
        String text=new String(bytes,StandardCharsets.US_ASCII);
        String[] lines=text.split("\\r?\\n",-1);
        int count=lines.length;
        if(count>0 && lines[count-1].isEmpty())--count;
        if(count!=height)throw new IOException("Incorrect sprite height: "+path);
        ByteArrayOutputStream output=new ByteArrayOutputStream(width*height);
        for(int y=0;y<height;++y){
            if(lines[y].length()!=width)throw new IOException("Incorrect sprite width: "+path);
            for(int x=0;x<width;++x){
                char c=lines[y].charAt(x);
                if(c!='.' && (c<'0'||c>'3'))throw new IOException("Invalid pixel: "+path);
                output.write(c);
            }
        }
        return output.toByteArray();
    }
}
