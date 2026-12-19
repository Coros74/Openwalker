package org.openwalker.app;

import android.content.Context;
import android.net.Uri;
import java.io.IOException;
import org.json.JSONObject;

/** Authenticated game-side wireless transactions. All instance operations are worker-only. */
final class WifiHost implements AutoCloseable {
    private static native long create(WifiHost owner,String root,boolean returning,String id,byte[] session);
    private static native void destroy(long handle);
    private static native String[] poll(long handle,long now);
    private static native void begin(long handle,int ip,int mask,int broadcast,long now);
    private static native void beginBle(long handle,BleGatt adapter,long now);
    private static native void dial(long handle,String endpoint,long now);
    private static native void approve(long handle,long now,boolean cancel);
    private static native boolean receiptStored(String root,String id);
    private static native boolean markFreshDraft(String root,String id);
    private static native boolean isUnexposedDraft(String root,String id);
    private static native boolean cancellationStored(String root,String id);
    private static native boolean mayRecoverCommitted(String root,String id,String departureHash);
    private static WifiHost active; // one host worker can own persistent native state at a time
    private final Context context;
    private final boolean returning;
    private long handle;
    private Uri target;
    private LocalWalkJournal.ReturnReview review;
    private String callbackError;
    WifiHost(Context context,boolean returning){
        this.context=context.getApplicationContext();this.returning=returning;
    }
    static boolean needsReturnTarget(Context context){
        try{
            LocalWalkJournal journal=new LocalWalkJournal(context,true);
            return journal.recovered()||(!journal.phase().equals("complete")&&!journal.phase().equals("returning"));
        }
        catch(Exception e){return true;}
    }
    static boolean pending(Context context){
        try{
            LocalWalkJournal j=new LocalWalkJournal(context,true);
            if(j.phase().equals("none"))return false;
            if(j.recovered())return false;
            if(j.pending()||j.walking()||j.recovering()||!WifiTestActivity.available())return true;
            final String root=context.getFilesDir().getAbsolutePath();
            return j.cancelled()?!cancellationStored(root,j.id()):!receiptStored(root,j.id());
        }catch(Exception e){return true;}
    }
    private static boolean writable(Context context,Uri uri){
        if(uri==null)return false;
        for(android.content.UriPermission p:context.getContentResolver().getPersistedUriPermissions())
            if(uri.equals(p.getUri())&&p.isReadPermission()&&p.isWritePermission())return true;
        return false;
    }
    static synchronized void stage(Context context,Uri source,byte[] snapshot,byte[][] prepared,JSONObject session,
                      int seed,boolean uncapped,boolean friendship,boolean noSleep)throws Exception{
        if(active!=null)throw new IOException("Close the current wireless transfer first.");
        if(!WifiTestActivity.available())throw new IOException("Wireless transfer support is not enabled.");
        if(!writable(context,source))throw new IOException("Choose a writable local save.");
        LocalWalkJournal local=new LocalWalkJournal(context);
        int wifi=WifiWalkActivity.state(context);
        if(local.pending()||local.walking()||RegisteredReturnJournal.localPending(context)||
           (wifi!=WifiWalkActivity.IDLE&&wifi!=WifiWalkActivity.REGISTERED)||pending(context))
            throw new IOException("Finish the current walk before sending another Pokémon.");
        LocalWalkJournal journal=new LocalWalkJournal(context,true);
        journal.begin(source,snapshot,prepared,session,seed,uncapped,friendship,noSleep);
        if(!markFreshDraft(context.getFilesDir().getAbsolutePath(),journal.id()))
            throw new IOException("Cannot mark this draft. Reopen Send to recover it.");
    }
    static synchronized boolean canCancelUnusedDraft(Context context){
        if(active!=null||!WifiTestActivity.available())return false;
        try{
            LocalWalkJournal j=new LocalWalkJournal(context,true);
            return j.phase().equals("departing")&&isUnexposedDraft(context.getFilesDir().getAbsolutePath(),j.id());
        }catch(Exception e){return false;}
    }
    static synchronized void cancelUnusedDraft(Context context)throws Exception{
        if(!canCancelUnusedDraft(context))throw new IOException("This departure may have reached the walker. Reconnect to cancel it.");
        new LocalWalkJournal(context,true).cancelUnwrittenDeparture();
    }
    private static boolean mayRecoverCommitted(Context context,LocalWalkJournal j)throws Exception{
        return mayRecoverCommitted(context.getFilesDir().getAbsolutePath(),j.id(),j.departedHash());
    }
    static synchronized boolean canRecoverLostWalker(Context context){
        if(active!=null||!WifiTestActivity.available())return false;
        try{
            LocalWalkJournal j=new LocalWalkJournal(context,true);
            return (j.walking()||j.recovering())&&mayRecoverCommitted(context,j);
        }catch(Exception e){return false;}
    }
    static synchronized void recoverLostWalker(Context context,Uri target)throws Exception{
        if(active!=null||!WifiTestActivity.available())throw new IOException("Close the wireless transfer before recovering.");
        LocalWalkJournal j=new LocalWalkJournal(context,true);
        if((!j.walking()&&!j.recovering())||!mayRecoverCommitted(context,j))
            throw new IOException("The departure cannot be recovered, or a return was already authorized.");
        if(j.recovering()){
            if(target!=null)throw new IOException("Resume recovery using the previously selected save.");
            j.resumeHostedRecovery();
        }else{
            if(!writable(context,target))throw new IOException("Choose a writable matching game save.");
            j.recoverHosted(target);
        }
    }
    void selectReturnTarget(Uri uri){target=uri;}
    private void prepare()throws Exception{
        close();callbackError=null;review=null;
        synchronized(WifiHost.class){
        if(active!=null)throw new IOException("Another wireless save transfer is open.");
        LocalWalkJournal journal=new LocalWalkJournal(context,true);
        if(journal.recovering())throw new IOException("Finish the interrupted Pokémon recovery first.");
        if(!returning&&journal.recovered())throw new IOException("This stroll was recovered and cannot be sent again.");
        if(!returning&&journal.cancelled()&&isUnexposedDraft(context.getFilesDir().getAbsolutePath(),journal.id()))
            throw new IOException("This unused departure was cancelled.");
        if(!returning&&journal.phase().equals("none"))throw new IOException("Choose a Pokémon from your save first.");
        // Even after completion, Receive can resend an old verified receipt.
        if(returning&&journal.phase().equals("none"))throw new IOException("No Pokémon has been sent from this device.");
        if(returning&&!writable(context,target)&&!journal.phase().equals("complete")&&!journal.phase().equals("returning"))
            throw new IOException("Select the writable game save.");
            handle=create(this,context.getFilesDir().getAbsolutePath(),returning,journal.id(),returning?null:journal.session());
            if(handle==0)throw new IOException("Cannot open wireless transfer state.");
            active=this;
        }
    }
    void start(int ip,int mask,int broadcast,long now)throws Exception{
        prepare();begin(handle,ip,mask,broadcast,now);
    }
    void startBle(BleGatt adapter,long now)throws Exception{
        prepare();beginBle(handle,adapter,now);
    }
    String[] tick(long now){
        if(handle==0)return new String[]{"9","Wireless transfer is not running.","","",""};
        String[] state=poll(handle,now);
        if(state!=null&&state[0].equals("9")&&callbackError!=null)state[1]=callbackError;
        return state;
    }
    void connect(String endpoint,long now){if(handle!=0)dial(handle,endpoint,now);}
    void approve(long now){if(handle!=0)approve(handle,now,false);}
    void cancelDeparture(long now){if(handle!=0&&!returning)approve(handle,now,true);}
    @Override public void close(){
        synchronized(WifiHost.class){
            if(handle!=0){destroy(handle);handle=0;}
            if(active==this)active=null;
        }
    }

    // Callbacks run on the same worker as poll/approve. Never put a provider
    // URI or native save image into network state.
    private boolean publishDeparture(String id,String digest){
        try{
            LocalWalkJournal j=new LocalWalkJournal(context,true);
            if(!id.equals(j.id())||!digest.equals(j.departedHash()))return false;
            if(j.phase().equals("departing"))j.resume();
            if(j.verifyHostedDeparture())return true;
            callbackError="The departure save changed; the walking Pokémon was not activated.";
            return false;
        }catch(Exception e){callbackError="Departure not verified: "+e.getMessage();return false;}
    }
    private boolean discardDeparture(String id){
        try{
            LocalWalkJournal j=new LocalWalkJournal(context,true);
            if(!id.equals(j.id()))return false;
            if(j.phase().equals("departing"))j.cancelUnwrittenDeparture();
            return j.cancelled();
        }catch(Exception e){callbackError="Could not verify cancellation: "+e.getMessage();return false;}
    }
    private String reviewReturn(String id,String digest,String results){
        try{
            JSONObject payload=new JSONObject(results);
            if(payload.getInt("schema")==2){
                if(!id.equals(payload.getString("walk_id"))||!digest.equals(payload.getString("departure_sha256")))return null;
                RegisteredReturnJournal registered=new RegisteredReturnJournal(context,true,id,payload.getInt("empty_sequence"));
                if(!registered.phase().equals("none")){
                    if(!registered.result().equals(results))throw new IOException("Frozen registered results differ.");
                    return "Finish the previously confirmed registered return.";
                }
                if(target==null)throw new IOException("Select your writable game save.");
                review=registered.review(target,results);
                return review.companionName+"\nSteps: "+review.steps+" · Watts: "+review.watts+
                    "\nCaught / joined: "+String.join(", ",review.captureNames)+
                    "\nItems: "+String.join(", ",review.itemNames)+"\nGifts: "+String.join(", ",review.giftNames);
            }
            LocalWalkJournal j=new LocalWalkJournal(context,true);
            if(!id.equals(j.id())||!digest.equals(j.departedHash())||j.cancelled()||j.recovered()||j.recovering()){
                if(id.equals(j.id())&&j.recovered())callbackError="This Pokémon was recovered. The old stroll cannot be returned.";
                return null;
            }
            if(j.phase().equals("returning")||j.phase().equals("complete"))return "Finish the previously confirmed return.";
            if(target==null)throw new IOException("Select your writable game save.");
            review=j.reviewReturn(target,results);
            return review.companionName+"\nEXP: "+review.xpGained+" · Levels: "+review.levelsGained+
                "\nWatts: "+review.watts+"\nCaught: "+String.join(", ",review.captureNames)+
                "\nItems: "+String.join(", ",review.itemNames)+"\nGifts: "+String.join(", ",review.giftNames);
        }catch(Exception e){callbackError="Return not verified: "+e.getMessage();return null;}
    }
    private boolean publishReturn(String id){
        try{
            LocalWalkJournal j=new LocalWalkJournal(context,true);
            if(!id.equals(j.id())||j.cancelled()||j.recovered()||j.recovering())return false;
            if(j.phase().equals("returning"))j.resume();
            else if(j.walking()&&review!=null)j.commitReturn(review);
            LocalWalkJournal complete=new LocalWalkJournal(context,true);
            if(!complete.phase().equals("complete"))return false;
            complete.ensureRegistration(id);
            return true;
        }catch(Exception e){callbackError="Return not verified: "+e.getMessage();return false;}
    }
    private boolean publishEmptyReturn(String id,String results){
        try{
            JSONObject payload=new JSONObject(results);
            RegisteredReturnJournal registered=new RegisteredReturnJournal(context,true,id,payload.getInt("empty_sequence"));
            if(registered.phase().equals("none"))registered.commit(review,results);
            else registered.resume(results);
            return registered.committed(results);
        }catch(Exception e){callbackError="Registered return not verified: "+e.getMessage();return false;}
    }
}
