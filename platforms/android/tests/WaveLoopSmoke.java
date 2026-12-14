package org.openwalker.app;

import java.io.File;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;

public final class WaveLoopSmoke {
    private static void check(boolean x,String message){if(!x)throw new AssertionError(message);}
    private static void tag(ByteBuffer b,String name){for(char ch:name.toCharArray())b.put((byte)ch);}
    private static byte[] wave(boolean mark,int inclusiveEnd){
        // 100 stereo frames with frame number in each sample; odd-sized
        // unknown chunk and trailing sampler metadata exercise RIFF padding.
        ByteBuffer b=ByteBuffer.allocate(12+24+10+8+400+(mark?68:0)).order(ByteOrder.LITTLE_ENDIAN);
        tag(b,"RIFF");b.putInt(b.capacity()-8);tag(b,"WAVE");
        tag(b,"fmt ");b.putInt(16).putShort((short)1).putShort((short)2).putInt(32768)
            .putInt(131072).putShort((short)4).putShort((short)16);
        tag(b,"JUNK");b.putInt(1).put((byte)7).put((byte)0);
        tag(b,"data");b.putInt(400);
        for(int i=0;i<100;i++)b.putShort((short)i).putShort((short)i);
        if(mark){
            tag(b,"smpl");b.putInt(60);
            for(int i=0;i<7;i++)b.putInt(0);
            b.putInt(1).putInt(0);
            b.putInt(0).putInt(0).putInt(20).putInt(inclusiveEnd).putInt(0).putInt(0);
        }
        return b.array();
    }
    public static void main(String[] args)throws Exception{
        File f=File.createTempFile("loop-markers-",".wav");
        try{
            Files.write(f.toPath(),wave(true,79));
            WaveLoop loop=WaveLoop.read(f);
            check(loop!=null && loop.rate==32768&&loop.channels==2&&loop.start==20&&loop.end==80&&loop.frames==100,"exact frame loop");
            try(RandomAccessFile in=new RandomAccessFile(f,"r")){
                byte[] data=new byte[64];long position=0;
                for(int n=0;n<200;){
                    int size=loop.fill(in,data,position);
                    ByteBuffer b=ByteBuffer.wrap(data,0,size).order(ByteOrder.LITTLE_ENDIAN);
                    for(int i=0;i<size/4;i++){
                        int expected=n<80?n:20+(n-80)%60;
                        check(b.getShort()==expected&&b.getShort()==expected,"intro + repeated samples");
                        n++;
                    }
                    position=loop.advance(position,size);
                }
            }
            Files.write(f.toPath(),wave(true,99));check(WaveLoop.read(f).end==100,"inclusive final frame");
            Files.write(f.toPath(),wave(true,100));check(WaveLoop.read(f)==null,"out of range");
            Files.write(f.toPath(),wave(false,0));check(WaveLoop.read(f)==null,"ordinary WAV fallback");
            Files.write(f.toPath(),new byte[]{1,2,3});check(WaveLoop.read(f)==null,"non-WAV fallback");
        }finally{f.delete();}
        if(args.length==1){
            WaveLoop actual=WaveLoop.read(new File(args[0]));
            check(actual!=null,"reference WAV loop");
            System.out.println("Reference: "+actual.rate+" Hz, start "+actual.start+", end-exclusive "+actual.end+
                ", period "+(actual.end-actual.start)/(double)actual.rate+" seconds");
        }
        System.out.println("RIFF forward loop markers, sample boundaries, and fallback validated.");
    }
}
