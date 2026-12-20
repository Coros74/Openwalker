package org.openwalker.app;

import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.Arrays;
import org.json.JSONObject;

/** Exercise real native session activation, profile restart and return from a disposable fixture. */
public final class NativeLocalWalkSmoke {
    private static final String ID="0123456789abcdef0123456789abcdef";
    static void check(boolean value){if(!value)throw new AssertionError("local walk lifecycle");}
    static String hex(byte[] bytes){
        StringBuilder s=new StringBuilder();for(byte b:bytes)s.append(String.format("%02x",b&255));return s.toString();
    }
    static int[] list(JSONObject data,String field)throws Exception{
        org.json.JSONArray list=data.getJSONArray(field);int[] values=new int[list.length()];
        for(int i=0;i<values.length;i++)values[i]=list.getInt(i);return values;
    }
    public static void main(String[] args)throws Exception{
        Path root=Path.of(args[0]),folder=root.resolve("local-walks").resolve(ID);
        if(args[1].equals("depart")){
            byte[] source=Files.readAllBytes(Path.of(args[2]));
            // A preexisting demo must not contaminate a real local profile.
            check(NativeWalker.init(root.toString())==null&&!NativeWalker.activeWalk());
            check(NativeWalker.sample(100)&&NativeWalker.sample(200));
            byte[][] stage=NativeSaveTransaction.depart(source,18,30,0,1234);
            check(stage.length==3&&stage[0].length==0x80000&&stage[1].length==187);
            LocalImagePlan departurePlan=new LocalImagePlan(source,stage[0]);check(departurePlan.target==0);
            JSONObject departed=new JSONObject(SavePreviewNative.previewHgssSave(stage[0]));
            check(departed.getJSONObject("walker").getBoolean("native_companion_present"));
            JSONObject session=new JSONObject(new String(stage[2],StandardCharsets.UTF_8));
            check(session.getJSONObject("companion").getInt("species")==25);
            // Pin known frame pairs, then verify exact selected art after process restart.
            session.getJSONObject("companion").put("art",new JSONObject().put("small",new org.json.JSONArray()
                .put("1"+".".repeat(767)).put("3"+".".repeat(767))));
            session.getJSONArray("encounters").getJSONObject(0).put("art",new JSONObject().put("small",new org.json.JSONArray()
                .put("2"+".".repeat(767)).put("1"+".".repeat(767))));
            String digest=hex(MessageDigest.getInstance("SHA-256").digest(stage[0]));
            session.put("transfer",new JSONObject().put("schema",1).put("walk_id",ID).put("departure_sha256",digest));
            byte[] document=session.toString().getBytes(StandardCharsets.UTF_8);
            check(NativeSaveTransaction.validSession(document));
            Files.createDirectories(folder);
            Files.write(folder.resolve("session.json"),document);
            Files.write(folder.resolve("binding.bin"),stage[1]);Files.write(folder.resolve("departed.sav"),stage[0]);
            Files.write(root.resolve("active-local-walk"),ID.getBytes(StandardCharsets.US_ASCII));
            check(NativeWalker.init(root.toString())==null&&NativeWalker.activeWalk());
            JSONObject zero=new JSONObject(NativeWalker.localReturnResult());
            check(ID.equals(zero.getString("walk_id"))&&zero.getInt("total_steps")==0);
            check(NativeWalker.resetCounter()&&NativeWalker.sample(1000)&&NativeWalker.sample(1080));
            check(new JSONObject(NativeWalker.localReturnResult()).getInt("total_steps")==80);
            check(Files.exists(folder.resolve("walker.session.json")));
        }else if(args[1].equals("sticky")||args[1].equals("sticky-again")){
            // This JVM is a new process. A UI launch may save first.
            check(NativeWalker.init(root.toString())==null&&NativeWalker.activeWalk());
            check(NativeWalker.trackingProfile()!=null&&NativeWalker.save());
            boolean again=args[1].equals("sticky-again");
            check(new JSONObject(NativeWalker.localReturnResult()).getInt("total_steps")== (again?140:80));
            check(NativeWalker.sample(1140)&&NativeWalker.sample(1140));
            check(new JSONObject(NativeWalker.localReturnResult()).getInt("total_steps")==140);
            if(again){
                // An explicit new start must not count a gap; lower counter
                // totals also rebase instead of yielding a huge delta.
                check(NativeWalker.resetCounter()&&NativeWalker.sample(1400)&&NativeWalker.sample(3));
                check(new JSONObject(NativeWalker.localReturnResult()).getInt("total_steps")==140);
                check(NativeWalker.sample(5));
                check(new JSONObject(NativeWalker.localReturnResult()).getInt("total_steps")==142);
            }
        }else if(args[1].equals("return")){
            check(NativeWalker.launchWalker(root.toString())&&NativeWalker.activeWalk());
            check(NativeWalker.press(1)&&NativeWalker.press(1)&&NativeWalker.press(2)&&NativeWalker.press(1)&&NativeWalker.press(1));
            check(NativeWalker.returnDestination()==1);
            // Journal art is derived from the live immutable session and
            // native themed icon renderer, without changing walk rewards.
            for(int kind=0;kind<4;kind++)for(int frame=0;frame<2;frame++){
                int[] art=NativeWalker.journalArt(kind,0,frame);
                check(art!=null&&art.length==32*24&&Arrays.stream(art).anyMatch(p->p!=0));
            }
            check(NativeWalker.journalArt(0,0,0)[0]==0xffa5b094&&NativeWalker.journalArt(0,0,1)[0]==0xff273027);
            check(NativeWalker.journalArt(1,0,0)[0]==0xff606f58&&NativeWalker.journalArt(1,0,0)[1]==0);
            check(NativeWalker.journalArt(1,3,0)==null&&NativeWalker.journalArt(0,0,2)==null);
            JSONObject result=new JSONObject(NativeWalker.localReturnResult());
            check(ID.equals(result.getString("walk_id"))&&result.getInt("total_steps")==80&&result.getInt("watts")==4);
            byte[] dep=Files.readAllBytes(folder.resolve("departed.sav")),binding=Files.readAllBytes(folder.resolve("binding.bin"));
            int[] summary=new int[7];
            byte[] ret=NativeSaveTransaction.stageReturn(dep,binding,result.getInt("total_steps"),result.getInt("watts"),
                list(result,"items"),list(result,"friend_gifts"),list(result,"captures"),false,-1,1234,new int[]{0,0,0},2026,12,14,summary);
            // Short walks still award partial experience even without a level-up.
            check(summary[0]==4&&summary[1]==25&&summary[2]==25&&summary[3]==0&&summary[6]==80);
            LocalImagePlan returnPlan=new LocalImagePlan(dep,ret);check(returnPlan.target==0x40000);
            JSONObject preview=new JSONObject(SavePreviewNative.previewHgssSave(ret));
            check(!preview.getJSONObject("walker").getBoolean("native_companion_present"));
            check(preview.getJSONObject("walker").getInt("steps")==123536);
            int[] emptySummary=new int[8];
            byte[] emptyReturned=NativeSaveTransaction.stageEmptyReturn(ret,binding,200,10,new int[]{17},new int[0],new int[0],
                false,1234,new int[3],0,177,2026,12,14,emptySummary);
            check(emptySummary[0]==10&&emptySummary[1]==0&&emptySummary[2]==0&&emptySummary[6]==0);
            byte[] joinedReturned=NativeSaveTransaction.stageEmptyReturn(emptyReturned,binding,300,15,new int[0],new int[0],
                new int[]{0,1,2},true,1234,new int[]{1,3,5},9,178,2026,12,14,emptySummary);
            check(emptySummary[3]>0&&emptySummary[4]>0&&emptySummary[5]>0&&emptySummary[7]>0&&emptySummary[6]==0);
            JSONObject joinedPreview=new JSONObject(SavePreviewNative.previewHgssSave(joinedReturned));
            check(joinedPreview.getJSONArray("pokemon").length()==6);
            try{NativeSaveTransaction.stageEmptyReturn(dep,binding,100,1,new int[0],new int[0],new int[0],
                    false,1234,new int[3],0,177,2026,12,14,emptySummary);
                throw new AssertionError("occupied save accepted for empty return");}
            catch(IllegalArgumentException expected){}
            try{NativeSaveTransaction.recover(ret,binding);throw new AssertionError("duplicate recovery accepted");}
            catch(IllegalArgumentException expected){}
            byte[] captured=NativeSaveTransaction.stageReturn(dep.clone(),binding,4000,9,new int[]{17,17},new int[]{149},
                new int[]{0,1,2},true,10,1234,new int[]{5,9,17},2026,12,14,summary);
            check(summary[0]==9&&summary[2]>summary[1]&&summary[3]>0&&summary[4]>0&&summary[5]>0&&summary[6]==4000);
            NativeSaveTransaction.stageReturn(dep,binding,4000,0,new int[0],new int[0],new int[0],
                false,-1,1234,new int[]{0,0,0},2026,12,14,summary);
            // Authentic mode credits only enough experience to reach the next level.
            check(summary[1]==25&&summary[2]==26&&summary[6]==1951);
            check(Arrays.equals(dep,Files.readAllBytes(folder.resolve("departed.sav"))));
            JSONObject capturedPreview=new JSONObject(SavePreviewNative.previewHgssSave(captured));
            check(capturedPreview.getJSONArray("pokemon").length()==5);
            byte[] again=NativeSaveTransaction.recover(dep,binding);
            check(!new JSONObject(SavePreviewNative.previewHgssSave(again)).getJSONObject("walker").getBoolean("native_companion_present"));
            String occupiedResult=NativeWalker.localReturnResult();
            check(NativeWalker.finishLocalWalk(ID));
            check(NativeWalker.retainLocalSuccessor(root.toString(),ID,0,occupiedResult));
            Files.writeString(root.resolve("registered-local-walk"),ID+":1",StandardCharsets.US_ASCII);
            Files.delete(root.resolve("active-local-walk"));
            check(!NativeWalker.launchWalker(root.toString())&&NativeWalker.activeWalk()&&NativeWalker.registeredWalk());
            check(NativeWalker.cleanRegistered()&&NativeWalker.cleanLocalRegistration(root.toString()));
            check(NativeWalker.resetCounter()&&NativeWalker.sample(1100)&&NativeWalker.sample(1300));
            String emptyResult=NativeWalker.localReturnResult();
            JSONObject emptyInfo=new JSONObject(emptyResult);
            check(emptyInfo.getInt("empty_sequence")==1&&emptyInfo.getInt("total_steps")==200&&!emptyInfo.getBoolean("joined"));
            check(!NativeWalker.cleanRegistered()&&!NativeWalker.cleanLocalRegistration(root.toString()));
            check(!NativeWalker.retainLocalSuccessor(root.toString(),ID,1,emptyResult+" "));
            check(NativeWalker.retainLocalSuccessor(root.toString(),ID,1,emptyResult));
            Files.writeString(root.resolve("registered-local-walk"),ID+":2",StandardCharsets.US_ASCII);
            check(NativeWalker.init(root.toString())==null&&NativeWalker.cleanRegistered());
            check(new JSONObject(NativeWalker.localReturnResult()).getInt("empty_sequence")==2);
            check(Files.exists(folder.resolve("walker.session.json"))); // retain audit and backup
        }else throw new AssertionError("unexpected mode");
        System.out.println("Native local "+args[1]+" fixture passed.");
    }
}
