package org.openwalker.app;

import java.util.Arrays;
import java.util.ArrayList;

public final class BlePipeSmoke {
    private static void check(boolean ok){if(!ok)throw new AssertionError();}
    public static void main(String[] args){
        ArrayList<byte[]> sent=new ArrayList<>();
        BlePipe pipe=new BlePipe(p->{sent.add(p);return true;});
        pipe.ready();check(pipe.connected());
        byte[] source=new byte[600];
        for(int i=0;i<source.length;i++)source[i]=(byte)i;
        check(pipe.write(source)==0&&sent.size()==1&&sent.get(0).length==20);
        check(pipe.write(source)==0&&sent.size()==1);
        pipe.mtu(517);check(pipe.acknowledged(true));check(pipe.write(source)==20);
        byte[] remainder=Arrays.copyOfRange(source,20,source.length);
        check(pipe.write(remainder)==0&&sent.size()==2&&sent.get(1).length==512);
        check(pipe.acknowledged(true)&&pipe.write(remainder)==512);
        check(pipe.receive(Arrays.copyOfRange(source,0,512)));
        check(pipe.receive(Arrays.copyOfRange(source,512,600)));
        byte[] first=new byte[13],rest=new byte[587];
        check(pipe.read(first)==13&&pipe.read(rest)==587&&pipe.read(first)==0);
        check(Arrays.equals(first,Arrays.copyOfRange(source,0,13)));
        check(Arrays.equals(rest,Arrays.copyOfRange(source,13,600)));
        // Cycle the ring repeatedly across wraparound.
        for(int i=0;i<1000;i++){
            byte[] chunk=Arrays.copyOf(source,512),out=new byte[512];
            check(pipe.receive(chunk)&&pipe.read(out)==512&&Arrays.equals(chunk,out));
        }
        for(int i=0;i<BlePipe.CAPACITY/512;i++)check(pipe.receive(new byte[512]));
        check(!pipe.receive(new byte[1])&&!pipe.connected()&&pipe.read(first)==-1);
        BlePipe mismatch=new BlePipe(p->true);mismatch.ready();
        check(mismatch.write(source)==0);source[0]^=1;
        check(mismatch.write(source)==-1&&!mismatch.connected());
        BlePipe drained=new BlePipe(p->true);drained.ready();
        check(drained.receive(new byte[]{1,2,3})&&drained.write(new byte[]{9})==0&&drained.acknowledged(true));
        drained.peerDisconnected();
        byte[] finalBytes=new byte[3];
        check(!drained.connected()&&!drained.failed()&&drained.read(finalBytes)==3&&Arrays.equals(finalBytes,new byte[]{1,2,3}));
        check(drained.read(finalBytes)==-1&&drained.write(new byte[]{9})==1&&drained.write(new byte[]{8})==-1);
        BlePipe interrupted=new BlePipe(p->true);interrupted.ready();
        check(interrupted.write(source)==0&&!interrupted.acknowledged(false));
        check(interrupted.write(source)==-1&&!interrupted.connected());
        System.out.println("BLE packet backpressure, acknowledgement, MTU, overflow and disconnect passed.");
    }
}
