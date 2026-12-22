package org.openwalker.app;

import java.security.SecureRandom;
import java.util.ArrayDeque;
import java.util.LinkedHashMap;

/** Session-local, unauthenticated discovery only. The established Trainer
 * Exchange protocol still confirms the peer before exchanging records. */
final class TrainerDiscovery {
    static final long EMPTY_MS=10_000, PEER_MS=25_000;
    private static final int READY=0x800000, MASK=READY-1;
    final int id;
    final String name;
    private final SecureRandom random=new SecureRandom();
    private final ArrayDeque<Long> scanStarts=new ArrayDeque<>();
    final LinkedHashMap<Integer,Peer> peers=new LinkedHashMap<>();
    int selected;
    TrainerDiscovery(String name){
        id=1+random.nextInt(MASK);
        String ascii=name==null?"":name.replaceAll("[^ -~]","?");
        this.name=ascii.substring(0,Math.min(7,ascii.length()));
    }
    static final class Peer {
        private final int id,target;
        private final boolean ready;
        private final String label,address;
        private final long seen;
        Peer(int id,int target,boolean ready,String label,String address,long seen){
            this.id=id;this.target=target;this.ready=ready;
            this.label=label;this.address=address;this.seen=seen;
        }
        int id(){return id;}
        int target(){return target;}
        boolean ready(){return ready;}
        String label(){return label;}
        String address(){return address;}
        long seen(){return seen;}
    }
    boolean initialScan(){return random.nextBoolean();}
    long window(){return 4000+random.nextInt(2001);}
    boolean reserveScan(long now){
        while(!scanStarts.isEmpty()&&now-scanStarts.peekFirst()>=31_000)scanStarts.removeFirst();
        if(scanStarts.size()>=4)return false;
        scanStarts.addLast(now);return true;
    }
    byte[] packet(boolean ready){
        byte[] out=new byte[6+name.length()];
        put(out,0,id);put(out,3,selected|(ready?READY:0));
        for(int i=0;i<name.length();i++)out[6+i]=(byte)name.charAt(i);
        return out;
    }
    private static void put(byte[] b,int i,int n){
        b[i]=(byte)(n>>16);b[i+1]=(byte)(n>>8);b[i+2]=(byte)n;
    }
    private static int get(byte[] b,int i){
        return (b[i]&255)<<16|(b[i+1]&255)<<8|(b[i+2]&255);
    }
    void expire(long now){peers.values().removeIf(p->now-p.seen()>PEER_MS);}
    void observe(byte[] b,String address,long now){
        if(b==null||b.length<6||b.length>13)return;
        int from=get(b,0),intent=get(b,3),to=intent&MASK;
        if(from<=0||from>MASK||from==id||to==from)return;
        boolean ready=(intent&READY)!=0;
        if(ready&&(to==0||from>to))return;
        StringBuilder label=new StringBuilder();
        for(int i=6;i<b.length;i++){
            if(b[i]<32||b[i]>126)return;
            label.append((char)b[i]);
        }
        expire(now);
        if(!peers.containsKey(from)&&peers.size()>=32)return;
        String pretty=label.length()==0?"Trainer":label.toString();
        peers.put(from,new Peer(from,to,ready,pretty+" "+Integer.toString(from,36).toUpperCase(java.util.Locale.ROOT),address,now));
    }
    boolean shouldHost(long now){
        Peer p=peers.get(selected);
        return p!=null&&now-p.seen()<=PEER_MS&&id<p.id()&&p.target()==id;
    }
    String readyAddress(long now){
        Peer p=peers.get(selected);
        return p!=null&&now-p.seen()<=3500&&id>p.id()&&p.ready()&&p.target()==id?p.address():null;
    }
}
