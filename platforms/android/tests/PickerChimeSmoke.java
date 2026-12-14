package org.openwalker.app;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

/** Validate the exact original sample supplied to the native SoundPool. */
public final class PickerChimeSmoke {
    private static void check(boolean x,String message){if(!x)throw new AssertionError(message);}
    private static String tag(ByteBuffer b){byte[] a=new byte[4];b.get(a);return new String(a,StandardCharsets.US_ASCII);}
    private static double power(byte[] wave,double from,double to,double pitch){
        ByteBuffer b=ByteBuffer.wrap(wave).order(ByteOrder.LITTLE_ENDIAN);
        double real=0,imag=0;
        for(int i=(int)(from*PickerChime.RATE);i<(int)(to*PickerChime.RATE);i++){
            double sample=b.getShort(44+i*2);
            double phase=2*Math.PI*pitch*i/PickerChime.RATE;
            real+=sample*Math.cos(phase);imag+=sample*Math.sin(phase);
        }
        return real*real+imag*imag;
    }
    public static void main(String[] args){
        byte[] bytes=PickerChime.wave();
        ByteBuffer b=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
        check(tag(b).equals("RIFF")&&b.getInt()==bytes.length-8&&tag(b).equals("WAVE"),"RIFF");
        check(tag(b).equals("fmt ")&&b.getInt()==16&&b.getShort()==1&&b.getShort()==1,"mono PCM");
        check(b.getInt()==PickerChime.RATE&&b.getInt()==PickerChime.RATE*2&&b.getShort()==2&&b.getShort()==16,"sample format");
        check(tag(b).equals("data")&&b.getInt()==PickerChime.FRAMES*2&&b.remaining()==PickerChime.FRAMES*2,"data size");
        check(PickerChime.FRAMES*1000/PickerChime.RATE==260,"brief cue");
        int peak=0,first=b.getShort(),last=first;
        while(b.hasRemaining()){last=b.getShort();peak=Math.max(peak,Math.abs(last));}
        check(first==0&&last==0,"no abrupt onset/end");
        check(peak>2000&&peak<12000,"audible but bounded amplitude");
        check(java.util.Arrays.equals(bytes,PickerChime.wave()),"deterministic");
        // The cue should resolve from the fast low/high alternation to a
        // bright higher tone with clear odd-harmonic content.
        check(power(bytes,.003,.013,2050)>power(bytes,.003,.013,2750)*4,"initial low blip");
        check(power(bytes,.018,.028,2750)>power(bytes,.018,.028,2050)*4,"higher blip");
        check(power(bytes,.033,.043,2050)>power(bytes,.033,.043,2750)*4,"second low blip");
        check(power(bytes,.060,.080,2750)>power(bytes,.060,.080,2050)*4,"higher ringing tone");
        check(power(bytes,.060,.080,8250)>power(bytes,.060,.080,2750)*.03,"bright third harmonic");
        System.out.println("Original picker chime: short, deterministic, safe PCM envelope.");
    }
}
