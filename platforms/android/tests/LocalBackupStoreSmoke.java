package org.openwalker.app;

import java.io.*;
import java.nio.file.Files;
import java.util.Arrays;
import java.util.Locale;

public final class LocalBackupStoreSmoke {
    private static void check(boolean x){if(!x)throw new AssertionError("backup store");}
    public static void main(String[] args)throws Exception{
        File root=Files.createTempDirectory("backup-fixture-").toFile();
        try{
            LocalBackupStore store=new LocalBackupStore(root);
            byte[] save=new byte[LocalImagePlan.SIZE];save[100]=7;
            String id="0123456789abcdef0123456789abcdef";
            String first=store.create("stroll",id,save,null);
            check(Arrays.equals(save,store.read(first)));
            save[100]=8;
            String second=store.create("return",id,save,null);
            check(!second.equals(first)&&store.read(first)[100]==7&&store.read(second)[100]==8);
            check(store.list().length==2);
            String orphan="before-stroll-20261213-123456789-"+id+".sav";
            Files.write(new File(root,"backup/"+orphan).toPath(),new byte[]{1});
            check(store.list().length==2);
            try{store.read("../not-a-backup");throw new AssertionError("path traversal accepted");}catch(IOException expected){}
            try(RandomAccessFile f=new RandomAccessFile(new File(root,"backup/"+first),"rw")){f.seek(100);f.write(6);}
            try{store.read(first);throw new AssertionError("corrupt backup accepted");}catch(IOException expected){}
            String own="a".repeat(64),other="b".repeat(64);
            String pending=store.create("stroll",id,save,own);
            String otherSave=store.create("return",id,save,other);
            store.release(otherSave);
            File exported=new File(root,"backup/exported.sav");
            Files.write(exported.toPath(),save);
            // Keep the pending fixture unambiguously older even on a fast host.
            Thread.sleep(2);
            String oldest=null,latest=null;
            for(int n=0;n<12;n++){
                latest=store.create("return",String.format(Locale.ROOT,"%032x",n),save,own);
                if(n==0)oldest=latest;
                store.release(latest);
            }
            check(store.list().length==14); // 10 owned, 1 pending, 1 other, 2 legacy.
            check(Arrays.equals(save,store.read(pending))&&Arrays.equals(save,store.read(otherSave)));
            check(exported.isFile()&&new File(root,"backup/"+first).isFile());
            check(!new File(root,"backup/"+oldest).exists());
            try{store.create("return",id,new byte[1],own);throw new AssertionError("invalid backup accepted");}
            catch(IOException expected){}
            check(store.list().length==14&&Arrays.equals(save,store.read(latest)));
        }finally{
            File dir=new File(root,"backup");File[] files=dir.listFiles();
            if(files!=null)for(File file:files)file.delete();dir.delete();root.delete();
        }
        System.out.println("Automatic backups: independent verified images, per-save rotation and protection of pending/legacy/exported copies passed.");
    }
}
