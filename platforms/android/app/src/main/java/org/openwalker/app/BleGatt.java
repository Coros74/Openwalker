package org.openwalker.app;

import android.annotation.SuppressLint;
import android.bluetooth.*;
import android.bluetooth.le.*;
import android.content.Context;
import android.os.Build;
import android.os.Handler;
import android.os.ParcelUuid;
import android.os.SystemClock;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.UUID;

/** Foreground GATT byte bearer. All controller actions are serialized on the
 * transfer worker. The receiver is the peripheral; the sender chooses a
 * matching advertisement and is central. No Bluetooth bonding is requested.
 * Neither advertisements nor GATT itself authenticate the other device. */
@SuppressLint("MissingPermission")
final class BleGatt {
    private static final UUID UP=UUID.fromString("434f5732-0100-4caf-a75c-3d162434a120");
    private static final UUID DOWN=UUID.fromString("434f5732-0200-4caf-a75c-3d162434a120");
    private static final UUID CCCD=UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");
    static UUID service(int purpose){
        if(purpose<1||purpose>4)throw new IllegalArgumentException("Unknown transfer purpose");
        return UUID.fromString(String.format(java.util.Locale.ROOT,"434f5732-000%d-4caf-a75c-3d162434a120",purpose));
    }
    static final int WALK=1, RETURN=2;
    private static final long DISCOVERY_MS=120000, CONNECT_MS=20000;
    private final Context context;
    private final Handler worker;
    private final BluetoothManager manager;
    private final BluetoothAdapter adapter;
    private final UUID service;
    private final byte[] trainerReadyPacket;
    private final String trainerAlias;
    private final boolean receiver;
    private final BlePipe pipe=new BlePipe(this::send);
    private BluetoothGattServer server;
    private BluetoothGatt client;
    private BluetoothDevice peer;
    private BluetoothGattCharacteristic up,down;
    private BluetoothLeAdvertiser advertiser;
    private BluetoothLeScanner scanner;
    private boolean closed,connecting,ready,discoveryStarted,peerGone;
    private long deadline;
    private String error="",alias="OpenWalker";
    private final LinkedHashMap<String,Seen> seen=new LinkedHashMap<>();
    private static final class Seen {
        final BluetoothDevice device;final String name;final long time;
        Seen(BluetoothDevice d,String n,long t){device=d;name=n;time=t;}
    }
    BleGatt(Context context,Handler worker,int purpose,boolean receiver,String trainerName){
        this(context,worker,service(purpose),receiver,purpose==3?trainerName:null,null);
    }
    BleGatt(Context context,Handler worker,UUID service,boolean receiver,String trainerName,byte[] trainerReadyPacket){
        this.context=context.getApplicationContext();this.worker=worker;this.receiver=receiver;
        this.trainerReadyPacket=trainerReadyPacket;
        String ascii=trainerName!=null?trainerName.replaceAll("[^ -~]","?"):"";
        trainerAlias=ascii.substring(0,Math.min(8,ascii.length()));
        this.service=service;manager=context.getSystemService(BluetoothManager.class);
        adapter=manager==null?null:manager.getAdapter();
    }
    boolean ready(){return ready&&pipe.connected();}
    boolean peerGone(){return peerGone;}
    boolean connecting(){return connecting;}
    String alias(){return alias;}
    boolean failed(){return closed&&!error.isEmpty();}
    String error(){return error;}
    int read(byte[] bytes){return pipe.read(bytes);}
    int write(byte[] bytes){return pipe.write(bytes);}
    private void fail(String message){if(closed)return;error=message;close();}
    private void guard(Runnable action){
        if(closed)return;
        try{action.run();}catch(RuntimeException e){fail("Bluetooth access interrupted. Reconnect or use Wi-Fi.");}
    }
    private void post(Runnable action){worker.post(()->guard(action));}
    private void discover(BluetoothGatt g){
        if(!discoveryStarted){discoveryStarted=true;if(!g.discoverServices())fail("Bluetooth service discovery failed.");}
    }
    void start(){
        try {
            if(adapter==null||!adapter.isEnabled()){fail("Turn on Bluetooth to continue.");return;}
            deadline=SystemClock.elapsedRealtime()+(trainerReadyPacket==null?DISCOVERY_MS:CONNECT_MS);
            if(receiver){
                advertiser=adapter.getBluetoothLeAdvertiser();
                if(advertiser==null){fail("This device cannot advertise over Bluetooth LE. Use Wi-Fi.");return;}
                server=manager.openGattServer(context,serverCallbacks);
                if(server==null){fail("Unable to open Bluetooth receiver.");return;}
                BluetoothGattService s=new BluetoothGattService(service,BluetoothGattService.SERVICE_TYPE_PRIMARY);
                up=new BluetoothGattCharacteristic(UP,BluetoothGattCharacteristic.PROPERTY_WRITE,
                    BluetoothGattCharacteristic.PERMISSION_WRITE);
                down=new BluetoothGattCharacteristic(DOWN,BluetoothGattCharacteristic.PROPERTY_INDICATE,0);
                down.addDescriptor(new BluetoothGattDescriptor(CCCD,BluetoothGattDescriptor.PERMISSION_READ|BluetoothGattDescriptor.PERMISSION_WRITE));
                s.addCharacteristic(up);s.addCharacteristic(down);
                if(!server.addService(s))fail("Could not register Bluetooth service.");
            }else{
                scanner=adapter.getBluetoothLeScanner();
                if(scanner==null){fail("Bluetooth LE scan is unavailable. Use Wi-Fi.");return;}
                scanner.startScan(java.util.Collections.singletonList(new ScanFilter.Builder().setServiceUuid(new ParcelUuid(service)).build()),
                    new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(),scanCallbacks);
            }
        }catch(RuntimeException e){fail("Bluetooth access unavailable. Check Nearby Devices permissions.");}
    }
    private final AdvertiseCallback adCallbacks=new AdvertiseCallback(){
        @Override public void onStartFailure(int code){post(()->fail("Bluetooth advertising unavailable ("+code+"). Use Wi-Fi."));}
    };
    private void advertise(){
        // No system name (may expose identity), trainer record or save data.
        // The short, random display suffix helps tell receivers apart.
        byte[] label=new byte[2];new java.security.SecureRandom().nextBytes(label);
        label=Arrays.copyOf(label,2+trainerAlias.length());
        for(int n=0;n<trainerAlias.length();n++)label[n+2]=(byte)trainerAlias.charAt(n);
        alias=displayAlias(label);
        ParcelUuid discovery=new ParcelUuid(trainerReadyPacket==null?service:TrainerBleDiscovery.UUID_DISCOVERY);
        AdvertiseData ad=new AdvertiseData.Builder().addServiceUuid(discovery).build();
        AdvertiseData response=new AdvertiseData.Builder().addServiceData(discovery,trainerReadyPacket==null?label:trainerReadyPacket).build();
        advertiser.startAdvertising(new AdvertiseSettings.Builder().setAdvertiseMode(AdvertiseSettings.ADVERTISE_MODE_LOW_LATENCY)
            .setConnectable(true).setTimeout(0).build(),ad,response,adCallbacks);
    }
    private static String displayAlias(byte[] data){
        if(data==null||data.length<2||data.length>10)return "OpenWalker";
        StringBuilder name=new StringBuilder();
        for(int n=2;n<data.length;n++){if(data[n]<32||data[n]>126){name.setLength(0);break;}name.append((char)data[n]);}
        return (name.length()==0?"OpenWalker":name.toString())+String.format(java.util.Locale.ROOT," %02X%02X",data[0]&255,data[1]&255);
    }
    private final ScanCallback scanCallbacks=new ScanCallback(){
        @Override public void onScanFailed(int code){post(()->fail("Bluetooth scan failed ("+code+"). Use Wi-Fi."));}
        @Override public void onScanResult(int type,ScanResult r){post(()->{
            if(closed||receiver||connecting||r.getScanRecord()==null)return;
            try{
                byte[] data=r.getScanRecord().getServiceData(new ParcelUuid(service));
                if(data==null&&(r.getScanRecord().getServiceUuids()==null||
                    !r.getScanRecord().getServiceUuids().contains(new ParcelUuid(service))))return;
                String name=displayAlias(data);
                String id=r.getDevice().getAddress();
                Seen prior=seen.get(id);
                if(data==null&&prior!=null)name=prior.name;
                if(prior==null&&seen.size()>=32)return;
                seen.put(id,new Seen(r.getDevice(),name,SystemClock.elapsedRealtime()));
            }catch(RuntimeException e){fail("Bluetooth discovery unavailable.");}
        });}
    };
    String[] candidates(){
        long now=SystemClock.elapsedRealtime();seen.entrySet().removeIf(e->now-e.getValue().time>10000);
        List<String> list=new ArrayList<>();
        for(java.util.Map.Entry<String,Seen> e:seen.entrySet()){list.add(e.getValue().name);list.add(e.getKey());}
        return list.toArray(new String[0]);
    }
    void select(String id){
        if(closed||receiver||connecting)return;
        Seen s=seen.get(id);if(s==null||SystemClock.elapsedRealtime()-s.time>10000)return;
        try{
            scanner.stopScan(scanCallbacks);scanner=null;connecting=true;
            connect(s.device);
        }catch(RuntimeException e){fail("Could not connect to Bluetooth receiver.");}
    }
    void connect(BluetoothDevice device){
        if(closed||receiver||client!=null)return;
        try{
            connecting=true;
            deadline=SystemClock.elapsedRealtime()+CONNECT_MS;
            peer=device;
            client=peer.connectGatt(context,false,clientCallbacks,BluetoothDevice.TRANSPORT_LE,BluetoothDevice.PHY_LE_1M_MASK,worker);
            if(client==null)fail("Could not connect to Bluetooth receiver.");
        }catch(RuntimeException e){fail("Could not connect to Bluetooth receiver.");}
    }
    void tick(long now){
        if(!closed&&(!ready&&now>=deadline))fail("Bluetooth connection timed out. Reconnect.");
        if(ready&&pipe.failed())fail("Bluetooth stream interrupted. Reconnect.");
    }
    private boolean send(byte[] data){
        if(closed||!ready)return false;
        try{
            if(receiver){
                if(Build.VERSION.SDK_INT>=33)return server.notifyCharacteristicChanged(peer,down,true,data)==BluetoothStatusCodes.SUCCESS;
                down.setValue(data);return server.notifyCharacteristicChanged(peer,down,true);
            }
            if(Build.VERSION.SDK_INT>=33)return client.writeCharacteristic(up,data,BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT)==BluetoothStatusCodes.SUCCESS;
            up.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT);up.setValue(data);
            return client.writeCharacteristic(up);
        }catch(RuntimeException e){return false;}
    }
    // The peer can close immediately after its final valid TLS frame.
    // Let native code drain bytes already delivered by GATT before EOF.
    private void disconnected(){
        if(ready){peerGone=true;pipe.peerDisconnected();}
        else fail("Bluetooth peer disconnected. Reconnect.");
    }
    private void connected(){
        ready=true;connecting=false;pipe.ready();
    }
    private boolean same(BluetoothDevice device){return peer!=null&&peer.equals(device);}
    // Server callbacks arrive on an arbitrary Binder thread. Move immutable
    // request contents to the sole transfer worker before responding.
    private final BluetoothGattServerCallback serverCallbacks=new BluetoothGattServerCallback(){
        @Override public void onServiceAdded(int status,BluetoothGattService s){post(()->{
            if(closed)return;
            if(status!=BluetoothGatt.GATT_SUCCESS||!service.equals(s.getUuid())){fail("Bluetooth service failed.");return;}
            try{advertise();}catch(RuntimeException e){fail("Bluetooth advertising failed.");}
        });}
        @Override public void onConnectionStateChange(BluetoothDevice d,int status,int state){post(()->{
            if(closed)return;
            if(status==BluetoothGatt.GATT_SUCCESS&&state==BluetoothProfile.STATE_CONNECTED){
                if(peer!=null&&!same(d)){server.cancelConnection(d);return;}
                if(peer==null){peer=d;connecting=true;deadline=SystemClock.elapsedRealtime()+CONNECT_MS;advertiser.stopAdvertising(adCallbacks);}
            }else if(same(d))disconnected();
        });}
        @Override public void onMtuChanged(BluetoothDevice d,int mtu){post(()->{if(!closed&&same(d))pipe.mtu(mtu);});}
        @Override public void onDescriptorWriteRequest(BluetoothDevice d,int request,BluetoothGattDescriptor desc,boolean prepared,boolean response,int offset,byte[] value){
            byte[] copy=value==null?null:value.clone();post(()->{
                if(closed)return;
                boolean ok=same(d)&&!prepared&&response&&offset==0&&!ready&&CCCD.equals(desc.getUuid())&&
                    DOWN.equals(desc.getCharacteristic().getUuid())&&Arrays.equals(copy,BluetoothGattDescriptor.ENABLE_INDICATION_VALUE);
                if(response&&!server.sendResponse(d,request,ok?BluetoothGatt.GATT_SUCCESS:BluetoothGatt.GATT_FAILURE,0,null))ok=false;
                if(ok)connected();else if(same(d))fail("Invalid Bluetooth subscription.");
            });
        }
        @Override public void onDescriptorReadRequest(BluetoothDevice d,int request,int offset,BluetoothGattDescriptor desc){post(()->{
            if(closed)return;
            if(same(d)&&offset==0&&CCCD.equals(desc.getUuid())&&DOWN.equals(desc.getCharacteristic().getUuid()))
                server.sendResponse(d,request,BluetoothGatt.GATT_SUCCESS,0,ready?BluetoothGattDescriptor.ENABLE_INDICATION_VALUE:BluetoothGattDescriptor.DISABLE_NOTIFICATION_VALUE);
            else server.sendResponse(d,request,BluetoothGatt.GATT_FAILURE,0,null);
        });}
        @Override public void onCharacteristicWriteRequest(BluetoothDevice d,int request,BluetoothGattCharacteristic c,boolean prepared,boolean response,int offset,byte[] value){
            byte[] copy=value==null?null:value.clone();post(()->{
                if(closed)return;
                boolean ok=same(d)&&ready&&!prepared&&response&&offset==0&&UP.equals(c.getUuid())&&pipe.receive(copy);
                if(response&&!server.sendResponse(d,request,ok?BluetoothGatt.GATT_SUCCESS:BluetoothGatt.GATT_FAILURE,0,null))ok=false;
                if(!ok&&same(d))fail("Invalid or overflowing Bluetooth stream.");
            });
        }
        @Override public void onExecuteWrite(BluetoothDevice d,int request,boolean execute){post(()->{
            if(!closed){server.sendResponse(d,request,BluetoothGatt.GATT_FAILURE,0,null);if(same(d))fail("Prepared writes are unsupported.");}
        });}
        @Override public void onNotificationSent(BluetoothDevice d,int status){post(()->{
            if(!closed&&same(d)&&!pipe.acknowledged(status==BluetoothGatt.GATT_SUCCESS))fail("Bluetooth indication failed.");
        });}
    };
    private final BluetoothGattCallback clientCallbacks=new BluetoothGattCallback(){
        @Override public void onConnectionStateChange(BluetoothGatt g,int status,int state){guard(()->{
            if(closed||g!=client)return;
            if(status!=BluetoothGatt.GATT_SUCCESS||state!=BluetoothProfile.STATE_CONNECTED){disconnected();return;}
            g.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH);
            if(!g.requestMtu(517))discover(g);
        });
        }
        @Override public void onMtuChanged(BluetoothGatt g,int mtu,int status){guard(()->{
            if(closed||g!=client)return;
            if(status==BluetoothGatt.GATT_SUCCESS)pipe.mtu(mtu);
            discover(g);
        });
        }
        @Override public void onServicesDiscovered(BluetoothGatt g,int status){guard(()->{
            if(closed||g!=client)return;
            BluetoothGattService s=g.getService(service);
            if(status!=BluetoothGatt.GATT_SUCCESS||s==null){fail("Receiver does not support this transfer.");return;}
            up=s.getCharacteristic(UP);down=s.getCharacteristic(DOWN);
            if(up==null||down==null||(up.getProperties()&BluetoothGattCharacteristic.PROPERTY_WRITE)==0||
                (down.getProperties()&BluetoothGattCharacteristic.PROPERTY_INDICATE)==0||!g.setCharacteristicNotification(down,true)){
                fail("Receiver's Bluetooth service is incompatible.");return;
            }
            BluetoothGattDescriptor desc=down.getDescriptor(CCCD);
            if(desc==null){fail("Receiver lacks Bluetooth indication support.");return;}
            boolean ok;
            if(Build.VERSION.SDK_INT>=33)ok=g.writeDescriptor(desc,BluetoothGattDescriptor.ENABLE_INDICATION_VALUE)==BluetoothStatusCodes.SUCCESS;
            else{desc.setValue(BluetoothGattDescriptor.ENABLE_INDICATION_VALUE);ok=g.writeDescriptor(desc);}
            if(!ok)fail("Could not subscribe to Bluetooth stream.");
        });
        }
        @Override public void onDescriptorWrite(BluetoothGatt g,BluetoothGattDescriptor d,int status){
            if(closed||g!=client)return;
            if(status==BluetoothGatt.GATT_SUCCESS&&CCCD.equals(d.getUuid())&&DOWN.equals(d.getCharacteristic().getUuid()))connected();
            else fail("Bluetooth subscription failed.");
        }
        @Override public void onCharacteristicWrite(BluetoothGatt g,BluetoothGattCharacteristic c,int status){
            if(!closed&&g==client&&(!UP.equals(c.getUuid())||!pipe.acknowledged(status==BluetoothGatt.GATT_SUCCESS)))fail("Bluetooth write failed.");
        }
        private void incoming(BluetoothGatt g,BluetoothGattCharacteristic c,byte[] data){
            if(!closed&&g==client&&(!DOWN.equals(c.getUuid())||!pipe.receive(data)))fail("Invalid or overflowing Bluetooth stream.");
        }
        @Override public void onCharacteristicChanged(BluetoothGatt g,BluetoothGattCharacteristic c,byte[] value){incoming(g,c,value);}
        @Override public void onCharacteristicChanged(BluetoothGatt g,BluetoothGattCharacteristic c){if(Build.VERSION.SDK_INT<33)incoming(g,c,c.getValue());}
    };
    void close(){
        if(closed)return;closed=true;ready=false;pipe.close();seen.clear();
        if(scanner!=null){try{scanner.stopScan(scanCallbacks);}catch(RuntimeException ignored){}scanner=null;}
        if(advertiser!=null){try{advertiser.stopAdvertising(adCallbacks);}catch(RuntimeException ignored){}advertiser=null;}
        if(client!=null){try{client.disconnect();}catch(RuntimeException ignored){}try{client.close();}catch(RuntimeException ignored){}client=null;}
        if(server!=null){try{if(peer!=null)server.cancelConnection(peer);}catch(RuntimeException ignored){}try{server.close();}catch(RuntimeException ignored){}server=null;}
        peer=null;
    }
}
