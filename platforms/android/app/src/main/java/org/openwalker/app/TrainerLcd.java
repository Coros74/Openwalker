package org.openwalker.app;

import android.Manifest;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.SystemClock;
import java.util.ArrayList;
import java.util.List;

/** Foreground-only trainer encounter. All prompts use the existing walker LCD. */
final class TrainerLcd {
    static final int PERMISSION=502;
    private static native long nativeTrainerStart(boolean receiver,BleGatt adapter,int ip,int mask,int broadcast,long now);
    private static native void nativeTrainerClose(long handle);
    private static native void nativeTrainerApprove(long handle,long now);
    private static native void nativeTrainerConnect(long handle,String peer,long now);
    private static native String[] nativeTrainerTick(long handle,long now);
    static native void nativeDraw(int[] pixels,String message,String row,boolean arrows,String code,String position,String heading);
    private static final int METHOD=-3, ROLE=-2, PERMIT=-1, WAIT=1, BROWSE=2, LINK=3,
        AUTO_OPTIONS=-4, CODE=5, ERROR=9, REVIEW=11, COMPLETE=12, SELECTED=18;

    private static final class Choice {
        final String label,key;
        final Runnable run;
        Choice(String label,String key,Runnable run){this.label=label;this.key=key;this.run=run;}
    }
    private final WalkerActivity activity;
    private int stage=METHOD,selected;
    private String message="Connection type",code="";
    private List<Choice> choices=new ArrayList<>();
    private long handle;
    private BleGatt ble;
    private TrainerBleDiscovery discovery;
    private boolean automatic;
    private long emptySince, selectedSince;
    private final android.os.Handler ui=new android.os.Handler(android.os.Looper.getMainLooper());
    private WifiTestActivity.WifiAddress address;
    private boolean receiver;
    private boolean permissionPending;
    TrainerLcd(WalkerActivity parent){activity=parent;methods();}
    boolean permissionPending(){return permissionPending;}
    int delay(){return ble==null?80:16;}
    private static long now(){return SystemClock.elapsedRealtime();}
    private static Choice choice(String label,Runnable run){return new Choice(label,label,run);}
    private void show(int next,String text,Choice... options){
        List<Choice> rows=new ArrayList<>();
        for(Choice c:options)rows.add(c);
        show(next,text,"",rows);
    }
    private void show(int next,String text,String digits,List<Choice> rows){
        String key=selected>=0&&selected<choices.size()?choices.get(selected).key:"";
        int nextSelection=0;
        if(next==stage&&!key.isEmpty()&&!(next==BROWSE&&choices.size()==1&&rows.size()>1)){
            nextSelection=rows.size()-1; // a vanished trainer must never select a different one
            for(int i=0;i<rows.size();++i)if(key.equals(rows.get(i).key)){nextSelection=i;break;}
        }
        // Do not put approval under a stray second tap.
        else if(next==CODE||next==REVIEW)nextSelection=rows.size()-1;
        selected=Math.max(0,nextSelection);stage=next;message=text;code=digits;choices=rows;
    }
    private Choice back(){return choice("BACK",activity::finishTrainerLcd);}
    private void methods(){
        show(METHOD,"Connection type",choice("WI-FI",this::wifi),
            choice("BLUETOOTH",()->bluetooth(false,true)),back());
    }
    private void roles(){
        closeTransport();
        show(ROLE,"Manual Bluetooth",choice("HOST",()->bluetooth(true,false)),
            choice("JOIN",()->bluetooth(false,false)),choice("BACK",this::methods));
    }
    private void wifi(){
        closeTransport();
        try{
            address=WifiTestActivity.wifiAddress(activity);
            if(address==null){error("Join the same\nWi-Fi network");return;}
            handle=nativeTrainerStart(false,null,address.ip,address.mask,address.broadcast,now());
            if(handle==0){error("Cannot start Wi-Fi");return;}
            show(BROWSE,"Looking for trainers",back());
        }catch(RuntimeException e){error("Cannot start Wi-Fi");}
    }
    private String[] missing(){
        String[] needed=Build.VERSION.SDK_INT>=31?
            automatic?new String[]{Manifest.permission.BLUETOOTH_CONNECT,Manifest.permission.BLUETOOTH_SCAN,Manifest.permission.BLUETOOTH_ADVERTISE}:
            new String[]{Manifest.permission.BLUETOOTH_CONNECT,receiver?Manifest.permission.BLUETOOTH_ADVERTISE:Manifest.permission.BLUETOOTH_SCAN}:
            receiver?new String[0]:new String[]{Manifest.permission.ACCESS_FINE_LOCATION};
        ArrayList<String> result=new ArrayList<>();
        for(String item:needed)if(activity.checkSelfPermission(item)!=PackageManager.PERMISSION_GRANTED)result.add(item);
        return result.toArray(new String[0]);
    }
    private void bluetooth(boolean listen,boolean auto){
        closeTransport();receiver=listen;automatic=auto;
        String[] needed=missing();
        if(needed.length!=0){
            show(PERMIT,"Allow Bluetooth");
            permissionPending=true;
            activity.requestPermissions(needed,PERMISSION);
        }else startBluetooth();
    }
    void onPermission(){
        permissionPending=false;
        if(missing().length==0)startBluetooth();
        else if(automatic)show(AUTO_OPTIONS,"Bluetooth permissions",choice("RETRY",()->bluetooth(false,true)),
            choice("QUIT",activity::finishTrainerLcd),choice("MANUAL",this::roles));
        else error("Bluetooth permission\nnot granted");
    }
    private void startBluetooth(){
        try{
            if(automatic){
                emptySince=now();selectedSince=0;
                discovery=new TrainerBleDiscovery(activity,ui,NativeWalker.peerName());
                discovery.start(emptySince);
                autoRows();return;
            }
            ble=new BleGatt(activity,ui,3,receiver,NativeWalker.peerName());
            ble.start();show(LINK,"Starting Bluetooth",back());
        }catch(RuntimeException e){error("Bluetooth unavailable");}
    }
    private void error(String text){closeTransport();show(ERROR,text,choice("TRY AGAIN",this::methods),back());}
    private void closeTransport(){
        if(handle!=0){nativeTrainerClose(handle);handle=0;}
        if(ble!=null){ble.close();ble=null;}
        if(discovery!=null){discovery.close();discovery=null;}
        address=null;
    }
    void close(){closeTransport();}
    private void approve(){if(handle!=0)nativeTrainerApprove(handle,now());}
    private void peers(String[] entries,int from,String prompt){
        List<Choice> rows=new ArrayList<>();
        for(int i=from;i+1<entries.length;i+=2){
            final String key=entries[i+1];
            final String label=entries[i];
            rows.add(new Choice(label,key,()->{
                if(ble!=null){ble.select(key);show(LINK,"Connecting",back());}
                else if(handle!=0)nativeTrainerConnect(handle,key,now());
            }));
        }
        rows.add(back());
        show(BROWSE,rows.size()==1?"Looking for trainers":prompt,"",rows);
    }
    private void autoOptions(String text){
        show(AUTO_OPTIONS,text,choice("RETRY",()->{
            emptySince=now();
            if(discovery==null){bluetooth(false,true);return;}
            discovery.retry(emptySince);
            if(discovery.error.isEmpty())autoRows();else autoOptions(discovery.error);
        }),choice("QUIT",activity::finishTrainerLcd),choice("MANUAL",this::roles));
    }
    private void autoRows(){
        TrainerBleDiscovery d=discovery;
        if(d==null)return;
        List<Choice> rows=new ArrayList<>();
        for(TrainerDiscovery.Peer p:d.model.peers.values()){
            rows.add(new Choice(p.label(),Integer.toString(p.id()),()->{
                if(discovery!=d)return;
                d.select(p.id());selectedSince=now();
                show(SELECTED,"Waiting for trainer\nto pick you",choice("BACK",()->{
                    d.model.selected=0;d.refresh();selectedSince=0;autoRows();
                }));
            }));
        }
        if(rows.isEmpty())show(BROWSE,"Looking for trainers",choice("OPTIONS",()->autoOptions("No trainers found")));
        else {
            rows.add(choice("OPTIONS",()->autoOptions("Bluetooth options")));
            show(BROWSE,"Pick each other","",rows);
        }
    }
    private void tickAuto(long now){
        TrainerBleDiscovery d=discovery;
        d.tick(now);
        if(!d.error.isEmpty()){
            if(stage!=AUTO_OPTIONS)autoOptions(d.error);
            return;
        }
        if(d.model.selected!=0){
            boolean host=d.model.shouldHost(now);
            String remote=d.model.readyAddress(now);
            android.bluetooth.BluetoothDevice peer=remote==null?null:d.device(remote);
            if(host||peer!=null){
                java.util.UUID service=d.linkService();
                byte[] packet=host?d.model.packet(true):null;
                d.close();discovery=null;receiver=host;
                ble=new BleGatt(activity,ui,service,host,NativeWalker.peerName(),packet);
                if(host)ble.start();else ble.connect(peer);
                show(LINK,"Connecting",back());return;
            }
            if(now-selectedSince>=30_000){
                d.model.selected=0;d.refresh();selectedSince=0;autoOptions("Trainer timed out");
            }
            return;
        }
        if(stage==AUTO_OPTIONS)return;
        if(d.model.peers.isEmpty()&&now-emptySince>=TrainerDiscovery.EMPTY_MS){autoOptions("No trainers found");return;}
        if(!d.model.peers.isEmpty())emptySince=now;
        autoRows();
    }
    void tick(){
        try{
            final long now=now();
            if(discovery!=null){tickAuto(now);return;}
            if(ble!=null){
                ble.tick(now);
                if(ble.failed()||ble.peerGone()){
                    if(automatic){closeTransport();autoOptions("Bluetooth stopped");}
                    else error("Bluetooth stopped");
                    return;
                }
                if(handle==0){
                    if(!ble.ready()){
                        if(ble.connecting())show(LINK,"Connecting",back());
                        else if(receiver)show(WAIT,"Waiting for trainer",back());
                        else peers(ble.candidates(),0,"Choose a trainer");
                        return;
                    }
                    handle=nativeTrainerStart(receiver,ble,0,0,0,now);
                    if(handle==0){error("Cannot start link");return;}
                }
            }else if(address!=null&&!address.same(WifiTestActivity.wifiAddress(activity))){
                error("Wi-Fi disconnected");return;
            }
            if(handle==0)return;
            String[] info=nativeTrainerTick(handle,now);
            if(info==null||info.length<5){error("Link could not finish");return;}
            switch(Integer.parseInt(info[0])){
            case BROWSE:peers(info,5,"Pick each other");break;
            case SELECTED:show(SELECTED,"Waiting for trainer\nto pick you",back());break;
            case CODE:
                if(!info[3].matches("[0-9]{3} [0-9]{3}")){error("Invalid link code");break;}
                show(CODE,"Match all six digits",info[3],java.util.Arrays.asList(choice("CODES MATCH",this::approve),back()));break;
            case REVIEW:
                String name=info[4].split("\\n",2)[0];
                show(REVIEW,name+"\nMeet this trainer?",choice("CONFIRM",this::approve),back());break;
            case COMPLETE:
                closeTransport();
                show(COMPLETE,info[1].startsWith("Previous")?"Already met today":"Trainer exchange\ncomplete!",
                    choice("DONE",activity::finishTrainerLcd));break;
            case ERROR:error("Link could not finish");break;
            case 6:show(WAIT,"Other trainer: check",info[3],java.util.Collections.singletonList(back()));break;
            case 10:show(WAIT,"Waiting for trainer",back());break;
            default:show(LINK,"Connecting",back());break;
            }
        }catch(RuntimeException e){error("Link could not finish");}
    }
    void draw(int[] pixels){
        String position=choices.size()>2&&stage==BROWSE&&selected<choices.size()-1?
            (selected+1)+"/"+(choices.size()-1):"";
        nativeDraw(pixels,message,choices.isEmpty()?"":choices.get(selected).label,choices.size()>1,code,position,"TRAINER LINK");
    }
    void press(int button){
        if(choices.isEmpty())return;
        if(button==1)choices.get(selected).run.run();
        else selected=(selected+(button==0?-1:1)+choices.size())%choices.size();
    }
}
