package org.openwalker.app;

import org.json.JSONArray;
import org.json.JSONObject;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

/** Immutable read-only view model. Save bytes never reach a UI control or the walker. */
final class SavePickerModel {
    static final int BOXES=18,SLOTS=30;
    final JSONObject trainer,walker;
    final JSONObject[][] pokemon=new JSONObject[BOXES][SLOTS];
    final boolean[][] corrupt=new boolean[BOXES][SLOTS];
    final List<JSONObject> unlocked=new ArrayList<>();
    final boolean outgoing;
    final int count,invalidCount;

    SavePickerModel(String json) throws Exception{
        JSONObject root=new JSONObject(json);
        if(!root.optBoolean("ok"))throw new IOException(root.optString("error","Unable to read save."));
        trainer=root.getJSONObject("trainer");
        walker=root.getJSONObject("walker");
        outgoing=walker.optBoolean("native_companion_present")||walker.optInt("state")==2;
        JSONArray mons=root.getJSONArray("pokemon");
        if(mons.length()>BOXES*SLOTS)throw new IOException("Invalid Pokémon list.");
        for(int i=0;i<mons.length();i++){
            JSONObject mon=mons.getJSONObject(i);
            int box=mon.getInt("box")-1,slot=mon.getInt("slot")-1;
            if(!valid(box,slot)||pokemon[box][slot]!=null)throw new IOException("Invalid PC box location.");
            pokemon[box][slot]=mon;
        }
        count=mons.length();
        JSONArray invalid=root.getJSONArray("invalid_slots");
        if(invalid.length()>BOXES*SLOTS-count)throw new IOException("Invalid PC box slots.");
        for(int i=0;i<invalid.length();i++){
            JSONObject bad=invalid.getJSONObject(i);
            int box=bad.getInt("box")-1,slot=bad.getInt("slot")-1;
            if(!valid(box,slot)||pokemon[box][slot]!=null||corrupt[box][slot])
                throw new IOException("Invalid corrupt PC box location.");
            corrupt[box][slot]=true;
        }
        invalidCount=invalid.length();
        boolean[] mask=new boolean[27],seen=new boolean[27];
        JSONArray ids=walker.getJSONArray("unlocked_routes");
        for(int i=0;i<ids.length();i++){
            int id=ids.getInt(i);if(id<0||id>=27)throw new IOException("Invalid course unlock.");
            mask[id]=true;
        }
        JSONArray routes=root.getJSONArray("routes");
        for(int i=0;i<routes.length();i++){
            JSONObject route=routes.getJSONObject(i);
            int id=route.getInt("id");
            if(id<0||id>=27||seen[id])throw new IOException("Invalid course list.");
            seen[id]=true;
            if(mask[id])unlocked.add(route);
        }
    }

    private static boolean valid(int box,int slot){return box>=0&&box<BOXES&&slot>=0&&slot<SLOTS;}
    JSONObject mon(int box,int slot){return valid(box,slot)?pokemon[box][slot]:null;}
    boolean selectable(int box,int slot) {
        JSONObject mon=mon(box,slot);
        return !outgoing&&mon!=null&&!mon.optBoolean("egg")&&!unlocked.isEmpty();
    }
    JSONObject route(int id) {
        for(JSONObject route:unlocked)if(route.optInt("id",-1)==id)return route;
        return null;
    }
    int firstOccupiedBox(){
        for(int b=0;b<BOXES;b++)for(int s=0;s<SLOTS;s++)if(selectable(b,s))return b;
        for(int b=0;b<BOXES;b++)for(int s=0;s<SLOTS;s++)if(pokemon[b][s]!=null)return b;
        return 0;
    }
}
