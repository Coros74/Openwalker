package org.openwalker.app;

import java.io.*;
import java.nio.file.Files;
import java.util.Arrays;

public final class LocalBackupStoreSmoke {
    private static void check(boolean x){if(!x)throw new AssertionError("backup store");}
    public static void main(String[] args)throws Exception{
        File root=Files.createTempDirectory("backup-fixture-").toFile();
        try{
            LocalBackupStore store=new LocalBackupStore(root);
            byte[] save=new byte[LocalImagePlan.SIZE];save[100]=7;
            String id="0123456789abcdef0123456789abcdef";
            String first=store.create("stroll",id,save);
            check(Arrays.equals(save,store.read(first)));
            save[100]=8;
            String second=store.create("return",id,save);
            check(!second.equals(first)&&store.read(first)[100]==7&&store.read(second)[100]==8);
            check(store.list().length==2);
            String orphan="before-stroll-20261213-123456789-"+id+".sav";
            Files.write(new File(root,"backup/"+orphan).toPath(),new byte[]{1});
            check(store.list().length==2);
            try{store.read("../not-a-backup");throw new AssertionError("path traversal accepted");}catch(IOException expected){}
            try(RandomAccessFile f=new RandomAccessFile(new File(root,"backup/"+first),"rw")){f.seek(100);f.write(6);}
            try{store.read(first);throw new AssertionError("corrupt backup accepted");}catch(IOException expected){}
        }finally{
            File dir=new File(root,"backup");File[] files=dir.listFiles();
            if(files!=null)for(File file:files)file.delete();dir.delete();root.delete();
        }
        System.out.println("Automatic backups: independent dated images, verified readback and corruption rejection passed.");
    }
}
