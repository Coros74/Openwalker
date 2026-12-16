package org.openwalker.app;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Typeface;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.SystemClock;
import android.text.InputFilter;
import android.text.method.DigitsKeyListener;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.Arrays;

/** Foreground-only authenticated walker transfers, separate from the diagnostic. */
public final class WifiWalkActivity extends Activity {
    static final String RETURN="remote_return", RESULTS="remote_results";
    static final int IDLE=WalkLifecycle.IDLE, PREPARED=WalkLifecycle.PREPARED, ACTIVE=WalkLifecycle.ACTIVE,
        FROZEN=WalkLifecycle.FROZEN, DAMAGED=WalkLifecycle.DAMAGED, RECOVERY=WalkLifecycle.RECOVERY;
    private static native int nativeState(String path);
    private static native long nativeStart(String path,boolean returning,String results,int ip,int mask,int broadcast,long now);
    private static native void nativeClose(long handle);
    private static native void nativeConnect(long handle,String endpoint,long now);
    private static native void nativeApprove(long handle,long now);
    private static native String[] nativeTick(long handle,long now);

    static int state(android.content.Context context){
        if(!WifiTestActivity.available())return new java.io.File(context.getFilesDir(),"wifi-live").exists()?DAMAGED:IDLE;
        return nativeState(context.getFilesDir().getAbsolutePath());
    }

    private final Handler ui=new Handler(Looper.getMainLooper());
    private HandlerThread thread;
    private Handler io;
    private long handle; // worker only
    private WifiTestActivity.WifiAddress address; // worker only
    private volatile int epoch;
    private boolean foreground,returning,departing;
    private String results;
    private LinearLayout body;
    private String[] shown;
    private AlertDialog directDialog;

    static Intent launch(android.content.Context context,boolean returning,String results){
        Intent intent=new Intent(context,WifiWalkActivity.class).putExtra(RETURN,returning);
        if(results!=null)intent.putExtra(RESULTS,results);
        return intent;
    }

    @Override protected void onCreate(Bundle saved){
        super.onCreate(saved);
        if(!WifiTestActivity.available()){finish();return;}
        returning=getIntent().getBooleanExtra(RETURN,false);
        results=getIntent().getStringExtra(RESULTS);
        thread=new HandlerThread("OpenWalker stroll transfer");thread.start();
        io=new Handler(thread.getLooper());
        ScrollView scroll=new ScrollView(this);
        LinearLayout shell=new LinearLayout(this);
        shell.setOrientation(LinearLayout.VERTICAL);shell.setPadding(dp(20),dp(16),dp(20),dp(24));
        shell.setOnApplyWindowInsetsListener((view,insets)->{
            if(android.os.Build.VERSION.SDK_INT>=30){
                android.graphics.Insets safe=insets.getInsets(android.view.WindowInsets.Type.systemBars()|
                    android.view.WindowInsets.Type.displayCutout());
                shell.setPadding(dp(20)+safe.left,dp(16)+safe.top,dp(20)+safe.right,dp(24)+safe.bottom);
            }
            return insets;
        });
        scroll.addView(shell);
        TextView title=label(returning?"Return to your game":"Receive a walking Pokémon");title.setTextSize(24);
        shell.addView(title);
        shell.addView(label(returning?
            "On the 3DS, close the game or emulator and choose Receive walk results. Both devices must be on the same Wi-Fi.":
            "On the game device, choose a Pokémon and send it over the same Wi-Fi. The game save stays on that device."));
        body=new LinearLayout(this);body.setOrientation(LinearLayout.VERTICAL);shell.addView(body);
        setContentView(scroll);
    }

    @Override protected void onResume(){
        super.onResume();
        if(io==null||departing)return;
        foreground=true;shown=null;
        start();
    }
    @Override protected void onPause(){
        foreground=false;
        if(directDialog!=null){directDialog.dismiss();directDialog=null;}
        stop();
        super.onPause();
    }
    @Override protected void onDestroy(){
        if(io!=null){
            stop();
            thread.quitSafely();
        }
        ui.removeCallbacksAndMessages(null);
        super.onDestroy();
    }

    private void stop(){
        ++epoch;
        if(io!=null){io.removeCallbacksAndMessages(null);io.post(this::close);}
    }
    private void close(){
        if(handle!=0){nativeClose(handle);handle=0;}
        address=null;
    }

    private void start(){
        if(!foreground||departing)return;
        // Prepared and frozen states use the same reconnect UI. They are
        // never cleared just because Android backgrounded this screen.
        stop();
        int token=epoch;
        show(snapshot("3","Checking Wi-Fi…"));
        final String path=getFilesDir().getAbsolutePath();
        final String result=results;
        io.post(()->{
            if(token!=epoch)return;
            address=WifiTestActivity.wifiAddress(this);
            if(address==null){
                deliver(token,snapshot("9","Join the same Wi-Fi network, then try again."));return;
            }
            handle=nativeStart(path,returning,result,address.ip,address.mask,address.broadcast,SystemClock.elapsedRealtime());
            poll(token);
        });
    }
    private static String[] snapshot(String phase,String message){
        return new String[]{phase,message,"","",""};
    }
    private void poll(int token){
        if(token!=epoch)return;
        if(handle==0){
            deliver(token,snapshot("9","Couldn't start the transfer. Original files are preserved."));return;
        }
        if(!address.same(WifiTestActivity.wifiAddress(this))){
            close();deliver(token,snapshot("9","Wi-Fi disconnected. Reconnect on both devices to continue."));return;
        }
        String[] next=nativeTick(handle,SystemClock.elapsedRealtime());
        if(next==null||next.length<5)next=snapshot("9","Couldn't verify the transfer. Reconnect to continue.");
        deliver(token,next);
        if("9".equals(next[0])||"12".equals(next[0])||"13".equals(next[0]))close();
        else io.postDelayed(()->poll(token),75);
    }
    private void deliver(int token,String[] data){ui.post(()->{
        if(foreground&&token==epoch&&!departing)show(data);
    });}
    private void accept(){
        int token=epoch;
        io.post(()->{if(token==epoch&&handle!=0)nativeApprove(handle,SystemClock.elapsedRealtime());});
    }
    private void connect(String endpoint){
        int token=epoch;
        io.post(()->{if(token==epoch&&handle!=0)nativeConnect(handle,endpoint,SystemClock.elapsedRealtime());});
    }
    private void done(){
        if(departing)return;
        departing=true;stop();
        // A background write that raced Back finishes before the previous
        // screen resumes and checks whether the walk is now frozen/active.
        io.post(()->ui.post(()->{setResult(RESULT_OK);finish();}));
    }
    @Override public void onBackPressed(){if(io==null)super.onBackPressed();else done();}
    private void show(String[] data){
        if(body==null||Arrays.equals(data,shown))return;
        shown=data;String phase=data[0];
        if(directDialog!=null&&!"2".equals(phase)){directDialog.dismiss();directDialog=null;}
        body.removeAllViews();
        if(!data[1].isEmpty())body.addView(label(data[1]));
        switch(phase){
        case "1":
            if(!data[2].isEmpty()){
                TextView ip=label("Receiver address: "+data[2]);ip.setTextIsSelectable(true);body.addView(ip);
            }
            break;
        case "2":
            for(int i=5;i+1<data.length;i+=2){
                final String endpoint=data[i+1];
                if(!endpoint.isEmpty())body.addView(button(data[i]+"\n"+endpoint,()->connect(endpoint)));
            }
            body.addView(button("Enter IP manually",this::manual));break;
        case "5": case "6":
            body.addView(label("Compare all eight groups on both devices. Back out if any group differs."));
            String[] groups=data[3].split(" ");
            StringBuilder formatted=new StringBuilder();
            for(int i=0;i<groups.length;i++){
                if(i>0)formatted.append(i%2==0?'\n':' ');
                formatted.append(groups[i]);
            }
            TextView code=label(formatted.toString());code.setTypeface(Typeface.MONOSPACE);code.setTextSize(19);
            body.addView(code);
            if("5".equals(phase)&&groups.length==8)
                body.addView(button("All eight groups match",this::accept));
            break;
        case "10":
            body.addView(label(returning?"Waiting for the game device to confirm and save the results.":
                "Waiting for the game device to finish the transfer."));break;
        case "11":
            body.addView(label(data[4]));
            body.addView(button(returning?"Send walk results":"Accept Pokémon",this::accept));break;
        case "12":
            body.addView(label(returning?"Your Pokémon and rewards were returned to the game save.":
                "Your Pokémon is ready for a stroll!"));
            body.addView(button(returning?"Done":"Open walker",this::done));return;
        case "13":
            body.addView(label("The game device cancelled the transfer."));
            body.addView(button("Try again",this::start));break;
        case "9":
            body.addView(button("Reconnect",this::start));break;
        default: break;
        }
        body.addView(button("Back",this::done));
    }
    private void manual(){
        EditText field=new EditText(this);field.setSingleLine(true);
        field.setKeyListener(DigitsKeyListener.getInstance("0123456789.:"));
        field.setFilters(new InputFilter[]{new InputFilter.LengthFilter(21)});
        field.setHint("192.168.1.23:45873");
        directDialog=new AlertDialog.Builder(this).setTitle("Receiver IP address")
            .setMessage("Enter the address shown on the game device.")
            .setView(field).setNegativeButton("Cancel",null)
            .setPositiveButton("Connect",(dialog,which)->connect(field.getText().toString())).create();
        directDialog.setOnDismissListener(dialog->directDialog=null);directDialog.show();
    }
    private int dp(int size){return Math.round(size*getResources().getDisplayMetrics().density);}
    private TextView label(String text){
        TextView view=new TextView(this);view.setText(text);view.setTextSize(16);view.setPadding(0,dp(6),0,dp(6));return view;
    }
    private Button button(String text,Runnable action){
        Button button=new Button(this);button.setAllCaps(false);button.setText(text);
        button.setOnClickListener(v->action.run());return button;
    }
}
