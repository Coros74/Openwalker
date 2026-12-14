package org.openwalker.app;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Original, brief synthesised menu cue. No ROM or recording audio is distributed. */
final class PickerChime {
    static final int RATE=22050, FRAMES=2646; // 120 ms
    private PickerChime(){}

    static byte[] wave(){
        ByteBuffer wav=ByteBuffer.allocate(44+FRAMES*2).order(ByteOrder.LITTLE_ENDIAN);
        putTag(wav,"RIFF");wav.putInt(36+FRAMES*2);putTag(wav,"WAVE");
        putTag(wav,"fmt ");wav.putInt(16);wav.putShort((short)1);wav.putShort((short)1);
        wav.putInt(RATE);wav.putInt(RATE*2);wav.putShort((short)2);wav.putShort((short)16);
        putTag(wav,"data");wav.putInt(FRAMES*2);
        for(int i=0;i<FRAMES;i++){
            double t=(double)i/RATE;
            // Fast, soft attack and short decaying bell partials. Fade to
            // zero at the end to avoid a click when retriggered.
            double envelope=Math.min(1,t/.003)*Math.exp(-t/.039)
                    *Math.min(1,(FRAMES-1-i)/(RATE*.010));
            double fundamental=Math.sin(2*Math.PI*1568*t);
            double high=Math.sin(2*Math.PI*2352*t)*Math.exp(-t/.032);
            double overtone=Math.sin(2*Math.PI*3136*t)*Math.exp(-t/.018);
            wav.putShort((short)Math.round(32767*.32*envelope*(.70*fundamental+.21*high+.09*overtone)));
        }
        return wav.array();
    }

    private static void putTag(ByteBuffer bytes,String tag){
        for(int i=0;i<tag.length();i++)bytes.put((byte)tag.charAt(i));
    }
}
