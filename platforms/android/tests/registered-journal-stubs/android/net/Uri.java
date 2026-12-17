package android.net;
public final class Uri {
    private final String path;
    private Uri(String path){this.path=path;}
    public static Uri parse(String path){return new Uri(path);}
    @Override public String toString(){return path;}
}
