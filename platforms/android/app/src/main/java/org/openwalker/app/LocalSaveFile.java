package org.openwalker.app;

import android.content.ContentResolver;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.system.Os;
import android.system.OsConstants;
import android.system.StructStat;
import java.io.FileDescriptor;
import java.io.IOException;
import java.util.Arrays;

/** Seekable local document only. No network provider, pipe or blind truncate. */
final class LocalSaveFile {
    private final ContentResolver resolver;
    private final Uri uri;
    LocalSaveFile(ContentResolver resolver,Uri uri)throws IOException{
        this.resolver=resolver;this.uri=uri;
        String authority=uri==null?null:uri.getAuthority();
        if(!"com.android.externalstorage.documents".equals(authority)&&!"com.android.providers.downloads.documents".equals(authority))
            throw new IOException("Choose a local file in internal storage or on the SD card, not a cloud provider.");
    }
    private static StructStat stat(FileDescriptor fd)throws Exception{
        StructStat st=Os.fstat(fd);
        if(!OsConstants.S_ISREG(st.st_mode))throw new IOException("Choose a seekable local save file.");
        return st;
    }
    private ParcelFileDescriptor open(String mode)throws Exception{
        ParcelFileDescriptor fd=resolver.openFileDescriptor(uri,mode);
        if(fd==null)throw new IOException("Unable to open the local file.");
        return fd;
    }
    private static byte[] read(FileDescriptor fd)throws Exception{
        if(stat(fd).st_size!=LocalImagePlan.SIZE)throw new IOException("Expected a raw 512 KiB HGSS save.");
        byte[] result=new byte[LocalImagePlan.SIZE];
        int n=0;
        while(n<result.length){
            int read=Os.pread(fd,result,n,result.length-n,n);
            if(read<=0)throw new IOException("Incomplete game save read.");
            n+=read;
        }
        return result;
    }
    private static void write(FileDescriptor fd,byte[] bytes,int offset,int length)throws Exception{
        int n=0;
        while(n<length){
            int written=Os.pwrite(fd,bytes,offset+n,length-n,offset+n);
            if(written<=0)throw new IOException("Incomplete native save write.");
            n+=written;
        }
    }
    byte[] read()throws Exception{
        try(ParcelFileDescriptor pfd=open("r")){return read(pfd.getFileDescriptor());}
    }
    // Export to an explicitly chosen new document. Never truncate or
    // overwrite any existing nonempty save, including the active source.
    void exportBackup(byte[] expected)throws Exception{
        if(expected.length!=LocalImagePlan.SIZE)throw new IOException("Invalid backup.");
        try(ParcelFileDescriptor dst=open("rw")){
            FileDescriptor d=dst.getFileDescriptor();StructStat st=stat(d);
            if(st.st_size!=0){
                if(st.st_size==LocalImagePlan.SIZE&&Arrays.equals(expected,read(d)))return;
                throw new IOException("Choose a new empty backup document.");
            }
            write(d,expected,0,expected.length);Os.fsync(d);
        }
        if(!Arrays.equals(expected,read()))throw new IOException("The exported backup could not be verified.");
    }
    interface AuthorizeWrite { void record(String identity)throws Exception; }
    private static String identity(FileDescriptor fd)throws Exception{
        StructStat s=stat(fd);return s.st_dev+":"+s.st_ino;
    }
    boolean verifyImage(byte[] expected,String expectedIdentity)throws Exception{
        try(ParcelFileDescriptor pfd=open("r")){
            FileDescriptor fd=pfd.getFileDescriptor();
            return expectedIdentity.equals(identity(fd))&&Arrays.equals(expected,read(fd));
        }
    }
    void commit(LocalImagePlan plan,boolean resumed)throws Exception{
        commit(plan,resumed,null,null);
    }
    void commit(LocalImagePlan plan,boolean resumed,String expectedIdentity,AuthorizeWrite authorize)throws Exception{
        String selectedIdentity;

        try(ParcelFileDescriptor pfd=open("rw")){
            FileDescriptor fd=pfd.getFileDescriptor();
            selectedIdentity=identity(fd);
            if(expectedIdentity!=null&&!expectedIdentity.equals(selectedIdentity))
                throw new IOException("The save document changed identity; preserve the pending transaction.");
            byte[] current=read(fd);
            if(authorize!=null&&!resumed){
                if(!Arrays.equals(plan.before,current))throw new IOException("Save changed before write authorization.");
                authorize.record(selectedIdentity);
                if(!Arrays.equals(current,read(fd)))throw new IOException("The save changed while writing the journal.");
            }
            if(!plan.committed(current)){
                if(!(Arrays.equals(plan.before,current)||(resumed&&plan.canResume(current))))throw new IOException("The game save changed. Stop the emulator; no conflicting bytes were overwritten.");
                // Write inactive chunk bodies first, footers last. A crash
                // cannot invalidate the previously coherent active sector.
                int[][] ranges=plan.ranges();
                for(int i=0;i<2;i++)write(fd,plan.after,ranges[i][0],ranges[i][1]);
                Os.fsync(fd);
                byte[] staged=read(fd);
                for(int i=0;i<2;i++)
                    for(int j=ranges[i][0];j<ranges[i][0]+ranges[i][1];j++)
                        if(staged[j]!=plan.after[j])throw new IOException("Could not verify the save body; footer not written.");
                for(int i=2;i<ranges.length;i++)write(fd,plan.after,ranges[i][0],ranges[i][1]);
            }
            // Readable after-bytes alone do not prove durability after an
            // interrupted previous flush. Always flush before a receipt.
            Os.fsync(fd);
            if(!Arrays.equals(plan.after,read(fd)))throw new IOException("In-place save verification failed.");
        }
        try(ParcelFileDescriptor pfd=open("r")){
            FileDescriptor fd=pfd.getFileDescriptor();
            if(!selectedIdentity.equals(identity(fd))||!Arrays.equals(plan.after,read(fd)))
                throw new IOException("Native save readback differs; retain backup and pending transaction.");
        }
    }
}
