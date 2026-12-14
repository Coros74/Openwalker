package org.openwalker.app;
public class AndroidSmoke {
    static void check(boolean condition) { if (!condition) throw new AssertionError(); }
    public static void main(String[] args) throws Exception {
        String error=NativeWalker.init(args[0]); if(error!=null) throw new AssertionError(error);
        if (args.length > 1) {
            int[] restoredPixels=new int[96*64];
            check(NativeWalker.frame(0,false,restoredPixels));
            check(restoredPixels[32]==0xff273027); // retained all-ink synthetic demo art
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
        check(NativeWalker.canImportDemoArt());
        int[] defaultArt=pixels.clone();
        check(NativeWalker.demoBackgroundId()==1); // Refreshing Field uses variant 1
        byte[] route="3".repeat(768).getBytes(java.nio.charset.StandardCharsets.US_ASCII);
        check(NativeWalker.demoRouteArt(route,false)==null);
        check(NativeWalker.frame(0,false,pixels));
        check(java.util.Arrays.equals(defaultArt,pixels));
        check(NativeWalker.demoRouteArt(route,true)==null);
        check(NativeWalker.frame(0,false,pixels));
        check(pixels[24*96]==0xff273027); // route begins at (0, 24)
        route[0]='x';
        check(NativeWalker.demoRouteArt(route,true)!=null);
        check(NativeWalker.frame(0,false,pixels));
        check(pixels[24*96]==0xff273027);
        check(NativeWalker.demoRouteArt(null,true)==null);
        check(NativeWalker.frame(0,false,pixels));
        check(java.util.Arrays.equals(defaultArt,pixels));
        byte[] art="3".repeat(7680).getBytes(java.nio.charset.StandardCharsets.US_ASCII);
        check(NativeWalker.demoArt(art,false)==null);
        check(NativeWalker.frame(0,false,pixels));
        check(java.util.Arrays.equals(defaultArt,pixels));
        check(NativeWalker.demoArt(art,true)==null);
        check(NativeWalker.frame(0,false,pixels));
        check(!java.util.Arrays.equals(defaultArt,pixels));
        int[] importedArt=pixels.clone();
        art[0]='x';
        check(NativeWalker.demoArt(art,true)!=null);
        check(NativeWalker.frame(0,false,pixels));
        check(java.util.Arrays.equals(importedArt,pixels));
        check(NativeWalker.demoArt(null,true)==null);
        check(NativeWalker.frame(0,false,pixels));
        check(java.util.Arrays.equals(defaultArt,pixels));

        // Reproduce the real folder picker regression: while the Activity
        // was outside the app, the original LCD timer could expire. A
        // validated live import must wake and redraw without restarting.
        check(NativeWalker.frame(90000,false,pixels));
        check(!NativeWalker.awake());
        check(java.util.Arrays.stream(pixels).distinct().count()==1);
        art[0]='3';
        check(NativeWalker.demoArt(art,false)==null);
        check(!NativeWalker.awake()); // validation is not an interaction
        art[0]='x';
        check(NativeWalker.demoArt(art,true)!=null);
        check(!NativeWalker.awake()); // invalid import must not change state
        art[0]='3';
        check(NativeWalker.demoArt(art,true)==null);
        check(NativeWalker.awake());
        check(NativeWalker.frame(0,false,pixels));
        check(java.util.Arrays.stream(pixels).distinct().count()>1);
        check(NativeWalker.frame(89999,false,pixels));
        check(NativeWalker.awake());
        check(NativeWalker.frame(1,false,pixels));
        check(!NativeWalker.awake());
        check(NativeWalker.demoArt(null,true)==null);
        check(NativeWalker.frame(0,false,pixels) && NativeWalker.awake());
        check(java.util.Arrays.stream(pixels).distinct().count()>1);

        // Settings import/reset also refreshes only after successful apply.
        check(NativeWalker.frame(90000,false,pixels) && !NativeWalker.awake());
        check(NativeWalker.theme(theme,false)==null && !NativeWalker.awake());
        check(NativeWalker.theme("{}".getBytes(java.nio.charset.StandardCharsets.US_ASCII),true)!=null);
        check(!NativeWalker.awake());
        check(NativeWalker.theme(theme,true)==null && NativeWalker.awake());
        check(NativeWalker.frame(0,false,pixels));
        check(pixels[6*96+7]!=before);
        check(NativeWalker.theme(null,true)==null && NativeWalker.awake());
        check(NativeWalker.canSetDemoNoSleep());
        check(!NativeWalker.noSleep());
        check(NativeWalker.demoNoSleep(true));
        check(NativeWalker.frame(90000,false,pixels));
        check(NativeWalker.awake() && NativeWalker.noSleep());
        check(NativeWalker.demoNoSleep(false));
        check(!NativeWalker.noSleep());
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
        // Simulate the Activity's atomic local-art persistence for the restart.
        java.nio.file.Files.writeString(java.nio.file.Path.of(args[0],"walker.demo-art.txt"),"3".repeat(7680));
        System.out.println("Host JNI step/render/audio/wake/demo-art smoke passed");
    }
}

