package org.openwalker.app;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import org.json.JSONObject;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Collections;
import java.util.List;

/** Read-only view of device-local artwork. No save or walk state is stored here. */
final class PickerArt {
    private final File manifest, routes;
    private final List<SpeciesArt.Entry> entries;
    final File music;
    private final java.util.Map<Integer,String> descriptions;

    PickerArt(Context context) {
        SharedPreferences prefs=context.getSharedPreferences("asset-packs",Context.MODE_PRIVATE);
        File sprites=asset(context,prefs.getString("sprites",null));
        List<SpeciesArt.Entry> list=Collections.emptyList();
        if(sprites!=null) try { list=AssetPack.spriteSelectors(sprites); }
        catch(Exception ignored){ sprites=null; }
        manifest=sprites;
        entries=list;
        File route=asset(context,prefs.getString("routes",null));
        if(route==null && manifest!=null){
            File legacy=new File(manifest.getParentFile(),AssetArchive.ROUTES);
            if(legacy.isFile())route=legacy;
        }
        routes=route;
        java.util.Map<Integer,String> text=Collections.emptyMap();
        try{text=AssetPack.routeDescriptions(routes);}catch(Exception ignored){}
        descriptions=text;
        music=asset(context,prefs.getString("music",null));
    }

    private static File asset(Context context,String relative){
        if(relative==null)return null;
        try {
            File file=new File(context.getFilesDir(),AssetArchive.path(relative));
            return file.isFile()?file:null;
        } catch(IOException e) { return null; }
    }

    // Pin selected art into the session, independent of future pack imports.
    void embedSessionArt(JSONObject session,int backgroundId) throws Exception {
        session.put("species_namespace","national");
        embed(session.getJSONObject("companion"));
        org.json.JSONArray encounters=session.getJSONArray("encounters");
        for(int i=0;i<encounters.length();i++)embed(encounters.getJSONObject(i));
        try{
            byte[] image=AssetPack.routeFrame(routes,backgroundId);
            if(image!=null)session.getJSONObject("route").put("art",new String(image,StandardCharsets.US_ASCII));
        }catch(Exception ignored){} // retain built-in route fallback
    }
    private void embed(JSONObject mon)throws Exception{
        if(manifest==null)return;
        int[] key={mon.getInt("species"),mon.optInt("form"),mon.optInt("gender"),mon.optBoolean("shiny")?1:0};
        JSONObject result=new JSONObject();
        for(SpeciesArt.Size size:new SpeciesArt.Size[]{SpeciesArt.Size.LARGE,SpeciesArt.Size.SMALL}){
            try{
                String[] paths=SpeciesArt.select(entries,key,0,size);
                if(paths==null)continue;
                int width=size==SpeciesArt.Size.LARGE?64:32,height=size==SpeciesArt.Size.LARGE?48:24;
                org.json.JSONArray pair=new org.json.JSONArray();
                for(String path:paths)pair.put(new String(AssetPack.readFrame(manifest.getParentFile(),path,width,height),StandardCharsets.US_ASCII));
                result.put(size==SpeciesArt.Size.LARGE?"large":"small",pair);
            }catch(Exception ignored){} // partial packs use original placeholder
        }
        if(result.length()>0)mon.put("art",result);
    }

    Bitmap[] pokemon(JSONObject mon) {
        if(manifest==null || mon==null || mon.optBoolean("egg"))return null;
        int[] key={mon.optInt("species"),mon.optInt("form"),mon.optInt("gender"),mon.optBoolean("shiny")?1:0};
        try {
            String[] box=SpeciesArt.select(entries,key,0,SpeciesArt.Size.BOX);
            if(box!=null)try {
                return new Bitmap[]{boxFrame(box[0]),boxFrame(box[1])};
            }catch(Exception ignored){} // a bad optional box frame must not hide valid walker art
            String[] small=SpeciesArt.select(entries,key,0,SpeciesArt.Size.SMALL);
            if(small!=null)return new Bitmap[]{
                indexed(AssetPack.readFrame(manifest.getParentFile(),small[0],32,24),32,24),
                indexed(AssetPack.readFrame(manifest.getParentFile(),small[1],32,24),32,24)};
        }catch(Exception ignored){}
        return null;
    }

    String routeDescription(int id,String fallback){
        String description=descriptions.get(id);
        return description==null?fallback:description;
    }

    Bitmap route(int id){
        try{
            byte[] frame=AssetPack.routeFrame(routes,id);
            return frame==null?null:indexed(frame,32,24);
        }catch(Exception ignored){return null;}
    }

    private Bitmap boxFrame(String path) throws IOException {
        File file=new File(manifest.getParentFile(),AssetArchive.path(path));
        if(!file.isFile() || file.length()>2*1024*1024)throw new IOException("Invalid box icon.");
        if(path.endsWith(".png")){
            BitmapFactory.Options options=new BitmapFactory.Options();options.inJustDecodeBounds=true;
            BitmapFactory.decodeFile(file.toString(),options);
            if(options.outWidth!=32 || options.outHeight!=32 || !"image/png".equals(options.outMimeType))
                throw new IOException("Invalid box frame size.");
            Bitmap bitmap=BitmapFactory.decodeFile(file.toString());
            if(bitmap==null || bitmap.getWidth()!=32 || bitmap.getHeight()!=32)throw new IOException("Invalid box icon.");
            return bitmap;
        }
        if(!path.endsWith(".rgba"))throw new IOException("Unknown box icon encoding.");
        String[] lines=new String(AssetArchive.read(file,16384),StandardCharsets.US_ASCII).split("\\r?\\n");
        if(lines.length!=32)throw new IOException("Invalid box icon height.");
        int[] colors=new int[1024];
        for(int y=0;y<32;y++){
            if(lines[y].length()!=256)throw new IOException("Invalid box row width.");
            for(int x=0;x<32;x++){
                int offset=x*8;
                long rgba=Long.parseLong(lines[y].substring(offset,offset+8),16);
                colors[y*32+x]=(int)((rgba>>>8)|((rgba&255)<<24));
            }
        }
        return Bitmap.createBitmap(colors,32,32,Bitmap.Config.ARGB_8888);
    }

    private static Bitmap indexed(byte[] frame,int width,int height) throws IOException {
        if(frame.length!=width*height)throw new IOException("Invalid art frame.");
        int[] colors=new int[frame.length];
        int[] palette={0xffeef0d9,0xffb6bc9e,0xff777d63,0xff273027};
        for(int i=0;i<frame.length;i++){
            int shade=frame[i]-'0';
            if(frame[i]=='.')colors[i]=Color.TRANSPARENT;
            else if(shade>=0 && shade<4)colors[i]=palette[shade];
            else throw new IOException("Invalid art shade.");
        }
        return Bitmap.createBitmap(colors,width,height,Bitmap.Config.ARGB_8888);
    }
}
