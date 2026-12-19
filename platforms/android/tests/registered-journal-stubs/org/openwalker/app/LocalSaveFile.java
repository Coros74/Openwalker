package org.openwalker.app;
import android.net.Uri;
import java.io.*;
import java.nio.file.*;
import java.util.Arrays;
/** Fake local provider with injected interruption after inactive bodies. The
 * actual Java journal and native save stager run unchanged in the test. */
final class LocalSaveFile {
    static boolean failAfterBodies,failAfterImage;
    private final Path path;
    LocalSaveFile(Object resolver,Uri uri){path=Path.of(uri.toString());}
    interface AuthorizeWrite{void record(String identity)throws Exception;}
    byte[] read()throws Exception{return Files.readAllBytes(path);}
    boolean verifyImage(byte[] expected,String identity)throws Exception{return identity.equals(path.toString())&&Arrays.equals(read(),expected);}
    void commit(LocalImagePlan plan,boolean resumed)throws Exception{commit(plan,resumed,null,null);}
    void commit(LocalImagePlan plan,boolean resumed,String expectedIdentity,AuthorizeWrite authorize)throws Exception{
        if(expectedIdentity!=null&&!path.toString().equals(expectedIdentity))throw new IOException("Wrong provider identity.");
        byte[] current=read();
        if(!plan.committed(current)){
            if(!Arrays.equals(plan.before,current)&&!(resumed&&plan.canResume(current)))throw new IOException("Conflicting source.");
            if(!resumed&&authorize!=null)authorize.record(path.toString());
            if(failAfterBodies){
                failAfterBodies=false;
                int[][] ranges=plan.ranges();
                for(int i=0;i<2;i++)System.arraycopy(plan.after,ranges[i][0],current,ranges[i][0],ranges[i][1]);
                Files.write(path,current);throw new IOException("Injected interruption after bodies.");
            }
            Files.write(path,plan.after);
        }
        if(!Arrays.equals(plan.after,read()))throw new IOException("Readback differs.");
        if(failAfterImage){
            failAfterImage=false;throw new IOException("Injected interruption after image publication.");
        }
    }
}
