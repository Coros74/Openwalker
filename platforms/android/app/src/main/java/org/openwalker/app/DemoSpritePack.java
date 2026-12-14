package org.openwalker.app;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;

/** Read only the four demo frames referenced by an extracted national pack.
 * Full host-side pack import remains separate. No ROM access or copying
 * thousands of assets into app storage. */
final class DemoSpritePack {
    interface Reader { byte[] read(String path, int limit) throws IOException; }
    private final ContentResolver resolver;
    private final Uri tree;
    private final String rootId;

    DemoSpritePack(ContentResolver resolver, Uri tree) {
        this.resolver=resolver;
        this.tree=tree;
        this.rootId=DocumentsContract.getTreeDocumentId(tree);
    }

    private Uri resolve(String path) throws IOException {
        if(path.length()>256)throw new IOException("Invalid sprite path.");
        String id=rootId;
        for(String part:path.split("/",-1)){
            if(!part.matches("[A-Za-z0-9._-]+") || part.equals(".") || part.equals(".."))
                throw new IOException("Invalid relative sprite path in manifest.");
            Uri children=DocumentsContract.buildChildDocumentsUriUsingTree(tree,id);
            String found=null;
            try(Cursor rows=resolver.query(children,new String[]{
                    DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                    DocumentsContract.Document.COLUMN_DISPLAY_NAME},null,null,null)){
                if(rows==null)throw new IOException("Cannot read selected folder.");
                while(rows.moveToNext())if(part.equals(rows.getString(1))){
                    if(found!=null)throw new IOException("Ambiguous sprite path: "+part);
                    found=rows.getString(0);
                }
            }
            if(found==null)throw new IOException("Missing file or folder: "+part);
            id=found;
        }
        return DocumentsContract.buildDocumentUriUsingTree(tree,id);
    }

    private byte[] read(String path,int limit) throws IOException {
        try(InputStream in=resolver.openInputStream(resolve(path));
            ByteArrayOutputStream data=new ByteArrayOutputStream()){
            if(in==null)throw new IOException("Unable to read "+path);
            byte[] buf=new byte[4096];
            for(int n;(n=in.read(buf))!=-1;){
                if(data.size()+n>limit)throw new IOException("File too large: "+path);
                data.write(buf,0,n);
            }
            return data.toByteArray();
        }
    }

    static void appendFrame(Reader reader,ByteArrayOutputStream output,String path,int width,int height) throws IOException {
        if(!path.endsWith(".txt"))throw new IOException("Expected canonical .txt indexed sprite: "+path);
        String text=new String(reader.read(path,8192),StandardCharsets.US_ASCII);
        String[] lines=text.split("\\r?\\n",-1);
        int count=lines.length;
        if(count>0 && lines[count-1].isEmpty())--count;
        if(count!=height)throw new IOException("Incorrect sprite height: "+path);
        for(int y=0;y<height;++y){
            if(lines[y].length()!=width)throw new IOException("Incorrect sprite width: "+path);
            for(int x=0;x<width;++x){
                char c=lines[y].charAt(x);
                if(c!='.' && (c<'0'||c>'3'))throw new IOException("Invalid pixel: "+path);
                output.write(c);
            }
        }
    }

    byte[] bulbasaur() throws Exception {
        JSONObject manifest=new JSONObject(new String(read("manifest.json",1024*1024),StandardCharsets.UTF_8));
        if(manifest.getInt("schema")!=1 || !"national".equals(manifest.getString("species_namespace")))
            throw new IOException("Select an extracted national sprite-pack folder containing manifest.json.");
        JSONArray entries=manifest.getJSONArray("entries");
        if(entries.length()>8192)throw new IOException("Sprite manifest has too many entries.");
        JSONObject base=null;
        for(int i=0;i<entries.length();++i){
            JSONObject entry=entries.getJSONObject(i);
            // Base species fallback is the exact selector emitted by the HGSS extractor.
            if(entry.getInt("species")==1 && !entry.has("form") && !entry.has("gender") && !entry.has("shiny")){
                if(base!=null)throw new IOException("Duplicate Bulbasaur base entry in sprite pack.");
                base=entry;
            }
        }
        if(base==null)throw new IOException("No base Bulbasaur entry in manifest.json.");
        return frames(this::read,base);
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
