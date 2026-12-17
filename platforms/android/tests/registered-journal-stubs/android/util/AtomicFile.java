package android.util;
import java.io.*;
import java.nio.file.*;
public final class AtomicFile {
    private final File base,temp;
    public AtomicFile(File base){this.base=base;temp=new File(base.getPath()+".new");}
    public File getBaseFile(){return base;}
    public byte[] readFully()throws IOException{
        if(!base.exists())throw new FileNotFoundException(base.toString());
        return Files.readAllBytes(base.toPath());
    }
    public FileOutputStream startWrite()throws IOException{return new FileOutputStream(temp);}
    public void finishWrite(FileOutputStream out)throws IOException{
        out.close();Files.move(temp.toPath(),base.toPath(),StandardCopyOption.REPLACE_EXISTING,StandardCopyOption.ATOMIC_MOVE);
    }
    public void failWrite(FileOutputStream out)throws IOException{out.close();Files.deleteIfExists(temp.toPath());}
    public void delete()throws IOException{Files.deleteIfExists(base.toPath());Files.deleteIfExists(temp.toPath());}
}
