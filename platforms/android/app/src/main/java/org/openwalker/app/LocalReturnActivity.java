package org.openwalker.app;

import android.app.Activity;
import android.content.Intent;
import android.content.UriPermission;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.View;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.view.Gravity;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.IOException;

/** A deliberate, cancellable review before committing a native return.
 * No game document is modified until the player confirms the staged result. */
public final class LocalReturnActivity extends Activity {
    private static final int OPEN_SAVE=74;
    private static final int INK=0xff29323a, LINE=0xff404d56, WHITE=0xfffafbfd;
    private LinearLayout body,footer;
    private PickerSound sound;
    private LocalWalkJournal.ReturnReview review;
    private String settled, selectedName;
    private boolean busy,complete,pending,resumeTracking,registered;
    private int generation;

    @Override public void onCreate(Bundle state){
        super.onCreate(state);
        sound=new PickerSound(this);
        try{
            LocalWalkJournal journal=new LocalWalkJournal(this);
            if(journal.pending()||RegisteredReturnJournal.localPending(this)){showPending("An interrupted transfer must be verified before continuing.");return;}
            if(journal.walking())journal.activateMarker();
            else if(journal.phase().equals("complete")&&RegisteredReturnJournal.localRegistration(this)==null){showComplete();return;}
            String error=NativeWalker.init(getFilesDir().getAbsolutePath());
            if(error!=null)throw new IOException(error);
            registered=NativeWalker.registeredWalk()&&!NativeWalker.remoteWalk();
            if(!journal.walking()&&!registered)throw new IOException("No linked local walk to return.");
            // Freeze the actual reward snapshot while the player is reviewing
            // it. The active session remains untouched and can be resumed.
            resumeTracking=(state!=null&&state.getBoolean("resume_tracking"))||WalkService.running;
            WalkService.running=false;WalkService.status="Walking paused for return review";
            stopService(new Intent(this,WalkService.class));
            settled=NativeWalker.localReturnResult();
            if(settled==null)throw new IOException("Unable to verify your active walk.");
            showWarning();
        }catch(Exception e){showError(e,false);}
    }
    @Override protected void onSaveInstanceState(Bundle out){
        out.putBoolean("resume_tracking",resumeTracking&&!complete&&!pending);
        super.onSaveInstanceState(out);
    }
    private int dp(float n){return Math.round(n*getResources().getDisplayMetrics().density);}
    private TextView label(String text,int size,boolean bold){
        TextView t=new TextView(this);t.setText(text);t.setTextColor(INK);t.setTextSize(size);
        if(bold)t.setTypeface(Typeface.DEFAULT,Typeface.BOLD);
        t.setPadding(0,dp(5),0,dp(5));return t;
    }
    private GradientDrawable panel(int color,int outline){
        GradientDrawable d=new GradientDrawable();d.setColor(color);d.setCornerRadius(dp(6));d.setStroke(dp(2),outline);return d;
    }
    private Button button(String text,boolean primary,Runnable action){
        Button b=new Button(this);b.setAllCaps(false);b.setText(text);b.setTextSize(15);b.setTextColor(primary?WHITE:INK);
        b.setMinHeight(dp(48));b.setBackgroundTintList(null);b.setSoundEffectsEnabled(false);
        GradientDrawable d=primary?new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,new int[]{0xff449ae7,0xff246fba,0xff1d5292}):panel(WHITE,LINE);
        if(primary){d.setCornerRadius(dp(6));d.setStroke(dp(2),0xff23476d);}
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(0x33ffffff),d,null));
        b.setOnClickListener(v->{if(!busy){if(sound!=null)sound.select();action.run();}});
        return b;
    }
    private void begin(String title){
        LinearLayout root=new LinearLayout(this);root.setOrientation(LinearLayout.VERTICAL);
        root.setBackground(new SavePickerBackdrop(getResources().getDisplayMetrics().density,false));
        int pad=dp(12);root.setPadding(pad,pad,pad,pad);
        root.setOnApplyWindowInsetsListener((v,insets)->{
            if(Build.VERSION.SDK_INT>=30){
                android.graphics.Insets bars=insets.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout());
                v.setPadding(pad+bars.left,pad+bars.top,pad+bars.right,pad+bars.bottom);
            }return insets;
        });
        TextView head=label(title,18,true);head.setGravity(Gravity.CENTER);head.setBackground(panel(WHITE,LINE));
        root.addView(head,new LinearLayout.LayoutParams(-1,dp(44)));
        ScrollView scroll=new ScrollView(this);scroll.setFillViewport(true);
        body=new LinearLayout(this);body.setOrientation(LinearLayout.VERTICAL);body.setPadding(0,dp(8),0,dp(8));
        scroll.addView(body,new ScrollView.LayoutParams(-1,-2));
        root.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));
        footer=new LinearLayout(this);footer.setOrientation(LinearLayout.VERTICAL);
        root.addView(footer,new LinearLayout.LayoutParams(-1,-2));
        setContentView(root);root.requestApplyInsets();
    }
    private LinearLayout cardFrame(String heading){
        LinearLayout c=new LinearLayout(this);c.setOrientation(LinearLayout.VERTICAL);c.setPadding(dp(12),dp(7),dp(12),dp(7));
        c.setBackground(panel(WHITE,LINE));c.addView(label(heading,17,true));
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,-2);lp.bottomMargin=dp(7);body.addView(c,lp);
        return c;
    }
    private void card(String heading,String text){cardFrame(heading).addView(label(text,15,false));}
    private void rewardRow(LinearLayout parent,String text,int kind,int index,boolean large){
        LinearLayout row=new LinearLayout(this);row.setGravity(Gravity.CENTER_VERTICAL);
        JournalSprite sprite=new JournalSprite(kind,index);
        row.addView(sprite,new LinearLayout.LayoutParams(dp(large?80:54),dp(large?60:42)));
        TextView desc=label(text,15,false);desc.setPadding(dp(7),dp(3),0,dp(3));
        row.addView(desc,new LinearLayout.LayoutParams(0,-2,1));parent.addView(row,new LinearLayout.LayoutParams(-1,-2));
    }
    private final class JournalSprite extends View {
        private final Bitmap[] frames=new Bitmap[2];
        private final Paint paint=new Paint();
        JournalSprite(int kind,int index){
            super(LocalReturnActivity.this);
            setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
            paint.setFilterBitmap(false);
            for(int f=0;f<2;f++){
                int[] pixels=NativeWalker.journalArt(kind,index,f);
                if(pixels!=null&&pixels.length==32*24)frames[f]=Bitmap.createBitmap(pixels,32,24,Bitmap.Config.ARGB_8888);
            }
        }
        @Override protected void onDraw(Canvas c){
            super.onDraw(c);
            Bitmap bitmap=frames[(int)(android.os.SystemClock.uptimeMillis()/500)%2];
            if(bitmap==null)bitmap=frames[0];
            if(bitmap==null)return;
            float w=Math.min(getWidth(),getHeight()*4f/3f),h=w*3f/4f;
            c.drawBitmap(bitmap,null,new RectF((getWidth()-w)/2,(getHeight()-h)/2,(getWidth()+w)/2,(getHeight()+h)/2),paint);
            if(isShown())postInvalidateDelayed(500);
        }
    }
    private void action(String text,boolean primary,Runnable click){
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,dp(48));lp.topMargin=dp(4);
        footer.addView(button(text,primary,click),lp);
    }
    private void showWarning(){
        review=null;begin("Return from your stroll");
        card("Welcome back!","Close the game or emulator before returning your Pokémon. Choose your current HeartGold or SoulSilver save, even if you have moved it since starting the stroll.");
        card("Your walk is protected","OpenWalker will verify the trainer, your Pokémon and available PC and bag space. Step counting pauses during review. Nothing is written until you choose to transfer.");
        action("Choose save",true,this::chooseSave);action("Keep walking",false,this::cancel);
    }
    private void chooseSave(){
        Intent file=new Intent(Intent.ACTION_OPEN_DOCUMENT);file.setType("*/*");file.addCategory(Intent.CATEGORY_OPENABLE);
        file.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_WRITE_URI_PERMISSION|Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        startActivityForResult(file,OPEN_SAVE);
    }
    @Override protected void onActivityResult(int request,int result,Intent data){
        super.onActivityResult(request,result,data);
        if(request!=OPEN_SAVE||result!=RESULT_OK||data==null||data.getData()==null)return;
        Uri target=data.getData();
        try{
            int flags=data.getFlags()&(Intent.FLAG_GRANT_READ_URI_PERMISSION|Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
            if(flags!=0)getContentResolver().takePersistableUriPermission(target,flags);
        }catch(Exception ignored){}
        boolean writable=false;
        for(UriPermission p:getContentResolver().getPersistedUriPermissions())
            if(p.getUri().equals(target)&&p.isReadPermission()&&p.isWritePermission())writable=true;
        if(!writable){showError(new IOException("Choose a writable local save document."),true);return;}
        prepare(target);
    }
    private String fileName(Uri target){
        try(android.database.Cursor c=getContentResolver().query(target,
                new String[]{android.provider.OpenableColumns.DISPLAY_NAME},null,null,null)){
            if(c!=null&&c.moveToFirst()&&!c.isNull(0))return c.getString(0);
        }catch(Exception ignored){}
        return "Selected local save";
    }
    private void prepare(Uri target){
        if(busy)return;
        busy=true;review=null;final int token=++generation;
        begin("Checking your save");card("Please wait…","Verifying the native Pokémon slot and calculating your rewards. Your save is still untouched.");
        new Thread(()->{
            try{
                LocalWalkJournal.ReturnReview r=registered?RegisteredReturnJournal.local(this,settled).review(target,settled):
                    new LocalWalkJournal(this).reviewReturn(target,settled);
                String name=fileName(target);
                runOnUiThread(()->{if(!live(token))return;busy=false;review=r;selectedName=name;showReview();});
            }catch(Exception e){runOnUiThread(()->{if(!live(token))return;busy=false;showError(e,true);});}
        },"local-return-review").start();
    }
    private boolean live(int token){return token==generation&&!isFinishing()&&!isDestroyed();}
    private void itemRows(String heading,String[] names,int kind){
        LinearLayout c=cardFrame(heading+" ("+names.length+")");
        if(names.length==0){c.addView(label("None",15,false));return;}
        java.util.LinkedHashMap<String,Integer> counts=new java.util.LinkedHashMap<>();
        for(String name:names)counts.put(name,counts.getOrDefault(name,0)+1);
        for(java.util.Map.Entry<String,Integer> e:counts.entrySet()){
            rewardRow(c,e.getKey()+(e.getValue()>1?" × "+e.getValue():""),kind,0,false);
        }
    }
    private void showReview(){
        begin("Stroll journal");
        if(review.empty)card("Registered walker",review.joined?"A wild companion joined your stroll.":"You walked without a companion.");
        else rewardRow(cardFrame("Your Pokémon"),review.companionName+"  ·  Lv. "+review.oldLevel+(review.levelsGained>0?" → "+review.newLevel:"")
                +"\nExperience gained: "+review.xpGained+" XP"
                +"\nLevels gained: "+review.levelsGained,0,0,true);
        card("Walking results",review.steps+" steps  ·  "+review.watts+" Watts to transfer"+(review.watts!=review.walkWatts?" (save limit; "+review.walkWatts+" earned)":""));
        LinearLayout catches=cardFrame("Pokémon caught ("+review.captureNames.length+")");
        if(review.captureNames.length==0)catches.addView(label("None",15,false));
        for(int i=0;i<review.captureNames.length;i++)
            rewardRow(catches,review.captureNames[i],1,review.captureIndexes[i],false);
        itemRows("Items found",review.itemNames,2);
        if(review.giftNames.length>0)itemRows("Trainer gifts",review.giftNames,3);
        card("Ready to transfer?",selectedName+"\nKeep the game closed. A verified backup is made before this save is updated.");
        // Keep a single sticky confirmation control on even the smallest
        // folded screen. Secondary actions scroll with the journal.
        body.addView(button("Choose another save",false,this::chooseSave));
        body.addView(button("Keep walking",false,this::cancel));
        action("Transfer back",true,this::confirm);
    }
    private void confirm(){
        if(busy||review==null)return;
        // A second view or tracker must never silently change the rewards
        // after the user has reviewed them.
        WalkService.running=false;stopService(new Intent(this,WalkService.class));
        String current=NativeWalker.localReturnResult();
        if(settled==null||!settled.equals(current)){settled=current;review=null;showError(new IOException("Your walk changed. Choose the save again to review your updated rewards."),current!=null);return;}
        busy=true;final int token=++generation;final LocalWalkJournal.ReturnReview approved=review;
        begin("Returning your Pokémon");card("Transferring…","Keep the game closed while OpenWalker makes and verifies the backup and updates your save.");
        new Thread(()->{
            try{
                LocalWalkJournal j=new LocalWalkJournal(this);
                if(registered){
                    RegisteredReturnJournal r=RegisteredReturnJournal.local(this,settled);
                    r.commit(approved,settled);r.advanceLocal(settled);
                }else j.commitReturn(approved);
                runOnUiThread(()->{if(!live(token))return;busy=false;
                    if(!registered)try{
                        if(!NativeWalker.finishLocalWalk(j.id()))throw new IOException("Another linked walk is active.");
                        j.clearMarker();
                    }catch(Exception e){showPending(message(e));return;}
                    showComplete();
                });
            }catch(Exception e){runOnUiThread(()->{
                if(!live(token))return;busy=false;
                try{
                    LocalWalkJournal j=new LocalWalkJournal(this);
                    if(registered){
                        RegisteredReturnJournal r=RegisteredReturnJournal.currentLocal(this);
                        if(r!=null&&!r.phase().equals("none")){showPending(message(e));return;}
                    }else{
                        if(j.phase().equals("complete")){showPending(message(e));return;}
                        if(j.pending()){showPending(message(e));return;}
                    }
                }catch(Exception journalError){showPending(message(journalError));return;}
                showError(e,true);
            });}
        },"local-return-commit").start();
    }
    private static String message(Exception e){return e.getMessage()==null?"Unable to verify the transfer.":e.getMessage();}
    private void showError(Exception e,boolean choose){
        review=null;begin("Your walk is still active");card("Return not completed",message(e)+" Your Pokémon and rewards have not been transferred.");
        if(choose)action("Choose save again",true,this::chooseSave);
        action("Keep walking",false,this::cancel);
    }
    private void showPending(String error){
        pending=true;resumeTracking=false;begin("Return interrupted");
        card("Your Pokémon is protected",error+" Keep the game closed. Resume the verified transfer from the save menu before continuing.");
        action("Open recovery menu",true,this::done);
    }
    private void showComplete(){
        complete=true;resumeTracking=false;begin("Stroll complete");
        card("Welcome home!","Your walk results were successfully returned to your save. The updated save has been verified and a backup is available in Settings. Your empty walker is ready.");
        action("Done",true,this::done);
    }
    private void done(){setResult(RESULT_OK);finish();}
    private void cancel(){
        if(busy||complete||pending)return;
        generation++;review=null;
        if(resumeTracking){
            try{WalkService.status="Starting step counter…";startForegroundService(new Intent(this,WalkService.class));}
            catch(RuntimeException e){WalkService.status="Unable to start walking; open the app and retry";}
        }
        setResult(RESULT_CANCELED);finish();
    }
    @Override public void onBackPressed(){
        if(busy)return;
        if(complete||pending)done();else cancel();
    }
    @Override protected void onDestroy(){generation++;if(sound!=null){sound.close();sound=null;}super.onDestroy();}
}
