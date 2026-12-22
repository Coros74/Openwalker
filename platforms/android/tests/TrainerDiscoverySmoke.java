package org.openwalker.app;

public final class TrainerDiscoverySmoke {
    private static void check(boolean ok,String reason){
        if(!ok)throw new AssertionError(reason);
    }
    public static void main(String[] args){
        TrainerDiscovery x=new TrainerDiscovery("SameGuy"),y=new TrainerDiscovery("SameGuy"),z;
        while(y.id==x.id)y=new TrainerDiscovery("SameGuy");
        do{z=new TrainerDiscovery("Third");}while(z.id==x.id||z.id==y.id);
        TrainerDiscovery host=x.id<y.id?x:y,join=x.id<y.id?y:x;
        byte[] hello=host.packet(false);
        check(hello.length==13,"One legacy AD record with 128-bit UUID (31 bytes)");
        join.observe(hello,"old",0);
        join.observe(z.packet(false),"other",0);
        check(join.peers.size()==2,"Both candidates visible");
        join.selected=host.id;
        host.observe(join.packet(false),"join",100);
        check(!host.shouldHost(100)&&join.readyAddress(100)==null,"One selection is not enough");
        host.selected=z.id;
        check(!host.shouldHost(100)&&join.readyAddress(100)==null,"Mismatched selections");
        host.selected=join.id;
        check(host.shouldHost(100)&&!join.shouldHost(100),"Only lower ID hosts on a mutual match");
        join.observe(host.packet(true),"rotated",400);
        check(join.peers.size()==2,"Rotated address does not duplicate the peer");
        check("rotated".equals(join.readyAddress(400)),"Use fresh address");
        check(join.readyAddress(4000)==null,"Old ready advertisement cannot initiate");
        join.observe(new byte[14],"bad",4000);
        check(join.peers.size()==2,"Reject oversized records");
        join.expire(26000);
        check(join.peers.isEmpty(),"Discovery expires");
        check(join.reserveScan(0)&&join.reserveScan(8000)&&join.reserveScan(16000)&&join.reserveScan(24000),
            "Four bounded scan windows fit in the default quota");
        check(!join.reserveScan(24001)&&join.reserveScan(32000),"Rapid retries cannot spend scan quota");
        for(int i=0;i<100;i++){long t=join.window();check(t>=4000&&t<=6000,"Randomized window range");}
        System.out.println("Trainer discovery smoke passed");
    }
}
