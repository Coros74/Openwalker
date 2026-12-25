package org.openwalker.app;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.media.AudioAttributes;
import android.media.MediaPlayer;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import org.json.JSONObject;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;

/** Native host UI: inspect a local HGSS save and prepare a verified local stroll. */
public final class SaveHubActivity extends Activity {
    private static final int OPEN_SAVE=61, OPEN_RETURN_SAVE=62, OPEN_RECOVERY_SAVE=63, SIZE=0x80000;
    private static final int INK=0xff29323a, ACCENT=0xff246fba, MINT=0xffdceee9,
        LINE=0xff404d56, WHITE=0xfffafbfd, BOX_BLUE=0xff246fba;
    private enum Page { HUB, LOADING, WELCOME, BACKUP_NOTE, BOXES, ROUTES, SUMMARY, READY, METHOD, PENDING, RECOVERY, SEND_RECOVERY, RETURN_SOURCE, RETURN_RECOVERY }
    private final Handler handler=new Handler(Looper.getMainLooper());
    private Page page=Page.HUB, pendingPage=Page.WELCOME;
    private SavePickerModel model;
    private PickerArt art;
    private Uri source;
    private String snapshotHash;
    private boolean busy;
    private int box,slot=-1,course=-1,routePage,loadId;
    private static final int LOCAL=0;
    private int connection=LOCAL;
    private boolean uncapped,noSleep,friendship,visible,musicEnabled;
    private LinearLayout root,body,footer,toolbar;
    private ScrollView scroll;
    private TextView detail,detailMeta,boxPrompt;
    private Portrait portrait;
    private Button next,music;
    private MediaPlayer player;
    private LoopedPickerMusic loopedMusic;
    private int musicGeneration;
    private boolean musicLoading;
    private PickerSound selectionSound;
    private final List<IconTile> animated=new ArrayList<>();
    private int frame;
    private final Runnable animate=new Runnable(){
        @Override public void run(){
            if(!visible)return;
            frame^=1;
            for(IconTile tile:animated)tile.invalidate();
            if((page==Page.BOXES||page==Page.READY)&&portrait!=null)portrait.invalidate();
            handler.postDelayed(this,500);
        }
    };

    @Override public void onCreate(Bundle state){
        super.onCreate(state);
        if(redirectToWalker())return;
        if(state==null&&Intent.ACTION_MAIN.equals(getIntent().getAction())&&
                (WifiWalkActivity.state(this)==WifiWalkActivity.IDLE||WifiWalkActivity.state(this)==WifiWalkActivity.REGISTERED)){
            try {
                if(!new LocalWalkJournal(this).pending()&&!RegisteredReturnJournal.localPending(this)){openWalker();return;}
            }catch(Exception e){/* Let the recovery handling below surface the details. */}
        }
        art=new PickerArt(this);
        selectionSound=new PickerSound(this);
        musicEnabled=getPreferences(MODE_PRIVATE).getBoolean("menu_music",true);
        try{LocalWalkJournal journal=new LocalWalkJournal(this);
            if(journal.pending()){showPending(journal.phase());return;}
            if(RegisteredReturnJournal.localPending(this)){showPending("returning");return;}
        }catch(Exception e){showError("Unable to read local walk",e);return;}
        if(state==null||state.getString("source")==null){showHub();return;}
        source=Uri.parse(state.getString("source"));
        snapshotHash=state.getString("snapshot_hash");
        connection=state.getInt("connection",LOCAL);
        box=state.getInt("box");
        slot=state.getInt("slot",-1);
        course=state.getInt("course",-1);routePage=state.getInt("route_page",0);
        uncapped=state.getBoolean("uncapped");noSleep=state.getBoolean("no_sleep");friendship=state.getBoolean("friendship");
        Page saved=Page.valueOf(state.getString("page","BOXES"));
        load(source,saved,true);
    }

    private boolean redirectToWalker(){
        if(busy)return false;
        try{
            LocalWalkJournal journal=new LocalWalkJournal(this);
            if(journal.pending())return false;
            RegisteredReturnJournal.recoverLocal(this);
            if(RegisteredReturnJournal.localPending(this))return false;
            int wifi=WifiWalkActivity.state(this);
            if(wifi==WifiWalkActivity.FROZEN||wifi==WifiWalkActivity.REGISTERED_FROZEN){openWalker();return true;}
            if(wifi==WifiWalkActivity.PREPARED||wifi==WifiWalkActivity.RECOVERY||wifi==WifiWalkActivity.DAMAGED)return false;
            if(journal.walking()){journal.activateMarker();openWalker();return true;}
            if(journal.phase().equals("complete")){
                if(!NativeWalker.finishLocalWalk(journal.id()))throw new IOException("Another linked walk is active.");
                journal.clearMarker();
            }
            if(!NativeWalker.refreshRemoteWalk())throw new IOException("Wireless transfer state could not be verified.");
            if(!NativeWalker.launchWalker(getFilesDir().getAbsolutePath()))return false;
            openWalker();return true;
        }catch(Exception e){
            if(art==null){
                new AlertDialog.Builder(this).setTitle("Unable to resume local walk")
                    .setMessage(e.getMessage()==null?"Local transaction data is unavailable.":e.getMessage())
                    .setCancelable(false).setPositiveButton("Close",(dialog,which)->finish()).show();
                return true;
            }
            showError("Unable to resume local walk",e);
            return false;
        }
    }
    private void openWalker(){openWalker(false);}
    private void openWalker(boolean settings){
        Intent intent=new Intent(this,WalkerActivity.class).addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP|Intent.FLAG_ACTIVITY_SINGLE_TOP);
        if(settings)intent.putExtra(WalkerActivity.OPEN_SETTINGS,true);
        startActivity(intent);
        finish();
    }
    private boolean pickerReady(){
        return model!=null && (page==Page.WELCOME || page==Page.BACKUP_NOTE || page==Page.BOXES
                || page==Page.ROUTES || page==Page.SUMMARY || page==Page.READY || page==Page.METHOD);
    }
    private void syncMusic(){
        if(pickerReady())startMusic();
        else stopMusic();
    }

    @Override protected void onSaveInstanceState(Bundle out){
        super.onSaveInstanceState(out);
        if(source!=null&&page!=Page.HUB){
            out.putString("source",source.toString());out.putString("snapshot_hash",snapshotHash);
            out.putString("page",(page==Page.LOADING?pendingPage:page).name());
            out.putInt("connection",connection);out.putInt("box",box);out.putInt("slot",slot);out.putInt("course",course);out.putInt("route_page",routePage);
            out.putBoolean("uncapped",uncapped);out.putBoolean("no_sleep",noSleep);out.putBoolean("friendship",friendship);
        }
    }

    private int dp(float n){return Math.round(n*getResources().getDisplayMetrics().density);}
    private TextView label(String s,int size){
        TextView text=new TextView(this);text.setText(s);text.setTextSize(size);text.setTextColor(INK);
        text.setPadding(0,dp(4),0,dp(4));return text;
    }
    private TextView heading(String s,int size){
        TextView t=label(s,size);t.setTypeface(Typeface.DEFAULT,Typeface.BOLD);return t;
    }
    private GradientDrawable panel(int color,int outline,int radius){
        GradientDrawable draw=new GradientDrawable();draw.setColor(color);draw.setCornerRadius(dp(radius));
        if(outline!=0)draw.setStroke(dp(2),outline);return draw;
    }
    private Button button(String s,boolean primary,Runnable click){
        Button b=new Button(this);b.setAllCaps(false);b.setText(s);b.setTextColor(primary?WHITE:INK);
        b.setTextSize(14);b.setMinWidth(0);b.setMinimumWidth(0);
        b.setPadding(dp(7),dp(5),dp(7),dp(5));b.setMinHeight(dp(44));
        // The DS-style blue controls use a light top and darker lower edge,
        // with clearly framed white secondary buttons.
        GradientDrawable face=primary?new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{0xff449ae7,0xff246fba,0xff1d5292}):panel(WHITE,LINE,5);
        if(primary){face.setCornerRadius(dp(5));face.setStroke(dp(2),0xff23476d);}
        b.setBackgroundTintList(null);
        b.setBackground(new android.graphics.drawable.RippleDrawable(
                android.content.res.ColorStateList.valueOf(0x33ffffff),face,null));
        b.setSoundEffectsEnabled(false);
        b.setOnClickListener(v->{playSelection();click.run();});return b;
    }
    private void enabled(Button b,boolean yes){b.setEnabled(yes);b.setAlpha(yes?1f:.48f);}
    private void begin(Page target,String title){
        page=target;animated.clear();allTiles.clear();portrait=null;
        root=new LinearLayout(this);root.setOrientation(LinearLayout.VERTICAL);
        root.setBackground(new SavePickerBackdrop(getResources().getDisplayMetrics().density,target==Page.BOXES));
        int pad=dp(12);
        root.setPadding(pad,pad,pad,pad);
        root.setOnApplyWindowInsetsListener((view,insets)->{
            if(Build.VERSION.SDK_INT>=30){
                android.graphics.Insets bars=insets.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout());
                view.setPadding(bars.left+pad,bars.top+pad,bars.right+pad,bars.bottom+pad);
            }return insets;
        });
        toolbar=new LinearLayout(this);toolbar.setGravity(Gravity.CENTER_VERTICAL);
        Button back=button("‹ Back",true,this::onBackPressed);
        back.setContentDescription("Back");toolbar.addView(back,new LinearLayout.LayoutParams(dp(68),dp(44)));
        TextView h=heading(title,17);h.setGravity(Gravity.CENTER);h.setBackground(panel(WHITE,LINE,5));
        LinearLayout.LayoutParams titleSize=new LinearLayout.LayoutParams(0,dp(42),1);titleSize.setMargins(dp(3),0,dp(3),0);
        toolbar.addView(h,titleSize);
        if(pickerReady()&&art.music!=null){
            music=button(musicEnabled?"♪":"♪ ×",true,()->{
                musicEnabled=!musicEnabled;getPreferences(MODE_PRIVATE).edit().putBoolean("menu_music",musicEnabled).apply();
                if(musicEnabled)startMusic();else stopMusic();
                music.setText(musicEnabled?"♪":"♪ ×");
                music.setContentDescription(musicEnabled?"Mute picker music":"Play picker music");
            });
            music.setTextSize(18);music.setContentDescription(musicEnabled?"Mute picker music":"Play picker music");
            toolbar.addView(music,new LinearLayout.LayoutParams(dp(48),dp(44)));
        }else if(target==Page.HUB){
            Button gear=button("⚙",true,()->openWalker(true));
            gear.setTextSize(20);gear.setContentDescription("OpenWalker asset and case settings");
            toolbar.addView(gear,new LinearLayout.LayoutParams(dp(48),dp(44)));
        }
        root.addView(toolbar);
        scroll=new ScrollView(this);scroll.setFillViewport(false);
        body=new LinearLayout(this);body.setOrientation(LinearLayout.VERTICAL);body.setPadding(0,dp(8),0,dp(8));
        scroll.addView(body,new ScrollView.LayoutParams(-1,-2));
        root.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));
        footer=new LinearLayout(this);footer.setGravity(Gravity.CENTER_VERTICAL);
        root.addView(footer,new LinearLayout.LayoutParams(-1,-2));
        setContentView(root);root.requestApplyInsets();syncMusic();
    }

    private void card(String title,String subtitle,boolean available,Runnable action){
        LinearLayout card=new LinearLayout(this);card.setOrientation(LinearLayout.VERTICAL);card.setPadding(dp(13),dp(9),dp(13),dp(9));
        card.setBackground(panel(WHITE,LINE,5));
        TextView h=heading(title,18);card.addView(h);card.addView(label(subtitle,13));
        if(available){card.setClickable(true);card.setFocusable(true);card.setSoundEffectsEnabled(false);
            card.setOnClickListener(v->{playSelection();action.run();});}
        else card.setAlpha(.58f);
        LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(-1,-2);params.bottomMargin=dp(8);
        body.addView(card,params);
    }
    private WalkLifecycle.SendStatus sendStatus(boolean wireless,int state,boolean pendingHost){
        return WalkLifecycle.sendStatus(wireless,state,NativeWalker.registeredCompanion(),pendingHost);
    }
    private static String sendDescription(WalkLifecycle.SendStatus status){
        switch(status){
            case READY: return "Choose a Pokémon to walk on another device. This device keeps the game save.";
            case UNAVAILABLE: return "This build does not support wireless transfers.";
            case OUTGOING: return "Resolve the previous wireless transfer before starting a new stroll.";
            case WALKING: return "Return the Pokémon walking on this device before sending another.";
            default: return "Use Transfer Recovery to resume the interrupted transfer.";
        }
    }
    private void showHub(){
        model=null;source=null;snapshotHash=null;loadId++;box=routePage=0;slot=course=-1;
        uncapped=noSleep=friendship=false;connection=LOCAL;
        begin(Page.HUB,"Save & transfer");
        TextView welcome=heading("Welcome! Choose how you want to use OpenWalker.",16);
        welcome.setPadding(dp(9),dp(8),dp(9),dp(8));welcome.setBackground(panel(WHITE,LINE,5));body.addView(welcome);
        body.addView(label("",4));
        int wifi=WifiWalkActivity.state(this);
        boolean noActiveWifi=wifi==WifiWalkActivity.IDLE||wifi==WifiWalkActivity.REGISTERED;
        boolean wireless=WifiTestActivity.available();
        boolean pendingHost=wireless&&WifiHost.pending(this);
        boolean canLocal=canLocalStroll(wifi)&&!pendingHost;
        WalkLifecycle.SendStatus send=sendStatus(wireless,wifi,pendingHost);
        WalkLifecycle.DepartureStatus departure=WalkLifecycle.departureStatus(canLocal,send);
        if(pendingHost){
            TextView notice=label(WifiHost.canCancelUnusedDraft(this)?
                "Unfinished wireless send. Resume it or start a new transfer after verifying the original save.":
                "Wireless transfer pending. Resume, return or recover it before starting another stroll.",14);
            notice.setPadding(dp(10),dp(8),dp(10),dp(8));
            notice.setBackground(panel(WHITE,LINE,5));body.addView(notice);
            body.addView(label("",4));
        }
        card("Send to Walker",departure==WalkLifecycle.DepartureStatus.READY?
            "Choose a Pokémon and send it on a stroll on this or another device.":
            departure==WalkLifecycle.DepartureStatus.BLOCKED&&send==WalkLifecycle.SendStatus.UNAVAILABLE?
                "Return or recover the current walk first.":sendDescription(send),
            departure.canOpen(),this::openSend);
        card("Receive Walk Results","Return a Pokémon and its rewards to a game save on this device.",
            wireless&&noActiveWifi,this::reviewReturnSource);
        if(send==WalkLifecycle.SendStatus.RECOVERY)
            card("Transfer Recovery","Resume an interrupted transfer on this walker.",true,this::showRecovery);
        else card("Save backups","View copies made before OpenWalker changes your saves.",true,this::openBackups);
        if(wifi==WifiWalkActivity.IDLE||wifi==WifiWalkActivity.REGISTERED)card("Open walker","Open the walker without starting a new local stroll.",true,this::openWalker);
        body.addView(label("Close the game or emulator before sending or returning a Pokémon. Your original save is backed up before departure.",13));
    }

    private boolean canLocalStroll(int wifi){
        if(wifi!=WifiWalkActivity.IDLE&&wifi!=WifiWalkActivity.REGISTERED)return false;
        boolean clean=!NativeWalker.registeredWalk()||NativeWalker.cleanRegistered();
        return clean||(wifi==WifiWalkActivity.REGISTERED?
            NativeWalker.emptyRegistration():NativeWalker.localReplacementResult(getFilesDir().getAbsolutePath())!=null);
    }

    private void openSend(){
        boolean enabled=WifiTestActivity.available(),outgoing=enabled&&WifiHost.pending(this);
        int wifi=WifiWalkActivity.state(this);
        WalkLifecycle.SendStatus status=sendStatus(enabled,wifi,outgoing);
        WalkLifecycle.DepartureStatus departure=WalkLifecycle.departureStatus(canLocalStroll(wifi)&&!outgoing,status);
        if(departure==WalkLifecycle.DepartureStatus.READY)chooseSave();
        else if(departure==WalkLifecycle.DepartureStatus.OUTGOING)showSendRecovery();
        else{showHub();showError("Cannot send yet",new IOException(sendDescription(status)));}
    }

    private boolean refreshSendRecoveryOnResume;
    private void resumeWirelessSend(){
        refreshSendRecoveryOnResume=true;
        startActivity(WifiWalkActivity.host(this,false,null));
    }
    private void showSendRecovery(){
        try{
            LocalWalkJournal journal=new LocalWalkJournal(this,true);
            boolean returning=!journal.cancelled()&&!WifiHost.needsReturnTarget(this);
            boolean alreadyOut=journal.walking();
            boolean unused=WifiHost.canCancelUnusedDraft(this);
            begin(Page.SEND_RECOVERY,unused?"Unfinished wireless send":"Wireless transfer pending");
            if(journal.recovering()){
                body.addView(label("Pokémon recovery was interrupted. Close the game or emulator before continuing.",16));
                body.addView(button("Resume Pokémon recovery",true,()->runLostWalkerRecovery(null)));
                body.addView(button("Back",false,this::showHub));
                return;
            }
            body.addView(label(returning?"A previous return still needs to finish.":
                alreadyOut?"This save has a Pokémon out on another walker. Return it first, or reconnect if the send was interrupted.":
                unused?"A wireless send was prepared, but no offer reached another walker. Resume it or start over after verifying the original save.":
                "A wireless send is already in progress. Reconnect to the same walker to resume or safely cancel it before starting another stroll.",16));
            if(returning)body.addView(button("Resume return",true,this::showReturnRecovery));
            else{
                body.addView(button("Resume wireless send",true,this::resumeWirelessSend));
                if(alreadyOut){
                    body.addView(button("Receive Walk Results",false,this::reviewReturnSource));
                    if(WifiHost.canRecoverLostWalker(this))body.addView(button("Recover lost walker Pokémon",false,
                        ()->returnPrompt(Page.SEND_RECOVERY,"Recover Pokémon without the walker?",
                            "Close the game or emulator and select the matching save. The original Pokémon returns with no stroll rewards. The old walker can no longer return this stroll.",
                            "Choose game save",()->openFile(OPEN_RECOVERY_SAVE))));
                }
                if(unused)body.addView(button("Start new transfer",false,()->showCancelUnusedDraft(true)));
            }
            body.addView(button("Back",false,this::showHub));
        }catch(Exception e){showRecovery();showError("Cannot read pending transfer",e);}
    }

    private void showRecovery(){
        begin(Page.RECOVERY,"Transfer recovery");
        if(WifiTestActivity.available()){
            if(WifiHost.canCancelUnusedDraft(this))card("Cancel unused departure",
                "Discard a departure that has not reached another device. The game save must still be unchanged.",
                true,this::showCancelUnusedDraft);
            if(WifiHost.pending(this))card("Resume sending Pokémon",
                "Reconnect the device that was receiving the Pokémon.",true,
                ()->startActivity(WifiWalkActivity.host(this,false,null)));
            int wifi=WifiWalkActivity.state(this);
            if(wifi==WifiWalkActivity.PREPARED||wifi==WifiWalkActivity.RECOVERY)
                card("Reconnect incoming Pokémon","Resume an interrupted transfer to this walker.",true,
                    ()->startActivity(WifiWalkActivity.launch(this,false,null)));
            if(!WifiHost.needsReturnTarget(this))card("Resume an authorized return","Retry only a return you previously approved. Close the game first.",true,
                this::showReturnRecovery);
        }
        card("Save backups","View copies made before OpenWalker changes your saves.",true,this::openBackups);
    }

    private void returnPrompt(Page target,String title,String message,String action,Runnable next){
        begin(target,title);
        TextView prompt=label(message,16);
        prompt.setPadding(dp(13),dp(10),dp(13),dp(10));prompt.setBackground(panel(WHITE,LINE,6));body.addView(prompt);
        body.addView(button(action,true,next));
        body.addView(button("Cancel",false,this::onBackPressed));
    }
    private void reviewReturnSource(){
        returnPrompt(Page.RETURN_SOURCE,"Receive Walk Results",
            "Close your game or emulator and choose the same save used to send the Pokémon. You’ll review the results before anything is written.",
            "Choose game save",()->openFile(OPEN_RETURN_SAVE));
        if(!WifiHost.needsReturnTarget(this))body.addView(button("Resume previous return",false,this::showReturnRecovery));
    }
    private void showReturnRecovery(){
        returnPrompt(Page.RETURN_RECOVERY,"Resume authorized return",
            "Close your game or emulator. OpenWalker will verify the existing transfer before resuming. This cannot start a new return.",
            "Continue",()->startActivity(WifiWalkActivity.host(this,true,null)));
    }
    private void runLostWalkerRecovery(Uri target){
        if(busy)return;
        busy=true;begin(Page.PENDING,"Recovering your Pokémon");
        body.addView(label("Keeping unrelated save progress. Verifying the save and its backup.",16));
        new Thread(()->{
            try{
                WifiHost.recoverLostWalker(this,target);
                runOnUiThread(()->{
                    busy=false;if(isFinishing()||isDestroyed())return;
                    returnPrompt(Page.SEND_RECOVERY,"Pokémon recovered",
                        "The original Pokémon is back in your PC Box. No rewards were applied. You can start a new transfer.",
                        "Done",this::showHub);
                });
            }catch(Exception error){runOnUiThread(()->{
                busy=false;if(isFinishing()||isDestroyed())return;
                showSendRecovery();showError("Cannot recover Pokémon",error);
            });}
        },"recover-lost-walker").start();
    }
    private void showCancelUnusedDraft(){showCancelUnusedDraft(false);}
    private void showCancelUnusedDraft(boolean restart){
        returnPrompt(restart?Page.SEND_RECOVERY:Page.RETURN_RECOVERY,restart?"Start new transfer?":"Cancel unused departure",
            "Close the game or emulator. OpenWalker will verify the original save is untouched and that no offer reached another device."+(restart?" You can choose any available connection method for your next stroll.":""),
            restart?"Verify and start over":"Verify and cancel",()->{
                if(busy)return;
                busy=true;begin(Page.PENDING,"Verifying unused departure");
                body.addView(label("Checking the original save. Please wait.",16));
                new Thread(()->{
                    try{WifiHost.cancelUnusedDraft(this);runOnUiThread(()->{
                        busy=false;
                        if(isFinishing()||isDestroyed())return;
                        showHub();if(restart)openSend();
                    });}
                    catch(Exception error){runOnUiThread(()->{
                        busy=false;if(!isFinishing()&&!isDestroyed()){
                            if(restart)showSendRecovery();else showRecovery();
                            showError("Cannot cancel departure",error);
                        }
                    });}
                },"cancel-unused-host-draft").start();
            });
    }

    private void chooseSave(){
        connection=LOCAL;
        openFile(OPEN_SAVE);
    }
    private void openFile(int request){
        Intent file=new Intent(Intent.ACTION_OPEN_DOCUMENT);file.setType("*/*");file.addCategory(Intent.CATEGORY_OPENABLE);
        file.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_WRITE_URI_PERMISSION|Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(file,request);
    }
    @Override protected void onActivityResult(int request,int result,Intent data){
        super.onActivityResult(request,result,data);
        if(request==OPEN_RECOVERY_SAVE&&result==RESULT_OK&&data!=null&&data.getData()!=null){
            Uri uri=data.getData();
            try{
                final int access=Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_WRITE_URI_PERMISSION;
                if((data.getFlags()&access)!=access)throw new IOException("Choose a writable game save.");
                getContentResolver().takePersistableUriPermission(uri,access);
                returnPrompt(Page.SEND_RECOVERY,"Recover this Pokémon?",
                    "OpenWalker will verify this save, back it up, and restore only the original Pokémon. The old stroll and its rewards will be forfeited.",
                    "Recover Pokémon",()->runLostWalkerRecovery(uri));
            }catch(Exception e){showError("Cannot open the game save for recovery",e);}
            return;
        }
        if(request==OPEN_RETURN_SAVE&&result==RESULT_OK&&data!=null&&data.getData()!=null){
            Uri uri=data.getData();
            try {
                final int access=Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_WRITE_URI_PERMISSION;
                if((data.getFlags()&access)!=access)throw new IOException("Choose a writable game save.");
                getContentResolver().takePersistableUriPermission(uri,access);
                startActivity(WifiWalkActivity.host(this,true,uri));
            } catch(Exception e){showError("Cannot open the game save for return",e);}
            return;
        }
        if(request==OPEN_SAVE&&result==RESULT_OK&&data!=null&&data.getData()!=null){
            source=data.getData();snapshotHash=null;slot=course=-1;routePage=0;uncapped=noSleep=friendship=false;
            try{
                int flags=data.getFlags()&(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
                getContentResolver().takePersistableUriPermission(source,flags);
            }catch(Exception ignored){} // reading can still proceed; actual departure requires durable write access
            load(source,Page.WELCOME,false);
        }
    }

    private void load(Uri uri,Page target,boolean restore){
        final int id=++loadId;
        final String priorHash=restore?snapshotHash:null;
        pendingPage=target;
        begin(Page.LOADING,"Reading save");
        body.addView(heading("Checking game save…",18));
        body.addView(label("Validating both native save sectors and PC Pokémon records.",14));
        new Thread(()->{
            try{
                byte[] data;
                try(InputStream in=getContentResolver().openInputStream(uri);ByteArrayOutputStream out=new ByteArrayOutputStream(SIZE)){
                    if(in==null)throw new IOException("Unable to open the selected file.");
                    byte[] chunk=new byte[8192];
                    for(int n;(n=in.read(chunk))!=-1;){
                        if(n>SIZE-out.size())throw new IOException("Choose a raw 512 KiB HGSS .sav file, not a save state.");
                        out.write(chunk,0,n);
                    }
                    data=out.toByteArray();
                }
                SavePickerModel preview=new SavePickerModel(SavePreviewNative.previewHgssSave(data));
                String digest=LocalWalkJournal.hash(data);
                java.util.Arrays.fill(data,(byte)0);
                handler.post(()->{
                    if(id!=loadId||isFinishing()||isDestroyed())return;
                    model=preview;snapshotHash=digest;
                    if(priorHash!=null&&!priorHash.equals(digest)){
                        slot=course=-1;
                        showWelcome();showError("Save changed",new IOException("Please select the Pokémon and route again."));return;
                    }
                    if(!restore)box=model.firstOccupiedBox();
                    box=Math.max(0,Math.min(SavePickerModel.BOXES-1,box));
                    if(target==Page.WELCOME||target==Page.LOADING)showWelcome();
                    else if(target==Page.BACKUP_NOTE)showBackupNote();
                    else if(!model.selectable(box,slot)){slot=-1;course=-1;showBoxes();}
                    else if(target==Page.METHOD&&model.route(course)!=null)showConnectionMethods();
                    else if(target==Page.READY&&model.route(course)!=null)showDepartureReady();
                    else if(target==Page.SUMMARY&&model.route(course)!=null)showSummary();
                    else if(target==Page.ROUTES||target==Page.SUMMARY||target==Page.READY||target==Page.METHOD)showRoutes();
                    else showBoxes();
                });
            }catch(Exception e){
                handler.post(()->{
                    if(id!=loadId||isFinishing()||isDestroyed())return;
                    showHub();new AlertDialog.Builder(this).setTitle("Unable to read save")
                        .setMessage(e.getMessage()==null?"Choose a supported HGSS raw save.":e.getMessage())
                        .setPositiveButton("OK",null).show();
                });
            }
        },"save-preview").start();
    }

    private void strollDialogue(Page target,String title,String introduction,String message,
            String action,Runnable advance){
        begin(target,title);
        scroll.setFillViewport(true);
        body.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout frame=new LinearLayout(this);
        frame.setOrientation(LinearLayout.VERTICAL);
        frame.setPadding(dp(14),dp(10),dp(14),dp(12));
        frame.setBackground(panel(WHITE,LINE,6));
        frame.addView(heading(introduction,19));
        TextView text=label(message,16);
        text.setLineSpacing(dp(2),1f);
        frame.addView(text);
        body.addView(frame,new LinearLayout.LayoutParams(-1,-2));
        footer.addView(button(action,true,advance),new LinearLayout.LayoutParams(-1,dp(48)));
    }
    private void showWelcome(){
        strollDialogue(Page.WELCOME,"A stroll awaits","Welcome!",
            "From here, you can select a Pokémon from your PC Box and send it to OpenWalker to take along on a stroll.",
            "Continue",this::showBackupNote);
    }
    private void showBackupNote(){
        strollDialogue(Page.BACKUP_NOTE,"Before your stroll","Keep your save safe!",
            "Before a stroll, OpenWalker will make and verify a separate backup of your save. Browsing the PC Box won’t change anything.",
            "Choose Pokémon",this::showBoxes);
    }

    private void trainerLabel(){
        TextView trainer=label(model.trainer.optString("name","Trainer")+" · "+model.trainer.optString("game","HGSS")
                +"  |  "+model.count+" in boxes  ·  "+model.walker.optLong("watts")+" W",14);
        trainer.setPadding(dp(7),dp(6),dp(7),dp(6));trainer.setBackground(panel(WHITE,LINE,5));
        body.addView(trainer);
        if(model.outgoing)body.addView(label("A Pokémon is already out on the native Pokéwalker. Return or recover it in HGSS before choosing another walk.",14));
        if(model.invalidCount>0)body.addView(label(model.invalidCount+" invalid slots will not be selectable.",13));
        if(model.unlocked.isEmpty())body.addView(label("No unlocked courses found in this save.",14));
    }
    private void showBoxes(){
        begin(Page.BOXES,"Choose Pokémon");trainerLabel();
        // The two DS screens are stacked here as a scrolling detail pane
        // above a six-column PC box. No fake empty party slots are shown.
        LinearLayout selected=new LinearLayout(this);selected.setGravity(Gravity.CENTER_VERTICAL);
        selected.setPadding(dp(5),dp(6),dp(5),dp(6));
        selected.setBackground(panel(0xff79b2a8,LINE,6));
        portrait=new Portrait();selected.addView(portrait,new LinearLayout.LayoutParams(dp(82),dp(82)));
        LinearLayout details=new LinearLayout(this);details.setOrientation(LinearLayout.VERTICAL);
        detail=heading("",16);detail.setPadding(dp(8),dp(5),dp(8),dp(5));detail.setBackground(panel(WHITE,LINE,4));
        detailMeta=label("",13);detailMeta.setPadding(dp(8),dp(5),dp(8),dp(5));detailMeta.setBackground(panel(WHITE,LINE,4));
        details.addView(detail,new LinearLayout.LayoutParams(-1,-2));
        LinearLayout.LayoutParams metaSize=new LinearLayout.LayoutParams(-1,-2);metaSize.topMargin=dp(3);
        details.addView(detailMeta,metaSize);selected.addView(details,new LinearLayout.LayoutParams(0,-2,1));
        LinearLayout.LayoutParams selectedSize=new LinearLayout.LayoutParams(-1,-2);selectedSize.setMargins(0,dp(6),0,dp(6));
        body.addView(selected,selectedSize);
        LinearLayout navigation=new LinearLayout(this);navigation.setGravity(Gravity.CENTER_VERTICAL);
        Button prev=button("◀",true,()->changeBox(-1));prev.setContentDescription("Previous PC box");
        navigation.addView(prev,new LinearLayout.LayoutParams(dp(44),dp(44)));
        TextView boxName=heading("BOX "+(box+1)+"  /  18",16);boxName.setGravity(Gravity.CENTER);boxName.setBackground(panel(WHITE,LINE,4));
        navigation.addView(boxName,new LinearLayout.LayoutParams(0,dp(40),1));
        Button right=button("▶",true,()->changeBox(1));right.setContentDescription("Next PC box");
        navigation.addView(right,new LinearLayout.LayoutParams(dp(44),dp(44)));body.addView(navigation);
        LinearLayout grid=new LinearLayout(this);grid.setOrientation(LinearLayout.VERTICAL);
        grid.setPadding(dp(4),dp(4),dp(4),dp(4));grid.setBackground(panel(WHITE,LINE,5));
        for(int r=0;r<5;r++){
            LinearLayout row=new LinearLayout(this);
            for(int c=0;c<6;c++){
                int index=r*6+c;JSONObject mon=model.mon(box,index);
                IconTile tile=new IconTile(index,mon,model.corrupt[box][index]);
                LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(0,dp(50),1);lp.setMargins(dp(2),dp(2),dp(2),dp(2));
                row.addView(tile,lp);
                if(tile.icons!=null)animated.add(tile);
            }
            grid.addView(row,new LinearLayout.LayoutParams(-1,-2));
        }
        body.addView(grid,new LinearLayout.LayoutParams(-1,-2));
        boxPrompt=label("",15);
        boxPrompt.setPadding(dp(8),dp(7),dp(8),dp(7));boxPrompt.setBackground(panel(WHITE,LINE,5));
        LinearLayout.LayoutParams promptSize=new LinearLayout.LayoutParams(-1,-2);promptSize.topMargin=dp(6);body.addView(boxPrompt,promptSize);
        next=button("Choose route",true,this::showRoutes);footer.addView(next,new LinearLayout.LayoutParams(-1,dp(48)));
        updateSelection();
    }
    private void changeBox(int amount){
        box=(box+amount+SavePickerModel.BOXES)%SavePickerModel.BOXES;slot=course=-1;routePage=0;showBoxes();
    }
    private void updateSelection(){
        JSONObject mon=model.mon(box,slot);
        if(mon==null){
            detail.setText("Choose a Pokémon");
            detailMeta.setText("Pick a slot from the PC box.");
            boxPrompt.setText("Please select a Pokémon from your PC Box.");
        }else{
            String name=mon.optBoolean("egg")?"Egg":mon.optString("name","Pokémon");
            String shiny=mon.optBoolean("shiny")?" · Shiny":"";
            detail.setText(name+(mon.optBoolean("egg")?"":"    Lv. "+mon.optInt("level")));
            detailMeta.setText((mon.optBoolean("egg")?"Egg":mon.optString("species_name","Unknown species")+shiny)+" · Box "+(box+1)+", slot "+(slot+1));
            boxPrompt.setText(mon.optBoolean("egg")?"Eggs cannot walk in authentic mode.":model.selectable(box,slot)?
                "Take "+name+" on a stroll?":"No departure is available for this save.");
        }
        if(portrait!=null){
            portrait.mon=mon;portrait.icons=null;
            for(IconTile tile:allTiles)if(tile.index==slot)portrait.icons=tile.icons;
            portrait.invalidate();
        }
        enabled(next,model.selectable(box,slot));
        // Repaint all visible tiles without re-reading their files or resetting scroll.
        root.invalidate();for(IconTile tile:allTiles)tile.invalidate();
    }
    private final List<IconTile> allTiles=new ArrayList<>();

    private final class IconTile extends View {
        final int index;final Bitmap[] icons;final JSONObject mon;final boolean bad;
        final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);final Paint imagePaint=new Paint();
        IconTile(int index,JSONObject mon,boolean bad){
            super(SaveHubActivity.this);this.index=index;this.mon=mon;this.bad=bad;icons=art.pokemon(mon);
            setContentDescription(bad?"Slot "+(index+1)+", invalid":mon==null?"Slot "+(index+1)+", empty":
                    "Slot "+(index+1)+", "+(mon.optBoolean("egg")?"Egg":mon.optString("name")+", "+mon.optString("species_name","Unknown species")+", level "+mon.optInt("level")));
            if(mon!=null){setFocusable(true);setClickable(true);setSoundEffectsEnabled(false);
                setOnClickListener(v->{playSelection();slot=index;course=-1;routePage=0;updateSelection();});}
            allTiles.add(this);
        }
        @Override protected void onDraw(Canvas c){
            super.onDraw(c);
            float w=getWidth(),h=getHeight();float radius=dp(6);
            RectF rect=new RectF(1,1,w-1,h-1);
            paint.setStyle(Paint.Style.FILL);paint.setColor(slot==index?0xffd8ecff:WHITE);c.drawRoundRect(rect,radius,radius,paint);
            if(slot==index||isFocused()){
                paint.setStyle(Paint.Style.STROKE);paint.setStrokeWidth(dp(2));paint.setColor(ACCENT);
                c.drawRoundRect(rect,radius,radius,paint);paint.setStyle(Paint.Style.FILL);
            }
            if(icons!=null){
                Bitmap bitmap=icons[frame];float size=Math.min(w-dp(4),h-dp(5));
                float width=size, height=size*bitmap.getHeight()/bitmap.getWidth();
                c.drawBitmap(bitmap,null,new RectF((w-width)/2,(h-height)/2,(w+width)/2,(h+height)/2),imagePaint);
            }else if(mon!=null||bad){
                paint.setColor(bad?0xff9c392e:ACCENT);paint.setTypeface(Typeface.DEFAULT_BOLD);
                paint.setTextAlign(Paint.Align.CENTER);
                if(bad){paint.setTextSize(dp(15));c.drawText("!",w/2,h/2+dp(5),paint);}
                else if(mon.optBoolean("egg")){
                    float rx=Math.min(w*.24f,dp(11)),ry=Math.min(h*.30f,dp(14));
                    c.drawOval(new RectF(w/2-rx,h*.46f-ry,w/2+rx,h*.46f+ry),paint);
                    paint.setColor(MINT);c.drawCircle(w/2-rx*.3f,h*.43f,dp(2),paint);
                    paint.setColor(INK);paint.setTextSize(dp(9));c.drawText("Egg",w/2,h-dp(4),paint);
                }else{
                    // Original neutral placeholder for packs without box art.
                    float size=Math.min(w*.54f,dp(24)),cx=w/2,cy=h*.39f;
                    c.drawRoundRect(new RectF(cx-size/2,cy-size*.38f,cx+size/2,cy+size*.38f),dp(7),dp(7),paint);
                    c.drawCircle(cx-size*.32f,cy-size*.38f,size*.16f,paint);
                    c.drawCircle(cx+size*.32f,cy-size*.38f,size*.16f,paint);
                    paint.setColor(WHITE);c.drawCircle(cx-size*.19f,cy-size*.05f,dp(1.5f),paint);
                    c.drawCircle(cx+size*.19f,cy-size*.05f,dp(1.5f),paint);
                    paint.setColor(INK);paint.setTextSize(dp(10));c.drawText("#"+mon.optInt("species"),cx,h-dp(5),paint);
                }
            }else{
                paint.setColor(0xffc4d1ce);paint.setTextSize(dp(12));paint.setTextAlign(Paint.Align.CENTER);
                c.drawText("·",w/2,h/2+dp(4),paint);
            }
        }
    }

    private final class Portrait extends View {
        JSONObject mon;Bitmap[] icons;
        final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG), imagePaint=new Paint();
        Portrait(){super(SaveHubActivity.this);setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);}
        @Override protected void onDraw(Canvas c){
            super.onDraw(c);
            float w=getWidth(),h=getHeight(),size=Math.min(w,h)-dp(9);
            if(icons!=null){
                Bitmap bitmap=icons[frame];
                float height=size*bitmap.getHeight()/bitmap.getWidth();
                c.drawBitmap(bitmap,null,new RectF((w-size)/2,(h-height)/2,(w+size)/2,(h+height)/2),imagePaint);
            }else{
                paint.setColor(mon==null?0xff548a80:ACCENT);
                c.drawRoundRect(new RectF(w*.22f,h*.25f,w*.78f,h*.71f),dp(9),dp(9),paint);
                paint.setColor(WHITE);paint.setTypeface(Typeface.DEFAULT_BOLD);
                paint.setTextSize(dp(13));paint.setTextAlign(Paint.Align.CENTER);
                c.drawText(mon==null?"?":mon.optBoolean("egg")?"Egg":"#"+mon.optInt("species"),w/2,h*.52f,paint);
            }
        }
    }

    private static String routeName(JSONObject route){
        String name=route.optString("name","Course "+route.optInt("id"));
        if(!name.equals(name.toUpperCase(java.util.Locale.ROOT)))return name;
        StringBuilder title=new StringBuilder();boolean capital=true;
        for(char ch:name.toLowerCase(java.util.Locale.ROOT).toCharArray()){
            title.append(capital?Character.toUpperCase(ch):ch);
            capital=ch==' '||ch=='-';
        }
        return title.toString();
    }

    private static final int ROUTES_PER_PAGE=5;

    private GradientDrawable routeFace(boolean selected,boolean available){
        GradientDrawable face=new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,available?
                new int[]{0xff9aead7,0xff53ccae,0xff24a58c}:new int[]{0xff94c9b3,0xff68b69e});
        face.setCornerRadius(dp(5));face.setStroke(dp(selected?3:2),selected?0xffd54335:0xff37675c);
        return face;
    }
    private void styleRouteButton(Button button,boolean selected,boolean available){
        button.setBackground(new android.graphics.drawable.RippleDrawable(
                android.content.res.ColorStateList.valueOf(0x33ffffff),routeFace(selected,available),null));
        button.setTextColor(INK);
    }
    private void showRoutes(){
        if(!model.selectable(box,slot)){showBoxes();return;}
        int pages=(model.unlocked.size()+ROUTES_PER_PAGE-1)/ROUTES_PER_PAGE;
        routePage=Math.max(0,Math.min(routePage,pages-1));
        int start=routePage*ROUTES_PER_PAGE,end=Math.min(start+ROUTES_PER_PAGE,model.unlocked.size());
        if(model.route(course)==null)course=model.unlocked.get(start).optInt("id");
        begin(Page.ROUTES,"Choose route");
        TextView h=heading("",18);h.setGravity(Gravity.CENTER);h.setPadding(dp(8),dp(5),dp(8),dp(5));
        h.setBackground(panel(WHITE,0xffb29241,5));body.addView(h);
        LinearLayout info=new LinearLayout(this);info.setGravity(Gravity.CENTER_VERTICAL);
        info.setPadding(dp(7),dp(7),dp(7),dp(7));info.setBackground(panel(WHITE,0xffb29241,5));
        android.widget.ImageView terrain=new android.widget.ImageView(this);
        terrain.setScaleType(android.widget.ImageView.ScaleType.FIT_CENTER);
        terrain.setContentDescription("Selected route background");
        info.addView(terrain,new LinearLayout.LayoutParams(dp(86),dp(64)));
        TextView statement=label("",14);
        info.addView(statement,new LinearLayout.LayoutParams(0,-2,1));
        LinearLayout.LayoutParams infoSize=new LinearLayout.LayoutParams(-1,-2);infoSize.setMargins(0,dp(5),0,dp(9));
        body.addView(info,infoSize);
        List<Button> buttons=new ArrayList<>();List<Integer> ids=new ArrayList<>();
        Runnable refresh=()->{
            JSONObject route=model.route(course);h.setText(routeName(route));
            statement.setText(art.routeDescription(course,route.optString("description","Choose this route for your stroll.")));
            Bitmap image=art.route(route.optInt("background_id"));
            if(image!=null){
                android.graphics.drawable.BitmapDrawable drawable=new android.graphics.drawable.BitmapDrawable(getResources(),image);
                drawable.setFilterBitmap(false);terrain.setImageDrawable(drawable);terrain.setVisibility(View.VISIBLE);
            }else{terrain.setImageDrawable(null);terrain.setVisibility(View.GONE);}
            for(int i=0;i<buttons.size();i++){
                int id=ids.get(i);boolean selected=id==course;
                styleRouteButton(buttons.get(i),selected,id>=0);
                buttons.get(i).setSelected(selected);
            }
        };
        for(int i=start;i<start+ROUTES_PER_PAGE;i++){
            final JSONObject route=i<end?model.unlocked.get(i):null;
            final int id=route==null?-1:route.optInt("id",-1);
            Button b=button(route==null?"– – – – –":routeName(route),false,()->{
                if(id>=0){course=id;refresh.run();}
            });
            b.setGravity(Gravity.CENTER_VERTICAL|Gravity.START);b.setEnabled(id>=0);
            buttons.add(b);ids.add(id);
            LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(-1,dp(43));params.bottomMargin=dp(5);
            body.addView(b,params);
        }
        refresh.run();
        LinearLayout pager=new LinearLayout(this);pager.setGravity(Gravity.CENTER_VERTICAL);
        Button prev=button("◀",true,()->{routePage--;course=-1;showRoutes();});
        Button after=button("▶",true,()->{routePage++;course=-1;showRoutes();});
        enabled(prev,routePage>0);enabled(after,routePage+1<pages);
        prev.setContentDescription("Previous courses");after.setContentDescription("Next courses");
        pager.addView(prev,new LinearLayout.LayoutParams(dp(44),dp(44)));
        TextView counter=heading((routePage+1)+" / "+pages,14);counter.setGravity(Gravity.CENTER);
        counter.setBackground(panel(WHITE,LINE,4));pager.addView(counter,new LinearLayout.LayoutParams(0,dp(40),1));
        pager.addView(after,new LinearLayout.LayoutParams(dp(44),dp(44)));body.addView(pager);
        next=button("Walk options",true,this::showSummary);footer.addView(next,new LinearLayout.LayoutParams(-1,dp(48)));
    }
    private void option(String name,String hint,boolean value,java.util.function.Consumer<Boolean> set){
        CheckBox check=new CheckBox(this);check.setText(name);check.setTextSize(16);check.setTextColor(INK);check.setChecked(value);
        check.setSoundEffectsEnabled(false);
        check.setOnCheckedChangeListener((view,checked)->{playSelection();set.accept(checked);});body.addView(check);
        TextView t=label(hint,13);t.setPadding(dp(36),0,dp(5),dp(7));body.addView(t);
    }
    private void showSummary(){
        JSONObject mon=model.mon(box,slot), route=model.route(course);
        if(!model.selectable(box,slot)||route==null){showRoutes();return;}
        begin(Page.SUMMARY,"Walk options");
        body.addView(heading(mon.optString("name")+" · Lv. "+mon.optInt("level"),19));
        body.addView(label(mon.optString("species_name","Unknown species"),15));
        body.addView(label(routeName(route),16));
        body.addView(heading("Optional enhancements",16));
        body.addView(label("Leave everything off for the authentic experience.",13));
        option("Uncapped walking experience","Allow more than one level per walk.",uncapped,v->uncapped=v);
        option("No Sleep","Keep the virtual LCD visible.",noSleep,v->noSleep=v);
        option("Walking friendship","Earn friendship from real steps.",friendship,v->friendship=v);
        body.addView(label("Keep the game closed for the transfer. A verified backup is created automatically before the Pokémon leaves the PC Box.",14));
        Button done=button("Continue",true,this::showDepartureReady);
        footer.addView(done,new LinearLayout.LayoutParams(-1,dp(48)));
    }

    private void showError(String title,Exception error){
        if(isFinishing()||isDestroyed())return;
        new AlertDialog.Builder(this).setTitle(title)
            .setMessage(error.getMessage()==null?"Unable to complete the local save operation.":error.getMessage())
            .setPositiveButton("OK",null).show();
    }
    private void openBackups(){startActivity(new Intent(this,BackupActivity.class));}
    private boolean hasWritableSource(){
        if(source==null)return false;
        for(android.content.UriPermission p:getContentResolver().getPersistedUriPermissions())
            if(p.getUri().equals(source)&&p.isReadPermission()&&p.isWritePermission())return true;
        return false;
    }
    // The final departure confirmation stays inside the game's themed flow.
    // Merely entering the page or going Back cannot modify the native save.
    private void showDepartureReady(){
        if(busy||source==null||model==null||!model.selectable(box,slot))return;
        JSONObject mon=model.mon(box,slot),route=model.route(course);
        if(route==null){showRoutes();return;}
        begin(Page.READY,"Ready for a stroll?");
        LinearLayout artFrame=new LinearLayout(this);artFrame.setOrientation(LinearLayout.VERTICAL);
        artFrame.setPadding(dp(4),dp(4),dp(4),dp(4));artFrame.setBackground(panel(0xffe6bd50,LINE,6));
        DeparturePicture picture=new DeparturePicture();
        picture.setContentDescription("Your game save sends the selected Pokémon to OpenWalker.");
        artFrame.addView(picture,new LinearLayout.LayoutParams(-1,dp(120)));
        body.addView(artFrame,new LinearLayout.LayoutParams(-1,-2));
        LinearLayout companion=new LinearLayout(this);companion.setGravity(Gravity.CENTER_VERTICAL);
        companion.setPadding(dp(6),dp(3),dp(6),dp(3));
        portrait=new Portrait();portrait.mon=mon;portrait.icons=art.pokemon(mon);
        companion.addView(portrait,new LinearLayout.LayoutParams(dp(68),dp(68)));
        LinearLayout detail=new LinearLayout(this);detail.setOrientation(LinearLayout.VERTICAL);
        detail.addView(heading(mon.optString("name","Pokémon")+" · Lv. "+mon.optInt("level"),17));
        detail.addView(label(mon.optString("species_name","Unknown species"),14));
        detail.addView(label(routeName(route),14));
        companion.addView(detail,new LinearLayout.LayoutParams(0,-2,1));
        body.addView(companion,new LinearLayout.LayoutParams(-1,-2));
        boolean writable=hasWritableSource();
        LinearLayout dialogue=new LinearLayout(this);dialogue.setOrientation(LinearLayout.VERTICAL);
        dialogue.setPadding(dp(13),dp(9),dp(13),dp(9));dialogue.setBackground(panel(WHITE,LINE,6));
        dialogue.addView(heading(writable?"Close your game first!":"Choose a writable save",18));
        TextView message=label(writable?
            "Close the game or emulator completely before continuing. OpenWalker will make and verify a separate untouched backup of your save, then send your Pokémon on a stroll. Keep the game closed until the transfer finishes.":
            "This save is read-only. Choose a writable local save before sending your Pokémon. Nothing has been changed.",16);
        message.setLineSpacing(dp(2),1f);dialogue.addView(message);
        body.addView(dialogue,new LinearLayout.LayoutParams(-1,-2));
        if(writable){
            footer.addView(button("Choose connection method",true,()->{
                if(page!=Page.READY||busy)return;
                if(!hasWritableSource()){showDepartureReady();return;}
                showConnectionMethods();
            }),new LinearLayout.LayoutParams(-1,dp(48)));
        }else footer.addView(button("Choose another save",true,()->{showHub();openSend();}),new LinearLayout.LayoutParams(-1,dp(48)));
    }
    private void showConnectionMethods(){
        if(busy||model==null||source==null||!model.selectable(box,slot)||model.route(course)==null)return;
        if(!hasWritableSource()){showDepartureReady();return;}
        boolean enabled=WifiTestActivity.available(),outgoing=enabled&&WifiHost.pending(this);
        int wifi=WifiWalkActivity.state(this);
        WalkLifecycle.SendStatus remote=sendStatus(enabled,wifi,outgoing);
        boolean local=canLocalStroll(wifi)&&!outgoing;
        WalkLifecycle.DepartureStatus departure=WalkLifecycle.departureStatus(local,remote);
        if(departure==WalkLifecycle.DepartureStatus.OUTGOING){showSendRecovery();return;}
        if(departure!=WalkLifecycle.DepartureStatus.READY){showHub();showError("Cannot send yet",new IOException(sendDescription(remote)));return;}
        begin(Page.METHOD,"Choose connection method");
        body.addView(heading("Where would you like to walk?",18));
        body.addView(label("Your Pokémon and route are ready. Choose this device or connect to another walker.",14));
        card("Local (this device)",local?"Walk using this device.":"Return or recover the current walk first.",
            local,()->chooseConnection(LOCAL));
        if(enabled){
            boolean available=remote==WalkLifecycle.SendStatus.READY;
            card("Wi-Fi",available?"Send to another walker on the same network.":sendDescription(remote),
                available,()->chooseConnection(WifiWalkActivity.Session.WIFI));
            card("Bluetooth",available?"Send to a nearby Bluetooth walker.":sendDescription(remote),
                available,()->chooseConnection(WifiWalkActivity.Session.BLUETOOTH));
        }
    }
    private void chooseConnection(int method){
        if(page!=Page.METHOD||busy)return;
        if(!hasWritableSource()){showDepartureReady();return;}
        connection=method;departWithBackup();
    }
    /** Original small illustration of a local save document and walker,
     * using the gold panel and dotted path of the surrounding picker. */
    private final class DeparturePicture extends View {
        private final Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
        DeparturePicture(){super(SaveHubActivity.this);}
        private void color(int c){p.setColor(c);p.setStyle(Paint.Style.FILL);}
        private void rect(Canvas c,float l,float t,float r,float b,int fill){
            color(fill);c.drawRect(l,t,r,b,p);
        }
        private void round(Canvas c,float l,float t,float r,float b,float radius,int fill){
            color(fill);c.drawRoundRect(new RectF(l,t,r,b),radius,radius,p);
        }
        private void oval(Canvas c,float l,float t,float r,float b,int fill){
            color(fill);c.drawOval(new RectF(l,t,r,b),p);
        }
        @Override protected void onDraw(Canvas c){
            super.onDraw(c);
            round(c,0,0,getWidth(),getHeight(),dp(3),WHITE);
            round(c,dp(3),dp(3),getWidth()-dp(3),getHeight()-dp(3),dp(2),0xffffdf77);
            float scale=Math.min(getWidth()/250f,getHeight()/105f);
            c.save();c.translate((getWidth()-250*scale)/2,(getHeight()-105*scale)/2);c.scale(scale,scale);
            // Folded save-file page, with a short symbolic record.
            round(c,30,16,87,89,5,LINE);round(c,33,19,84,86,3,WHITE);
            rect(c,43,36,72,40,0xff84919a);rect(c,43,47,78,51,0xff84919a);
            rect(c,43,58,70,62,0xff84919a);rect(c,43,69,76,73,0xff84919a);
            color(0xff9eb7bd);android.graphics.Path fold=new android.graphics.Path();
            fold.moveTo(70,19);fold.lineTo(84,33);fold.lineTo(70,33);fold.close();c.drawPath(fold,p);
            color(0xff1aa984);for(int i=0;i<6;i++)c.drawCircle(100+i*8,52,2.5f,p);
            android.graphics.Path arrow=new android.graphics.Path();
            arrow.moveTo(151,46);arrow.lineTo(160,52);arrow.lineTo(151,58);arrow.close();c.drawPath(arrow,p);
            // A self-contained walker with a contrasting shell, screen and keys.
            oval(c,169,12,235,94,LINE);oval(c,172,15,232,91,WHITE);
            color(0xffd94b4a);c.drawArc(new RectF(172,15,232,91),180,180,true,p);
            round(c,182,29,222,58,3,LINE);round(c,185,32,219,55,2,0xffb3c6ac);
            rect(c,173,62,231,66,LINE);
            oval(c,182,70,192,80,LINE);oval(c,198,69,207,81,LINE);oval(c,213,70,223,80,LINE);
            oval(c,184,72,190,78,WHITE);oval(c,200,71,205,79,WHITE);oval(c,215,72,221,78,WHITE);
            c.restore();
        }
    }
    private void departWithBackup(){departWithBackup(null);}
    private void departWithBackup(String approvedReplacement){
        int wireless=WifiWalkActivity.state(this);
        if(busy||source==null||model==null||!model.selectable(box,slot)||model.route(course)==null)return;
        boolean enabled=WifiTestActivity.available(),pendingHost=enabled&&WifiHost.pending(this);
        if(connection!=LOCAL){
            WalkLifecycle.SendStatus status=sendStatus(enabled,wireless,pendingHost);
            if(status!=WalkLifecycle.SendStatus.READY){
                if(status==WalkLifecycle.SendStatus.OUTGOING)showSendRecovery();
                else{showHub();showError("Cannot send yet",new IOException(sendDescription(status)));}
                return;
            }
        }else{
            boolean dirty=NativeWalker.registeredWalk()&&!NativeWalker.cleanRegistered();
            if((wireless!=WifiWalkActivity.IDLE&&wireless!=WifiWalkActivity.REGISTERED)||
                    (dirty&&(wireless==WifiWalkActivity.REGISTERED?
                     !NativeWalker.emptyRegistration():NativeWalker.localReplacementResult(getFilesDir().getAbsolutePath())==null))||
                    pendingHost){
                if(pendingHost&&sendStatus(enabled,wireless,pendingHost)==WalkLifecycle.SendStatus.OUTGOING)showSendRecovery();
                else showError("Cannot start local stroll",new IOException("Return or recover the current walk first."));
                return;
            }
            WalkService.running=false;WalkService.status="Walking paused";stopService(new Intent(this,WalkService.class));
        }
        busy=true;
        final Uri selected=source;final String expected=snapshotHash;
        final int b=box+1,s=slot+1,c=course,seed=LocalWalkJournal.seed(),background=model.route(course).optInt("background_id");
        final int method=connection;
        final boolean xp=uncapped,friend=friendship,awake=noSleep,remote=method!=LOCAL;
        begin(Page.PENDING,"Preparing stroll");
        TextView progress=label("Verifying the backup and transferring your Pokémon. Please keep the game closed.",16);
        progress.setBackground(panel(WHITE,LINE,6));progress.setPadding(dp(13),dp(10),dp(13),dp(10));body.addView(progress);
        new Thread(()->{
            try{
                byte[] snapshot=new LocalSaveFile(getContentResolver(),selected).read();
                if(!LocalWalkJournal.hash(snapshot).equals(expected))throw new IOException("Your save changed. Reopen it and choose the Pokémon again.");
                byte[][] prepared=NativeSaveTransaction.depart(snapshot,b,s,c,seed);
                JSONObject session=new JSONObject(new String(prepared[2],java.nio.charset.StandardCharsets.UTF_8));
                art.embedSessionArt(session,background);
                if(remote){
                    WifiHost.stage(this,selected,snapshot,prepared,session,seed,xp,friend,awake);
                    runOnUiThread(()->{
                        busy=false;if(isFinishing()||isDestroyed())return;
                        showHub();startActivity(WifiWalkActivity.host(this,false,null,method));
                    });
                    return;
                }
                LocalWalkJournal j=new LocalWalkJournal(this);
                LocalWalkJournal.Replacement replacement=j.reviewReplacement(prepared[1]);
                if(replacement!=null&&approvedReplacement==null){
                    runOnUiThread(()->{
                        busy=false;if(isFinishing()||isDestroyed())return;
                        showReplacement(replacement.discard,replacement.summary,replacement.digest);
                    });
                    return;
                }
                if(wireless==WifiWalkActivity.REGISTERED&&approvedReplacement==null){
                    session.put("save_tag",LocalWalkJournal.saveTag(prepared[1]));
                    String[] decision=WifiWalkActivity.nativeReviewLocalTarget(getFilesDir().getAbsolutePath(),session.toString());
                    if(decision==null||"3".equals(decision[0]))
                        throw new IOException(decision==null?"The wireless registration could not be verified.":decision[1]);
                    if(!"0".equals(decision[0])){
                        runOnUiThread(()->{
                            busy=false;if(!isFinishing()&&!isDestroyed())showReplacement("2".equals(decision[0]),decision[1],decision[2]);
                        });
                        return;
                    }
                }
                j.begin(selected,snapshot,prepared,session,seed,xp,friend,awake,approvedReplacement);
                j.activateMarker();
                runOnUiThread(()->{busy=false;if(!isFinishing()&&!isDestroyed())openWalker();});
            }catch(Exception error){
                runOnUiThread(()->{busy=false;if(isFinishing()||isDestroyed())return;
                    try{LocalWalkJournal j=new LocalWalkJournal(this);if(j.pending())showPending(j.phase());else if(j.walking()){redirectToWalker();return;}else showHub();}
                    catch(Exception e){showHub();}
                    showError("Departure not completed",error);
                });
            }
        },"local-walk-departure").start();
    }
    private void showReplacement(boolean discard,String summary,String digest){
        begin(Page.READY,discard?"Switch game saves?":"Keep your walk rewards");
        String detail=discard?
            "These rewards belong to the previous save. You can return them there instead. Nothing is discarded unless the new stroll starts.":
            "Your unclaimed rewards will come back with this stroll.";
        body.addView(label(detail,16));
        body.addView(label(summary,14));
        footer.setOrientation(LinearLayout.VERTICAL);
        footer.addView(button(discard?"Keep rewards":"Continue",true,
            discard?this::showHub:()->departWithBackup(digest)),
            new LinearLayout.LayoutParams(-1,dp(48)));
        footer.addView(button(discard?"Discard rewards and switch saves":"Go back",false,
            discard?()->departWithBackup(digest):this::showHub),
            new LinearLayout.LayoutParams(-1,dp(48)));
    }
    private void showPending(String phase){
        begin(Page.PENDING,"Resume local transfer");
        body.addView(heading("Your Pokémon is protected",18));
        body.addView(label("A local "+(phase.equals("departing")?"departure":"return")+" was interrupted. Keep the game closed. OpenWalker will verify the saved transaction before retrying; it won’t overwrite unrelated changes. The backup remains available.",15));
        body.addView(button("View save backups",false,this::openBackups));
        footer.setOrientation(LinearLayout.VERTICAL);
        footer.addView(button("Resume transfer",true,this::resumePending),new LinearLayout.LayoutParams(-1,dp(48)));
        if(phase.equals("departing"))footer.addView(button("Cancel if save is untouched",false,this::cancelPendingDeparture),new LinearLayout.LayoutParams(-1,dp(44)));
    }
    private void cancelPendingDeparture(){
        if(busy)return;busy=true;
        new Thread(()->{
            try{
                LocalWalkJournal j=new LocalWalkJournal(this);j.cancelUnwrittenDeparture();
                runOnUiThread(()->{busy=false;if(!isFinishing()&&!isDestroyed())showHub();});
            }catch(Exception e){runOnUiThread(()->{busy=false;showError("Departure still pending",e);});}
        },"cancel-unwritten-departure").start();
    }
    private void resumePending(){
        if(busy)return;busy=true;
        begin(Page.PENDING,"Verifying transfer");
        new Thread(()->{
            try{
                LocalWalkJournal j=new LocalWalkJournal(this);
                if(j.pending()){
                    j.resume();if(j.walking())j.activateMarker();
                }else{
                    RegisteredReturnJournal registered=RegisteredReturnJournal.currentLocal(this);
                    if(registered==null)throw new IOException("No registered return to resume.");
                    String result=registered.result();registered.resume(result);registered.advanceLocal(result);
                }
                runOnUiThread(()->{
                    busy=false;if(isFinishing()||isDestroyed())return;
                    if(!redirectToWalker()){
                        try{if(RegisteredReturnJournal.localRegistration(this)!=null){openWalker();return;}}
                        catch(Exception e){showError("Could not reopen walker",e);return;}
                        showHub();
                    }
                });
            }catch(Exception error){
                runOnUiThread(()->{busy=false;if(isFinishing()||isDestroyed())return;
                    try{showPending(RegisteredReturnJournal.localPending(this)?"returning":new LocalWalkJournal(this).phase());}catch(Exception e){showError("Unable to load journal",e);}
                    showError("Transfer still pending",error);
                });
            }
        },"local-walk-resume").start();
    }

    @Override public void onBackPressed(){
        if(busy)return;
        switch(page){
        case PENDING:finish();break;
        case HUB:
            if(WifiWalkActivity.state(this)==WifiWalkActivity.IDLE||WifiWalkActivity.state(this)==WifiWalkActivity.REGISTERED)openWalker();
            else finish();
            break;
        case LOADING:case WELCOME:case RECOVERY:case SEND_RECOVERY:case RETURN_SOURCE:showHub();break;
        case RETURN_RECOVERY:showRecovery();break;
        case BACKUP_NOTE:showWelcome();break;
        case BOXES:showHub();break;
        case ROUTES:showBoxes();break;
        case SUMMARY:showRoutes();break;
        case READY:showSummary();break;
        case METHOD:showDepartureReady();break;
        default:finish();break;
        }
    }

    @Override protected void onResume(){
        super.onResume();
        if(isFinishing() || (!busy&&redirectToWalker()))return;
        if(!busy)try{LocalWalkJournal j=new LocalWalkJournal(this);if(page!=Page.PENDING){if(j.pending())showPending(j.phase());else if(RegisteredReturnJournal.localPending(this))showPending("returning");}}
        catch(Exception e){showError("Local walk unavailable",e);return;}
        if(refreshSendRecoveryOnResume){
            refreshSendRecoveryOnResume=false;
            if(WifiHost.pending(this))showSendRecovery();else showHub();
        }else if(page==Page.HUB)showHub();
        visible=true;handler.removeCallbacks(animate);handler.post(animate);syncMusic();
    }
    @Override protected void onPause(){
        visible=false;handler.removeCallbacks(animate);stopMusic();
        if(selectionSound!=null)selectionSound.stop();
        super.onPause();
    }
    @Override protected void onDestroy(){
        loadId++;handler.removeCallbacksAndMessages(null);stopMusic();
        if(selectionSound!=null){selectionSound.close();selectionSound=null;}
        super.onDestroy();
    }
    private void playSelection(){
        if(visible&&selectionSound!=null)selectionSound.select();
    }
    private void startMusic(){
        if(!visible||!pickerReady()||!musicEnabled||art.music==null||player!=null||loopedMusic!=null||musicLoading)return;
        final int generation=++musicGeneration;
        final java.io.File file=art.music;
        musicLoading=true;
        // Probe marked WAVs on a worker; unmarked WAV/MP3 retain the existing
        // MediaPlayer fallback. Do not block layout or read a large file into RAM.
        new Thread(()->{
            LoopedPickerMusic prepared=LoopedPickerMusic.prepare(file);
            runOnUiThread(()->{
                if(generation!=musicGeneration||!visible||!pickerReady()||!musicEnabled){
                    if(prepared!=null)prepared.close();
                    return;
                }
                musicLoading=false;
                if(prepared!=null){loopedMusic=prepared;prepared.start();}
                else startWholeFileMusic();
            });
        },"picker-music-prepare").start();
    }
    private void startWholeFileMusic(){
        try {
            MediaPlayer next=new MediaPlayer();
            player=next;
            next.setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build());
            next.setDataSource(art.music.getAbsolutePath());next.setLooping(true);next.setVolume(.5f,.5f);
            next.setOnPreparedListener(p->{if(player==p&&visible&&pickerReady()&&musicEnabled)p.start();});
            next.setOnErrorListener((p,what,extra)->{if(player==p)stopMusic();return true;});
            next.prepareAsync();
        }catch(Exception e){stopMusic();}
    }
    private void stopMusic(){
        musicGeneration++;musicLoading=false;
        if(loopedMusic!=null){LoopedPickerMusic old=loopedMusic;loopedMusic=null;old.close();}
        if(player!=null){MediaPlayer old=player;player=null;old.release();}
    }
}
