package org.openwalker.app;
public class AndroidSmoke {
    static void check(boolean condition) { if (!condition) throw new AssertionError(); }
    public static void main(String[] args) throws Exception {
        String error=NativeWalker.init(args[0]);
        if(args.length>1&&"reject".equals(args[1])){check(error!=null);return;}
        if(error!=null)throw new AssertionError(error);
        check(!NativeWalker.activeWalk());
        check(!NativeWalker.canImportDemoArt()&&NativeWalker.demoBackgroundId()==0);
        check(NativeWalker.localReturnResult()==null&&!NativeWalker.receiveRequested());
        check(!java.nio.file.Files.exists(java.nio.file.Path.of(args[0],"walker.idle.session.json")));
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
        // Reach the actual incoming-transfer request through the three-button
        // LCD menu; an unlinked device cannot create its own return rewards.
        NativeWalker.setReceiveAvailable(true);
        check(NativeWalker.press(1)); // Home -> main menu, Connect highlighted
        check(NativeWalker.press(1)); // Connect
        check(NativeWalker.press(2)); // Receive Pokémon
        check(NativeWalker.press(1));
        check(NativeWalker.receiveRequested()&&NativeWalker.returnDestination()==0);
        check(NativeWalker.press(1)&&!NativeWalker.receiveRequested());
        check(NativeWalker.press(2)&&NativeWalker.press(1)); // Back to main menu
        check(NativeWalker.press(0)&&NativeWalker.press(0)&&NativeWalker.press(0)); // Home LCD
        // Native press/sensor/save calls above may never award idle rewards.
        check(NativeWalker.localReturnResult()==null);

        // Settings import/reset also refreshes only after successful apply.
        check(NativeWalker.frame(90000,false,pixels) && !NativeWalker.awake());
        check(NativeWalker.theme(theme,false)==null && !NativeWalker.awake());
        check(NativeWalker.theme("{}".getBytes(java.nio.charset.StandardCharsets.US_ASCII),true)!=null);
        check(!NativeWalker.awake());
        check(NativeWalker.theme(theme,true)==null && NativeWalker.awake());
        check(NativeWalker.frame(0,false,pixels));
        check(pixels[6*96+7]!=before);
        check(NativeWalker.theme(null,true)==null && NativeWalker.awake());
        check(!NativeWalker.canSetDemoNoSleep());
        check(!NativeWalker.noSleep()&&!NativeWalker.demoNoSleep(true));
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
        System.out.println("Host JNI empty walker, Receive Pokémon, theme, audio and wake smoke passed");
    }
}
