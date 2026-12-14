package org.openwalker.app;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;

/** RIFF PCM and an optional forward sampler loop, measured in sample frames. */
final class WaveLoop {
    final int channels,rate,frameBytes;
    final long dataOffset,frames,start,end; // end is exclusive, unlike RIFF smpl
    private WaveLoop(int channels,int rate,long dataOffset,long frames,long start,long end){
        this.channels=channels;this.rate=rate;frameBytes=channels*2;
        this.dataOffset=dataOffset;this.frames=frames;this.start=start;this.end=end;
    }

    static WaveLoop read(File file) throws IOException {
        try(RandomAccessFile in=new RandomAccessFile(file,"r")){
            if(in.length()<12||!tag(in,"RIFF"))return null;
            long limit=8+u32(in);
            if(limit>in.length()||limit<12||!tag(in,"WAVE"))return null;
            int format=0,channels=0,rate=0,align=0,bits=0;
            long data=-1,bytes=0,start=-1,end=-1;
            while(in.getFilePointer()+8<=limit){
                long type=u32(in),size=u32(in),offset=in.getFilePointer();
                long next=offset+size+(size&1);
                if(next>limit)return null;
                if(type==0x20746d66L && size>=16){ // fmt
                    format=u16(in);channels=u16(in);long sampleRate=u32(in);u32(in);
                    align=u16(in);bits=u16(in);
                    if(sampleRate>Integer.MAX_VALUE)return null;
                    rate=(int)sampleRate;
                }else if(type==0x61746164L && data<0){ // data
                    data=offset;bytes=size;
                }else if(type==0x6c706d73L && size>=60 && start<0){ // smpl
                    in.seek(offset+28);
                    long loops=u32(in);u32(in);
                    // Bounded parsing; choose first forward loop. RIFF's end
                    // frame is inclusive and may be the final data frame.
                    if(loops>(size-36)/24 || loops>1024)return null;
                    for(long i=0;i<loops;i++){
                        u32(in);long kind=u32(in),first=u32(in),last=u32(in);
                        u32(in);u32(in);
                        if(kind==0 && last>first){start=first;end=last+1;break;}
                    }
                }
                in.seek(next);
            }
            if(format!=1 || (channels!=1&&channels!=2)||bits!=16||align!=channels*2||
                    rate<8000||rate>96000||data<0||bytes%align!=0||start<0)return null;
            long frames=bytes/align;
            if(end>frames||end-start<16)return null;
            return new WaveLoop(channels,rate,data,frames,start,end);
        }
    }

    // Stream intro once and repeat only the marked range. All reads/writes
    // remain frame-aligned; the exclusive end is never read as a loop frame.
    int fill(RandomAccessFile in,byte[] buffer,long position) throws IOException {
        int count=(int)Math.min(buffer.length/frameBytes,end-position);
        if(position<0||position>=end||count<=0)throw new IOException("Invalid loop position");
        in.seek(dataOffset+position*frameBytes);
        in.readFully(buffer,0,count*frameBytes);
        return count*frameBytes;
    }
    long advance(long position,int bytes){
        long next=position+bytes/frameBytes;
        return next==end?start:next;
    }

    private static boolean tag(RandomAccessFile in,String tag) throws IOException {
        for(int i=0;i<tag.length();i++)if(in.readUnsignedByte()!=tag.charAt(i))return false;
        return true;
    }
    private static int u16(RandomAccessFile in)throws IOException{return Short.toUnsignedInt(Short.reverseBytes(in.readShort()));}
    private static long u32(RandomAccessFile in)throws IOException{return Integer.toUnsignedLong(Integer.reverseBytes(in.readInt()));}
}
