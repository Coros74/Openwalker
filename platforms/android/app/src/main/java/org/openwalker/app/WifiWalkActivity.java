package org.openwalker.app;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.SystemClock;
import android.text.InputFilter;
import android.text.method.DigitsKeyListener;
import android.view.Gravity;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.Arrays;

/** Foreground-only authenticated walker transfers, separate from the diagnostic. */
public final class WifiWalkActivity extends Activity {
    private static final int INK=0xff29323a, LINE=0xff404d56, WHITE=0xfffafbfd;
    static final String RETURN="remote_return", RESULTS="remote_results", HOST="game_device", TARGET="return_save", METHOD="connection_method";
    static final int IDLE=WalkLifecycle.IDLE, PREPARED=WalkLifecycle.PREPARED, ACTIVE=WalkLifecycle.ACTIVE,
        FROZEN=WalkLifecycle.FROZEN, DAMAGED=WalkLifecycle.DAMAGED, RECOVERY=WalkLifecycle.RECOVERY,
        REGISTERED=WalkLifecycle.REGISTERED, REGISTERED_FROZEN=WalkLifecycle.REGISTERED_FROZEN;
    private static native int nativeState(String path);
    private static native boolean nativeSuspendRegistered(String path);
    static native String[] nativeReviewLocalTarget(String path,String document);
    static native byte[] nativeApproveLocalTarget(String path,String document,String token);
    static native boolean nativeFinishLocalTarget(String path,String document);
    static boolean suspendRegistered(android.content.Context context){return !WifiTestActivity.available()||nativeSuspendRegistered(context.getFilesDir().getAbsolutePath());}
    private static native long nativeStart(String path,boolean returning,String results,int ip,int mask,int broadcast,long now);
    private static native long nativeStartBle(String path,boolean returning,String results,BleGatt adapter,long now);
    private static native void nativeClose(long handle);
    private static native void nativeConnect(long handle,String endpoint,long now);
    private static native void nativeApprove(long handle,long now);
    private static native String[] nativeTick(long handle,long now);

    static int state(android.content.Context context){
        if(!WifiTestActivity.available())return (new java.io.File(context.getFilesDir(),"wifi-live").exists()||new java.io.File(context.getFilesDir(),"wifi-fallback").exists())?DAMAGED:IDLE;
        return nativeState(context.getFilesDir().getAbsolutePath());
    }

    private Session session;
    private boolean hosting,returning;
    private LinearLayout body;
    private ReceiveLcd receiveLcd;
    private String[] shown;
    private AlertDialog directDialog;
    static Intent launch(android.content.Context context,boolean returning,String results){
        Intent intent=new Intent(context,WifiWalkActivity.class).putExtra(RETURN,returning);
        if(results!=null)intent.putExtra(RESULTS,results);
        return intent;
    }


    static Intent host(android.content.Context context,boolean returning,Uri target){
        return host(context,returning,target,Session.CHOOSE);
    }
    static Intent host(android.content.Context context,boolean returning,Uri target,int method){
        Intent intent=launch(context,returning,null).putExtra(HOST,true).putExtra(METHOD,method);
        if(target!=null)intent.putExtra(TARGET,target.toString());
        return intent;
    }

    @Override protected void onCreate(Bundle saved){
        super.onCreate(saved);
        if(!WifiTestActivity.available()){finish();return;}
        hosting=getIntent().getBooleanExtra(HOST,false);
        String savedTarget=getIntent().getStringExtra(TARGET);
        Uri target=savedTarget==null?null:Uri.parse(savedTarget);
        returning=getIntent().getBooleanExtra(RETURN,false);
        String results=getIntent().getStringExtra(RESULTS);
        session=new Session(this,hosting,returning,target,results,this::show,()->{setResult(RESULT_OK);finish();});
        if(!hosting&&!returning){receiveLcd=new ReceiveLcd(this,session::done);return;}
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
        scroll.setFillViewport(true);
        scroll.setBackground(new SavePickerBackdrop(getResources().getDisplayMetrics().density,false));
        scroll.addView(shell);
        String titleText=hosting?(returning?"Receive Walk Results":"Send to Walker"):
            returning?"Return Pokémon":"Receive Pokémon";
        TextView title=label(titleText);title.setTextSize(20);title.setTypeface(Typeface.DEFAULT_BOLD);
        title.setGravity(Gravity.CENTER);
        shell.addView(title);
        String help=hosting?(returning?
            "On the walker, select Connect and return to another device. Keep the game closed until the return finishes.":
            "On the other device, open Connect and choose Receive Pokémon. Your game save stays on this device."):
            returning?
            "On the game device, close the game or emulator and choose Receive Walk Results. Choose the same connection method on both devices.":
            "On the game device, choose Send to Walker using the same connection method. The game save stays on that device.";
        shell.addView(label(help));
        body=new LinearLayout(this);body.setOrientation(LinearLayout.VERTICAL);shell.addView(body);
        setContentView(scroll);shell.requestApplyInsets();
    }

    @Override protected void onResume(){
        super.onResume();
        if(session!=null){
            int method=getIntent().getIntExtra(METHOD,Session.CHOOSE);
            getIntent().removeExtra(METHOD);
            session.resume(method);
        }
    }
    @Override protected void onPause(){
        if(directDialog!=null){directDialog.dismiss();directDialog=null;}
        if(session!=null)session.pause();super.onPause();
    }
    @Override protected void onDestroy(){if(session!=null)session.destroy();super.onDestroy();}
    @Override public void onBackPressed(){if(session==null)super.onBackPressed();else session.done();}
    @Override public void onRequestPermissionsResult(int request,String[] permissions,int[] grants){
        super.onRequestPermissionsResult(request,permissions,grants);
        if(session!=null)session.permissionResult(request);
    }
    private void show(String[] data){
        if(body==null&&receiveLcd==null)return;
        shown=data;String phase=data[0];
        if(receiveLcd!=null){receiveLcd.update(data,session);return;}
        if(directDialog!=null&&!"2".equals(phase)){directDialog.dismiss();directDialog=null;}
        body.removeAllViews();
        if(!data[1].isEmpty())body.addView(label(data[1]));
        switch(phase){
        case "16":
            body.addView(button("Wi-Fi",()->session.choose(Session.WIFI)));
            body.addView(button("Bluetooth",()->session.choose(Session.BLUETOOTH)));
            break;
        case "1":
            if(!data[2].isEmpty()){
                TextView ip=label("Receiver address: "+data[2]);ip.setTextIsSelectable(true);body.addView(ip);
            }
            break;
        case "2":
            for(int i=5;i+1<data.length;i+=2){
                final String endpoint=data[i+1];
                if(!endpoint.isEmpty())body.addView(button(session.isBluetooth()?data[i]:data[i]+"\n"+endpoint,()->session.connect(endpoint)));
            }
            if(!session.isBluetooth())body.addView(button("Enter IP manually",false,this::manual));break;
        case "5": case "6":
            body.addView(label("Compare all six digits on both devices. Cancel if they differ."));
            String pairingCode=data[3];
            TextView code=label(pairingCode);
            code.setTypeface(Typeface.MONOSPACE);
            code.setTextSize(32);code.setGravity(Gravity.CENTER);
            body.addView(code);
            if("5".equals(phase)&&pairingCode.matches("[0-9]{3} [0-9]{3}"))
                body.addView(button("Codes match",session::accept));
            break;
        case "10":
            if(hosting) {
                if(data[1].isEmpty())body.addView(label(returning?"Receiving and verifying the walk results.":
                    "Exchanging your Pokémon securely. Keep the game closed."));
            }else body.addView(label(returning?"Waiting for the game device to confirm and save the results.":
                "Waiting for the game device to finish the transfer."));
            break;
        case "11": case "15": case "18":
            body.addView(label(data[4]));
            final boolean irreversible="15".equals(phase);
            final boolean discard="18".equals(phase);
            final String action=discard?"Discard rewards and switch saves":hosting?(returning?(session.target==null?"Resume authorized return":"Back up and save return"):
                irreversible?"Resume verified departure":"Commit departure"):returning?"Send walk results":"Accept Pokémon";
            if(hosting)body.addView(label("Keep the game closed. The save will be verified before sending the confirmation."));
            if(discard)body.addView(button("Keep rewards",session::done));
            body.addView(button(action,!discard,()->{if(shown==data)session.accept();}));
            if(hosting&&!returning&&!irreversible)
                body.addView(button("Cancel departure on both devices",false,()->{if(shown==data)session.cancelHostDeparture();}));
            break;
        case "12":
            body.addView(label(hosting?(returning?"Your Pokémon and rewards were saved. The return has been verified.":
                "Pokémon sent! Your game save remains on this device."):
                returning?"Your Pokémon and rewards were returned to the game save.":"Your Pokémon is ready for a stroll!"));
            body.addView(button(hosting||returning?"Done":"Open walker",session::done));return;
        case "13":
            body.addView(label("The departure was cancelled. No Pokémon was removed from the game."));
            body.addView(button(hosting?"Done":"Try again",hosting?session::done:session::start));break;
        case "9":
            body.addView(button("Reconnect",session::start));
            body.addView(button("Change connection method",false,()->session.choose(Session.CHOOSE)));break;
        default: break;
        }
        body.addView(button("Back",false,session::done));
    }
    private void manual(){
        EditText field=new EditText(this);field.setSingleLine(true);
        field.setKeyListener(DigitsKeyListener.getInstance("0123456789.:"));
        field.setFilters(new InputFilter[]{new InputFilter.LengthFilter(21)});
        field.setHint("192.168.1.23:45873");
        directDialog=new AlertDialog.Builder(this).setTitle("Receiver IP address")
            .setMessage("Enter the address shown on the receiving device.")
            .setView(field).setNegativeButton("Cancel",null)
            .setPositiveButton("Connect",(dialog,which)->session.connect(field.getText().toString())).create();
        directDialog.setOnDismissListener(dialog->directDialog=null);directDialog.show();
    }
    private int dp(int size){return Math.round(size*getResources().getDisplayMetrics().density);}
    private TextView label(String text){
        TextView view=new TextView(this);view.setText(text);view.setTextColor(INK);view.setTextSize(16);
        view.setBackground(panel(WHITE,LINE));
        view.setPadding(dp(12),dp(9),dp(12),dp(9));
        LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(-1,-2);
        params.bottomMargin=dp(7);view.setLayoutParams(params);return view;
    }
    private GradientDrawable panel(int color,int edge){
        GradientDrawable face=new GradientDrawable();face.setColor(color);
        face.setCornerRadius(dp(6));face.setStroke(dp(2),edge);return face;
    }
    private Button button(String text,Runnable action){
        return button(text,true,action);
    }
    private Button button(String text,boolean primary,Runnable action){
        Button button=new Button(this);button.setAllCaps(false);button.setText(text);
        button.setTextColor(primary?WHITE:INK);button.setTextSize(15);
        GradientDrawable face=primary?new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
            new int[]{0xff449ae7,0xff246fba,0xff1d5292}):panel(WHITE,LINE);
        if(primary){face.setCornerRadius(dp(6));face.setStroke(dp(2),0xff23476d);}
        button.setBackgroundTintList(null);
        button.setBackground(new android.graphics.drawable.RippleDrawable(
            android.content.res.ColorStateList.valueOf(0x33ffffff),face,null));
        button.setMinHeight(dp(48));
        LinearLayout.LayoutParams params=new LinearLayout.LayoutParams(-1,-2);
        params.setMargins(0,dp(6),0,0);button.setLayoutParams(params);
        button.setOnClickListener(v->action.run());return button;
    }
    /** Shared foreground transfer engine. The walker can use it without launching another Activity. */
    static final class Session {
        private final Activity activity;
        private final java.util.function.Consumer<String[]> display;
        private final Runnable finished;
        private boolean destroyed;
        private final Handler ui=new Handler(Looper.getMainLooper());
        private HandlerThread thread;
        private Handler io;
        private WifiHost host; // worker only
        private boolean hosting;
        private Uri target;
        private long handle; // worker only
        private WifiTestActivity.WifiAddress address; // worker only
        private BleGatt ble; // worker only
        static final int CHOOSE=0, WIFI=1, BLUETOOTH=2, BLE_PERMISSION=501;
        private volatile int mode=CHOOSE;
        private boolean permissionPending;
        private volatile int epoch;
        private boolean foreground,returning,departing;
        private String results;
        private String[] shown;


        Session(Activity activity,boolean hosting,boolean returning,Uri target,String results,
                java.util.function.Consumer<String[]> display,Runnable finished){
            this.activity=activity;this.hosting=hosting;this.returning=returning;
            this.target=target;this.results=results;this.display=display;this.finished=finished;
            thread=new HandlerThread("OpenWalker stroll transfer");thread.start();io=new Handler(thread.getLooper());
        }
        boolean canPress(){return foreground&&!departing&&!permissionPending&&!destroyed;}
        boolean isShown(String[] data){return canPress()&&shown==data;}
        boolean isBluetooth(){return mode==BLUETOOTH;}
        private void show(String[] data){
            if(Arrays.equals(data,shown))return;
            shown=data;display.accept(data);
        }
        void resume(){resume(CHOOSE);}
        void resume(int initialMethod){
            if(io==null||departing)return;
            foreground=true;
            if(shown!=null&&"12".equals(shown[0]))return;
            shown=null;
            if(!permissionPending){
                if(initialMethod==WIFI||initialMethod==BLUETOOTH)choose(initialMethod);
                else start();
            }
        }
        void pause(){
            foreground=false;
            if(!departing)stop();
        }
        void destroy(){
            destroyed=true;
            if(io!=null){
                stop();
                if(thread!=null)thread.quitSafely();
            }
            ui.removeCallbacksAndMessages(null);
        }

        private void stop(){
            ++epoch;
            if(io!=null){io.removeCallbacksAndMessages(null);io.post(this::close);}
        }
        private void close(){
            if(host!=null){host.close();host=null;}
            if(handle!=0){nativeClose(handle);handle=0;}
            if(ble!=null){ble.close();ble=null;}
            address=null;
        }

        private boolean receiver(){return hosting==returning;}
        private String[] missingBlePermissions(){
            java.util.ArrayList<String> missing=new java.util.ArrayList<>();
            String[] needed=android.os.Build.VERSION.SDK_INT>=31?
                new String[]{android.Manifest.permission.BLUETOOTH_CONNECT,receiver()?android.Manifest.permission.BLUETOOTH_ADVERTISE:android.Manifest.permission.BLUETOOTH_SCAN}:
                receiver()?new String[0]:new String[]{android.Manifest.permission.ACCESS_FINE_LOCATION};
            for(String p:needed)if(activity.checkSelfPermission(p)!=android.content.pm.PackageManager.PERMISSION_GRANTED)missing.add(p);
            return missing.toArray(new String[0]);
        }
        void choose(int value){
            if(!canPress())return;
            mode=value;shown=null;
            if(value==BLUETOOTH){
                String[] needed=missingBlePermissions();
                if(needed.length>0){
                    permissionPending=true;
                    activity.requestPermissions(needed,BLE_PERMISSION);return;
                }
            }
            start();
        }
        void permissionResult(int request){
            if(request!=BLE_PERMISSION)return;
            permissionPending=false;
            if(missingBlePermissions().length>0){
                mode=CHOOSE;
                show(snapshot("16","Bluetooth permission was not granted. Choose Wi-Fi or try Bluetooth again."));
            } else if(foreground)start();
        }
        void start(){
            if(!foreground||departing||permissionPending)return;
            if(mode==CHOOSE){stop();show(snapshot("16","Choose a connection method."));return;}
            if(mode==BLUETOOTH&&missingBlePermissions().length>0){
                mode=CHOOSE;show(snapshot("16","Bluetooth access is unavailable. Choose a connection method."));return;
            }
            if(!hosting&&!returning&&WifiHost.pending(activity)){
                show(snapshot("14","Finish the game-side transfer in Save & transfer before receiving a Pokémon here."));
                return;
            }
            // Prepared and frozen states use the same reconnect UI. They are
            // never cleared just because Android backgrounded this screen.
            stop();
            int token=epoch;
            final int selected=mode;
            show(snapshot("3",selected==BLUETOOTH?"Checking Bluetooth…":"Checking Wi-Fi…"));
            final String path=activity.getFilesDir().getAbsolutePath();
            final String result=results;
            io.post(()->{
                if(token!=epoch)return;
                if(selected==BLUETOOTH){
                    try{
                        ble=new BleGatt(activity,io,returning?BleGatt.RETURN:BleGatt.WALK,receiver(),null);
                        ble.start();poll(token);
                    }catch(Exception e){failTransfer(token,e);}
                    return;
                }
                address=WifiTestActivity.wifiAddress(activity);
                if(address==null){
                    deliver(token,snapshot("9","Join the same Wi-Fi network, then try again."));return;
                }
                try {
                    if(hosting){
                        host=new WifiHost(activity,returning);
                        if(returning&&target!=null)host.selectReturnTarget(target);
                        host.start(address.ip,address.mask,address.broadcast,SystemClock.elapsedRealtime());
                    }else handle=nativeStart(path,returning,result,address.ip,address.mask,address.broadcast,SystemClock.elapsedRealtime());
                } catch(Exception error){
                    close();
                    deliver(token,snapshot("9",error.getMessage()==null?"Could not start the transfer.":error.getMessage()));return;
                }
                poll(token);
            });
        }
        private static String[] snapshot(String phase,String message){
            return new String[]{phase,message,"","",""};
        }
        private void poll(int token){
            if(token!=epoch)return;
            if(ble!=null){
                ble.tick(SystemClock.elapsedRealtime());
                if(ble.failed()){
                    String error=ble.error();close();deliver(token,snapshot("9",error));return;
                }
                if(host==null&&handle==0){
                    if(ble.peerGone()){close();deliver(token,snapshot("9","Bluetooth peer disconnected. Reconnect."));return;}
                    if(!ble.ready()){
                        String[] peers=receiver()||ble.connecting()?new String[0]:ble.candidates();
                        String[] status=Arrays.copyOf(snapshot(ble.connecting()?"3":receiver()?"1":"2",ble.connecting()?
                            "Connecting over Bluetooth…":receiver()?"Waiting for a nearby Bluetooth sender…\n"+ble.alias():
                            "Choose a nearby Bluetooth receiver."),5+peers.length);
                        System.arraycopy(peers,0,status,5,peers.length);
                        deliver(token,status);io.postDelayed(()->poll(token),150);return;
                    }
                    try{
                        long now=SystemClock.elapsedRealtime();
                        if(hosting){
                            host=new WifiHost(activity,returning);
                            if(returning&&target!=null)host.selectReturnTarget(target);
                            host.startBle(ble,now);
                        }else handle=nativeStartBle(activity.getFilesDir().getAbsolutePath(),returning,results,ble,now);
                    }catch(Exception e){failTransfer(token,e);return;}
                }
            }
            if(host==null&&handle==0){
                deliver(token,snapshot("9","Couldn't start the transfer. Original files are preserved."));return;
            }
            if(ble==null&&(address==null||!address.same(WifiTestActivity.wifiAddress(activity)))){
                close();deliver(token,snapshot("9","Wi-Fi disconnected. Reconnect on both devices to continue."));return;
            }
            String[] next;
            try {
                long now=SystemClock.elapsedRealtime();
                next=host==null?nativeTick(handle,now):host.tick(now);
            } catch(Exception e){
                next=snapshot("9",e.getMessage()==null?"Could not continue the transfer.":e.getMessage());
            }
            if(next==null||next.length<5)next=snapshot("9","Couldn't verify the transfer. Reconnect to continue.");
            if(ble!=null&&ble.peerGone()&&("4".equals(next[0])||"5".equals(next[0])||"6".equals(next[0])||"11".equals(next[0])||"15".equals(next[0])))
                next=snapshot("9","Bluetooth peer disconnected. Reconnect to continue.");
            deliver(token,next);
            if("9".equals(next[0])||"12".equals(next[0])||"13".equals(next[0]))close();
            else io.postDelayed(()->poll(token),ble==null?75:8);
        }
        private void deliver(int token,String[] data){ui.post(()->{
            if(foreground&&token==epoch&&!departing)show(data);
        });}
        void accept(){
            if(!canPress())return;
            if(hosting&&shown!=null&&("11".equals(shown[0])||"15".equals(shown[0])))
                show(snapshot("10","Backing up and verifying the game save. Keep the game closed."));
            int token=epoch;
            io.post(()->{
                if(token!=epoch)return;
                try {
                    long now=SystemClock.elapsedRealtime();
                    if(host!=null)host.approve(now);else if(handle!=0)nativeApprove(handle,now);
                }catch(Exception e){failTransfer(token,e);}
            });
        }
        void cancelHostDeparture(){
            if(!canPress())return;
            if(!hosting||returning||shown==null||!"11".equals(shown[0]))return;
            show(snapshot("10","Cancelling this departure on both devices. Keep the game closed."));
            int token=epoch;
            io.post(()->{
                if(token!=epoch)return;
                try{if(host!=null)host.cancelDeparture(SystemClock.elapsedRealtime());}
                catch(Exception e){failTransfer(token,e);}
            });
        }
        void connect(String endpoint){
            if(!canPress())return;
            int token=epoch;
            io.post(()->{
                if(token!=epoch)return;
                try {
                    long now=SystemClock.elapsedRealtime();
                    if(ble!=null){ble.select(endpoint);return;}
                    if(host!=null)host.connect(endpoint,now);else if(handle!=0)nativeConnect(handle,endpoint,now);
                }catch(Exception e){failTransfer(token,e);}
            });
        }
        private void failTransfer(int token,Exception error){
            io.removeCallbacksAndMessages(null);
            close();
            deliver(token,snapshot("9",error.getMessage()==null?"Could not continue the transfer.":error.getMessage()));
        }
        void done(){
            if(departing||destroyed)return;
            departing=true;stop();
            // A background write that raced Back finishes before the previous
            // screen resumes and checks whether the walk is now frozen/active.
            io.post(()->ui.post(()->{if(!destroyed)finished.run();}));
        }


    }
}
