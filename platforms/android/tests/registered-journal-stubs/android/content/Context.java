package android.content;
import java.io.File;
/** Host-JVM test adapter only. No Android code or permissions are mocked beyond the journal boundary. */
public final class Context {
    private final File files;
    public Context(File files){this.files=files;}
    public Context getApplicationContext(){return this;}
    public File getFilesDir(){return files;}
    public Object getContentResolver(){return this;}
}
