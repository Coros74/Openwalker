package org.openwalker.app;

import android.content.Context;
import android.net.Uri;
import android.util.AtomicFile;
import java.io.*;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.Calendar;
import org.json.JSONObject;

/** One immutable reward interval in a completed root registration. A native
 * authenticated wireless offer (or the actual local frozen checkpoint)
 * supplies the exact result. The source binding, seed and entropy are
 * exclusively private host data. No native outgoing record is moved. */
final class RegisteredReturnJournal {
    private final Context context;
    private final String id;
    private final int sequence;
    private final File root,dir;
    private final JSONObject registration;
    RegisteredReturnJournal(Context context,boolean hosted,String id,int sequence)throws Exception{
        this.context=context.getApplicationContext();this.id=id;this.sequence=sequence;
        if(id==null||!id.matches("[0-9a-f]{32}")||sequence<1)
            throw new IOException("Invalid registered walk interval.");
        root=new File(new File(context.getFilesDir(),hosted?"wifi-host-walks":"local-walks"),id);
        dir=new File(root,"empty-return-"+sequence);
        synchronized(LocalWalkJournal.LOCK){
            new LocalWalkJournal(context,hosted).ensureRegistration(id);
            byte[] registered=read(new File(root,"registered.json"),262144);
            String digest=new String(read(new File(root,"registered.sha256"),64),StandardCharsets.US_ASCII);
            if(!LocalWalkJournal.hash(registered).equals(digest))throw new IOException("Registered root checksum differs.");
            registration=new JSONObject(new String(registered,StandardCharsets.UTF_8));
            if(registration.getInt("schema")!=1||!id.equals(registration.getString("id"))||
               !"complete".equals(registration.getString("phase"))||registration.optBoolean("cancelled"))
                throw new IOException("No committed registration for these rewards.");
            verify(new File(root,"binding.bin"),registration.getString("binding_hash"),187);
            verify(new File(root,"session.json"),registration.getString("session_hash"),128*1024);
            verify(new File(root,"return-before.sav"),registration.getString("return_before"),LocalImagePlan.SIZE);
            verify(new File(root,"return-after.sav"),registration.getString("return_after"),LocalImagePlan.SIZE);
            if(sequence>1){
                JSONObject previous=json(new File(new File(root,"empty-return-"+(sequence-1)),"journal.json"),65536);
                if(!id.equals(previous.getString("id"))||previous.getInt("sequence")!=sequence-1||
                   !"complete".equals(previous.getString("phase")))
                    throw new IOException("Preceding empty return is not committed.");
            }
        }
    }
    static final class LocalRegistration {
        final String id;final int sequence;
        LocalRegistration(String id,int sequence){this.id=id;this.sequence=sequence;}
    }
    static File localMarker(Context context){return new File(context.getFilesDir(),"registered-local-walk");}
    static LocalRegistration localRegistration(Context context)throws Exception{
        synchronized(LocalWalkJournal.LOCK){
            File f=localMarker(context);
            if(!f.exists()&&!new File(f.getPath()+".bak").exists()&&!new File(f.getPath()+".new").exists())return null;
            String raw=new String(read(f,44),StandardCharsets.US_ASCII);
            if(!raw.matches("[0-9a-f]{32}:[1-9][0-9]{0,9}"))throw new IOException("Invalid retained local registration.");
            return new LocalRegistration(raw.substring(0,32),Integer.parseInt(raw.substring(33)));
        }
    }
    static void registerAfterOccupiedReturn(Context context,String id,String frozen)throws Exception{
        synchronized(LocalWalkJournal.LOCK){
            File marker=localMarker(context);
            // An unfinished first AtomicFile temporary is not a published
            // marker. The still-present occupied marker and complete return
            // are authority to rebuild it, not authority to lose a prior base.
            if(!marker.exists()&&!new File(marker.getPath()+".bak").exists()&&new File(marker.getPath()+".new").exists())
                new AtomicFile(marker).delete();
            LocalRegistration previous=localRegistration(context);
            if(previous!=null&&previous.id.equals(id))return;
            if(previous!=null&&!NativeWalker.cleanLocalRegistration(context.getFilesDir().getAbsolutePath()))
                throw new IOException("A prior registration has outstanding rewards.");
            if(!NativeWalker.retainLocalSuccessor(context.getFilesDir().getAbsolutePath(),id,0,frozen))
                throw new IOException("Could not retain the empty walker profile. Original files kept.");
            LocalWalkJournal.atomic(localMarker(context),(id+":1").getBytes(StandardCharsets.US_ASCII));
        }
    }
    static RegisteredReturnJournal local(Context context,String raw)throws Exception{
        LocalRegistration r=localRegistration(context);
        if(r==null)throw new IOException("No retained local registration.");
        RegisteredReturnJournal journal=new RegisteredReturnJournal(context,false,r.id,r.sequence);
        journal.checkResult(raw);return journal;
    }
    static RegisteredReturnJournal currentLocal(Context context)throws Exception{
        LocalRegistration r=localRegistration(context);
        return r==null?null:new RegisteredReturnJournal(context,false,r.id,r.sequence);
    }
    static boolean localPending(Context context)throws Exception{
        RegisteredReturnJournal j=currentLocal(context);return j!=null&&j.phase().equals("returning");
    }
    static void recoverLocal(Context context)throws Exception{
        RegisteredReturnJournal j=currentLocal(context);
        if(j!=null&&j.phase().equals("complete"))j.advanceLocal(j.result());
    }
    void advanceLocal(String raw)throws Exception{
        synchronized(LocalWalkJournal.LOCK){
            LocalRegistration r=localRegistration(context);
            if(r==null||!id.equals(r.id))throw new IOException("Registered local walk changed.");
            if(r.sequence==sequence+1)return;
            if(r.sequence!=sequence||!committed(raw))throw new IOException("Registered local receipt not verified.");
            if(sequence==Integer.MAX_VALUE||!NativeWalker.retainLocalSuccessor(context.getFilesDir().getAbsolutePath(),id,sequence,raw))
                throw new IOException("Could not retain successor; retry transfer recovery.");
            LocalWalkJournal.atomic(localMarker(context),(id+":"+(sequence+1)).getBytes(StandardCharsets.US_ASCII));
        }
    }
    private static byte[] read(File path,int limit)throws Exception{
        if(path.length()>limit)throw new IOException("Private return file exceeds its limit.");
        byte[] data=new AtomicFile(path).readFully();
        if(data.length>limit)throw new IOException("Private return file exceeds its limit.");
        return data;
    }
    private static JSONObject json(File path,int limit)throws Exception{
        return new JSONObject(new String(read(path,limit),StandardCharsets.UTF_8));
    }
    private static byte[] verify(File path,String hash,int limit)throws Exception{
        byte[] bytes=read(path,limit);
        if(!LocalWalkJournal.hash(bytes).equals(hash))throw new IOException("Private registered return data failed verification.");
        return bytes;
    }
    private File file(String name){return new File(dir,name);}
    private JSONObject metadata()throws Exception{
        File path=file("journal.json");
        if(!path.exists()&&!new File(path.getPath()+".bak").exists())return null;
        JSONObject m=json(path,65536);
        if(m.getInt("schema")!=1||!id.equals(m.getString("id"))||sequence!=m.getInt("sequence")||
           !registration.getString("binding_hash").equals(m.getString("binding_hash"))||
           !(m.getString("phase").equals("returning")||m.getString("phase").equals("complete")))
            throw new IOException("Registered return journal is invalid.");
        return m;
    }
    String phase()throws Exception{
        synchronized(LocalWalkJournal.LOCK){JSONObject m=metadata();return m==null?"none":m.getString("phase");}
    }
    String result()throws Exception{
        synchronized(LocalWalkJournal.LOCK){
            JSONObject m=metadata();if(m==null)throw new IOException("No frozen registered result.");
            return new String(verify(file("result.json"),m.getString("result"),LocalWalkJournal.RESULT_LIMIT),StandardCharsets.UTF_8);
        }
    }
    private JSONObject checkResult(String raw)throws Exception{
        if(raw==null||raw.length()>LocalWalkJournal.RESULT_LIMIT)throw new IOException("Invalid registered reward payload.");
        JSONObject r=new JSONObject(raw);
        if(r.getInt("schema")!=2||!"empty_walk_result".equals(r.getString("kind"))||
           !id.equals(r.getString("walk_id"))||sequence!=r.getInt("empty_sequence")||
           !registration.getString("departed").equals(r.getString("departure_sha256")))
            throw new IOException("Return does not belong to this registered walk.");
        return r;
    }
    byte[] carryBinding()throws Exception{
        if(metadata()!=null)throw new IOException("Finish the pending registered return first.");
        return verify(new File(root,"binding.bin"),registration.getString("binding_hash"),187);
    }
    JSONObject checkCarry(String raw)throws Exception{
        JSONObject r=checkResult(raw);
        if(r.getBoolean("joined")||LocalWalkJournal.list(r,"captures",3).length!=0)
            throw new IOException("Return the wild Pokémon before starting another stroll.");
        return r;
    }
    private int draw(byte[] key,String domain,int index,int bound)throws Exception{
        byte[] input=LocalWalkJournal.join(domain.getBytes(StandardCharsets.US_ASCII),
            ByteBuffer.allocate(8).putInt(sequence).putInt(index).array());
        byte[] value=LocalWalkJournal.mac(key,input);
        return new java.math.BigInteger(1,value).mod(java.math.BigInteger.valueOf(bound)).intValue();
    }
    private LocalSaveFile target(Uri uri)throws Exception{return new LocalSaveFile(context.getContentResolver(),uri);}
    LocalWalkJournal.ReturnReview review(Uri uri,String raw)throws Exception{
        synchronized(LocalWalkJournal.LOCK){
            if(metadata()!=null)throw new IOException("This exact registered return must be resumed instead.");
            JSONObject r=checkResult(raw);
            int steps=r.getInt("total_steps"),watts=r.getInt("watts");
            boolean joined=r.getBoolean("joined");
            int[] items=LocalWalkJournal.list(r,"items",3),gifts=LocalWalkJournal.list(r,"friend_gifts",10),
                captures=LocalWalkJournal.list(r,"captures",3),nature=new int[3],summary=new int[8];
            byte[] key=LocalWalkJournal.unhex(registration.getString("key"));
            for(int i=0;i<captures.length;i++)nature[i]=draw(key,"OpenWalker/empty/nature/v1",i,24);
            int joinNature=draw(key,"OpenWalker/empty/nature/v1",3,24);
            int captureSeed=draw(key,"OpenWalker/empty/IV/v1",0,86400);
            Calendar now=Calendar.getInstance();
            byte[] before=target(uri).read();
            byte[] after=NativeSaveTransaction.stageEmptyReturnWithTrainer(before,
                verify(new File(root,"binding.bin"),registration.getString("binding_hash"),187),
                steps,watts,items,gifts,captures,joined,registration.getInt("seed"),nature,joinNature,captureSeed,
                now.get(Calendar.YEAR),now.get(Calendar.MONTH)+1,now.get(Calendar.DAY_OF_MONTH),summary,LocalWalkJournal.returnSupplement(r));
            JSONObject session=new JSONObject(new String(verify(new File(root,"session.json"),registration.getString("session_hash"),128*1024),StandardCharsets.UTF_8));
            return new LocalWalkJournal.ReturnReview(uri,id,new LocalImagePlan(before,after),summary,
                items,gifts,captures,steps,watts,session,sequence,joined,LocalWalkJournal.hash(raw.getBytes(StandardCharsets.UTF_8)));
        }
    }
    void commit(LocalWalkJournal.ReturnReview approved,String raw)throws Exception{
        synchronized(LocalWalkJournal.LOCK){
            checkResult(raw);
            String hash=LocalWalkJournal.hash(raw.getBytes(StandardCharsets.UTF_8));
            if(metadata()!=null){resume(raw);return;}
            if(approved==null||!approved.empty||approved.sequence!=sequence||!id.equals(approved.walkId)||
               !hash.equals(approved.resultHash))throw new IOException("Registered return has not been reviewed.");
            if(!Arrays.equals(approved.plan.before,target(approved.target).read()))
                throw new IOException("The save changed. Review the return again.");
            if(!dir.isDirectory()&&!dir.mkdirs())throw new IOException("Cannot create registered return journal.");
            String backup=new LocalBackupStore(context.getFilesDir()).create("return",id,approved.plan.before,
                LocalWalkJournal.backupOwner(approved.target,approved.plan.before));
            LocalWalkJournal.atomic(file("before.sav"),approved.plan.before);
            LocalWalkJournal.atomic(file("after.sav"),approved.plan.after);
            LocalWalkJournal.atomic(file("result.json"),raw.getBytes(StandardCharsets.UTF_8));
            JSONObject m=new JSONObject().put("schema",1).put("id",id).put("sequence",sequence)
                .put("phase","returning").put("result",hash).put("binding_hash",registration.getString("binding_hash"))
                .put("target",approved.target.toString()).put("backup",backup)
                .put("before",LocalWalkJournal.hash(approved.plan.before)).put("after",LocalWalkJournal.hash(approved.plan.after));
            LocalWalkJournal.atomic(file("journal.json"),m.toString().getBytes(StandardCharsets.UTF_8));
            resume(raw);
        }
    }
    boolean committed(String raw)throws Exception{
        synchronized(LocalWalkJournal.LOCK){
            JSONObject m=metadata();if(m==null||!"complete".equals(m.getString("phase")))return false;
            if(!result().equals(raw))throw new IOException("Registered result differs from its committed receipt.");
            // Durable completion and the verified private journal images
            // are the receipt; only pending publication needs the external
            // backup, which can now rotate out.
            verify(file("before.sav"),m.getString("before"),LocalImagePlan.SIZE);
            verify(file("after.sav"),m.getString("after"),LocalImagePlan.SIZE);
            if(!m.optBoolean("attempted")||m.optString("identity").isEmpty())
                throw new IOException("Registered commit evidence differs.");
            return true;
        }
    }
    void resume(String raw)throws Exception{
        synchronized(LocalWalkJournal.LOCK){
            checkResult(raw);
            JSONObject m=metadata();
            if(m==null||!result().equals(raw))throw new IOException("No matching frozen registered return.");
            if("complete".equals(m.getString("phase")))return;
            byte[] before=verify(file("before.sav"),m.getString("before"),LocalImagePlan.SIZE);
            byte[] after=verify(file("after.sav"),m.getString("after"),LocalImagePlan.SIZE);
            if(!Arrays.equals(before,new LocalBackupStore(context.getFilesDir()).read(m.getString("backup"))))
                throw new IOException("Verified return backup is missing.");
            LocalImagePlan plan=new LocalImagePlan(before,after);
            boolean attempted=m.optBoolean("attempted");
            String identity=m.optString("identity","");
            if(attempted&&identity.isEmpty())throw new IOException("Missing registered save identity.");
            target(Uri.parse(m.getString("target"))).commit(plan,attempted,attempted?identity:null,authorized->{
                m.put("identity",authorized).put("attempted",true);
                LocalWalkJournal.atomic(file("journal.json"),m.toString().getBytes(StandardCharsets.UTF_8));
            });
            m.put("phase","complete");
            LocalWalkJournal.atomic(file("journal.json"),m.toString().getBytes(StandardCharsets.UTF_8));
            new LocalBackupStore(context.getFilesDir()).release(m.getString("backup"));
        }
    }
}
