package org.openwalker.app;

import java.nio.file.Files;
import java.nio.file.Path;
import org.json.JSONObject;

/** Run the actual native parser through the same selection model used by the UI. */
public final class SavePickerModelSmoke {
    static void check(boolean yes,String why){if(!yes)throw new AssertionError(why);}
    public static void main(String[] args) throws Exception{
        byte[] normal=Files.readAllBytes(Path.of(args[0]));
        byte[] unchanged=normal.clone();
        String json=SavePreviewNative.previewHgssSave(normal);
        SavePickerModel preview=new SavePickerModel(json);
        check(preview.count==2&&preview.firstOccupiedBox()==17,"opens box containing the selectable Pokémon");
        check(preview.mon(0,0)==null&&!preview.selectable(0,0),"empty slots cannot depart");
        check(preview.mon(0,1).getBoolean("egg")&&!preview.selectable(0,1),"authentic eggs are visible but cannot depart");
        check(preview.selectable(17,29)&&preview.mon(17,29).getInt("species")==25,"last slot maps to the actual Pokémon");
        check(preview.mon(17,29).getString("name").equals("PIKA")&&
              preview.mon(17,29).getString("species_name").equals("Pikachu"),"nickname and species are distinct picker labels");
        check(preview.route(0)!=null&&preview.route(1)!=null&&preview.route(22)!=null&&preview.route(2)==null,
              "only save-unlocked routes are selectable");
        check(java.util.Arrays.equals(normal,unchanged),"preview and selections never modify save bytes");
        SavePickerModel outgoing=new SavePickerModel(SavePreviewNative.previewHgssSave(Files.readAllBytes(Path.of(args[1]))));
        check(outgoing.outgoing&&outgoing.invalidCount==1&&outgoing.corrupt[0][0],
              "coherent outgoing save and corrupt slot surfaced");
        check(!outgoing.selectable(17,29)&&!outgoing.selectable(0,1),"outgoing native walk blocks another departure");
        JSONObject noRoutes=new JSONObject(json);
        noRoutes.getJSONObject("walker").put("unlocked_routes",new org.json.JSONArray());
        SavePickerModel locked=new SavePickerModel(noRoutes.toString());
        check(!locked.selectable(17,29)&&locked.unlocked.isEmpty(),"no unlocked routes blocks departure");
        JSONObject duplicate=new JSONObject(json);
        duplicate.getJSONArray("pokemon").put(duplicate.getJSONArray("pokemon").getJSONObject(0));
        boolean rejected=false;
        try{new SavePickerModel(duplicate.toString());}catch(Exception expected){rejected=true;}
        check(rejected,"duplicate box locations rejected");
        System.out.println("Native save picker selection, unlocked routes and read-only safety smoke passed");
    }
}
