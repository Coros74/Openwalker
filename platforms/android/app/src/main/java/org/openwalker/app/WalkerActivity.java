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
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.ArrayList;

/** Small-window-friendly display. The platform UI never interprets game state. */
public final class WalkerActivity extends Activity {
    static final String OPEN_SETTINGS="org.openwalker.app.OPEN_SETTINGS";
    private static final int ACTIVITY_PERMISSION = 20, NOTIFICATION_PERMISSION = 21, PACK_REQUEST = 25, RETURN_REQUEST = 26, WIFI_RETURN_REQUEST = 27;
    private static final java.util.Set<File> ACTIVE_STAGING=new java.util.HashSet<>();
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final int[] pixels = new int[96 * 64];
    private TrainerLcd trainerLcd;
    private ReceiveLcd receiveLcd;
    private WifiWalkActivity.Session receiveSession;
    private LinearLayout controls;
    private Button saves;
    private AudioTrack tone;
    private Lcd lcd;
    private WalkerCase walkerCase;
    private WalkerCaseStyle caseStyle;
    private Button tracking;
    private TextView status;
    private boolean remoteHold;
    private boolean initialized, visible, held, failed, refreshOnResume, importingPack,settingsOnly,transferBusy,activityResumed;
    private long lastFrame, lastSave, lastBattery;
    private String lastStatus = "";
    private final Runnable loop = new Runnable() {
        @Override public void run() {
            if (!visible || failed) return;
            long now = SystemClock.elapsedRealtime();
            if(trainerLcd!=null){
                lastFrame=now;
                trainerLcd.tick();
                trainerLcd.draw(pixels);
                lcd.bitmap.setPixels(pixels,0,96,0,0,96,64);lcd.invalidate();
                ui.postDelayed(this,trainerLcd.delay());
                return;
            }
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
        if(visible && !failed && !settingsOnly && !transferBusy && renderFrame(0)){
            playSound();
            updateStatus();
        }
    }

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        transferBusy=state!=null&&state.getBoolean("local_return_open");
        if(!loadProfile())return;
        initialized = true;
        settingsOnly=getIntent()!=null&&getIntent().getBooleanExtra(OPEN_SETTINGS,false)&&!NativeWalker.activeWalk();
        applySavedPack();
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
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
        keys.setGravity(android.view.Gravity.CENTER_VERTICAL);
        caseStyle=WalkerCaseStyle.fromId(getSharedPreferences("walker-options",MODE_PRIVATE).getString("case_style",null));
        walkerCase=new WalkerCase(layout,keys,caseStyle);
        addCaseKey(keys,"◀","Left",0);
        addCaseKey(keys,"","Confirm, hold to wake",1);
        addCaseKey(keys,"▶","Right",2);
        layout.addView(keys);
        status = new TextView(this);
        status.setTextColor(WalkerCase.INK);
        status.setTextSize(12);
        status.setGravity(android.view.Gravity.CENTER);
        layout.addView(status, new LinearLayout.LayoutParams(-1, -2));
        tracking = new Button(this);
        tracking.setAllCaps(false);
        tracking.setText("Start walking");
        walkerCase.styleUtility(tracking,true);
        tracking.setOnClickListener(view -> toggleWalking());
        controls=new LinearLayout(this);
        controls.addView(tracking,new LinearLayout.LayoutParams(0,dp(48),1));
        {
            saves=new Button(this);
            saves.setAllCaps(false);
            saves.setText("Saves");
            saves.setContentDescription("Save and transfer");
            saves.setPadding(0,0,0,0);saves.setMinWidth(0);
            walkerCase.styleUtility(saves,false);
            saves.setOnClickListener(view -> {
                if(!transferBusy&&!importingPack&&(!NativeWalker.activeWalk()||NativeWalker.registeredWalk()))openSaveHub();
            });
            LinearLayout.LayoutParams saveSize=new LinearLayout.LayoutParams(dp(60),dp(48));
            saveSize.setMarginStart(dp(6));
            controls.addView(saves,saveSize);
        }
        Button settings=new Button(this);
        settings.setAllCaps(false);
        settings.setText("⚙");
        settings.setTextSize(23);
        settings.setContentDescription("OpenWalker settings");
        settings.setPadding(0,0,0,0);
        settings.setMinWidth(dp(48));
        walkerCase.styleUtility(settings,false);
        settings.setOnClickListener(view -> chooseSettings());
        LinearLayout.LayoutParams gearSize=new LinearLayout.LayoutParams(dp(52),dp(48));
        gearSize.setMarginStart(dp(6));
        controls.addView(settings,gearSize);
        layout.addView(controls);
        updateUtilityVisibility();
        if(settingsOnly){
            layout.removeAllViews();layout.setGravity(android.view.Gravity.CENTER);
            layout.setBackgroundColor(WalkerCase.LOWER);
            TextView title=new TextView(this);title.setText("OpenWalker settings");title.setTextSize(23);
            title.setTextColor(WalkerCase.INK);layout.addView(title);
            Button options=new Button(this);options.setText("Asset and case settings");walkerCase.styleUtility(options,true);
            options.setOnClickListener(v->chooseSettings());layout.addView(options,new LinearLayout.LayoutParams(-1,dp(52)));
            Button back=new Button(this);back.setText("Back to save menu");walkerCase.styleUtility(back,false);
            back.setOnClickListener(v->openSaveHub());layout.addView(back,new LinearLayout.LayoutParams(-1,dp(52)));
        }
        setContentView(layout);
        styleCaseSystemBars();
        layout.requestApplyInsets();
        lastFrame = lastSave = SystemClock.elapsedRealtime();
        updateStatus();
        if(getIntent()!=null&&getIntent().getBooleanExtra(OPEN_SETTINGS,false)){
            getIntent().removeExtra(OPEN_SETTINGS);
            ui.post(()->{if(!isFinishing()&&!failed)chooseSettings();});
        }
    }

    // Shared verification for Activity startup and an in-place received stroll.
    private boolean loadProfile(){
        int wireless=WifiWalkActivity.state(this);
        try{
            LocalWalkJournal journal=new LocalWalkJournal(this);
            if(journal.pending()){openSaveHub();return false;}
            if(journal.phase().equals("complete")){
                if(!NativeWalker.finishLocalWalk(journal.id()))throw new java.io.IOException("Another linked walk is active.");
                journal.clearMarker();
            }
            if(journal.walking())journal.activateMarker();
            RegisteredReturnJournal.recoverLocal(this);
            if(RegisteredReturnJournal.localPending(this)){openSaveHub();return false;}
        }catch(Exception e){fail(e.getMessage()==null?"Local walk unavailable.":e.getMessage());return false;}
        if(wireless==WifiWalkActivity.FROZEN||wireless==WifiWalkActivity.REGISTERED_FROZEN){showRemoteHold();return false;}
        if(wireless==WifiWalkActivity.PREPARED||wireless==WifiWalkActivity.RECOVERY){openSaveHub();return false;}
        if(wireless==WifiWalkActivity.DAMAGED){fail("Wireless transfer needs the wireless-enabled build and may need recovery. Original files are preserved.");return false;}
        if(!NativeWalker.refreshRemoteWalk()){fail("Wireless session could not be verified.");return false;}
        String error = NativeWalker.init(getFilesDir().getAbsolutePath());
        if (error != null) {
            fail(error);
            return false;
        }
        return true;
    }

    @Override protected void onNewIntent(Intent intent){
        super.onNewIntent(intent);setIntent(intent);
        if(intent.getBooleanExtra(OPEN_SETTINGS,false)){
            intent.removeExtra(OPEN_SETTINGS);
            if(initialized&&!failed&&!importingPack&&!transferBusy)chooseSettings();
        }
    }

    private void openSaveHub(){
        startActivity(new Intent(this,SaveHubActivity.class).addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP|Intent.FLAG_ACTIVITY_SINGLE_TOP));
        finish();
    }

    @Override public void onBackPressed(){
        if(receiveSession!=null){receiveSession.done();return;}
        if(trainerLcd!=null){finishTrainerLcd();return;}
        if(transferBusy)return;
        if(initialized&&(!NativeWalker.activeWalk()||NativeWalker.registeredWalk())&&!failed&&!importingPack)openSaveHub();
        else super.onBackPressed();
    }

    @SuppressWarnings("deprecation")
    private void styleCaseSystemBars() {
        // Android 15 draws edge-to-edge over the case. Older Android versions
        // paint opaque system bars, so color those to match the case too.
        if(Build.VERSION.SDK_INT<35) {
            getWindow().setStatusBarColor(caseStyle.upper);
            getWindow().setNavigationBarColor(WalkerCase.LOWER);
        }
        if(Build.VERSION.SDK_INT>=30 && getWindow().getInsetsController()!=null)
            getWindow().getInsetsController().setSystemBarsAppearance(0,
                    android.view.WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS);
        else {
            View decor=getWindow().getDecorView();
            decor.setSystemUiVisibility(decor.getSystemUiVisibility() & ~View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR);
        }
    }

    private void addCaseKey(LinearLayout row,String glyph,String description,int id) {
        Button button=key(glyph,description,id);
        walkerCase.styleKey(button,id==1);
        // Grow the circular confirm housing while keeping the two arrow keys centered on the stripe.
        LinearLayout.LayoutParams size=new LinearLayout.LayoutParams(0,dp(id==1?72:48),1);
        size.setMargins(dp(3),dp(3),dp(3),dp(3));
        row.addView(button,size);
    }

    private void chooseCaseStyle() {
        WalkerCaseStyle[] styles=WalkerCaseStyle.values();
        String[] labels=new String[styles.length];
        for(int i=0;i<styles.length;i++)labels[i]=styles[i].label;
        new AlertDialog.Builder(this).setTitle("Walker case")
                .setSingleChoiceItems(labels,caseStyle.ordinal(),(dialog,choice)->{
                    caseStyle=styles[choice];
                    walkerCase.select(caseStyle);
                    styleCaseSystemBars();
                    getSharedPreferences("walker-options",MODE_PRIVATE)
                            .edit().putString("case_style",caseStyle.id).apply();
                    dialog.dismiss();
                }).setNegativeButton("Cancel",null).show();
    }

    private void chooseSettings() {
        if(trainerLcd!=null||transferBusy)return;
        if(importingPack)return;
        ArrayList<String> choices=new ArrayList<>();
        choices.add("Import OpenWalker asset pack (ZIP)");
        choices.add("Restore default assets…");
        choices.add("Walker case: "+caseStyle.label);
        choices.add("Save backups");
        new AlertDialog.Builder(this).setTitle("OpenWalker settings")
                .setItems(choices.toArray(new String[0]),(dialog,choice)->{
            switch(choice){
            case 0:
                Intent file=new Intent(Intent.ACTION_OPEN_DOCUMENT);
                file.setType("*/*");file.addCategory(Intent.CATEGORY_OPENABLE);
                startActivityForResult(file,PACK_REQUEST);break;
            case 1:
                chooseRestoreAssets();break;
            case 2:
                chooseCaseStyle();break;
            case 3:
                startActivity(new Intent(this,BackupActivity.class));break;
            default:break;
            }
        }).show();
    }

    // Keep individual restore controls available without cluttering the
    // normal settings menu. Imported components are independent.
    private void chooseRestoreAssets() {
        ArrayList<String> choices=new ArrayList<>();
        choices.add("Restore default interface icons");
        choices.add("Restore default sound effects");
        if(NativeWalker.canImportDemoArt())choices.add("Restore default Pokémon and route artwork");
        new AlertDialog.Builder(this).setTitle("Restore default assets")
                .setItems(choices.toArray(new String[0]),(dialog,choice)->{
            switch(choice){
            case 0:
                new AtomicFile(new File(getFilesDir(),"walker.theme.json")).delete();
                packPrefs().edit().remove("theme").apply();
                if(NativeWalker.theme(null,true)==null)refreshAfterLocalConfiguration();
                break;
            case 1:
                new AtomicFile(new File(getFilesDir(),"walker.sound.json")).delete();
                packPrefs().edit().remove("sound").apply();
                if(NativeWalker.soundTheme(null,true)==null){releaseAudio();refreshAfterLocalConfiguration();}
                break;
            case 2:
                if(!NativeWalker.canImportDemoArt())return;
                new AtomicFile(new File(getFilesDir(),"walker.demo-art.txt")).delete();
                packPrefs().edit().remove("demo").remove("sprites").remove("routes").apply();
                if(NativeWalker.demoArt(null,true)==null && NativeWalker.demoEncounterArt(null,true)==null &&
                        NativeWalker.demoRouteArt(null,true)==null)
                    refreshAfterLocalConfiguration();
                break;
            default:return;
            }
            prunePacks();
        }).setNegativeButton("Cancel",null).show();
    }

    private void saveAtomic(AtomicFile file,byte[] bytes) throws java.io.IOException {
        FileOutputStream stream=file.startWrite();
        try {stream.write(bytes);file.finishWrite(stream);}
        catch(java.io.IOException e){file.failWrite(stream);throw e;}
    }

    private android.content.SharedPreferences packPrefs() {
        return getSharedPreferences("asset-packs", MODE_PRIVATE);
    }

    private void applySavedPack() {
        applySavedAsset("theme",65536,NativeWalker::theme);
        applySavedAsset("sound",16384,NativeWalker::soundTheme);
        if(NativeWalker.canImportDemoArt()){
            applySavedAsset("demo",7680,NativeWalker::demoArt);
            try {
                byte[] route=AssetPack.routeFrame(savedRoutes(),NativeWalker.demoBackgroundId());
                if(route!=null)checkAsset(NativeWalker.demoRouteArt(route,true));
            } catch(Exception e) {
                Toast.makeText(this,"Unable to load imported route artwork",Toast.LENGTH_LONG).show();
            }
            // A ZIP on the previous version already retained the complete
            // sprite manifest. Resolve current encounter identities on startup,
            // not from a new route roll or a stale cached species selection.
            String manifest=packPrefs().getString("sprites",null);
            if(manifest!=null)try{
                byte[] frames=AssetPack.encounterFrames(new File(getFilesDir(),AssetArchive.path(manifest)),
                        NativeWalker.demoEncounterKeys());
                checkAsset(NativeWalker.demoEncounterArt(frames,true));
            }catch(Exception e){
                Toast.makeText(this,"Unable to load imported encounter artwork",Toast.LENGTH_LONG).show();
            }
        }
    }

    private File savedRoutes() throws java.io.IOException {
        String routeManifest=packPrefs().getString("routes",null);
        if(routeManifest!=null)return new File(getFilesDir(),AssetArchive.path(routeManifest));
        // Existing ZIP imports already retained the manifest beside the sprites.
        String spriteManifest=packPrefs().getString("sprites",null);
        if(spriteManifest==null)return null;
        File previous=new File(new File(getFilesDir(),AssetArchive.path(spriteManifest)).getParentFile(),AssetArchive.ROUTES);
        return previous.isFile()?previous:null;
    }

    private interface AssetApply { String run(byte[] bytes, boolean apply); }

    private void applySavedAsset(String kind,int limit,AssetApply apply) {
        String relative=packPrefs().getString(kind,null);
        if(relative==null)return;
        try {
            byte[] bytes=AssetArchive.read(new File(getFilesDir(),AssetArchive.path(relative)),limit);
            checkAsset(apply.run(bytes,true));
        } catch(Exception e) {
            Toast.makeText(this,"Unable to load imported "+kind,Toast.LENGTH_LONG).show();
        }
    }

    private static void checkAsset(String error) throws java.io.IOException {
        if(error!=null) throw new java.io.IOException(error);
    }

    private void importPack(android.net.Uri uri) {
        if(importingPack)return;
        importingPack=true;updateStatus();
        // JNI calls stay on the main looper. Pass the immutable session's
        // actual three encounter keys to the archive-validation worker.
        int[] keys=NativeWalker.demoEncounterKeys();
        int backgroundId=NativeWalker.demoBackgroundId();
        new Thread(()->{
            File staging=null;
            try {
                synchronized(ACTIVE_STAGING){
                    staging=java.nio.file.Files.createTempDirectory(getFilesDir().toPath(),"assets-").toFile();
                    ACTIVE_STAGING.add(staging);
                }
                AssetPack pack;
                try(InputStream in=getContentResolver().openInputStream(uri)){
                    if(in==null)throw new java.io.IOException("Unable to read selected ZIP.");
                    pack=new AssetPack(AssetArchive.unpack(in,staging));
                }
                byte[] encounterArt=pack.sprites!=null && keys!=null?
                        AssetPack.encounterFrames(pack.sprites,keys):null;
                byte[] routeArt=AssetPack.routeFrame(pack.routes,backgroundId);
                File ready=staging;
                ui.post(()->finishPack(ready,pack,keys,encounterArt,backgroundId,routeArt));
            } catch(Exception e) {
                if(staging!=null) discardStage(staging);
                ui.post(()->{
                    importingPack=false;
                    if(isFinishing() || isDestroyed())return;
                    updateStatus();
                    showImportError("Asset pack not imported",e.getMessage());
                });
            }
        }).start();
    }

    private void finishPack(File staging,AssetPack pack,int[] keys,byte[] encounterArt,int backgroundId,byte[] routeArt) {
        boolean published=false, keepStage=false;
        try {
            if(isFinishing() || isDestroyed())return;
            boolean useDemo=pack.demo!=null && NativeWalker.canImportDemoArt();
            boolean useEncounters=encounterArt!=null &&
                    java.util.Arrays.equals(keys,NativeWalker.demoEncounterKeys());
            boolean useRoute=backgroundId!=0 && backgroundId==NativeWalker.demoBackgroundId() && pack.routes!=null;
            File previousRoutes=savedRoutes();
            if(useRoute)checkAsset(NativeWalker.demoRouteArt(routeArt,false));
            if(useEncounters)checkAsset(NativeWalker.demoEncounterArt(encounterArt,false));
            if(pack.theme!=null)checkAsset(NativeWalker.theme(pack.theme,false));
            if(pack.sound!=null)checkAsset(NativeWalker.soundTheme(pack.sound,false));
            File demoFile=new File(staging,"demo-art.txt");
            if(useDemo){
                checkAsset(NativeWalker.demoArt(pack.demo,false));
                saveAtomic(new AtomicFile(demoFile),pack.demo);
            }
            ArrayList<String> applied=new ArrayList<>();
            java.util.Map<String,?> previous=packPrefs().getAll();
            android.content.SharedPreferences.Editor next=packPrefs().edit();
            if(pack.theme!=null){
                next.putString("theme",assetRelative(new File(pack.root,AssetArchive.THEME)));
                applied.add("interface icons");
            }
            if(pack.sound!=null){
                next.putString("sound",assetRelative(new File(pack.root,AssetArchive.SOUND)));
                applied.add("sound effects");
            }
            if(pack.sprites!=null){
                next.putString("sprites",assetRelative(pack.sprites));
                if(useEncounters){
                    int matched=Integer.bitCount(encounterArt[0]&7);
                    applied.add("sprite pack ("+(useDemo?"Bulbasaur and ":"")+matched+"/3 route encounters applied)");
                }else applied.add(useDemo?"sprite pack (Bulbasaur applied)":"sprite pack (saved for the Pokémon picker)");
            }
            if(pack.routes!=null){
                next.putString("routes",assetRelative(pack.routes));
                applied.add(routeArt!=null && useRoute?"route background":"route backgrounds (saved)");
            } else if(previousRoutes!=null) {
                next.putString("routes",assetRelative(previousRoutes));
            }
            if(useDemo) next.putString("demo",assetRelative(demoFile));
            if(pack.music!=null){
                next.putString("music",assetRelative(pack.music));
                applied.add("menu music (saved for the Pokémon picker)");
            }
            if(applied.isEmpty())throw new java.io.IOException("No supported OpenWalker assets found.");
            // One preferences commit publishes the complete staged generation.
            // Older references remain intact for components absent from the ZIP.
            if(!next.commit()){
                android.content.SharedPreferences.Editor restore=packPrefs().edit().clear();
                for(java.util.Map.Entry<String,?> entry:previous.entrySet())
                    if(entry.getValue() instanceof String)restore.putString(entry.getKey(),(String)entry.getValue());
                // If rollback itself cannot persist, retain the generation in
                // case a reference reached disk. A future successful import
                // can prune it; never delete potentially referenced files.
                keepStage=!restore.commit();
                throw new java.io.IOException("Unable to save asset selections.");
            }
            published=true;
            if(pack.theme!=null)checkAsset(NativeWalker.theme(pack.theme,true));
            if(pack.sound!=null){checkAsset(NativeWalker.soundTheme(pack.sound,true));releaseAudio();}
            if(useDemo)checkAsset(NativeWalker.demoArt(pack.demo,true));
            if(useEncounters)checkAsset(NativeWalker.demoEncounterArt(encounterArt,true));
            if(useRoute)checkAsset(NativeWalker.demoRouteArt(routeArt,true));
            refreshAfterLocalConfiguration();
            new AlertDialog.Builder(this).setTitle("Asset pack imported")
                    .setMessage(String.join("\n",applied)).setPositiveButton("OK",null).show();
            prunePacks();
        }catch(Exception e){
            showImportError(published?"Asset pack saved; display update failed":"Asset pack not imported",e.getMessage());
        }finally{
            if(!published && !keepStage)discardStage(staging);
            else synchronized(ACTIVE_STAGING){ACTIVE_STAGING.remove(staging);}
            importingPack=false;updateStatus();
        }
    }

    private String assetRelative(File file) {
        return getFilesDir().toPath().relativize(file.toPath()).toString();
    }

    private static void discardStage(File stage){
        AssetArchive.remove(stage);
        synchronized(ACTIVE_STAGING){ACTIVE_STAGING.remove(stage);}
    }

    private void prunePacks(){
        java.util.HashSet<String> retained=new java.util.HashSet<>();
        for(Object value:packPrefs().getAll().values()){
            if(value instanceof String)retained.add(((String)value).split("/",2)[0]);
        }
        File[] old;
        synchronized(ACTIVE_STAGING){
            old=getFilesDir().listFiles((dir,name)->name.matches("assets-[0-9]+")
                    && !retained.contains(name) && !ACTIVE_STAGING.contains(new File(dir,name)));
        }
        if(old!=null)new Thread(()->{for(File folder:old)AssetArchive.remove(folder);}).start();
    }

    private void showImportError(String title,String message) {
        new AlertDialog.Builder(this).setTitle(title).setMessage(message).setPositiveButton("OK",null).show();
    }

    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if(request==WIFI_RETURN_REQUEST){
            transferBusy=false;
            int state=WifiWalkActivity.state(this);
            if(state==WifiWalkActivity.FROZEN||state==WifiWalkActivity.REGISTERED_FROZEN){showRemoteHold();return;}
            if(state==WifiWalkActivity.DAMAGED){fail("Could not verify your wireless return. Original files are preserved.");return;}
            if(state==WifiWalkActivity.REGISTERED){
                initialized=false;
                if(NativeWalker.refreshRemoteWalk())recreate();
                else fail("Could not verify the registered empty walk.");
                return;
            }
            if(state==WifiWalkActivity.IDLE){
                initialized=false;
                if(NativeWalker.refreshRemoteWalk())openSaveHub();
                else fail("Could not verify the completed wireless return.");
                return;
            }
            if(remoteHold){showRemoteHold();return;}
            if(NativeWalker.returnDestination()==2)NativeWalker.press(1);
            refreshAfterLocalConfiguration();
            if(activityResumed&&!failed){visible=true;ui.removeCallbacks(loop);ui.post(loop);}
            return;
        }
        if(request==RETURN_REQUEST){
            transferBusy=false;
            try {
                LocalWalkJournal journal=new LocalWalkJournal(this);
                if(journal.pending()||RegisteredReturnJournal.localPending(this)){
                    initialized=false;openSaveHub();return;
                }
                if(journal.phase().equals("complete")&&RegisteredReturnJournal.localRegistration(this)!=null){
                    initialized=false;recreate();return;
                }
                if(journal.phase().equals("complete")){initialized=false;openSaveHub();return;}
            }catch(Exception e){fail(e.getMessage());return;}
            if(NativeWalker.returnDestination()==1)NativeWalker.press(1);
            refreshAfterLocalConfiguration();
            if(activityResumed&&!failed){visible=true;ui.removeCallbacks(loop);ui.post(loop);}
            return;
        }
        if(result!=RESULT_OK || data==null || data.getData()==null)return;
        if(request==PACK_REQUEST)importPack(data.getData());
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

    private boolean canReceiveWalk(){
        if(!WifiTestActivity.available()||WifiHost.pending(this))return false;
        final int state=WifiWalkActivity.state(this);
        return (state==WifiWalkActivity.IDLE&&(!NativeWalker.registeredWalk()||NativeWalker.emptyRegistration()))||
            (state==WifiWalkActivity.REGISTERED&&NativeWalker.emptyRegistration());
    }
    private void press(int id) {
        if(receiveSession!=null){if(receiveSession.canPress())receiveLcd.press(id);return;}
        if (failed||transferBusy||settingsOnly) return;
        if(trainerLcd!=null){trainerLcd.press(id);return;}
        if (!NativeWalker.press(id)) fail("Unable to save the walker profile.");
        else {
            playSound();
            if(NativeWalker.peerName()!=null){
                trainerLcd=new TrainerLcd(this);
            }else if(NativeWalker.receiveRequested()){
                beginReceive();
            }else if(NativeWalker.returnDestination()==1)offerLocalReturn();
            else if(NativeWalker.returnDestination()==2&&NativeWalker.remoteWalk())offerRemoteReturn();
        }
    }
    private void updateUtilityVisibility(){
        tracking.setVisibility(NativeWalker.activeWalk()?View.VISIBLE:View.GONE);
        saves.setVisibility(!NativeWalker.activeWalk()||NativeWalker.registeredWalk()?View.VISIBLE:View.GONE);
    }
    private void enableUtilities(boolean enabled){
        for(int i=0;i<controls.getChildCount();i++){
            View child=controls.getChildAt(i);child.setEnabled(enabled);child.setAlpha(enabled?1f:0.45f);
        }
    }
    private void beginReceive(){
        // Freeze gameplay and the step service before the transport inspects
        // its durable checkpoints. Leave every view and its dimensions intact.
        pauseForRemoteReturn();
        WalkService.status="Walking paused";
        enableUtilities(false);
        receiveSession=new WifiWalkActivity.Session(this,false,false,null,null,
            data->receiveLcd.update(data,receiveSession),this::finishReceive);
        receiveLcd=new ReceiveLcd(this,receiveSession::done,this::drawReceive);
        receiveSession.resume();
    }
    private void drawReceive(){
        if(receiveLcd==null)return;
        receiveLcd.draw(pixels);
        lcd.bitmap.setPixels(pixels,0,96,0,0,96,64);
        lcd.setContentDescription(receiveLcd.description());
        lcd.invalidate();
    }
    private void finishReceive(){
        // The session's close barrier guarantees no transport writer is
        // still changing the durable profile before we load it.
        receiveSession.destroy();receiveSession=null;receiveLcd=null;
        transferBusy=false;
        int state=WifiWalkActivity.state(this);
        if(state==WifiWalkActivity.DAMAGED){fail("Could not verify the incoming Pokémon.");return;}
        if(state==WifiWalkActivity.PREPARED||state==WifiWalkActivity.RECOVERY){
            initialized=false;openSaveHub();return;
        }
        if(state==WifiWalkActivity.ACTIVE||state==WifiWalkActivity.REGISTERED){
            initialized=false;
            if(!loadProfile())return;
            initialized=true;applySavedPack();
        }
        if(NativeWalker.receiveRequested())NativeWalker.press(1);
        NativeWalker.setReceiveAvailable(canReceiveWalk());
        lcd.setContentDescription("OpenWalker LCD");
        updateUtilityVisibility();
        enableUtilities(true);
        visible=activityResumed;
        refreshAfterLocalConfiguration();
        if(visible&&!failed){ui.removeCallbacks(loop);ui.post(loop);}
    }
    void finishTrainerLcd(){
        if(trainerLcd==null)return;
        trainerLcd.close();trainerLcd=null;
        if(NativeWalker.peerName()!=null)NativeWalker.press(1);
        if(!NativeWalker.save()){fail("Could not verify the trainer checkpoint. Reopen OpenWalker to recover.");return;}
        refreshAfterLocalConfiguration();
    }
    private void pauseForRemoteReturn(){
        transferBusy=true;held=false;visible=false;ui.removeCallbacks(loop);
        WalkService.running=false;WalkService.status="Walking paused for wireless return";
        stopService(new Intent(this,WalkService.class));
    }
    private void showRemoteHold(){
        pauseForRemoteReturn();transferBusy=false;initialized=false;remoteHold=true;
        LinearLayout panel=new LinearLayout(this);panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(20),dp(32),dp(20),dp(20));
        TextView text=new TextView(this);
        text.setText("Return pending. Your walk is safe, but walking is paused until the game device confirms the return.");
        panel.addView(text);
        Button retry=new Button(this);retry.setText("Reconnect to return");
        retry.setOnClickListener(v->{
            if(transferBusy)return;transferBusy=true;
            startActivityForResult(WifiWalkActivity.launch(this,true,null),WIFI_RETURN_REQUEST);
        });
        panel.addView(retry);setContentView(panel);
    }
    private void offerRemoteReturn(){
        pauseForRemoteReturn();
        String result=NativeWalker.localReturnResult();
        if(result==null){transferBusy=false;fail("Unable to settle this walk's results.");return;}
        startActivityForResult(WifiWalkActivity.launch(this,true,result),WIFI_RETURN_REQUEST);
    }
    private void offerLocalReturn(){
        try{
            LocalWalkJournal j=new LocalWalkJournal(this);
            if(!j.walking()&&!(NativeWalker.registeredWalk()&&!NativeWalker.remoteWalk()))return;
        }catch(Exception e){fail(e.getMessage());return;}
        transferBusy=true;held=false;visible=false;ui.removeCallbacks(loop);
        if(!NativeWalker.save()){transferBusy=false;fail("Unable to save the walker profile.");return;}
        startActivityForResult(new Intent(this,LocalReturnActivity.class),RETURN_REQUEST);
    }

    @Override protected void onSaveInstanceState(Bundle out){
        out.putBoolean("local_return_open",transferBusy&&receiveSession==null);
        super.onSaveInstanceState(out);
    }

    private void toggleWalking() {
        if(transferBusy||!NativeWalker.activeWalk())return;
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
        if(request==WifiWalkActivity.Session.BLE_PERMISSION&&receiveSession!=null){receiveSession.permissionResult(request);return;}
        if(request==TrainerLcd.PERMISSION&&trainerLcd!=null){trainerLcd.onPermission();return;}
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
        String text = importingPack ? "Importing OpenWalker asset pack…" : WalkService.status;
        if (!importingPack && !NativeWalker.awake()) text += " · Hold center to wake";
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
        activityResumed=true;
        if(receiveSession!=null){receiveSession.resume();return;}
        if(initialized&&!failed)NativeWalker.setReceiveAvailable(canReceiveWalk());
        if (!initialized || failed||settingsOnly||transferBusy) return;
        visible = true;
        held = false;
        // With No Sleep, backgrounded time must not consume a radar/battle
        // interaction window while the user cannot see the app.
        boolean noSleep=NativeWalker.noSleep();
        if(refreshOnResume || noSleep){
            long now=SystemClock.elapsedRealtime();
            if(noSleep && !refreshOnResume)
                NativeWalker.resumeNoSleep((int)Math.min(90000,Math.max(0,now-lastFrame)));
            lastFrame=now;
        }
        refreshOnResume=false;
        readBattery();
        lastBattery = SystemClock.elapsedRealtime();
        ui.removeCallbacks(loop);
        ui.post(loop);
    }

    @Override protected void onPause() {
        activityResumed=false;
        visible = false;
        held = false;
        ui.removeCallbacks(loop);
        releaseAudio();
        if(receiveSession!=null)receiveSession.pause();
        if(trainerLcd!=null&&!trainerLcd.permissionPending())finishTrainerLcd();
        if (initialized && !failed && !transferBusy && !NativeWalker.save()) {
            stopService(new Intent(this, WalkService.class));
        }
        super.onPause();
    }

    @Override protected void onDestroy(){
        if(receiveSession!=null){receiveSession.destroy();receiveSession=null;receiveLcd=null;}
        super.onDestroy();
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
            int inset = dp(5);
            int width = getWidth() - inset * 2, height = getHeight() - inset * 2;
            if (width <= 0 || height <= 0) return;
            float scale = Math.min(width / 96f, height / 64f);
            if (scale >= 1f) scale = (int)scale;
            int w = Math.round(96 * scale), h = Math.round(64 * scale);
            int x = (getWidth() - w) / 2, y = (getHeight() - h) / 2;
            paint.setColor(Color.rgb(36, 44, 38));
            canvas.drawRoundRect(x - inset, y - inset, x + w + inset, y + h + inset,
                    dp(3),dp(3),paint);
            target.set(x, y, x + w, y + h);
            canvas.drawBitmap(bitmap, null, target, paint);
        }
    }
}
