package org.openwalker.app;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;

/** Read indexed animation frames from a validated national sprite pack. */
final class DemoSpritePack {
    interface Reader { byte[] read(String path, int limit) throws IOException; }

    static void appendFrame(Reader reader,ByteArrayOutputStream output,String path,int width,int height) throws IOException {
        if(!path.endsWith(".txt"))throw new IOException("Expected canonical .txt indexed sprite: "+path);
        output.write(SpeciesArt.indexedText(reader.read(path,8192),path,width,height));
    }

    static byte[] frames(Reader reader,JSONObject base) throws Exception {
        ByteArrayOutputStream result=new ByteArrayOutputStream(7680);
        for(String kind:new String[]{"large","small"}){
            JSONArray frames=base.getJSONArray(kind);
            if(frames.length()!=2)throw new IOException("Bulbasaur requires exactly two "+kind+" frames.");
            for(int f=0;f<2;++f)appendFrame(reader,result,frames.getString(f),
                    kind.equals("large")?64:32,kind.equals("large")?48:24);
        }
        return result.toByteArray();
    }
}
