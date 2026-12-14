package org.openwalker.app;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Rect;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;
import android.util.AtomicFile;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.ArrayList;

/** Small-window-friendly display. The platform UI never interprets game state. */
public final class WalkerActivity extends Activity {
    private static final int ACTIVITY_PERMISSION = 20, NOTIFICATION_PERMISSION = 21, THEME_REQUEST = 22, SOUND_REQUEST = 23, ART_REQUEST = 24;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final int[] pixels = new int[96 * 64];
    private AudioTrack tone;
    private Lcd lcd;
    private Button tracking;
    private TextView status;
    private boolean initialized, visible, held, failed, refreshOnResume, importingDemoArt;
    private long lastFrame, lastSave, lastBattery;
    private String lastStatus = "";
    private final Runnable loop = new Runnable() {
        @Override public void run() {
            if (!visible || failed) return;
            long now = SystemClock.elapsedRealtime();
            int elapsed = (int)Math.min(90000, Math.max(0, now - lastFrame));
            lastFrame = now;
            if (now - lastBattery >= 30000) {
                readBattery();
                lastBattery = now;
            }
            if(!renderFrame(elapsed))return;
            playSound();
            updateStatus();
            if (now - lastSave >= 30000) {
                if (!NativeWalker.save()) {
                    fail("Unable to save the walker profile.");
                    return;
                }
                lastSave = now;
            }
            ui.postDelayed(this, NativeWalker.awake() || held ? 33 : 100);
        }
    };

    private boolean renderFrame(int elapsed) {
        if (!NativeWalker.frame(elapsed, held, pixels)) {
            fail("Unable to read or save the walker profile.");
            return false;
        }
        lcd.bitmap.setPixels(pixels,0,96,0,0,96,64);
        lcd.invalidate();
        return true;
    }

    // The file picker pauses the Activity; the real elapsed time may be
    // longer than the virtual LCD timeout. Native successful applies wake
    // the current view. Rebase the render clock and paint it now rather than
    // letting the next tick immediately blank it again.
    private void refreshAfterLocalConfiguration() {
        lastFrame=SystemClock.elapsedRealtime();
        held=false;
        refreshOnResume=!visible;
        if(visible && !failed && renderFrame(0)){
            playSound();
            updateStatus();
        }
    }

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        String error = NativeWalker.init(getFilesDir().getAbsolutePath());
        if (error != null) {
            fail(error);
            return;
        }
        initialized = true;
        if(NativeWalker.canSetDemoNoSleep())
            NativeWalker.demoNoSleep(getSharedPreferences("walker-options",MODE_PRIVATE).getBoolean("demo_no_sleep",false));
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setBackgroundColor(Color.rgb(233, 237, 229));
        int padding = dp(8);
        layout.setPadding(padding, padding, padding, padding);
        // Android 15 enforces edge-to-edge for target 35. Keep all controls
        // inside system bars/cutouts, including small or rotated windows.
        layout.setOnApplyWindowInsetsListener((view, insets) -> {
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets safe = insets.getInsets(WindowInsets.Type.systemBars()
                        | WindowInsets.Type.displayCutout());
                view.setPadding(safe.left + padding, safe.top + padding,
                        safe.right + padding, safe.bottom + padding);
            }
            return insets;
        });
        lcd = new Lcd();
        layout.addView(lcd, new LinearLayout.LayoutParams(-1, 0, 1f));
        LinearLayout keys = new LinearLayout(this);
        keys.setOrientation(LinearLayout.HORIZONTAL);
        keys.addView(key("◀", "Left", 0), new LinearLayout.LayoutParams(0, dp(54), 1));
        keys.addView(key("●", "Confirm, hold to wake", 1), new LinearLayout.LayoutParams(0, dp(54), 1));
        keys.addView(key("▶", "Right", 2), new LinearLayout.LayoutParams(0, dp(54), 1));
        layout.addView(keys);
        status = new TextView(this);
        status.setTextColor(Color.rgb(48, 76, 59));
        status.setTextSize(12);
        status.setGravity(android.view.Gravity.CENTER);
        layout.addView(status, new LinearLayout.LayoutParams(-1, -2));
        tracking = new Button(this);
        tracking.setAllCaps(false);
        tracking.setText("Start walking");
        tracking.setOnClickListener(view -> toggleWalking());
        LinearLayout controls=new LinearLayout(this);
        controls.addView(tracking,new LinearLayout.LayoutParams(0,dp(48),1));
        Button settings=new Button(this);
        settings.setAllCaps(false);
        settings.setText("⚙");
        settings.setTextSize(23);
        settings.setContentDescription("OpenWalker settings");
        settings.setPadding(0,0,0,0);
        settings.setMinWidth(dp(48));
        settings.setOnClickListener(view -> chooseSettings());
        controls.addView(settings,new LinearLayout.LayoutParams(dp(56),dp(48)));
        layout.addView(controls);
        setContentView(layout);
        layout.requestApplyInsets();
        lastFrame = lastSave = SystemClock.elapsedRealtime();
        updateStatus();
    }

    private AtomicFile themeFile() {
        return new AtomicFile(new File(getFilesDir(),"walker.theme.json"));
    }

    private void chooseSettings() {
        ArrayList<String> choices=new ArrayList<>();
        choices.add("Import interface icons (walker.theme.json)");
        choices.add("Import sound effects (native-sound-scores.json)");
        choices.add("Restore default interface icons");
        choices.add("Restore default sound effects");
        if(NativeWalker.canImportDemoArt()){
            choices.add("Import Bulbasaur demo art (sprite-pack folder)");
            choices.add("Restore placeholder demo art");
        }
        if(NativeWalker.canSetDemoNoSleep())
            choices.add("Demo No Sleep: "+(NativeWalker.noSleep()?"On — tap to disable":"Off — tap to enable"));
        AlertDialog.Builder builder=new AlertDialog.Builder(this).setTitle("OpenWalker settings");
        builder.setItems(choices.toArray(new String[0]),(dialog,choice)->{
            switch(choice){
            case 0:case 1:
                Intent file=new Intent(Intent.ACTION_OPEN_DOCUMENT);
                file.setType("*/*");file.addCategory(Intent.CATEGORY_OPENABLE);
                startActivityForResult(file,choice==0?THEME_REQUEST:SOUND_REQUEST);
                break;
            case 2:
                themeFile().delete();
                if(NativeWalker.theme(null,true)==null)refreshAfterLocalConfiguration();break;
            case 3:
                new AtomicFile(new File(getFilesDir(),"walker.sound.json")).delete();
                if(NativeWalker.soundTheme(null,true)==null){releaseAudio();refreshAfterLocalConfiguration();}break;
            case 4:
                // Only shown for the built-in demo; select the extracted folder
                // itself, not an arbitrary manifest or ROM.
                Intent folder=new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
                startActivityForResult(folder,ART_REQUEST);break;
            case 5:
                new AtomicFile(new File(getFilesDir(),"walker.demo-art.txt")).delete();
                if(NativeWalker.demoArt(null,true)==null)refreshAfterLocalConfiguration();break;
            case 6:
                boolean enabled=!NativeWalker.noSleep();
                if(NativeWalker.demoNoSleep(enabled)){
                    getSharedPreferences("walker-options",MODE_PRIVATE).edit().putBoolean("demo_no_sleep",enabled).apply();
                    refreshAfterLocalConfiguration();
                }
                break;
            default:break;
            }
        });
        builder.show();
    }

    private void saveAtomic(AtomicFile file,byte[] bytes) throws java.io.IOException {
        FileOutputStream stream=file.startWrite();
        try {stream.write(bytes);file.finishWrite(stream);}
        catch(java.io.IOException e){file.failWrite(stream);throw e;}
    }

    private void importDemoArt(android.net.Uri folder) {
        if(!NativeWalker.canImportDemoArt() || importingDemoArt)return;
        importingDemoArt=true;updateStatus();
        new Thread(()->{
            try{
                byte[] bytes=new DemoSpritePack(getContentResolver(),folder).bulbasaur();
                ui.post(()->{
                    if(isFinishing() || isDestroyed())return;
                    importingDemoArt=false;
                    try{
                        String error=NativeWalker.demoArt(bytes,false);
                        if(error!=null)throw new java.io.IOException(error);
                        saveAtomic(new AtomicFile(new File(getFilesDir(),"walker.demo-art.txt")),bytes);
                        error=NativeWalker.demoArt(bytes,true);
                        if(error!=null)throw new java.io.IOException(error);
                        refreshAfterLocalConfiguration();
                        Toast.makeText(this,"Bulbasaur artwork imported",Toast.LENGTH_SHORT).show();
                    } catch(Exception e){updateStatus();showImportError("Bulbasaur art not imported",e.getMessage());}
                });
            }catch(Exception e){
                ui.post(()->{
                    if(!isFinishing() && !isDestroyed()){
                        importingDemoArt=false;updateStatus();
                        showImportError("Bulbasaur art not imported",e.getMessage());
                    }
                });
            }
        }).start();
    }

    private void showImportError(String title,String message) {
        new AlertDialog.Builder(this).setTitle(title).setMessage(message).setPositiveButton("OK",null).show();
    }

    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if(result!=RESULT_OK || data==null || data.getData()==null)return;
        if(request==ART_REQUEST){importDemoArt(data.getData());return;}
        if(request!=THEME_REQUEST && request!=SOUND_REQUEST)return;
        boolean sound=request==SOUND_REQUEST;
        try {
            byte[] bytes;
            try (InputStream in=getContentResolver().openInputStream(data.getData());
                 ByteArrayOutputStream output=new ByteArrayOutputStream()) {
                if(in==null)throw new java.io.IOException("Unable to read selected file.");
                byte[] buffer=new byte[4096];
                for(int n;(n=in.read(buffer))!=-1;){
                    if(output.size()+n>(sound?16384:65536))throw new java.io.IOException(sound?"Sound theme is larger than 16 KiB.":"Theme is larger than 64 KiB.");
                    output.write(buffer,0,n);
                }
                bytes=output.toByteArray();
            }
            String error=sound?NativeWalker.soundTheme(bytes,false):NativeWalker.theme(bytes,false);
            if(error!=null)throw new java.io.IOException(error);
            AtomicFile file=sound?new AtomicFile(new File(getFilesDir(),"walker.sound.json")):themeFile();
            saveAtomic(file,bytes);
            error=sound?NativeWalker.soundTheme(bytes,true):NativeWalker.theme(bytes,true);
            if(sound)releaseAudio();
            if(error!=null)throw new java.io.IOException(error);
            refreshAfterLocalConfiguration();
        } catch(Exception e) {
            showImportError(sound?"Sound effects not imported":"Interface icons not imported",
                    "Expected "+(sound?"native-sound-scores.json":"walker.theme.json")+". "+e.getMessage());
        }
    }

    private Button key(String label, String description, int id) {
        Button b = new Button(this);
        b.setText(label);
        b.setTextSize(22);
        b.setContentDescription(description);
        b.setOnClickListener(view -> press(id)); // accessibility/keyboard activation
        b.setOnTouchListener((view, event) -> {
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    view.setPressed(true);
                    if (id == 1) held = true;
                    press(id);
                    return true;
                case MotionEvent.ACTION_UP:
                case MotionEvent.ACTION_CANCEL:
                    view.setPressed(false);
                    if (id == 1) held = false;
                    return true;
                default:
                    return true;
            }
        });
        return b;
    }

    private void press(int id) {
        if (failed) return;
        if (!NativeWalker.press(id)) fail("Unable to save the walker profile.");
        else playSound();
    }

    private void toggleWalking() {
        if (WalkService.running) {
            stopService(new Intent(this, WalkService.class));
            return;
        }
        if (Build.VERSION.SDK_INT >= 29 &&
                checkSelfPermission(Manifest.permission.ACTIVITY_RECOGNITION) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.ACTIVITY_RECOGNITION}, ACTIVITY_PERMISSION);
            return;
        }
        if (Build.VERSION.SDK_INT >= 33 &&
                checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED &&
                !getPreferences(MODE_PRIVATE).getBoolean("notificationAsked", false)) {
            getPreferences(MODE_PRIVATE).edit().putBoolean("notificationAsked", true).apply();
            requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, NOTIFICATION_PERMISSION);
            return;
        }
        startWalking();
    }

    private void startWalking() {
        WalkService.status = "Starting step counter…";
        try {
            startForegroundService(new Intent(this, WalkService.class));
        } catch (RuntimeException e) {
            WalkService.status = "Unable to start walking; open the app and retry";
        }
        updateStatus();
    }

    @Override public void onRequestPermissionsResult(int request, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(request, permissions, results);
        if (request == ACTIVITY_PERMISSION) {
            if (results.length > 0 && results[0] == PackageManager.PERMISSION_GRANTED) toggleWalking();
            else {
                WalkService.status = "Allow physical activity to count steps";
                updateStatus();
            }
        } else if (request == NOTIFICATION_PERMISSION) startWalking();
    }

    private void updateStatus() {
        if (status == null) return;
        String text = importingDemoArt ? "Importing Bulbasaur artwork…" : WalkService.status;
        if (!importingDemoArt && !NativeWalker.awake()) text += " · Hold center to wake";
        if (!lastStatus.equals(text)) {
            status.setText(text);
            lastStatus = text;
        }
        String button = WalkService.running ? "Stop walking" : "Start walking";
        if (!button.contentEquals(tracking.getText())) tracking.setText(button);
    }

    private void readBattery() {
        Intent state = registerReceiver(null, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        if (state == null || state.getIntExtra(BatteryManager.EXTRA_PLUGGED, 0) != 0) {
            NativeWalker.battery(-1);
            return;
        }
        int level = state.getIntExtra(BatteryManager.EXTRA_LEVEL, -1);
        int scale = state.getIntExtra(BatteryManager.EXTRA_SCALE, -1);
        NativeWalker.battery(level >= 0 && scale > 0 ? 100 * level / scale : -1);
    }

    private void playSound() {
        int sound = NativeWalker.takeSound();
        if (!visible || sound < 0) return;
        releaseAudio();
        if (sound == 0) return;
        try {
            short[] pcm = NativeWalker.tone(sound);
            if(pcm==null || pcm.length==0)return;
            tone = new AudioTrack.Builder()
                    .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                            .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build())
                    .setAudioFormat(new AudioFormat.Builder().setSampleRate(16000)
                            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                            .setChannelMask(AudioFormat.CHANNEL_OUT_MONO).build())
                    .setBufferSizeInBytes(pcm.length * 2)
                    .setTransferMode(AudioTrack.MODE_STATIC).build();
            if(tone.write(pcm,0,pcm.length)!=pcm.length){releaseAudio();return;}
            tone.play();
        } catch(RuntimeException ignored){releaseAudio();}
    }

    private void releaseAudio() {
        if(tone!=null){tone.release();tone=null;}
    }

    @Override protected void onResume() {
        super.onResume();
        if (!initialized || failed) return;
        visible = true;
        held = false;
        // With No Sleep, backgrounded time must not consume a radar/battle
        // interaction window while the user cannot see the app.
        if(refreshOnResume || NativeWalker.noSleep())lastFrame=SystemClock.elapsedRealtime();
        refreshOnResume=false;
        readBattery();
        lastBattery = SystemClock.elapsedRealtime();
        ui.removeCallbacks(loop);
        ui.post(loop);
    }

    @Override protected void onPause() {
        visible = false;
        held = false;
        ui.removeCallbacks(loop);
        releaseAudio();
        if (initialized && !failed && !NativeWalker.save()) {
            stopService(new Intent(this, WalkService.class));
        }
        super.onPause();
    }

    private void fail(String message) {
        if (failed) return;
        failed = true;
        ui.removeCallbacks(loop);
        stopService(new Intent(this, WalkService.class));
        new AlertDialog.Builder(this).setTitle("OpenWalker").setMessage(message)
                .setCancelable(false).setPositiveButton("Close", (dialog, which) -> finish()).show();
    }

    private int dp(int size) {
        return Math.round(size * getResources().getDisplayMetrics().density);
    }

    private final class Lcd extends View {
        final Bitmap bitmap = Bitmap.createBitmap(96, 64, Bitmap.Config.ARGB_8888);
        final Paint paint = new Paint();
        final Rect target = new Rect();
        Lcd() {
            super(WalkerActivity.this);
            setContentDescription("OpenWalker LCD");
            paint.setFilterBitmap(false);
        }
        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            canvas.drawColor(Color.rgb(233, 237, 229));
            int inset = dp(5);
            int width = getWidth() - inset * 2, height = getHeight() - inset * 2;
            if (width <= 0 || height <= 0) return;
            float scale = Math.min(width / 96f, height / 64f);
            if (scale >= 1f) scale = (int)scale;
            int w = Math.round(96 * scale), h = Math.round(64 * scale);
            int x = (getWidth() - w) / 2, y = (getHeight() - h) / 2;
            paint.setColor(Color.rgb(36, 44, 38));
            canvas.drawRect(x - inset, y - inset, x + w + inset, y + h + inset, paint);
            target.set(x, y, x + w, y + h);
            canvas.drawBitmap(bitmap, null, target, paint);
        }
    }
}
