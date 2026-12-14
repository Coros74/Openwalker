package org.openwalker.app;
import org.json.JSONObject;
import java.io.IOException;
public final class RouteDescriptionsSmoke {
    private static void check(boolean x){if(!x)throw new AssertionError("route descriptions");}
    public static void main(String[] args)throws Exception{
        JSONObject old=new JSONObject().put("schema",1).put("catalog","hgss");
        check(RouteDescriptions.read(old).isEmpty());
        JSONObject newer=new JSONObject(old.toString()).put("descriptions",
           new JSONObject().put("0","A peaceful Pokémon meadow.").put("8","A wide field in another region."));
        check(RouteDescriptions.read(newer).get(0).contains("Pokémon"));
        check(!RouteDescriptions.read(newer).get(8).equals(RouteDescriptions.read(newer).get(0)));
        try{newer.getJSONObject("descriptions").put("27","wrong");RouteDescriptions.read(newer);throw new AssertionError("bad key accepted");}
        catch(IOException expected){}
        System.out.println("Optional course text, shared-background independence and older packs passed.");
    }
}
