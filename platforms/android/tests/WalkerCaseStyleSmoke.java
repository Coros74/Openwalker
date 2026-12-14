package org.openwalker.app;

import java.util.HashSet;

public final class WalkerCaseStyleSmoke {
    private static void check(boolean ok,String why) {
        if(!ok)throw new AssertionError(why);
    }

    private static double linear(int channel) {
        double srgb=channel/255.0;
        return srgb<=.04045?srgb/12.92:Math.pow((srgb+.055)/1.055,2.4);
    }

    private static double contrastOnWhite(int color) {
        double l=.2126*linear((color>>16)&255)+.7152*linear((color>>8)&255)+.0722*linear(color&255);
        return 1.05/(l+.05);
    }

    public static void main(String[] args) {
        check(WalkerCaseStyle.fromId(null)==WalkerCaseStyle.POKE,"default style");
        check(WalkerCaseStyle.fromId("future")==WalkerCaseStyle.POKE,"unknown style falls back");
        var ids=new HashSet<String>();
        var colors=new HashSet<Integer>();
        for(var style:WalkerCaseStyle.values()) {
            check(ids.add(style.id)&&colors.add(style.upper),"distinct styles");
            check(WalkerCaseStyle.fromId(style.id)==style,"saved style round trip");
            check(contrastOnWhite(style.upper)>=4.5,"white status icons stay readable: "+style.id);
        }
        check(ids.equals(java.util.Set.of("poke","great","ultra","master")),"four selectable styles");
        System.out.println("Walker case defaults, all four saved palette IDs and status contrast passed");
    }
}
