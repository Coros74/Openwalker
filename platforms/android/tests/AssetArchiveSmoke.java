package org.openwalker.app;
import java.io.*;
import java.nio.file.*;
import java.util.zip.*;

public final class AssetArchiveSmoke {
    private static byte[] zip(String... names) throws IOException {
        ByteArrayOutputStream bytes=new ByteArrayOutputStream();
        try(ZipOutputStream archive=new ZipOutputStream(bytes)){
            for(String name:names){
                archive.putNextEntry(new ZipEntry(name));
                archive.write('x');
                archive.closeEntry();
            }
        }
        return bytes.toByteArray();
    }
    private static File unpack(File dir, String... names) throws IOException {
        File stage=Files.createTempDirectory(dir.toPath(),"test-").toFile();
        return AssetArchive.unpack(new ByteArrayInputStream(zip(names)),stage);
    }
    private static void reject(File stage,String... names) throws IOException {
        try { unpack(stage,names); }
        catch(IOException expected){return;}
        throw new AssertionError("Invalid archive accepted.");
    }
    public static void main(String[] args) throws IOException {
        File tmp=Files.createTempDirectory("archive-smoke").toFile();
        try{
            File full=unpack(tmp,"manifest.json","walker.theme.json","native-sound-scores.json",
                    "music/pokewalker-menu.wav","large/001-0.txt");
            if(!new File(full,"music/pokewalker-menu.wav").isFile())throw new AssertionError("Music not extracted.");
            File wrapped=unpack(tmp,"my pack/native-sound-scores.json","__MACOSX/my pack/.hidden");
            if(!wrapped.getName().equals("my pack") || new File(wrapped,"walker.theme.json").exists())
                throw new AssertionError("Wrong partial pack root.");
            File routes=unpack(tmp,"route only/route-backgrounds.json","route only/routes/wood.txt");
            if(!routes.getName().equals("route only") || !new File(routes,"routes/wood.txt").isFile())
                throw new AssertionError("Route-only ZIP root not retained.");
            reject(tmp,"walker.theme.json","other/route-backgrounds.json");
            reject(tmp,"walker.theme.json","../unsafe.txt");
            reject(tmp,"walker.theme.json","WALKER.THEME.JSON");
            reject(tmp,"walker.theme.json","other/native-sound-scores.json");
            reject(tmp,"reference-only.json");
            reject(tmp,"walker.theme.json","large/image.txt","Large/frame.txt");
            reject(tmp,"walker.theme.json","nul.txt");
            reject(tmp,"walker.theme.json","trailing./bad");
            byte[] malformed=zip("walker.theme.json");
            try {
                AssetArchive.unpack(new ByteArrayInputStream(java.util.Arrays.copyOf(malformed,malformed.length-12)),
                        Files.createTempDirectory(tmp.toPath(),"bad-").toFile());
                throw new AssertionError("Truncated ZIP accepted.");
            } catch(IOException expected){}
            try{
                AssetArchive.copy(new ByteArrayInputStream(new byte[5]),new ByteArrayOutputStream(),new byte[4],4);
                throw new AssertionError("Over-limit member accepted.");
            }catch(IOException expected){}
        }finally{AssetArchive.remove(tmp);}
    }
}
