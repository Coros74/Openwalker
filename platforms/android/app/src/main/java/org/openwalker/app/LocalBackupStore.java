package org.openwalker.app;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.security.MessageDigest;
import java.text.SimpleDateFormat;
import java.util.*;

/** Dated, independent app-private copies. A digest is published only after
 * the complete untouched save has been flushed and read back. */
final class LocalBackupStore {
    private static final int RETAIN=10;
    private static final Object LOCK=new Object();
    private final File dir;
    LocalBackupStore(File files){dir=new File(files,"backup");}
    private static boolean validName(String name){
        return name!=null&&name.matches("before-(stroll|return)-[0-9]{8}-[0-9]{9}-[0-9a-f]{32}\\.sav");
    }
    private File path(String name)throws IOException{
        if(!validName(name))throw new IOException("Invalid backup name.");
        return new File(dir,name);
    }
    private static String digest(byte[] bytes)throws Exception{
        byte[] hash=MessageDigest.getInstance("SHA-256").digest(bytes);
        StringBuilder out=new StringBuilder(64);
        for(byte b:hash){out.append(Character.forDigit((b&255)>>>4,16));out.append(Character.forDigit(b&15,16));}
        return out.toString();
    }
    private static void newFile(File f,byte[] bytes)throws IOException{
        if(!f.createNewFile())throw new IOException("Backup already exists; refusing to replace it.");
        try(FileOutputStream out=new FileOutputStream(f)){out.write(bytes);out.getFD().sync();}
    }
    String create(String kind,String walkId,byte[] snapshot,String owner)throws Exception{
        synchronized(LOCK){
        if(snapshot.length!=LocalImagePlan.SIZE)throw new IOException("Invalid backup image.");
        if(!dir.isDirectory()&&!dir.mkdirs())throw new IOException("Unable to create the backup folder.");
        String timestamp=new SimpleDateFormat("yyyyMMdd-HHmmssSSS",Locale.ROOT).format(new Date());
        String name="before-"+kind+"-"+timestamp+"-"+walkId+".sav";
        File save=path(name);
        newFile(save,snapshot);
        if(save.length()!=snapshot.length||!Arrays.equals(snapshot,Files.readAllBytes(save.toPath())))
            throw new IOException("Backup readback differs. No game save was modified.");
        // A partially created file has no verified receipt and is never offered
        // by the export screen; never overwrite a previous backup.
        newFile(new File(dir,name+".sha256"),digest(snapshot).getBytes(StandardCharsets.US_ASCII));
        if(!Arrays.equals(snapshot,read(name)))throw new IOException("Backup verification failed.");
        // Owner data is not required for backup integrity. If it cannot be
        // established or persisted, don't rotate this document's backups.
        if(owner!=null&&owner.matches("[0-9a-f]{64}")){
            try{
                newFile(new File(dir,name+".owner"),owner.getBytes(StandardCharsets.US_ASCII));
                rotate(owner,name);
            }catch(Exception ignored){}  // Retention must not prevent a verified transfer.
        }
        return name;
        }
    }
    private static boolean ordinary(File file){
        return Files.isRegularFile(file.toPath(),LinkOption.NOFOLLOW_LINKS);
    }
    private static String readDigest(File file)throws IOException{
        if(!ordinary(file)||file.length()!=64)return "";
        byte[] raw=Files.readAllBytes(file.toPath());
        String value=new String(raw,StandardCharsets.US_ASCII);
        return value.matches("[0-9a-f]{64}")?value:"";
    }
    private static String timestamp(String name){return name.substring(name.indexOf('-',7)+1);}
    private void rotate(String owner,String latest)throws Exception{
        if(!Files.isDirectory(dir.toPath(),LinkOption.NOFOLLOW_LINKS))return;
        int rank=0;
        for(String name:list()){
            File save=path(name);
            if(!ordinary(save)||!owner.equals(readDigest(new File(dir,name+".owner"))))continue;
            String checksum=readDigest(new File(dir,name+".sha256"));
            if(checksum.isEmpty())continue;
            if(++rank<=RETAIN||timestamp(name).compareTo(timestamp(latest))>=0)continue;
            File release=new File(dir,name+".released");
            if(!checksum.equals(readDigest(release)))continue;
            try{read(name);}catch(Exception uncertain){continue;}
            if(!save.delete())continue;
            new File(dir,name+".sha256").delete();
            new File(dir,name+".owner").delete();
            release.delete();
        }
    }
    // Called only after the enclosing transfer's complete phase has been
    // durably stored. A crash before this marker keeps one extra backup.
    void release(String name){
        synchronized(LOCK){
            try{
                path(name);
                String owner=readDigest(new File(dir,name+".owner"));
                if(owner.isEmpty())return;  // No rotation for legacy/uncertain ownership.
                String checksum=digest(read(name));
                File marker=new File(dir,name+".released");
                if(!checksum.equals(readDigest(marker)))
                    newFile(marker,checksum.getBytes(StandardCharsets.US_ASCII));
            }catch(Exception ignored){}  // A failed release pins rather than deletes.
        }
    }
    byte[] read(String name)throws Exception{
        synchronized(LOCK){
        File save=path(name),receipt=new File(dir,name+".sha256");
        if(!save.isFile()||save.length()!=LocalImagePlan.SIZE||!receipt.isFile()||receipt.length()!=64)
            throw new IOException("Backup is missing or incomplete.");
        byte[] bytes=Files.readAllBytes(save.toPath());
        String expected=new String(Files.readAllBytes(receipt.toPath()),StandardCharsets.US_ASCII);
        if(bytes.length!=LocalImagePlan.SIZE||!digest(bytes).equals(expected))throw new IOException("Backup checksum mismatch.");
        return bytes;
        }
    }
    String[] list(){
        String[] names=dir.list((folder,name)->validName(name)&&new File(folder,name).length()==LocalImagePlan.SIZE&&new File(folder,name+".sha256").length()==64);
        if(names==null)return new String[0];
        // Sort by timestamp, independent of before-stroll/return prefix.
        Arrays.sort(names,(a,b)->timestamp(b).compareTo(timestamp(a)));
        return names;
    }
}
