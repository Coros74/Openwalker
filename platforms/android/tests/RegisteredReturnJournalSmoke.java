package org.openwalker.app;
import android.content.Context;
import android.net.Uri;
import java.nio.file.*;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import org.json.*;

public final class RegisteredReturnJournalSmoke {
    static void check(boolean ok,String what){if(!ok)throw new AssertionError(what);}
    static String result(String id,String digest,int seq,int steps,boolean joined)throws Exception{
        JSONObject out=new JSONObject().put("schema",seq==0?1:2).put("kind",seq==0?"walk_result":"empty_walk_result")
            .put("walk_id",id).put("departure_sha256",digest).put("total_steps",steps).put("watts",10)
            .put("items",new JSONArray().put(17)).put("friend_gifts",new JSONArray()).put("captures",joined?new JSONArray().put(0).put(1).put(2):new JSONArray());
        if(seq>0)out.put("empty_sequence",seq).put("joined",joined);
        return out.toString();
    }
    public static void main(String[] args)throws Exception{
        Path root=Path.of(args[0]),original=Path.of(args[1]),copy=root.resolve("host-copy.sav");
        Files.createDirectories(root);byte[] raw=Files.readAllBytes(original);Files.write(copy,raw);
        Context ctx=new Context(root.toFile());Uri target=Uri.parse(copy.toString());
        byte[][] staged=NativeSaveTransaction.depart(raw,18,30,0,1234);
        LocalWalkJournal host=new LocalWalkJournal(ctx,true);
        host.begin(target,raw,staged,new JSONObject(new String(staged[2],StandardCharsets.UTF_8)),1234,false,false,false);
        host.resume();check(host.verifyHostedDeparture(),"verified hosted departure");
        String id=host.id(),digest=host.departedHash();
        String initial=result(id,digest,0,100,false);
        host.commitReturn(host.reviewReturn(target,initial));host.ensureRegistration(id);
        check(host.phase().equals("complete"),"original return committed and archived");
        byte[] originalReturn=Files.readAllBytes(copy);
        String first=result(id,digest,1,200,false);
        RegisteredReturnJournal j=new RegisteredReturnJournal(ctx,true,id,1);
        LocalWalkJournal.ReturnReview review=j.review(target,first);
        check(review.empty&&!review.joined&&review.xpGained==0&&review.captures.length==0,"review empty rewards");
        check(Arrays.equals(originalReturn,Files.readAllBytes(copy)),"review read-only");
        LocalSaveFile.failAfterBodies=true;
        try{j.commit(review,first);throw new AssertionError("interruption expected");}catch(java.io.IOException expected){}
        j=new RegisteredReturnJournal(ctx,true,id,1);
        check(j.phase().equals("returning")&&!j.committed(first),"interrupted commit not a receipt");
        try{j.resume(result(id,digest,1,201,false));throw new AssertionError("altered result accepted");}catch(java.io.IOException expected){}
        j.resume(first);check(j.committed(first),"exact retry committed");
        byte[] firstReturn=Files.readAllBytes(copy);
        JSONObject finished=new JSONObject(Files.readString(root.resolve("wifi-host-walks").resolve(id)
            .resolve("empty-return-1").resolve("journal.json")));
        LocalBackupStore store=new LocalBackupStore(root.toFile());
        String owner=LocalWalkJournal.backupOwner(target,firstReturn);
        check(owner!=null,"registered backup ownership established");
        Thread.sleep(2);
        for(int n=0;n<11;n++){
            String rotated=store.create("return",String.format(java.util.Locale.ROOT,"%032x",n),firstReturn,owner);
            store.release(rotated);
        }
        check(!Files.exists(root.resolve("backup").resolve(finished.getString("backup"))),
            "committed registered backup aged out");
        check(j.committed(first),"archived registered receipt remains valid after backup rotation");
        // Overwrite only the host singleton with another cancelled departure.
        // The completed root registration must independently remain usable.
        Path other=root.resolve("other.sav");Files.write(other,raw);
        byte[][] next=NativeSaveTransaction.depart(raw,18,30,0,1235);
        host.begin(Uri.parse(other.toString()),raw,next,new JSONObject(new String(next[2],StandardCharsets.UTF_8)),1235,false,false,false);
        host.cancelUnwrittenDeparture();
        check(!host.id().equals(id),"host singleton changed");
        String second=result(id,digest,2,300,true);
        RegisteredReturnJournal k=new RegisteredReturnJournal(ctx,true,id,2);
        LocalWalkJournal.ReturnReview joined=k.review(target,second);
        check(joined.joined&&joined.captures.length==4&&joined.xpGained==0,"joined Pokemon separate from three catches");
        k.commit(joined,second);check(k.committed(second),"second registered return committed");
        byte[] finalSave=Files.readAllBytes(copy);
        j.resume(first);check(Arrays.equals(finalSave,Files.readAllBytes(copy)),"old receipt doesn't overwrite later progress");
        check(!Arrays.equals(firstReturn,finalSave)&&Arrays.equals(raw,Files.readAllBytes(original))&&
              Arrays.equals(raw,Files.readAllBytes(other)),"original and cancelled source unchanged");
        // Exercise the actual local journal, profile JNI and marker bridge,
        // including the recovery path following a frozen empty return.
        Path device=root.resolve("local-device"),localSave=root.resolve("local-copy.sav");
        Files.createDirectories(device);Files.write(localSave,raw);
        Context localContext=new Context(device.toFile());Uri localUri=Uri.parse(localSave.toString());
        byte[][] localStage=NativeSaveTransaction.depart(raw,18,30,0,1234);
        LocalWalkJournal local=new LocalWalkJournal(localContext);
        local.begin(localUri,raw,localStage,new JSONObject(new String(localStage[2],StandardCharsets.UTF_8)),1234,false,false,true);
        local.activateMarker();
        check(NativeWalker.init(device.toString())==null&&NativeWalker.activeWalk(),"local active profile");
        check(NativeWalker.resetCounter()&&NativeWalker.sample(100)&&NativeWalker.sample(300),"local walking checkpoint");
        String occupied=NativeWalker.localReturnResult();local.commitReturn(local.reviewReturn(localUri,occupied));
        check(NativeWalker.finishLocalWalk(local.id()),"settled local runtime released");
        local.clearMarker();
        check(NativeWalker.init(device.toString())==null&&NativeWalker.cleanRegistered()&&NativeWalker.noSleep(),"local return automatically retains registered route");
        check(NativeWalker.resetCounter()&&NativeWalker.sample(400)&&NativeWalker.sample(600),"registered local tracking");
        String localEmpty=NativeWalker.localReturnResult();
        RegisteredReturnJournal localReturn=RegisteredReturnJournal.local(localContext,localEmpty);
        LocalWalkJournal.ReturnReview localReview=localReturn.review(localUri,localEmpty);
        LocalSaveFile.failAfterBodies=true;
        try{localReturn.commit(localReview,localEmpty);throw new AssertionError("interrupt expected");}catch(java.io.IOException expected){}
        check(RegisteredReturnJournal.localPending(localContext),"frozen local return surfaced for recovery");
        localReturn=RegisteredReturnJournal.currentLocal(localContext);
        localReturn.resume(localReturn.result());
        // Deliberately omit marker transition to model power loss after commit.
        RegisteredReturnJournal.recoverLocal(localContext);
        check(NativeWalker.init(device.toString())==null&&NativeWalker.cleanRegistered()&&
              !RegisteredReturnJournal.localPending(localContext),"startup advances verified local receipt");
        check(new JSONObject(NativeWalker.localReturnResult()).getInt("empty_sequence")==2,"new local result identity after recovery");
        check(NativeWalker.resetCounter()&&NativeWalker.sample(700)&&NativeWalker.sample(900),"previous rewards before next companion");
        byte[] beforeNext=Files.readAllBytes(localSave);
        byte[][] nextLocal=NativeSaveTransaction.depart(beforeNext,18,30,0,1235);
        LocalWalkJournal.Replacement carry=local.reviewReplacement(nextLocal[1]);
        check(carry!=null&&!carry.discard&&carry.summary.contains("10 Watts"),"review shared save carryover");
        try{
            local.begin(localUri,beforeNext,nextLocal,new JSONObject(new String(nextLocal[2],StandardCharsets.UTF_8)),1235,false,false,true);
            throw new AssertionError("explicit review required");
        }catch(java.io.IOException expected){}
        check(Arrays.equals(beforeNext,Files.readAllBytes(localSave)),"unapproved departure leaves save unchanged");
        local.begin(localUri,beforeNext,nextLocal,new JSONObject(new String(nextLocal[2],StandardCharsets.UTF_8)),1235,false,false,true,carry.digest);
        // Republish activation as startup would after a crash. Neither the
        // new owner nor the predecessor's reward escrow may be lost.
        local=new LocalWalkJournal(localContext);
        local.activateMarker();local.activateMarker();
        check(RegisteredReturnJournal.localRegistration(localContext)==null,"old marker retired after activation");
        check(NativeWalker.init(device.toString())==null&&NativeWalker.activeWalk(),"next companion starts active");
        check(NativeWalker.resetCounter()&&NativeWalker.sample(1000)&&NativeWalker.sample(1060),"next walk tracks fresh steps");
        String secondOccupied=NativeWalker.localReturnResult();
        LocalWalkJournal.ReturnReview combined=local.reviewReturn(localUri,secondOccupied);
        check(combined.xpGained==60&&combined.watts==13,"parked steps do not increase the next companion's XP");
        local.commitReturn(combined);
        check(NativeWalker.finishLocalWalk(local.id()),"second occupied return completed");
        local.clearMarker();
        check(NativeWalker.init(device.toString())==null&&NativeWalker.cleanRegistered(),"combined return credited once");
        check(Arrays.equals(raw,Files.readAllBytes(original)),"independent fixture remains intact");
        // A hosted recall uses the current matching save, not a complete
        // rollback, and its intent survives loss of the completion callback.
        Path recallDevice=root.resolve("lost-device"),recallSave=root.resolve("lost-save.sav");
        Files.createDirectories(recallDevice);Files.write(recallSave,raw);
        Context recallContext=new Context(recallDevice.toFile());Uri recallUri=Uri.parse(recallSave.toString());
        LocalWalkJournal recall=new LocalWalkJournal(recallContext,true);
        recall.begin(recallUri,raw,staged,new JSONObject(new String(staged[2],StandardCharsets.UTF_8)),1234,false,false,false);
        recall.resume();String lostId=recall.id(),lostHash=recall.departedHash();
        byte[] changed=Files.readAllBytes(recallSave);changed[0x3fff0]=0x5a;
        Path moved=recallSave.resolveSibling("lost-save-moved.sav");Files.move(recallSave,moved);
        Files.write(moved,changed);Uri movedUri=Uri.parse(moved.toString());
        try{recall.recoverHosted(target);throw new AssertionError("wrong/mismatched active record accepted");}
        catch(IllegalArgumentException expected){}
        LocalSaveFile.failAfterImage=true;
        try{recall.recoverHosted(movedUri);throw new AssertionError("recall interruption expected");}
        catch(java.io.IOException expected){}
        recall=new LocalWalkJournal(recallContext,true);
        check(recall.recovering()&&!recall.recovered(),"incomplete hosted recall remains recoverable");
        recall.resumeHostedRecovery();
        check(recall.recovered()&&!recall.walking(),"completion retires hosted walk");
        byte[] recovered=Files.readAllBytes(moved);
        check(Arrays.equals(recovered,NativeSaveTransaction.recover(changed,staged[1]))&&recovered[0x3fff0]==0x5a,
            "original returns exactly and unrelated current bytes remain intact");
        try{recall.reviewReturn(movedUri,result(lostId,lostHash,0,500,false));throw new AssertionError("late return accepted");}
        catch(java.io.IOException expected){}
        byte[][] newDeparture=NativeSaveTransaction.depart(recovered,18,30,0,1235);
        recall.begin(movedUri,recovered,newDeparture,new JSONObject(new String(newDeparture[2],StandardCharsets.UTF_8)),1235,false,false,false);
        check(!recall.id().equals(lostId),"recovered walk permits a new departure without registering a returned walker");
        System.out.println("Android registered journal: archive, exact interrupted retry, four catches and old receipt replay passed.");
    }
}
