package org.openwalker.app;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Context;
import android.graphics.Typeface;
import android.net.ConnectivityManager;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.Bundle;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.SystemClock;
import android.text.InputFilter;
import android.text.method.DigitsKeyListener;
import android.view.View;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.net.Inet4Address;
import java.util.Arrays;

/** Foreground-only diagnostic. No walker, trainer, or save objects cross this boundary. */
public final class WifiTestActivity extends Activity {
    private static final boolean ENABLED;
    static {
        System.loadLibrary("openwalker");
        boolean enabled;
        try { enabled=nativeAvailable(); }
        catch(UnsatisfiedLinkError offlineBuild){enabled=false;}
        ENABLED=enabled;
    }
    private static native boolean nativeAvailable();
    private static native long createPilot();
    private static native void destroyPilot(long handle);
    private static native void startPilot(long handle, boolean receive, int ip, int mask, int broadcast, long now);
    private static native void connectPilot(long handle, String endpoint, long now);
    private static native void approvePilot(long handle, long now);
    private static native String[] snapshotPilot(long handle, long now);

    static boolean available() {
        return ENABLED;
    }

    private final Handler ui=new Handler(Looper.getMainLooper());
    private HandlerThread networkThread;
    private Handler worker;
    private long handle; // accessed only by worker
    private WifiAddress currentAddress; // accessed only by worker
    private volatile int epoch;
    private boolean foreground;
    private LinearLayout body;
    private String[] displayed;
    private AlertDialog addressDialog;

    static final class WifiAddress {
        final Network network;
        final int ip,mask,broadcast;
        WifiAddress(Network n,int i,int m){network=n;ip=i;mask=m;broadcast=i|~m;}
        boolean same(WifiAddress other) {
            return other!=null && network.equals(other.network) && ip==other.ip && mask==other.mask;
        }
    }

    static WifiAddress wifiAddress(Context context) {
        ConnectivityManager manager=(ConnectivityManager)context.getSystemService(Context.CONNECTIVITY_SERVICE);
        if(manager==null)return null;
        try {
            Network active=manager.getActiveNetwork();
            WifiAddress preferred=addressOn(manager,active);
            if(preferred!=null)return preferred;
            for(Network candidate:manager.getAllNetworks()) {
                WifiAddress address=addressOn(manager,candidate);
                if(address!=null)return address;
            }
        } catch(SecurityException ignored) { /* Optional build permissions absent. */ }
        return null;
    }

    private static WifiAddress addressOn(ConnectivityManager manager,Network network) {
        if(network==null)return null;
        NetworkCapabilities capabilities=manager.getNetworkCapabilities(network);
        if(capabilities==null||!capabilities.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)||
                capabilities.hasTransport(NetworkCapabilities.TRANSPORT_VPN))return null;
        LinkProperties link=manager.getLinkProperties(network);
        if(link==null||link.getInterfaceName()==null)return null;
        for(LinkAddress address:link.getLinkAddresses()) {
            if(!(address.getAddress() instanceof Inet4Address)||address.getAddress().isLoopbackAddress()||
                    address.getAddress().isAnyLocalAddress()||address.getAddress().isMulticastAddress())continue;
            int prefix=address.getPrefixLength();
            if(prefix<1||prefix>32)continue;
            int ip=0;
            for(byte octet:address.getAddress().getAddress())ip=(ip<<8)|(octet&255);
            return new WifiAddress(network,ip,-1<<(32-prefix));
        }
        return null;
    }

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        if(!available()){finish();return;}
        networkThread=new HandlerThread("OpenWalker Wi-Fi test");
        networkThread.start();
        worker=new Handler(networkThread.getLooper());

        ScrollView scroll=new ScrollView(this);
        LinearLayout content=new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(dp(20),dp(16),dp(20),dp(24));
        scroll.addView(content);
        TextView title=label("Wi-Fi connection test");
        title.setTextSize(24);
        content.addView(title);
        content.addView(label("Connect both devices to the same Wi-Fi. This test exchanges only a test message, not Pokémon, trainer details, or save data."));
        body=new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        content.addView(body);
        setContentView(scroll);
    }

    @Override protected void onResume() {
        super.onResume();
        if(worker==null)return;
        foreground=true;
        ++epoch;
        displayed=null;
        show(new String[]{"0","","",""});
    }

    @Override protected void onPause() {
        foreground=false;
        if(addressDialog!=null){addressDialog.dismiss();addressDialog=null;}
        stopPilot();
        super.onPause();
    }

    @Override protected void onDestroy() {
        if(worker!=null){
            worker.removeCallbacksAndMessages(null);
            worker.post(this::closeNative);
            networkThread.quitSafely();
        }
        ui.removeCallbacksAndMessages(null);
        super.onDestroy();
    }

    private void closeNative(){
        if(handle!=0){destroyPilot(handle);handle=0;}
        currentAddress=null;
    }

    private void stopPilot() {
        ++epoch;
        if(worker!=null){worker.removeCallbacksAndMessages(null);worker.post(this::closeNative);}
    }

    private void start(boolean receive) {
        if(!foreground)return;
        stopPilot();
        int token=epoch;
        show(new String[]{"3","Checking Wi-Fi…","",""});
        worker.post(()->{
            if(token!=epoch)return;
            currentAddress=wifiAddress(this);
            if(currentAddress==null){
                deliver(token,new String[]{"9","Join a Wi-Fi network with an IPv4 address, then try again.","",""});
                return;
            }
            handle=createPilot();
            startPilot(handle,receive,currentAddress.ip,currentAddress.mask,currentAddress.broadcast,
                       SystemClock.elapsedRealtime());
            poll(token);
        });
    }

    private void poll(int token){
        if(token!=epoch||handle==0)return;
        if(!currentAddress.same(wifiAddress(this))){
            closeNative();
            deliver(token,new String[]{"9","Wi-Fi changed or disconnected. Start the test again.","",""});
            return;
        }
        String[] snapshot=snapshotPilot(handle,SystemClock.elapsedRealtime());
        if(snapshot==null||snapshot.length<4){
            closeNative();
            deliver(token,new String[]{"9","Couldn't read the connection state.","",""});
            return;
        }
        deliver(token,snapshot);
        if("8".equals(snapshot[0])||"9".equals(snapshot[0]))closeNative();
        else worker.postDelayed(()->poll(token),150);
    }

    private void deliver(int token,String[] snapshot){
        ui.post(()->{if(foreground&&token==epoch)show(snapshot);});
    }
    private void connect(String endpoint){
        int token=epoch;
        worker.post(()->{if(token==epoch&&handle!=0)connectPilot(handle,endpoint,SystemClock.elapsedRealtime());});
    }
    private void approve(){
        int token=epoch;
        worker.post(()->{if(token==epoch&&handle!=0)approvePilot(handle,SystemClock.elapsedRealtime());});
    }

    private void show(String[] snapshot){
        if(body==null||Arrays.equals(displayed,snapshot))return;
        displayed=snapshot;
        if(addressDialog!=null&&!"2".equals(snapshot[0])){addressDialog.dismiss();addressDialog=null;}
        body.removeAllViews();
        String state=snapshot[0];
        if(!snapshot[1].isEmpty())body.addView(label(snapshot[1]));
        if("0".equals(state)||"8".equals(state)||"9".equals(state)){
            body.addView(button("Receive test",()->start(true)));
            body.addView(button("Send test",()->start(false)));
            body.addView(button("Back",this::finish));
            return;
        }
        if("1".equals(state)&&!snapshot[2].isEmpty()){
            TextView ip=label("Receiver address: "+snapshot[2]);
            ip.setTextIsSelectable(true);
            body.addView(ip);
        }
        if("2".equals(state)){
            body.addView(button("Enter IP manually",this::manualAddress));
            for(int i=4;i+1<snapshot.length;i+=2){
                final String endpoint=snapshot[i+1];
                if(!endpoint.isEmpty())body.addView(button(snapshot[i]+"\n"+endpoint,()->connect(endpoint)));
            }
        }
        if(("5".equals(state)||"6".equals(state))&&!snapshot[3].isEmpty()){
            body.addView(label("Compare all eight groups on both devices. Cancel if any group differs."));
            String[] groups=snapshot[3].split(" ");
            StringBuilder formatted=new StringBuilder();
            for(int i=0;i<groups.length;i++){
                if(i>0)formatted.append(i%2==0?'\n':' ');
                formatted.append(groups[i]);
            }
            TextView code=label(formatted.toString());
            code.setTypeface(Typeface.MONOSPACE);
            code.setTextSize(19);
            body.addView(code);
            if("5".equals(state))body.addView(button("All eight groups match",this::approve));
        }
        body.addView(button("Cancel",()->{stopPilot();show(new String[]{"0","","",""});}));
    }

    private void manualAddress(){
        EditText field=new EditText(this);
        field.setSingleLine(true);
        field.setKeyListener(DigitsKeyListener.getInstance("0123456789.:"));
        field.setFilters(new InputFilter[]{new InputFilter.LengthFilter(21)});
        field.setHint("192.168.1.23:45873");
        addressDialog=new AlertDialog.Builder(this).setTitle("Receiver IP address")
                .setMessage("Enter the address shown on the receiving device.")
                .setView(field).setNegativeButton("Cancel",null)
                .setPositiveButton("Connect",(dialog,which)->connect(field.getText().toString()))
                .create();
        addressDialog.setOnDismissListener(dialog->addressDialog=null);
        addressDialog.show();
    }

    private TextView label(String text){
        TextView view=new TextView(this);
        view.setText(text);
        view.setTextSize(16);
        view.setPadding(0,dp(6),0,dp(6));
        return view;
    }

    private Button button(String text,Runnable action){
        Button button=new Button(this);
        button.setAllCaps(false);
        button.setText(text);
        button.setOnClickListener((View view)->action.run());
        return button;
    }

    private int dp(int size){return Math.round(size*getResources().getDisplayMetrics().density);}
}
