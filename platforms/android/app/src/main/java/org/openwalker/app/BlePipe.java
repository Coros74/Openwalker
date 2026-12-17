package org.openwalker.app;

import java.util.Arrays;

/** Nonblocking, bounded byte stream over one acknowledged packet operation
 * per direction. Platform callbacks own packet delivery; TLS owns byte order.
 * Codes: positive = bytes consumed, zero = retry, -1 = closed/error. */
final class BlePipe {
    static final int CAPACITY=256*1024;
    interface Sender { boolean send(byte[] packet); }
    private final byte[] rx=new byte[CAPACITY];
    private int head, size, payload=20;
    private byte[] inFlight;
    private boolean ack,closed,connected,remoteClosed;
    private final Sender sender;
    BlePipe(Sender sender){this.sender=sender;}
    synchronized void ready(){if(!closed)connected=true;}
    synchronized boolean connected(){return connected&&!closed&&!remoteClosed;}
    synchronized boolean failed(){return closed;}
    synchronized void peerDisconnected(){remoteClosed=true;}
    synchronized void mtu(int mtu){payload=Math.max(20,Math.min(512,mtu-3));}
    synchronized boolean receive(byte[] v){
        if(closed||!connected||remoteClosed||v==null||v.length==0||v.length>512||v.length>CAPACITY-size){
            close();return false;
        }
        int tail=(head+size)%CAPACITY;
        int first=Math.min(v.length,CAPACITY-tail);
        System.arraycopy(v,0,rx,tail,first);
        System.arraycopy(v,first,rx,0,v.length-first);
        size+=v.length;return true;
    }
    synchronized int read(byte[] dest){
        if(closed||dest==null||dest.length==0)return -1;
        int count=Math.min(size,dest.length);
        if(count==0&&remoteClosed)return -1;
        int first=Math.min(count,CAPACITY-head);
        System.arraycopy(rx,head,dest,0,first);
        System.arraycopy(rx,0,dest,first,count-first);
        head=(head+count)%CAPACITY;size-=count;
        return count;
    }
    // Called by the TLS worker. RETRY must present the same prefix until the
    // controller acknowledges it. Never enqueue a duplicate on WANT_WRITE.
    synchronized int write(byte[] data){
        if(closed||!connected||data==null||data.length==0)return -1;
        if(inFlight!=null){
            if(data.length<inFlight.length){close();return -1;}
            for(int i=0;i<inFlight.length;++i)if(data[i]!=inFlight[i]){close();return -1;}
            if(!ack)return remoteClosed?-1:0;
            int consumed=inFlight.length;
            inFlight=null;ack=false;return consumed;
        }
        if(remoteClosed)return -1;
        inFlight=Arrays.copyOf(data,Math.min(data.length,payload));
        if(!sender.send(inFlight)){close();return -1;}
        return 0;
    }
    synchronized boolean acknowledged(boolean success){
        if(closed||inFlight==null||ack||!success){close();return false;}
        ack=true;return true;
    }
    synchronized void close(){closed=true;connected=false;inFlight=null;ack=false;head=size=0;}
}
