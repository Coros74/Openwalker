package org.openwalker.app;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Original, brief synthesised menu cue. No ROM or recording audio is distributed. */
final class PickerChime {
    static final int RATE=44100, FRAMES=11466; // 260 ms
    private PickerChime(){}

    static byte[] wave(){
        ByteBuffer wav=ByteBuffer.allocate(44+FRAMES*2).order(ByteOrder.LITTLE_ENDIAN);
        putTag(wav,"RIFF");wav.putInt(36+FRAMES*2);putTag(wav,"WAVE");
        putTag(wav,"fmt ");wav.putInt(16);wav.putShort((short)1);wav.putShort((short)1);
        wav.putInt(RATE);wav.putInt(RATE*2);wav.putShort((short)2);wav.putShort((short)16);
        putTag(wav,"data");wav.putInt(FRAMES*2);
        double phase=0;
        for(int i=0;i<FRAMES;i++){
            double t=(double)i/RATE;
            // Bright handheld-style blip: a rapid two-pitch trill resolves to
            // a higher ringing tone. Odd harmonics approximate a band-limited
            // pulse rather than the earlier soft wooden/bell timbre.
            double pitch=t<.015|| (t>=.030&&t<.045)?2050:2750;
            phase+=2*Math.PI*pitch/RATE;
            double envelope=Math.min(1,t/.0015)*Math.exp(-Math.max(0,t-.065)/.065)
                    *Math.min(1,(FRAMES-1-i)/(RATE*.018));
            double pulse=.76*Math.sin(phase)+.24*Math.sin(3*phase)
                    +.09*Math.sin(5*phase)+.035*Math.sin(7*phase);
            wav.putShort((short)Math.round(32767*.32*envelope*pulse));
        }
        return wav.array();
    }

    private static void putTag(ByteBuffer bytes,String tag){
        for(int i=0;i<tag.length();i++)bytes.put((byte)tag.charAt(i));
    }
}
