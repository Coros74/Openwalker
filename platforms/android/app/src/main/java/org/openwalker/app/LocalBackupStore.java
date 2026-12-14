package org.openwalker.app;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.security.MessageDigest;
import java.text.SimpleDateFormat;
import java.util.*;

/** Dated, independent app-private copies. A digest is published only after
 * the complete untouched save has been flushed and read back. */
final class LocalBackupStore {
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
    String create(String kind,String walkId,byte[] snapshot)throws Exception{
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
        return name;
    }
    byte[] read(String name)throws Exception{
        File save=path(name),receipt=new File(dir,name+".sha256");
        if(!save.isFile()||save.length()!=LocalImagePlan.SIZE||!receipt.isFile()||receipt.length()!=64)
            throw new IOException("Backup is missing or incomplete.");
        byte[] bytes=Files.readAllBytes(save.toPath());
        String expected=new String(Files.readAllBytes(receipt.toPath()),StandardCharsets.US_ASCII);
        if(bytes.length!=LocalImagePlan.SIZE||!digest(bytes).equals(expected))throw new IOException("Backup checksum mismatch.");
        return bytes;
    }
    String[] list(){
        String[] names=dir.list((folder,name)->validName(name)&&new File(folder,name).length()==LocalImagePlan.SIZE&&new File(folder,name+".sha256").length()==64);
        if(names==null)return new String[0];
        Arrays.sort(names,(a,b)->{
            // Sort by timestamp, independent of before-stroll/return prefix.
            int result=b.substring(b.indexOf('-',7)+1).compareTo(a.substring(a.indexOf('-',7)+1));
            return result;
        });
        return names;
    }
}
