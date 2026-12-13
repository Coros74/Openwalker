package org.openwalker.app;
public class AndroidSmoke {
    static void check(boolean condition) { if (!condition) throw new AssertionError(); }
    public static void main(String[] args) {
        String error=NativeWalker.init(args[0]); if(error!=null) throw new AssertionError(error);
        if (args.length > 1) {
            check(NativeWalker.resetCounter());
            check(NativeWalker.sample(5000));
            check(NativeWalker.sample(5020));
            check(NativeWalker.save());
            System.out.println("Host JNI profile restart smoke passed");
            return;
        }
        check(NativeWalker.resetCounter());
        check(NativeWalker.sample(1000));
        check(NativeWalker.sample(1020));
        check(NativeWalker.sample(1020));
        check(NativeWalker.sample(1039));
        int[] pixels=new int[96*64];
        check(NativeWalker.frame(33,false,pixels));
        check(java.util.Arrays.stream(pixels).distinct().count()>1);
        int before=pixels[6*96+7]; // blank interior of original home clock
        byte[] theme=("{\"schema\":1,\"icons\":{\"home.clock\":\""+ "3".repeat(180)+"\"}}")
            .getBytes(java.nio.charset.StandardCharsets.US_ASCII);
        check(NativeWalker.theme(theme,false)==null);
        check(NativeWalker.frame(0,false,pixels));
        check(pixels[6*96+7]==before);
        check(NativeWalker.theme(theme,true)==null);
        check(NativeWalker.frame(0,false,pixels));
        check(pixels[6*96+7]!=before);
        check(NativeWalker.theme("{}".getBytes(java.nio.charset.StandardCharsets.US_ASCII),true)!=null);
        check(NativeWalker.frame(0,false,pixels));
        check(pixels[6*96+7]!=before);
        check(NativeWalker.theme(null,true)==null);
        check(NativeWalker.frame(0,false,pixels));
        check(pixels[6*96+7]==before);
        check(NativeWalker.press(1));
        check(NativeWalker.takeSound()>0);
        check(NativeWalker.tone(3).length==800);
        byte[] sound="{\"schema\":1,\"format\":\"native-duration-pitch-pairs\",\"scores\":{\"move\":[120,123,6,2,0,127]}}".getBytes(java.nio.charset.StandardCharsets.US_ASCII);
        check(NativeWalker.soundTheme(sound,false)==null);
        check(NativeWalker.tone(1).length==800);
        check(NativeWalker.soundTheme(sound,true)==null);
        check(NativeWalker.tone(1).length>800);
        check(NativeWalker.soundTheme("{}".getBytes(java.nio.charset.StandardCharsets.US_ASCII),true)!=null);
        check(NativeWalker.tone(1).length>800);
        check(NativeWalker.soundTheme(null,true)==null);
        check(NativeWalker.tone(1).length==800);
        check(NativeWalker.sample(5)); // counter resets, not a giant delta
        check(NativeWalker.sample(6));
        check(NativeWalker.save());
        check(NativeWalker.frame(90000,false,pixels));
        check(!NativeWalker.awake());
        check(NativeWalker.press(1));
        check(NativeWalker.frame(499,true,pixels));
        check(!NativeWalker.awake());
        check(NativeWalker.frame(1,true,pixels));
        check(NativeWalker.awake());
        System.out.println("Host JNI step/render/audio/wake smoke passed");
    }
}

