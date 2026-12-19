package org.openwalker.app;

import android.content.Context;
import android.net.Uri;
import android.util.AtomicFile;
import org.json.JSONArray;
import org.json.JSONObject;
import javax.crypto.Mac;
import javax.crypto.spec.SecretKeySpec;
import java.io.*;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.Arrays;
import java.util.Calendar;

/** Durable single local transfer. The game's save remains on the device.
 * Before every commit retain both verified native images and journal phase. */
final class LocalWalkJournal {
    private static final SecureRandom RANDOM=new SecureRandom();
    static final Object LOCK=new Object();
    private final Context context;
    private final AtomicFile journal;
    private final File root;
    private JSONObject record;
    private final boolean hosted;
    LocalWalkJournal(Context context)throws Exception{
        this(context,false);
    }
    LocalWalkJournal(Context context,boolean hosted)throws Exception{
        this.hosted=hosted;
        this.context=context.getApplicationContext();root=new File(context.getFilesDir(),hosted?"wifi-host-walks":"local-walks");
        journal=new AtomicFile(new File(context.getFilesDir(),hosted?"wifi-host.json":"local-walk.json"));
        synchronized(LOCK){reload();}
    }
    private void reload()throws Exception{
        record=null;
        // AtomicFile can retain recovery data after interruption.
        try{
            byte[] raw=journal.readFully();
            if(raw.length>262144)throw new IOException("Local walk journal is too large.");
            record=new JSONObject(new String(raw,StandardCharsets.UTF_8));
            validate();
        }catch(FileNotFoundException e){
            if(journal.getBaseFile().exists()||new File(journal.getBaseFile().getPath()+".bak").exists())throw e;
        }
    }
    String phase(){return record==null?"none":record.optString("phase");}
    String id(){return record==null?"":record.optString("id");}
    boolean pending(){return phase().equals("departing")||phase().equals("returning");}
    boolean walking(){return phase().equals("walking");}
    boolean recovering(){return hosted&&phase().equals("recovering");}
    boolean recovered(){return hosted&&phase().equals("complete")&&record.optBoolean("recovered");}
    private File dir(){return new File(root,id());}
    private File file(String name){return new File(dir(),name);}
    private static boolean hex(String s,int n){return s!=null&&s.matches("[0-9a-f]{"+n+"}");}
    private void validate()throws Exception{
        if(record.optInt("schema")!=1||!hex(id(),32)||!hex(record.optString("key"),64)||
            !hex(record.optString("departed"),64)||!hex(record.optString("original"),64)||
            !(pending()||walking()||recovering()||phase().equals("complete"))||record.optString("source").isEmpty())
            throw new IOException("Local walk journal is invalid. Original files have been kept.");
    }
    static void atomic(File file,byte[] bytes)throws IOException{
        AtomicFile store=new AtomicFile(file);
        FileOutputStream out=null;
        try{out=store.startWrite();out.write(bytes);out.getFD().sync();store.finishWrite(out);out=null;}
        finally{if(out!=null)store.failWrite(out);}
        if(!Arrays.equals(bytes,store.readFully()))throw new IOException("Unable to verify committed private data.");
    }
    private void persist()throws Exception{validate();atomic(journal.getBaseFile(),record.toString().getBytes(StandardCharsets.UTF_8));}
    private void write(String name,byte[] data)throws IOException{atomic(file(name),data);}
    private byte[] read(String name,int limit)throws Exception{
        File f=file(name);if(f.length()>limit)throw new IOException("Invalid private walk file.");
        byte[] data=new AtomicFile(f).readFully();if(data.length>limit)throw new IOException("Invalid private walk file.");return data;
    }
    static String hash(byte[] bytes)throws Exception{return hexBytes(MessageDigest.getInstance("SHA-256").digest(bytes));}
    static String hexBytes(byte[] data){
        StringBuilder s=new StringBuilder(data.length*2);
        for(byte b:data){int v=b&255;s.append(Character.forDigit(v>>>4,16)).append(Character.forDigit(v&15,16));}
        return s.toString();
    }
    static byte[] unhex(String s){
        byte[] b=new byte[s.length()/2];for(int i=0;i<b.length;i++)b[i]=(byte)Integer.parseInt(s.substring(2*i,2*i+2),16);return b;
    }
    private static byte[] random(int n){byte[] b=new byte[n];RANDOM.nextBytes(b);return b;}
    static byte[] mac(byte[] key,byte[] data)throws Exception{
        Mac m=Mac.getInstance("HmacSHA256");m.init(new SecretKeySpec(key,"HmacSHA256"));return m.doFinal(data);
    }
    static byte[] join(byte[]... chunks)throws IOException{
        ByteArrayOutputStream out=new ByteArrayOutputStream();for(byte[] c:chunks)out.write(c);return out.toByteArray();
    }
    static int seed(){
        Calendar now=Calendar.getInstance();
        return now.get(Calendar.HOUR_OF_DAY)*3600+now.get(Calendar.MINUTE)*60+now.get(Calendar.SECOND);
    }
    static JSONObject binding(String id,String departed)throws Exception{
        return new JSONObject().put("schema",1).put("walk_id",id).put("departure_sha256",departed);
    }
    static JSONObject saveTag(byte[] binding)throws Exception{
        if(binding.length!=187)throw new IOException("Invalid save registration binding.");
        byte[] domain="OpenWalker HGSS registration v1".getBytes(StandardCharsets.US_ASCII);
        return new JSONObject().put("schema",1).put("identity",hash(join(domain,Arrays.copyOf(binding,23))))
            .put("departure_counter",Integer.toUnsignedLong(ByteBuffer.wrap(binding,183,4)
                    .order(ByteOrder.LITTLE_ENDIAN).getInt()));
    }
    static final class Replacement {
        final String marker,raw,digest;
        final byte[] binding;
        final boolean discard;
        final String summary;
        Replacement(String marker,String raw,byte[] binding,boolean discard,JSONObject r)throws Exception{
            this.marker=marker;this.raw=raw;this.binding=binding;this.discard=discard;
            digest=hash(join(marker.getBytes(StandardCharsets.US_ASCII),binding,
                    raw.getBytes(StandardCharsets.UTF_8),new byte[]{(byte)(discard?1:0)}));
            summary=r.getInt("total_steps")+" steps, "+r.getInt("watts")+" Watts, "+
                    list(r,"items",3).length+" items, "+list(r,"friend_gifts",10).length+" gifts"+
                    (r.has("supplement")?", and trainer records.":".");
        }
    }
    Replacement reviewReplacement(byte[] selected)throws Exception{
        synchronized(LOCK){
            String dir=context.getFilesDir().getAbsolutePath();
            if(hosted||NativeWalker.cleanLocalRegistration(dir))return null;
            RegisteredReturnJournal.LocalRegistration marker=RegisteredReturnJournal.localRegistration(context);
            if(marker==null)throw new IOException("The registered walker state is unavailable.");
            String raw=NativeWalker.localReplacementResult(dir);
            if(raw==null)throw new IOException("Return the current Pokémon or finish the pending transfer first.");
            RegisteredReturnJournal old=new RegisteredReturnJournal(context,false,marker.id,marker.sequence);
            byte[] binding=old.carryBinding();
            int match=NativeSaveTransaction.compareRegisteredSave(binding,selected);
            if(match<0)throw new IOException("This copy of the save is too old for the pending rewards.");
            return new Replacement(marker.id+":"+marker.sequence,raw,binding,match!=0,old.checkCarry(raw));
        }
    }
    // Include the selected document so copied slots with identical
    // trainer metadata cannot prune each other's copies. A moved document
    // starts another rotation group rather than guessing that it is the same save.
    static String backupOwner(Uri uri,byte[] snapshot){
        try{
            JSONObject preview=new JSONObject(SavePreviewNative.previewHgssSave(snapshot));
            if(!preview.getBoolean("ok"))return null;
            JSONObject trainer=preview.getJSONObject("trainer");
            return hash(join(uri.toString().getBytes(StandardCharsets.UTF_8),new byte[]{0},
                new JSONArray().put(trainer.getString("game")).put(trainer.getString("name"))
                    .put(trainer.getInt("tid")).put(trainer.getInt("sid")).put(trainer.getInt("gender"))
                    .put(trainer.getInt("language")).toString().getBytes(StandardCharsets.UTF_8)));
        }catch(Exception e){return null;}
    }
    void begin(Uri source,byte[] snapshot,byte[][] prepared,JSONObject session,int seed,
               boolean uncapped,boolean friendship,boolean noSleep)throws Exception{
        begin(source,snapshot,prepared,session,seed,uncapped,friendship,noSleep,null);
    }
    void begin(Uri source,byte[] snapshot,byte[][] prepared,JSONObject session,int seed,
               boolean uncapped,boolean friendship,boolean noSleep,String approvedReplacement)throws Exception{
        synchronized(LOCK){reload();
        if(!phase().equals("none")&&!phase().equals("complete"))throw new IOException("A local Pokémon is already out.");
        archiveCompleted();
        Replacement replacement=reviewReplacement(prepared[1]);
        final boolean replaceRemote=!hosted&&WifiTestActivity.available()&&
            WifiWalkActivity.state(context)==WifiWalkActivity.REGISTERED;
        if(replaceRemote&&replacement!=null)throw new IOException("Conflicting registered walkers.");
        if(replacement!=null&&!replacement.digest.equals(approvedReplacement))
            throw new IOException("Review the current empty walk rewards before replacing this stroll.");
        if(replacement==null&&!replaceRemote&&approvedReplacement!=null)
            throw new IOException("The previous walk changed. Review the departure again.");
        String id=hexBytes(random(16)),key=hexBytes(random(32)),before=hash(snapshot),after=hash(prepared[0]);
        LocalImagePlan plan=new LocalImagePlan(snapshot,prepared[0]);
        session.put("transfer",binding(id,after));
        session.put("save_tag",saveTag(prepared[1]));
        if(noSleep)session.put("walk_rules",new JSONObject().put("schema",1).put("no_sleep",true));
        byte[] document=session.toString().getBytes(StandardCharsets.UTF_8);
        if(!NativeSaveTransaction.validSession(document))throw new IOException("The selected walk session is invalid.");
        LocalSaveFile src=new LocalSaveFile(context.getContentResolver(),source);
        if(!Arrays.equals(snapshot,src.read()))
            throw new IOException("Game save changed; reopen it before departing.");
        byte[] remoteCarry=null;
        if(replaceRemote){
            final String token=approvedReplacement==null?"":approvedReplacement;
            remoteCarry=WifiWalkActivity.nativeApproveLocalTarget(context.getFilesDir().getAbsolutePath(),
                session.toString(),token);
            if(remoteCarry==null)throw new IOException("Review the wireless walk rewards before starting this stroll.");
        }
        // The independent dated backup is automatic and verified before we
        // even publish a pending journal, much less write the source.
        String backup=new LocalBackupStore(context.getFilesDir()).create("stroll",id,snapshot,backupOwner(source,snapshot));
        File destination=new File(root,id);
        if(!destination.mkdirs())throw new IOException("Unable to create local walk storage.");
        record=new JSONObject().put("schema",1).put("id",id).put("key",key).put("phase","departing")
                .put("source",source.toString()).put("backup_file",backup).put("original",before)
                .put("departed",after).put("seed",seed).put("uncapped",uncapped).put("friendship",friendship);
        write("departure-before.sav",snapshot);write("departure-after.sav",plan.after);
        write("binding.bin",prepared[1]);write("session.json",document);
        record.put("binding_hash",hash(prepared[1])).put("session_hash",hash(document));
        if(replaceRemote){
            record.put("replace_remote",true);
            if(remoteCarry.length!=0){
                write("remote-carry.bin",remoteCarry);
                record.put("remote_carry",hash(remoteCarry));
            }
        }
        if(replacement!=null){
            record.put("supersedes",replacement.marker).put("discard_previous",replacement.discard);
            if(!replacement.discard){
                byte[] rewards=replacement.raw.getBytes(StandardCharsets.UTF_8);
                write("carry-binding.bin",replacement.binding);write("carry-result.json",rewards);
                record.put("carry_binding",hash(replacement.binding)).put("carry_result",hash(rewards));
            }
        }
        persist();
        if(!hosted)resume();
        }
    }
    private byte[] verified(String name,String expected,int limit)throws Exception{
        byte[] data=read(name,limit);
        if(!hex(expected,64)||!hash(data).equals(expected))throw new IOException("Private walk data failed integrity verification.");
        return data;
    }
    private byte[] bindingBytes()throws Exception{return verified("binding.bin",record.getString("binding_hash"),187);}
    String departedHash()throws Exception{return record.getString("departed");}
    boolean verifyHostedDeparture()throws Exception{
        synchronized(LOCK){
            reload();
            if(!hosted||!walking())return false;
            byte[] expected=verified("departure-after.sav",departedHash(),LocalImagePlan.SIZE);
            return source().verifyImage(expected,record.getString("departure_identity"));
        }
    }
    boolean cancelled(){return record!=null&&record.optBoolean("cancelled");}
    byte[] session()throws Exception{return verified("session.json",record.getString("session_hash"),128*1024);}
    // Immutable root registration evidence. Archive only after verified
    // publication of the occupied return; the singleton may later point
    // at a different stroll. No raw save data enters a network message.
    private void archiveCompleted()throws Exception{
        if(!phase().equals("complete")||cancelled()||recovered())return;
        bindingBytes();session();
        verified("return-before.sav",record.getString("return_before"),LocalImagePlan.SIZE);
        verified("return-after.sav",record.getString("return_after"),LocalImagePlan.SIZE);
        File dst=file("registered.json");
        byte[] data=record.toString().getBytes(StandardCharsets.UTF_8);
        if(dst.exists()){
            byte[] saved=new AtomicFile(dst).readFully();
            JSONObject old=new JSONObject(new String(saved,StandardCharsets.UTF_8));
            for(String field:new String[]{"id","key","departed","binding_hash","session_hash","return_before","return_after","seed","original","return_target"})
                if(!String.valueOf(old.opt(field)).equals(String.valueOf(record.opt(field))))throw new IOException("Retained registration differs.");
            if(!"complete".equals(old.getString("phase"))||old.optBoolean("cancelled"))
                throw new IOException("Retained registration is not committed.");
            data=saved;
        }else atomic(dst,data);
        File check=file("registered.sha256");
        byte[] digest=hash(data).getBytes(StandardCharsets.US_ASCII);
        if(check.exists()){
            if(!Arrays.equals(digest,new AtomicFile(check).readFully()))throw new IOException("Retained registration checksum differs.");
        }else atomic(check,digest);
    }
    void ensureRegistration(String rootId)throws Exception{
        synchronized(LOCK){reload();if(id().equals(rootId))archiveCompleted();}
    }
    private LocalSaveFile source()throws Exception{return new LocalSaveFile(context.getContentResolver(),Uri.parse(record.getString("source")));}
    private LocalSaveFile saveAt(Uri uri)throws Exception{return new LocalSaveFile(context.getContentResolver(),uri);}
    void resume()throws Exception{
        synchronized(LOCK){reload();
        if(!pending())throw new IOException("No pending local transaction.");
        bindingBytes();session();
        boolean departure=phase().equals("departing");
        String prefix=departure?"departure":"return";
        byte[] before=verified(prefix+"-before.sav",record.getString(departure?"original":"return_before"),LocalImagePlan.SIZE);
        byte[] after=verified(prefix+"-after.sav",record.getString(departure?"departed":"return_after"),LocalImagePlan.SIZE);
        // Existing older journals have an external backup URI. Use their
        // verified private before-image to migrate one automatically too.
        String backupKey=departure?"backup_file":"return_backup_file";
        LocalBackupStore backups=new LocalBackupStore(context.getFilesDir());
        boolean valid=false;
        try{valid=Arrays.equals(before,backups.read(record.optString(backupKey)));}
        catch(Exception ignored){}
        Uri targetUri=Uri.parse(departure?record.getString("source"):
            record.optString("return_target",record.getString("source")));
        if(!valid){
            record.put(backupKey,backups.create(departure?"stroll":"return",id(),before,backupOwner(targetUri,before)));
            persist();
        }
        boolean attempted=record.optBoolean(prefix+"_attempted");
        // Older pending journals always returned to the departure source.
        LocalSaveFile target=saveAt(targetUri);
        LocalImagePlan plan=new LocalImagePlan(before,after);
        if(hosted){
            String identity=record.optString(prefix+"_identity","");
            if(attempted&&identity.isEmpty())throw new IOException("Missing recorded save document identity.");
            target.commit(plan,attempted,attempted?identity:null,verifiedIdentity->{
                record.put(prefix+"_identity",verifiedIdentity).put(prefix+"_attempted",true);persist();
            });
        }else{
            record.put(prefix+"_attempted",true);persist();
            target.commit(plan,attempted);
        }
        record.put("phase",departure?"walking":"complete");persist();
        if(!departure){
            archiveCompleted();
            backups.release(record.optString("backup_file"));
            backups.release(record.optString(backupKey));
        }
        }
    }
    // Host-only escape hatch. Start from the current save, not the departure
    // backup: unrelated game progress remains intact. No rewards are applied.
    void recoverHosted(Uri targetUri)throws Exception{
        synchronized(LOCK){reload();
            if(!hosted||!walking())throw new IOException("This stroll is not available for recovery.");
            byte[] binding=bindingBytes();session();
            byte[] before=saveAt(targetUri).read();
            byte[] after=NativeSaveTransaction.recover(before,binding);
            new LocalImagePlan(before,after); // validate the publication plan before creating intent
            String backup=new LocalBackupStore(context.getFilesDir()).create(
                "return",id(),before,backupOwner(targetUri,before));
            write("recovery-before.sav",before);write("recovery-after.sav",after);
            record.put("recovery_before",hash(before)).put("recovery_after",hash(after))
                .put("recovery_target",targetUri.toString()).put("recovery_backup",backup)
                .put("phase","recovering");
            persist();
            resumeHostedRecovery();
        }
    }
    void resumeHostedRecovery()throws Exception{
        synchronized(LOCK){reload();
            if(!recovering())throw new IOException("No interrupted recovery to resume.");
            byte[] binding=bindingBytes();session();
            byte[] before=verified("recovery-before.sav",record.getString("recovery_before"),LocalImagePlan.SIZE);
            byte[] after=verified("recovery-after.sav",record.getString("recovery_after"),LocalImagePlan.SIZE);
            if(!Arrays.equals(after,NativeSaveTransaction.recover(before,binding)))
                throw new IOException("The recovery plan does not match this stroll.");
            String backup=record.getString("recovery_backup");
            LocalBackupStore backups=new LocalBackupStore(context.getFilesDir());
            if(!Arrays.equals(before,backups.read(backup)))
                throw new IOException("The recovery backup cannot be verified. Keep the save and recovery journal intact.");
            LocalSaveFile target=saveAt(Uri.parse(record.getString("recovery_target")));
            boolean attempted=record.optBoolean("recovery_attempted");
            String identity=record.optString("recovery_identity");
            if(attempted&&identity.isEmpty())throw new IOException("Missing recorded recovery save identity.");
            target.commit(new LocalImagePlan(before,after),attempted,attempted?identity:null,verifiedIdentity->{
                record.put("recovery_identity",verifiedIdentity).put("recovery_attempted",true);persist();
            });
            record.put("phase","complete").put("recovered",true);
            persist();
            backups.release(record.optString("backup_file"));backups.release(backup);
        }
    }
    // Abort only a departure that provably never modified the selected save.
    // Partial or already committed writes must be resumed instead.
    void cancelUnwrittenDeparture()throws Exception{
        synchronized(LOCK){
            reload();
            if(!phase().equals("departing"))throw new IOException("No unwritten departure to cancel.");
            byte[] original=verified("departure-before.sav",record.getString("original"),LocalImagePlan.SIZE);
            if(!Arrays.equals(original,source().read()))
                throw new IOException("The source is no longer the untouched original. Resume the pending transaction.");
            record.put("phase","complete").put("cancelled",true);persist();
            new LocalBackupStore(context.getFilesDir()).release(record.optString("backup_file"));
        }
    }
    private void checkResult(JSONObject result)throws Exception{
        if(!walking()||result.getInt("schema")!=1||!"walk_result".equals(result.getString("kind"))||
            !id().equals(result.getString("walk_id"))||!record.getString("departed").equals(result.getString("departure_sha256")))
            throw new IOException("Return result does not match the active local walk.");
    }
    static final int RESULT_LIMIT=18432;
    static byte[] returnSupplement(JSONObject data)throws Exception{
        if(!data.has("supplement"))return null;
        String hex=data.getString("supplement");
        if(hex.length()>16384||(hex.length()&1)!=0||!hex.matches("[0-9a-f]+"))
            throw new IOException("Invalid optional return data.");
        return unhex(hex);
    }
    static int[] list(JSONObject data,String name,int cap)throws Exception{
        JSONArray a=data.getJSONArray(name);if(a.length()>cap)throw new IOException("Walk inventory exceeds its limit.");
        int[] out=new int[a.length()];for(int i=0;i<a.length();i++)out[i]=a.getInt(i);return out;
    }
    /** In-memory preview only. Dropping this review leaves the walk and save untouched. */
    static final class ReturnReview {
        final Uri target;
        final int watts, walkWatts, steps, levelsGained, oldLevel, newLevel, xpGained;
        final int[] items, gifts, captures, captureIndexes;
        final String companionName;
        final String[] captureNames, itemNames, giftNames;
        final String walkId;
        final LocalImagePlan plan;
        final boolean empty,joined;
        final int sequence;
        final String resultHash;
        String frozenResult;
        private ReturnReview(Uri target,String walkId,LocalImagePlan plan,int[] summary,
                             int[] items,int[] gifts,int[] indexes,int steps,int walkWatts,JSONObject session)throws Exception{
            this(target,walkId,plan,summary,items,gifts,indexes,steps,walkWatts,session,0,false,"");
        }
        ReturnReview(Uri target,String walkId,LocalImagePlan plan,int[] summary,
                     int[] items,int[] gifts,int[] indexes,int steps,int walkWatts,JSONObject session,
                     int sequence,boolean joined,String resultHash)throws Exception{
            this.target=target;this.walkId=walkId;this.plan=plan;this.sequence=sequence;
            this.empty=sequence>0;this.joined=joined;this.resultHash=resultHash;
            this.watts=summary[0];this.oldLevel=summary[1];this.newLevel=summary[2];this.xpGained=summary[6];
            this.levelsGained=newLevel-oldLevel;this.items=items;this.gifts=gifts;
            this.steps=steps;this.walkWatts=walkWatts;
            int count=indexes.length+(joined?1:0);this.captures=new int[count];
            for(int i=0;i<count;i++)this.captures[i]=summary[i==3?7:3+i];
            this.captureIndexes=Arrays.copyOf(indexes,count);
            if(joined)this.captureIndexes[count-1]=2;
            JSONArray encounters=session.getJSONArray("encounters");
            this.companionName=empty?(joined?encounters.getJSONObject(2).getString("name"):"Empty walker"):
                session.getJSONObject("companion").getString("name");
            this.captureNames=new String[count];
            for(int i=0;i<count;i++)captureNames[i]=encounters.getJSONObject(captureIndexes[i]).getString("name");
            if(joined)captureNames[count-1]+=" (joined on stroll)";
            JSONArray routeItems=session.getJSONObject("route").getJSONArray("items");
            this.itemNames=rewardNames(routeItems,items);this.giftNames=rewardNames(routeItems,gifts);
        }
        private static String[] rewardNames(JSONArray catalog,int[] ids)throws Exception{
            String[] names=new String[ids.length];
            for(int i=0;i<ids.length;i++){
                names[i]="Item #"+ids[i];
                for(int j=0;j<catalog.length();j++){
                    JSONObject item=catalog.getJSONObject(j);
                    if(item.getInt("id")==ids[i]){names[i]=item.getString("name");break;}
                }
            }
            return names;
        }
    }
    ReturnReview reviewReturn(Uri target,String json)throws Exception{
        synchronized(LOCK){reload();
        if(json==null||json.length()>RESULT_LIMIT)throw new IOException("Invalid walk reward payload.");
        JSONObject result=new JSONObject(json);checkResult(result);byte[] key=unhex(record.getString("key"));
        int[] captures=list(result,"captures",3),nature=new int[3];
        for(int i=0;i<captures.length;i++){
            byte[] entropy=mac(key,join("pwx-capture-nature-v1".getBytes(StandardCharsets.US_ASCII),new byte[]{(byte)i,(byte)captures[i]}));
            nature[i]=new java.math.BigInteger(1,entropy).mod(java.math.BigInteger.valueOf(24)).intValue();
        }
        int steps=result.getInt("total_steps");if(steps<0||steps>9999999)throw new IOException("Invalid walk step count.");
        int rolls=-1;
        if(record.getBoolean("friendship")){
            byte[] stream=mac(key,join("OpenWalker/HGSS/walking-friendship/v1\0".getBytes(StandardCharsets.US_ASCII),
                                      unhex(id()),unhex(record.getString("departed"))));
            rolls=0;
            for(int i=0;i<steps/128;i++)if((mac(stream,ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(i).array())[0]&1)==0)rolls++;
        }
        Calendar now=Calendar.getInstance();
        int[] items=list(result,"items",3),gifts=list(result,"friend_gifts",10),summary=new int[7];
        byte[] before=saveAt(target).read();
        int walkWatts=result.getInt("watts");
        int year=now.get(Calendar.YEAR),month=now.get(Calendar.MONTH)+1,day=now.get(Calendar.DAY_OF_MONTH);
        byte[] after;
        byte[] supplement=returnSupplement(result);
        if(record.has("remote_carry")){
            supplement=verified("remote-carry.bin",record.getString("remote_carry"),8192);
            supplement=NativeSaveTransaction.attachPortableTrainerCards(supplement,returnSupplement(result));
            if(supplement==null)throw new IOException("Could not verify carried rewards.");
        }
        boolean portable=supplement!=null&&supplement.length>=4&&supplement[0]=='H'&&
            supplement[1]=='G'&&supplement[2]=='C'&&supplement[3]=='1';
        JSONObject selected=new JSONObject(new String(session(),StandardCharsets.UTF_8));
        if(portable){
            byte[] activeBinding=bindingBytes();
            String expected=saveTag(activeBinding).getString("identity");
            JSONObject tag=selected.optJSONObject("save_tag");
            if((!hosted&&!record.has("remote_carry"))||record.has("carry_result")||tag==null||!expected.equals(tag.optString("identity")))
                throw new IOException("The carried rewards do not match this transfer.");
            after=NativeSaveTransaction.stagePortableReturn(before,activeBinding,steps,walkWatts,
                items,gifts,captures,record.getBoolean("uncapped"),rolls,record.getInt("seed"),nature,
                year,month,day,summary,supplement,expected);
        }else if(record.has("carry_result")){
            JSONObject previous=new JSONObject(new String(verified("carry-result.json",
                record.getString("carry_result"),RESULT_LIMIT),StandardCharsets.UTF_8));
            byte[] binding=verified("carry-binding.bin",record.getString("carry_binding"),187);
            after=NativeSaveTransaction.stageReturnWithCarry(before,bindingBytes(),steps,walkWatts,
                items,gifts,captures,record.getBoolean("uncapped"),rolls,record.getInt("seed"),nature,
                year,month,day,summary,returnSupplement(result),binding,
                previous.getInt("total_steps"),previous.getInt("watts"),list(previous,"items",3),
                list(previous,"friend_gifts",10),returnSupplement(previous));
            walkWatts=Math.addExact(walkWatts,previous.getInt("watts"));
        }else{
            after=NativeSaveTransaction.stageReturnWithTrainer(before,bindingBytes(),steps,walkWatts,
                items,gifts,captures,record.getBoolean("uncapped"),rolls,record.getInt("seed"),nature,
                year,month,day,summary,returnSupplement(result));
        }
        ReturnReview review=new ReturnReview(target,id(),new LocalImagePlan(before,after),summary,items,gifts,captures,steps,walkWatts,selected);
        review.frozenResult=json;return review;
        }
    }
    void commitReturn(ReturnReview review)throws Exception{
        synchronized(LOCK){reload();
        if(review==null||review.empty||!walking()||!id().equals(review.walkId))
            throw new IOException("Return review does not match the active local walk.");
        byte[] before=review.plan.before,after=review.plan.after;
        if(!Arrays.equals(before,saveAt(review.target).read()))
            throw new IOException("The selected save changed. Close the emulator and review the return again.");
        String backup=new LocalBackupStore(context.getFilesDir()).create("return",id(),before,backupOwner(review.target,before));
        write("return-before.sav",before);write("return-after.sav",after);
        record.put("return_target",review.target.toString()).put("return_backup_file",backup)
              .put("return_before",hash(before)).put("return_after",hash(after)).put("return_result",review.frozenResult).put("phase","returning");persist();
        resume();
        }
    }
    // Marker controls native profile selection, separate from the old demo.
    // It is only published after a verified departure receipt.
    void activateMarker()throws Exception{
        synchronized(LOCK){reload();
        if(hosted)throw new IllegalStateException("Wireless host cannot activate this device as walker.");
        if(!walking())throw new IOException("Local departure not committed.");
        session();bindingBytes();
        if(record.has("supersedes")){
            String expected=record.getString("supersedes");
            File archived=file("superseded-marker");
            RegisteredReturnJournal.LocalRegistration existing=RegisteredReturnJournal.localRegistration(context);
            if(existing!=null){
                String current=existing.id+":"+existing.sequence;
                if(!current.equals(expected))throw new IOException("Previous registration changed; original files kept.");
                atomic(archived,current.getBytes(StandardCharsets.US_ASCII));
            }else if(!Arrays.equals(new AtomicFile(archived).readFully(),expected.getBytes(StandardCharsets.US_ASCII))){
                throw new IOException("Previous registration archive is unavailable.");
            }
            // Publish active ownership before retiring the old marker. If
            // interrupted, activation is retried with the same journal.
            atomic(new File(context.getFilesDir(),"active-local-walk"),id().getBytes(StandardCharsets.US_ASCII));
            File old=RegisteredReturnJournal.localMarker(context);
            new AtomicFile(old).delete();
            if(old.exists()||new File(old.getPath()+".bak").exists()||new File(old.getPath()+".new").exists())
                throw new IOException("Could not retire the previous registration. Resume activation.");
        }else atomic(new File(context.getFilesDir(),"active-local-walk"),id().getBytes(StandardCharsets.US_ASCII));
        if(record.optBoolean("replace_remote")&&
           !WifiWalkActivity.nativeFinishLocalTarget(context.getFilesDir().getAbsolutePath(),
               new String(session(),StandardCharsets.UTF_8)))
            throw new IOException("Could not archive the previous wireless registration. Resume activation.");
        }
    }
    void clearMarker()throws Exception{
        synchronized(LOCK){reload();
        if(!phase().equals("complete"))throw new IllegalStateException("Return not verified.");
        File marker=new File(context.getFilesDir(),"active-local-walk");
        AtomicFile active=new AtomicFile(marker);
        if(!marker.exists()&&!new File(marker.getPath()+".bak").exists()&&!new File(marker.getPath()+".new").exists())return;
        String current=new String(active.readFully(),StandardCharsets.US_ASCII);
        if(!id().equals(current))throw new IOException("The active marker belongs to another walk.");
        if(!cancelled()&&!NativeWalker.hasRemoteRegistration(context.getFilesDir().getAbsolutePath())){
            archiveCompleted();
            RegisteredReturnJournal.registerAfterOccupiedReturn(context,id(),record.optString("return_result",""));
        }
        active.delete();
        }
    }
}
