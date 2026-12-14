package org.openwalker.app;

import android.content.Context;
import android.media.AudioAttributes;
import android.media.SoundPool;
import java.io.File;
import java.io.FileOutputStream;

/** Low-latency short menu sound; separate from imported music and walker tones. */
final class PickerSound {
    private SoundPool pool;
    private File staging;
    private int sound,stream;
    private boolean loaded;

    PickerSound(Context context){
        try {
            pool=new SoundPool.Builder().setMaxStreams(1).setAudioAttributes(
                new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                    .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build()).build();
            staging=File.createTempFile("picker-chime-", ".wav",context.getCacheDir());
            try(FileOutputStream out=new FileOutputStream(staging)){out.write(PickerChime.wave());}
            pool.setOnLoadCompleteListener((p,id,status)->{
                if(pool==p&&sound==id){loaded=status==0;deleteStaging();}
            });
            sound=pool.load(staging.getAbsolutePath(),1);
            if(sound==0)close();
        }catch(Exception e){close();}
    }
    void select(){
        if(pool==null||!loaded)return;
        stop();
        stream=pool.play(sound,.8f,.8f,1,0,1f);
    }
    void stop(){
        if(pool!=null&&stream!=0)pool.stop(stream);
        stream=0;
    }
    private void deleteStaging(){
        if(staging!=null){staging.delete();staging=null;}
    }
    void close(){
        if(pool!=null){SoundPool old=pool;pool=null;old.release();}
        loaded=false;stream=0;deleteStaging();
    }
}
