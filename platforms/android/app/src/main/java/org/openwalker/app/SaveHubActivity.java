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

/** First native host UI: inspect a local HGSS save and preview a walk.
 * No departure, return, save modification or network transfer is performed. */
public final class SaveHubActivity extends Activity {
    private static final int OPEN_SAVE=61, SIZE=0x80000;
    private static final int INK=0xff243c35, ACCENT=0xff346b59, MINT=0xffd6ead8,
        PALE=0xfff3f6ef, LINE=0xffa3c4ad, WHITE=0xffffffff;
    private enum Page { HUB, LOADING, BOXES, ROUTES, SUMMARY }
    private final Handler handler=new Handler(Looper.getMainLooper());
    private Page page=Page.HUB;
    private SavePickerModel model;
    private PickerArt art;
    private Uri source;
    private int box,slot=-1,course=-1,loadId;
    private boolean sendMode,uncapped,noSleep,friendship,visible,musicEnabled;
    private LinearLayout root,body,footer,toolbar;
    private ScrollView scroll;
    private TextView detail;
    private Button next,music;
    private MediaPlayer player;
    private final List<IconTile> animated=new ArrayList<>();
    private int frame;
    private final Runnable animate=new Runnable(){
        @Override public void run(){
            if(!visible)return;
            frame^=1;
            for(IconTile tile:animated)tile.invalidate();
            handler.postDelayed(this,500);
        }
    };

    @Override public void onCreate(Bundle state){
        super.onCreate(state);
        art=new PickerArt(this);
        musicEnabled=getPreferences(MODE_PRIVATE).getBoolean("menu_music",true);
        if(state==null||state.getString("source")==null){showHub();return;}
        source=Uri.parse(state.getString("source"));
        sendMode=state.getBoolean("send");
        box=state.getInt("box");
        slot=state.getInt("slot",-1);
        course=state.getInt("course",-1);
        uncapped=state.getBoolean("uncapped");noSleep=state.getBoolean("no_sleep");friendship=state.getBoolean("friendship");
        Page saved=Page.valueOf(state.getString("page","BOXES"));
        load(source,saved,true);
    }

    @Override protected void onSaveInstanceState(Bundle out){
        super.onSaveInstanceState(out);
        if(source!=null&&page!=Page.HUB){
            out.putString("source",source.toString());out.putString("page",page.name());
            out.putBoolean("send",sendMode);out.putInt("box",box);out.putInt("slot",slot);out.putInt("course",course);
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
        if(outline!=0)draw.setStroke(dp(1),outline);return draw;
    }
    private Button button(String s,boolean primary,Runnable click){
        Button b=new Button(this);b.setAllCaps(false);b.setText(s);b.setTextColor(primary?WHITE:INK);
        b.setTextSize(14);b.setMinWidth(0);b.setMinimumWidth(0);
        b.setPadding(dp(7),dp(5),dp(7),dp(5));b.setMinHeight(dp(44));
        b.setBackground(new android.graphics.drawable.RippleDrawable(
                android.content.res.ColorStateList.valueOf(0x33405b42),
                panel(primary?ACCENT:WHITE,primary?ACCENT:LINE,9),null));
        b.setOnClickListener(v->click.run());return b;
    }
    private void enabled(Button b,boolean yes){b.setEnabled(yes);b.setAlpha(yes?1f:.48f);}
    private void begin(Page target,String title){
        page=target;animated.clear();allTiles.clear();
        root=new LinearLayout(this);root.setOrientation(LinearLayout.VERTICAL);root.setBackgroundColor(PALE);
        int pad=dp(10);
        root.setPadding(pad,pad,pad,pad);
        root.setOnApplyWindowInsetsListener((view,insets)->{
            if(Build.VERSION.SDK_INT>=30){
                android.graphics.Insets bars=insets.getInsets(WindowInsets.Type.systemBars()|WindowInsets.Type.displayCutout());
                view.setPadding(bars.left+pad,bars.top+pad,bars.right+pad,bars.bottom+pad);
            }return insets;
        });
        toolbar=new LinearLayout(this);toolbar.setGravity(Gravity.CENTER_VERTICAL);
        Button back=button("‹ Back",false,this::onBackPressed);
        back.setContentDescription("Back");toolbar.addView(back,new LinearLayout.LayoutParams(dp(68),dp(44)));
        TextView h=heading(title,19);h.setGravity(Gravity.CENTER);toolbar.addView(h,new LinearLayout.LayoutParams(0,-2,1));
        if(art.music!=null){
            music=button(musicEnabled?"♪":"♪ ×",false,()->{
                musicEnabled=!musicEnabled;getPreferences(MODE_PRIVATE).edit().putBoolean("menu_music",musicEnabled).apply();
                if(musicEnabled)startMusic();else stopMusic();
                music.setText(musicEnabled?"♪":"♪ ×");
                music.setContentDescription(musicEnabled?"Mute picker music":"Play picker music");
            });
            music.setTextSize(18);music.setContentDescription(musicEnabled?"Mute picker music":"Play picker music");
            toolbar.addView(music,new LinearLayout.LayoutParams(dp(48),dp(44)));
        }
        root.addView(toolbar);
        scroll=new ScrollView(this);scroll.setFillViewport(false);
        body=new LinearLayout(this);body.setOrientation(LinearLayout.VERTICAL);body.setPadding(0,dp(8),0,dp(8));
        scroll.addView(body,new ScrollView.LayoutParams(-1,-2));
        root.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));
        footer=new LinearLayout(this);footer.setGravity(Gravity.CENTER_VERTICAL);
        root.addView(footer,new LinearLayout.LayoutParams(-1,-2));
        setContentView(root);root.requestApplyInsets();
    }

    private void card(String title,String subtitle,boolean available,Runnable action){
        LinearLayout card=new LinearLayout(this);card.setOrientation(LinearLayout.VERTICAL);card.setPadding(dp(13),dp(9),dp(13),dp(9));
        card.setBackground(panel(WHITE,LINE,11));
        TextView h=heading(title,18);card.addView(h);card.addView(label(subtitle,13));
        if(available){card.setClickable(true);card.setFocusable(true);card.setOnClickListener(v->action.run());}
        else card.setAlpha(.58f);
        LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(-1,-2);params.bottomMargin=dp(8);
        body.addView(card,params);
    }
    private void showHub(){
        model=null;source=null;loadId++;box=0;slot=course=-1;
        uncapped=noSleep=friendship=false;
        begin(Page.HUB,"Save & transfer");
        body.addView(label("Choose how you want to use OpenWalker.",15));
        card("Local walk","Choose a local HeartGold or SoulSilver save and preview your walk.",true,()->chooseSave(false));
        card("Send to another device","Select a Pokémon and route from a save on this device.",true,()->chooseSave(true));
        card("Receive a walking Pokémon","Coming later with device-to-device communication.",false,null);
        card("Return / recover Pokémon","Coming later with verified native save transactions.",false,null);
        body.addView(label("Preview milestone: all save access is read-only. Nothing is sent or modified.",13));
    }

    private void chooseSave(boolean send){
        sendMode=send;
        Intent file=new Intent(Intent.ACTION_OPEN_DOCUMENT);file.setType("*/*");file.addCategory(Intent.CATEGORY_OPENABLE);
        file.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        startActivityForResult(file,OPEN_SAVE);
    }
    @Override protected void onActivityResult(int request,int result,Intent data){
        super.onActivityResult(request,result,data);
        if(request==OPEN_SAVE&&result==RESULT_OK&&data!=null&&data.getData()!=null){
            source=data.getData();slot=course=-1;uncapped=noSleep=friendship=false;
            load(source,Page.BOXES,false);
        }
    }

    private void load(Uri uri,Page target,boolean restore){
        final int id=++loadId;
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
                java.util.Arrays.fill(data,(byte)0);
                handler.post(()->{
                    if(id!=loadId||isFinishing()||isDestroyed())return;
                    model=preview;
                    if(!restore)box=model.firstOccupiedBox();
                    box=Math.max(0,Math.min(SavePickerModel.BOXES-1,box));
                    if(!model.selectable(box,slot)){slot=-1;course=-1;showBoxes();}
                    else if(target==Page.SUMMARY&&model.route(course)!=null)showSummary();
                    else if(target==Page.ROUTES||target==Page.SUMMARY)showRoutes();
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

    private void trainerLabel(){
        body.addView(heading(model.trainer.optString("name","Trainer")+" · "+model.trainer.optString("game","HGSS"),17));
        body.addView(label(model.count+" boxed Pokémon · "+model.walker.optLong("watts")+" W",13));
        if(model.outgoing)body.addView(label("A Pokémon is already out on the native Pokéwalker. Return or recover it in HGSS before choosing another walk.",14));
        if(model.invalidCount>0)body.addView(label(model.invalidCount+" invalid slots will not be selectable.",13));
        if(model.unlocked.isEmpty())body.addView(label("No unlocked courses found in this save.",14));
    }
    private void showBoxes(){
        begin(Page.BOXES,"Choose Pokémon");trainerLabel();
        LinearLayout navigation=new LinearLayout(this);navigation.setGravity(Gravity.CENTER_VERTICAL);
        Button prev=button("◀",false,()->changeBox(-1));prev.setContentDescription("Previous PC box");
        navigation.addView(prev,new LinearLayout.LayoutParams(dp(44),dp(44)));
        TextView boxName=heading("Box "+(box+1)+" of 18",17);boxName.setGravity(Gravity.CENTER);
        navigation.addView(boxName,new LinearLayout.LayoutParams(0,-2,1));
        Button right=button("▶",false,()->changeBox(1));right.setContentDescription("Next PC box");
        navigation.addView(right,new LinearLayout.LayoutParams(dp(44),dp(44)));body.addView(navigation);
        LinearLayout grid=new LinearLayout(this);grid.setOrientation(LinearLayout.VERTICAL);
        grid.setPadding(dp(4),dp(4),dp(4),dp(4));grid.setBackground(panel(MINT,LINE,10));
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
        detail=label("",15);detail.setPadding(dp(3),dp(10),dp(3),dp(4));body.addView(detail);
        next=button("Choose route",true,this::showRoutes);footer.addView(next,new LinearLayout.LayoutParams(-1,dp(48)));
        updateSelection();
    }
    private void changeBox(int amount){
        box=(box+amount+SavePickerModel.BOXES)%SavePickerModel.BOXES;slot=course=-1;showBoxes();
    }
    private void updateSelection(){
        JSONObject mon=model.mon(box,slot);
        if(mon==null){
            detail.setText("Select a Pokémon from the PC box.");
        }else{
            String name=mon.optBoolean("egg")?"Egg":mon.optString("name","Pokémon");
            String shiny=mon.optBoolean("shiny")?" · Shiny":"";
            detail.setText(name+(mon.optBoolean("egg")?" · Eggs cannot walk in authentic mode":
                " · Lv. "+mon.optInt("level")+" · #"+mon.optInt("species")+shiny)+"\nBox "+(box+1)+", slot "+(slot+1));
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
                    "Slot "+(index+1)+", "+(mon.optBoolean("egg")?"Egg":mon.optString("name")+", level "+mon.optInt("level")));
            if(mon!=null){setFocusable(true);setClickable(true);setOnClickListener(v->{slot=index;course=-1;updateSelection();});}
            allTiles.add(this);
        }
        @Override protected void onDraw(Canvas c){
            super.onDraw(c);
            float w=getWidth(),h=getHeight();float radius=dp(6);
            RectF rect=new RectF(1,1,w-1,h-1);
            paint.setStyle(Paint.Style.FILL);paint.setColor(mon==null?0xffc1d8c7:WHITE);c.drawRoundRect(rect,radius,radius,paint);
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
                paint.setColor(0xff739580);paint.setTextSize(dp(12));paint.setTextAlign(Paint.Align.CENTER);
                c.drawText("·",w/2,h/2+dp(4),paint);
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

    private void showRoutes(){
        if(!model.selectable(box,slot)){showBoxes();return;}
        begin(Page.ROUTES,"Choose route");
        JSONObject mon=model.mon(box,slot);
        body.addView(heading(mon.optString("name")+" · Lv. "+mon.optInt("level"),17));
        body.addView(label("Select one of the "+model.unlocked.size()+" courses unlocked in this save.",14));
        List<Button> buttons=new ArrayList<>();List<Integer> ids=new ArrayList<>();
        for(JSONObject route:model.unlocked){
            int id=route.optInt("id",-1);
            LinearLayout row=new LinearLayout(this);row.setGravity(Gravity.CENTER_VERTICAL);
            Bitmap image=art.route(route.optInt("background_id"));
            if(image!=null){
                android.widget.ImageView view=new android.widget.ImageView(this);
                android.graphics.drawable.BitmapDrawable drawable=new android.graphics.drawable.BitmapDrawable(getResources(),image);
                drawable.setFilterBitmap(false);view.setImageDrawable(drawable);
                view.setScaleType(android.widget.ImageView.ScaleType.FIT_CENTER);
                row.addView(view,new LinearLayout.LayoutParams(dp(64),dp(48)));
            }
            String name=routeName(route);
            Button b=button(name,false,()->{
                course=id;
                for(int i=0;i<buttons.size();i++)buttons.get(i).setText((ids.get(i)==course?"✓  ":"")+routeName(model.route(ids.get(i))));
                enabled(next,true);
            });
            b.setGravity(Gravity.CENTER_VERTICAL|Gravity.START);
            if(id==course)b.setText("✓  "+name);
            buttons.add(b);ids.add(id);
            row.addView(b,new LinearLayout.LayoutParams(0,dp(48),1));
            LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(-1,-2);params.bottomMargin=dp(5);
            body.addView(row,params);
        }
        next=button("Walk options",true,this::showSummary);footer.addView(next,new LinearLayout.LayoutParams(-1,dp(48)));
        enabled(next,model.route(course)!=null);
    }
    private void option(String name,String hint,boolean value,java.util.function.Consumer<Boolean> set){
        CheckBox check=new CheckBox(this);check.setText(name);check.setTextSize(16);check.setTextColor(INK);check.setChecked(value);
        check.setOnCheckedChangeListener((view,checked)->set.accept(checked));body.addView(check);
        TextView t=label(hint,13);t.setPadding(dp(36),0,dp(5),dp(7));body.addView(t);
    }
    private void showSummary(){
        JSONObject mon=model.mon(box,slot), route=model.route(course);
        if(!model.selectable(box,slot)||route==null){showRoutes();return;}
        begin(Page.SUMMARY,"Walk options");
        body.addView(heading(mon.optString("name")+" · Lv. "+mon.optInt("level"),19));
        body.addView(label(routeName(route)+" · "+(sendMode?"Send to another device":"Local walk"),16));
        body.addView(heading("Optional enhancements",16));
        body.addView(label("Leave everything off for the authentic experience.",13));
        option("Uncapped walking experience","Allow more than one level per walk.",uncapped,v->uncapped=v);
        option("No Sleep","Keep the virtual LCD visible.",noSleep,v->noSleep=v);
        option("Walking friendship","Earn friendship from real steps.",friendship,v->friendship=v);
        body.addView(label("Preview only. The native departure / return transaction is not enabled in this build. Your save has not been changed.",14));
        Button done=button("Done",true,this::showHub);
        footer.addView(done,new LinearLayout.LayoutParams(-1,dp(48)));
    }

    @Override public void onBackPressed(){
        switch(page){
        case LOADING:case BOXES:showHub();break;
        case ROUTES:showBoxes();break;
        case SUMMARY:showRoutes();break;
        default:finish();break;
        }
    }

    @Override protected void onResume(){
        super.onResume();visible=true;handler.removeCallbacks(animate);handler.post(animate);startMusic();
    }
    @Override protected void onPause(){
        visible=false;handler.removeCallbacks(animate);stopMusic();super.onPause();
    }
    @Override protected void onDestroy(){
        loadId++;handler.removeCallbacksAndMessages(null);stopMusic();super.onDestroy();
    }
    private void startMusic(){
        if(!visible||!musicEnabled||art.music==null||player!=null)return;
        try {
            MediaPlayer next=new MediaPlayer();
            player=next;
            next.setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build());
            next.setDataSource(art.music.getAbsolutePath());next.setLooping(true);next.setVolume(.5f,.5f);
            next.setOnPreparedListener(p->{if(player==p&&visible&&musicEnabled)p.start();});
            next.setOnErrorListener((p,what,extra)->{if(player==p)stopMusic();return true;});
            next.prepareAsync();
        }catch(Exception e){stopMusic();}
    }
    private void stopMusic(){
        if(player!=null){MediaPlayer old=player;player=null;old.release();}
    }
}
