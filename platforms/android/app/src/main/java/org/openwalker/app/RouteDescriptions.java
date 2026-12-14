package org.openwalker.app;

import org.json.JSONObject;
import java.io.IOException;
import java.util.Collections;
import java.util.HashMap;
import java.util.Iterator;
import java.util.Map;

/** Optional host-only course text, keyed by course, not shared background ID. */
final class RouteDescriptions {
    static Map<Integer,String> read(JSONObject manifest)throws Exception{
        if(!manifest.has("descriptions"))return Collections.emptyMap();
        if(manifest.optInt("schema")!=1||!"hgss".equals(manifest.optString("catalog")))
            throw new IOException("Unsupported route description catalog.");
        JSONObject values=manifest.getJSONObject("descriptions");
        if(values.length()>27)throw new IOException("Too many HGSS descriptions.");
        Map<Integer,String> result=new HashMap<>();
        for(Iterator<String> keys=values.keys();keys.hasNext();){
            String key=keys.next();
            if(!key.matches("0|[1-9]|1[0-9]|2[0-6]"))throw new IOException("Invalid HGSS course description ID.");
            Object raw=values.get(key);
            if(!(raw instanceof String))throw new IOException("Invalid course description text.");
            String text=((String)raw).trim();
            if(text.isEmpty()||text.length()>240||text.codePoints().anyMatch(c->Character.isISOControl(c)||Character.getType(c)==Character.FORMAT))
                throw new IOException("Invalid course description length or characters.");
            result.put(Integer.parseInt(key),text);
        }
        return Collections.unmodifiableMap(result);
    }
    private RouteDescriptions(){}
}
