package org.openwalker.app;

import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;

/** Frame-aligned PCM streaming, no timer/seek or empty buffer between loops. */
final class LoopedPickerMusic {
    private final WaveLoop loop;
    private final RandomAccessFile file;
    private final AudioTrack audio;
    private volatile boolean running;
    private boolean started;

    static LoopedPickerMusic prepare(File path) {
        AudioTrack track=null; RandomAccessFile in=null;
        try{
            WaveLoop loop=WaveLoop.read(path);
            if(loop==null)return null;
            int mask=loop.channels==1?AudioFormat.CHANNEL_OUT_MONO:AudioFormat.CHANNEL_OUT_STEREO;
            int min=AudioTrack.getMinBufferSize(loop.rate,mask,AudioFormat.ENCODING_PCM_16BIT);
            if(min<=0)return null;
            int size=Math.max(min*4,32768);
            size=(size+loop.frameBytes-1)/loop.frameBytes*loop.frameBytes;
            track=new AudioTrack.Builder()
                    .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                        .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
                    .setAudioFormat(new AudioFormat.Builder().setSampleRate(loop.rate)
                        .setChannelMask(mask).setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
                    .setTransferMode(AudioTrack.MODE_STREAM).setBufferSizeInBytes(size).build();
            if(track.getState()!=AudioTrack.STATE_INITIALIZED)throw new IOException("Stream unavailable");
            track.setVolume(.5f);
            in=new RandomAccessFile(path,"r");
            return new LoopedPickerMusic(loop,in,track);
        }catch(Exception e){
            if(track!=null)track.release();
            if(in!=null)try{in.close();}catch(IOException ignored){}
            return null;
        }
    }

    private LoopedPickerMusic(WaveLoop loop,RandomAccessFile file,AudioTrack audio){
        this.loop=loop;this.file=file;this.audio=audio;
    }

    void start(){
        started=true;running=true;
        new Thread(()->{
            try{
                byte[] buffer=new byte[16384];
                long position=0;
                if(!running)return;
                audio.play();
                while(running){
                    int size=loop.fill(file,buffer,position);
                    for(int offset=0;running&&offset<size;){
                        int written=audio.write(buffer,offset,size-offset,AudioTrack.WRITE_BLOCKING);
                        if(written<=0){if(running)throw new IOException("Stream write failed");break;}
                        offset+=written;
                    }
                    position=loop.advance(position,size);
                }
            }catch(Exception ignored){}
            finally{running=false;release();}
        },"picker-loop-music").start();
    }

    void close(){
        running=false;
        if(!started){release();return;}
        // Interrupt a blocking write; the writer owns the final release.
        try{audio.pause();audio.flush();}catch(IllegalStateException ignored){}
    }
    private void release(){
        try{audio.release();}catch(Exception ignored){}
        try{file.close();}catch(IOException ignored){}
    }
}
