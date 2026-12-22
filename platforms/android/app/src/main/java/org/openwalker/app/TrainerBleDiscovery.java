package org.openwalker.app;

import android.annotation.SuppressLint;
import android.bluetooth.*;
import android.bluetooth.le.*;
import android.content.Context;
import android.os.Handler;
import android.os.ParcelUuid;
import android.os.SystemClock;
import java.util.Collections;
import java.util.UUID;

/** Trainer discovery never uses the Pokémon-transfer service. */
@SuppressLint("MissingPermission")
final class TrainerBleDiscovery {
    static final UUID UUID_DISCOVERY=UUID.fromString("434f5732-1000-4caf-a75c-3d162434a120");
    private static final ParcelUuid MARKER=new ParcelUuid(UUID_DISCOVERY);
    private final Handler ui;
    private final BluetoothAdapter adapter;
    final TrainerDiscovery model;
    private ScanCallback scan;
    private final java.util.LinkedHashMap<String,BluetoothDevice> devices=new java.util.LinkedHashMap<>();
    private AdvertiseCallback ad;
    private BluetoothLeScanner scanner;
    private BluetoothLeAdvertiser advertiser;
    private boolean closed,alternating,scanPhase;
    private long switchAt,expires;
    String error="";
    TrainerBleDiscovery(Context ctx,Handler ui,String name){
        this.ui=ui;model=new TrainerDiscovery(name);
        BluetoothManager manager=ctx.getSystemService(BluetoothManager.class);
        adapter=manager==null?null:manager.getAdapter();
    }
    void start(long now){
        expires=now+120_000;
        if(adapter==null||!adapter.isEnabled()){error="Turn on Bluetooth";return;}
        scanner=adapter.getBluetoothLeScanner();
        advertiser=adapter.getBluetoothLeAdvertiser();
        if(scanner==null||advertiser==null){error="Use Manual Host/Join";return;}
        startScan(now);startAd();
    }
    private void startScan(long now){
        if(scan!=null||!model.reserveScan(now))return;
        final ScanCallback cb=new ScanCallback(){
            @Override public void onScanResult(int type,ScanResult r){
                ui.post(()->{
                    if(closed||scan!=this||r.getScanRecord()==null)return;
                    try{
                        byte[] bytes=r.getScanRecord().getServiceData(MARKER);
                        if(bytes==null)return;
                        String address=r.getDevice().getAddress();
                        model.observe(bytes,address,SystemClock.elapsedRealtime());
                        devices.put(address,r.getDevice());
                        if(devices.size()>64)devices.remove(devices.keySet().iterator().next());
                    }catch(RuntimeException ignored){/* Invalid/stale result. */}
                });
            }
            @Override public void onScanFailed(int code){
                ui.post(()->{if(!closed&&scan==this)radioFailed();});
            }
        };
        scan=cb;
        try{
            scanner.startScan(Collections.singletonList(new ScanFilter.Builder().setServiceUuid(MARKER).build()),
                new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(),cb);
        }catch(RuntimeException e){radioFailed();}
    }
    private void startAd(){
        if(ad!=null||closed||!error.isEmpty())return;
        final AdvertiseCallback cb=new AdvertiseCallback(){
            @Override public void onStartFailure(int code){
                ui.post(()->{if(!closed&&ad==this)radioFailed();});
            }
        };
        ad=cb;
        try{
            advertiser.startAdvertising(new AdvertiseSettings.Builder()
                    .setAdvertiseMode(AdvertiseSettings.ADVERTISE_MODE_LOW_LATENCY).setConnectable(false).build(),
                new AdvertiseData.Builder().addServiceUuid(MARKER).build(),
                new AdvertiseData.Builder().addServiceData(MARKER,model.packet(false)).build(),cb);
        }catch(RuntimeException e){radioFailed();}
    }
    private void radioFailed(){
        stopScan();stopAd();
        if(alternating){error="Bluetooth unavailable";return;}
        alternating=true;scanPhase=model.initialScan();
        switchAt=0; // Tick after stale callbacks have been invalidated.
    }
    void select(int id){
        if(!model.peers.containsKey(id))return;
        model.selected=id;
        refresh();
    }
    void refresh(){if(!alternating||!scanPhase){stopAd();startAd();}}
    void tick(long now){
        model.expire(now);
        if(closed||!error.isEmpty())return;
        if(now>=expires){stopScan();stopAd();error="Bluetooth search ended";return;}
        if(alternating){
            if(now>=switchAt){
                if(switchAt!=0)scanPhase=!scanPhase;
                stopScan();stopAd();switchAt=now+model.window();
                if(scanPhase)startScan(now);else startAd();
            }else if(scanPhase&&scan==null)startScan(now);
        }else if(scan==null)startScan(now);
    }
    BluetoothDevice device(String address){return devices.get(address);}
    void retry(long now){
        if(error.isEmpty())return; // Do not spend another scan start on Retry.
        error="";
        if(alternating&&scanner!=null&&advertiser!=null&&adapter.isEnabled()){
            expires=now+120_000;scanPhase=model.initialScan();switchAt=0;
        }else start(now);
    }
    UUID linkService(){
        int low=Math.min(model.id,model.selected),high=Math.max(model.id,model.selected);
        return UUID.fromString(String.format(java.util.Locale.ROOT,
            "434f5732-1001-4caf-a75c-%06x%06x",low,high));
    }
    private void stopScan(){
        ScanCallback current=scan;scan=null;
        if(current!=null)try{scanner.stopScan(current);}catch(RuntimeException ignored){}
    }
    private void stopAd(){
        AdvertiseCallback current=ad;ad=null;
        if(current!=null)try{advertiser.stopAdvertising(current);}catch(RuntimeException ignored){}
    }
    void close(){closed=true;stopScan();stopAd();devices.clear();}
}
