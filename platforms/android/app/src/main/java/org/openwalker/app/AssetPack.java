package org.openwalker.app;

import org.json.*;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import android.graphics.BitmapFactory;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;

final class AssetPack {
    final File root;
    final byte[] theme, sound, demo;
    final File sprites, routes, music;
    private final Set<File> retained = new HashSet<>();

    AssetPack(File root) throws Exception {
        this.root = root;
        theme = optional(AssetArchive.THEME, 65536);
        sound = optional(AssetArchive.SOUND, 16384);
        File manifest = new File(root, AssetArchive.SPRITES);
        JSONObject manifestDoc = manifest.isFile() ? json(AssetArchive.SPRITES,1024*1024) : null;
        // Standalone theme exports include an authoring-only manifest without sprites.
        sprites = manifestDoc!=null && (manifestDoc.has("entries") || manifestDoc.has("species_namespace"))
                ? manifest : null;
        if(manifestDoc!=null && sprites==null && theme==null)
            throw new IOException("No playable sprite or interface theme in manifest.json.");
        demo = sprites == null ? null : validateSprites();
        File routesFile=new File(root,AssetArchive.ROUTES);
        routes=routesFile.isFile()?routesFile:null;
        if(routes!=null)validateRoutes();
        File track=null;
        for(String path:new String[]{AssetArchive.MUSIC,AssetArchive.MUSIC_ROOT,AssetArchive.MUSIC_MP3,AssetArchive.MP3_ROOT}){
            File file=new File(root,path);
            if(!file.isFile())continue;
            if(track!=null)throw new IOException("More than one menu track.");
            track=file;
        }
        music=track;
        if (music != null) {
            retained.add(music);
            MediaExtractor media = new MediaExtractor();
            try {
                media.setDataSource(music.getAbsolutePath());
                if (media.getTrackCount()!=1 || !Objects.toString(media.getTrackFormat(0)
                        .getString(MediaFormat.KEY_MIME),"").startsWith("audio/"))
                    throw new IOException("Invalid menu audio.");
            } finally { media.release(); }
        }
        // Keep the validated canonical data and native theme/music files,
        // not arbitrary members or optional PNG previews unreferenced by
        // the manifest. The source ZIP remains unchanged.
        trim(root);
    }

    private void trim(File directory) throws IOException {
        File[] files=directory.listFiles();
        if(files==null)throw new IOException("Unable to list extracted assets.");
        for(File file:files){
            if(file.isDirectory()){
                trim(file);
                String[] remaining=file.list();
                if(remaining!=null && remaining.length==0 && !file.delete())
                    throw new IOException("Unable to clean empty asset folder.");
            }else if(!retained.contains(file) && !file.delete())
                throw new IOException("Unable to clean unrelated asset member.");
        }
    }

    private byte[] optional(String path, int limit) throws IOException {
        File file = new File(root,path);
        if(!file.isFile())return null;
        retained.add(file);
        return AssetArchive.read(file,limit);
    }

    private File asset(String path) throws IOException {
        File file = new File(root, AssetArchive.path(path));
        if (!file.isFile() || file.length() > 2 * 1024 * 1024)
            throw new IOException("Missing or oversized sprite: " + path);
        retained.add(file);
        return file;
    }

    private JSONObject json(String path, int limit) throws Exception {
        return new JSONObject(new String(AssetArchive.read(asset(path),limit), StandardCharsets.UTF_8));
    }

    private byte[] validateSprites() throws Exception {
        JSONObject doc = json(AssetArchive.SPRITES, 1024*1024);
        String namespace = label(doc,"species_namespace",80);
        JSONArray records = doc.getJSONArray("entries");
        if (number(doc,"schema",1,1)!=1 || namespace.isEmpty() || namespace.length()>80 ||
                records.length()<1 || records.length()>8192) throw new IOException("Invalid sprite manifest.");
        Set<String> selectors = new HashSet<>(), assets = new HashSet<>();
        JSONObject base = null;
        for (int i=0; i<records.length(); i++) {
            JSONObject entry = records.getJSONObject(i);
            int species = number(entry,"species",1,65535);
            int form = entry.has("form") ? number(entry,"form",0,255) : -1;
            int gender = entry.has("gender") ? number(entry,"gender",0,255) : -1;
            Object shiny = entry.opt("shiny");
            if (shiny!=null && !(shiny instanceof Boolean)) throw new IOException("Invalid shiny selector.");
            boolean any = false;
            for (String kind : new String[]{"large","small","box"}) {
                if (!entry.has(kind)) continue;
                any = true;
                if (!selectors.add(species+":"+form+":"+gender+":"+shiny+":"+kind))
                    throw new IOException("Duplicate sprite selector.");
                JSONArray pair=entry.getJSONArray(kind);
                if (pair.length()!=2) throw new IOException("Sprites need two frames.");
                for (int f=0; f<2; f++) {
                    Object raw=pair.get(f);
                    if(!(raw instanceof String))throw new IOException("Invalid sprite path.");
                    frame(assets,(String)raw,kind);
                }
            }
            if (!any) throw new IOException("Sprite entry contains no frames.");
            if (namespace.equals("national") && species==1 && form==-1 && gender==-1 && shiny==null &&
                    entry.has("large") && entry.has("small")) base=entry;
        }
        JSONObject ui=doc.optJSONObject("ui");
        if (doc.has("ui") && ui==null) throw new IOException("Invalid UI mapping.");
        if (ui!=null) for (Iterator<String> keys=ui.keys(); keys.hasNext();) asset(label(ui,keys.next(),240));
        if (base==null) return null;
        for (String kind:new String[]{"large","small"})
            for(int i=0;i<2;i++) if(!base.getJSONArray(kind).getString(i).endsWith(".txt"))return null;
        byte[] demo=DemoSpritePack.frames((path,limit)->AssetArchive.read(asset(path),limit),base);
        if(demo.length!=7680)throw new IOException("Incorrect demo frame length.");
        return demo;
    }

    private void validateRoutes() throws Exception {
        JSONObject doc=json(AssetArchive.ROUTES,1024*1024);
        number(doc,"schema",1,1);
        label(doc,"catalog",80);
        JSONObject backgrounds=doc.getJSONObject("backgrounds");
        if(backgrounds.length()>8192)throw new IOException("Too many route backgrounds.");
        RouteDescriptions.read(doc);
        Set<String> validated=new HashSet<>();
        for(Iterator<String> keys=backgrounds.keys();keys.hasNext();){
            String key=keys.next();
            if(!validLabel(key,80))throw new IOException("Invalid route background identifier.");
            frame(validated,label(backgrounds,key,240),"small");
        }
    }

    static java.util.Map<Integer,String> routeDescriptions(File routes)throws Exception{
        if(routes==null)return java.util.Collections.emptyMap();
        JSONObject doc=new JSONObject(new String(AssetArchive.read(routes,1024*1024),StandardCharsets.UTF_8));
        return RouteDescriptions.read(doc);
    }

    static byte[] routeFrame(File routes,int backgroundId) throws Exception {
        if(routes==null || backgroundId==0)return null;
        JSONObject doc=new JSONObject(new String(AssetArchive.read(routes,1024*1024),StandardCharsets.UTF_8));
        number(doc,"schema",1,1);
        if(!"hgss".equals(label(doc,"catalog",80)))return null;
        JSONObject backgrounds=doc.getJSONObject("backgrounds");
        String key=Integer.toString(backgroundId);
        if(!backgrounds.has(key))return null;
        return readFrame(routes.getParentFile(),label(backgrounds,key,240),32,24);
    }

    /**
     * Read the installed canonical manifest and choose art for the actual
     * current native session. Works with an earlier imported ZIP after an
     * app update/restart: the complete pack was retained already.
     */
    static byte[] encounterFrames(File manifest,int[] keys) throws Exception {
        return SpeciesArt.encounterFrames(spriteSelectors(manifest),keys,
                (path,width,height)->readFrame(manifest.getParentFile(),path,width,height));
    }

    static List<SpeciesArt.Entry> spriteSelectors(File manifest) throws Exception {
        JSONObject doc=new JSONObject(new String(AssetArchive.read(manifest,1024*1024),StandardCharsets.UTF_8));
        number(doc,"schema",1,1);
        // HGSS demo stores National Dex species IDs; never interpret a
        // different content namespace with the same numeric identifiers.
        if(!"national".equals(label(doc,"species_namespace",80)))return java.util.Collections.emptyList();
        JSONArray records=doc.getJSONArray("entries");
        if(records.length()<1 || records.length()>8192)throw new IOException("Invalid sprite manifest entry count.");
        List<SpeciesArt.Entry> selectors=new ArrayList<>();
        for(int i=0;i<records.length();++i){
            JSONObject entry=records.getJSONObject(i);
            int species=number(entry,"species",1,65535);
            int form=entry.has("form")?number(entry,"form",0,255):-1;
            int gender=entry.has("gender")?number(entry,"gender",0,255):-1;
            int shiny=-1;
            if(entry.has("shiny")){
                if(!(entry.get("shiny") instanceof Boolean))throw new IOException("Invalid shiny selector.");
                shiny=entry.getBoolean("shiny")?1:0;
            }
            selectors.add(new SpeciesArt.Entry(species,form,gender,shiny,paths(entry,"small"),paths(entry,"large"),paths(entry,"box")));
        }
        return selectors;
    }

    private static String[] paths(JSONObject entry,String kind) throws Exception {
        if(!entry.has(kind))return null;
        JSONArray pair=entry.getJSONArray(kind);
        if(pair.length()!=2)throw new IOException("Expected two "+kind+" frames.");
        String[] paths=new String[2];
        for(int frame=0;frame<2;frame++){
            Object value=pair.get(frame);
            if(!(value instanceof String))throw new IOException("Invalid sprite path.");
            paths[frame]=AssetArchive.path((String)value);
        }
        return paths;
    }

    static byte[] readFrame(File root,String path,int width,int height) throws IOException {
        File file=new File(root,AssetArchive.path(path));
        if(!file.isFile() || file.length()>2*1024*1024)throw new IOException("Missing or oversized sprite: "+path);
        if(path.endsWith(".txt"))return SpeciesArt.indexedText(AssetArchive.read(file,8192),path,width,height);
        if(!path.endsWith(".png"))throw new IOException("Unsupported sprite format: "+path);
        BitmapFactory.Options opts=new BitmapFactory.Options();
        opts.inJustDecodeBounds=true;
        BitmapFactory.decodeFile(file.toString(),opts);
        if(opts.outWidth!=width || opts.outHeight!=height || !"image/png".equals(opts.outMimeType))
            throw new IOException("Invalid sprite PNG: "+path);
        android.graphics.Bitmap bitmap=BitmapFactory.decodeFile(file.toString());
        if(bitmap==null)throw new IOException("Unable to decode sprite: "+path);
        try {
            if(bitmap.getWidth()!=width || bitmap.getHeight()!=height)throw new IOException("Invalid sprite size.");
            int[] rgba=new int[width*height];
            bitmap.getPixels(rgba,0,width,0,0,width,height);
            byte[] pixels=new byte[rgba.length];
            for(int i=0;i<rgba.length;++i){
                int c=rgba[i],a=c>>>24,r=(c>>>16)&255,g=(c>>>8)&255,b=c&255;
                pixels[i]=(byte)(a<128?'.':'0'+3-Math.min(3,(299*r+587*g+114*b)*4/256000));
            }
            return pixels;
        }finally{bitmap.recycle();}
    }

    private static boolean validLabel(String value,int limit){
        return !value.isEmpty() && value.length()<=limit &&
                value.chars().allMatch(c->c>=32 && c<=126);
    }
    private static String label(JSONObject doc,String key,int limit) throws Exception{
        Object value=doc.get(key);
        if(!(value instanceof String) || !validLabel((String)value,limit))
            throw new IOException("Invalid text: "+key);
        return (String)value;
    }

    private static int number(JSONObject entry,String key,int min,int max) throws Exception {
        Object value=entry.get(key);
        if (!(value instanceof Integer) || (int)value<min || (int)value>max)
            throw new IOException("Invalid integer: " + key);
        return (int)value;
    }

    private void frame(Set<String> validated,String path,String kind) throws IOException {
        if (!validated.add(kind+":"+path)) return;
        File file=asset(path);
        int width=kind.equals("large")?64:32, height=kind.equals("large")?48:kind.equals("box")?32:24;
        if (path.endsWith(".txt") && !kind.equals("box")) {
            DemoSpritePack.appendFrame((p,limit)->AssetArchive.read(file,limit),new ByteArrayOutputStream(),path,width,height);
        } else if (path.endsWith(".rgba") && kind.equals("box")) {
            String[] rows=new String(AssetArchive.read(file,16384),StandardCharsets.US_ASCII).split("\\r?\\n");
            if (rows.length!=32) throw new IOException("Invalid RGBA frame: "+path);
            for (String row:rows) if (!row.matches("[a-fA-F0-9]{256}"))
                throw new IOException("Invalid RGBA frame: "+path);
        } else if (path.endsWith(".png")) {
            BitmapFactory.Options options=new BitmapFactory.Options();
            options.inJustDecodeBounds=true;
            BitmapFactory.decodeFile(file.toString(),options);
            if (options.outWidth!=width || options.outHeight!=height || !"image/png".equals(options.outMimeType))
                throw new IOException("Invalid PNG frame: "+path);
            android.graphics.Bitmap bitmap=BitmapFactory.decodeFile(file.toString());
            if(bitmap==null)throw new IOException("Unable to decode PNG frame: "+path);
            bitmap.recycle();
        } else throw new IOException("Unsupported sprite file: "+path);
    }
}
