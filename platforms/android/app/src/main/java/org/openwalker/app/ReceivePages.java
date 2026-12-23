package org.openwalker.app;
import java.util.ArrayList;
import java.util.List;

final class ReceivePages {
    private ReceivePages(){}
    /** Wrap text without losing content, including long tokens such as IP addresses. */
    static List<String> paginate(String text,int rows){
        List<String> lines=new ArrayList<>();
        for(String line:text.split("\\n",-1)){
            String rest=line.trim();
            while(rest.length()>22){
                int count=rest.lastIndexOf(' ',22);
                if(count<=0)count=22;
                lines.add(rest.substring(0,count));
                rest=rest.substring(count).trim();
            }
            lines.add(rest);
        }
        List<String> result=new ArrayList<>();
        for(int i=0;i<lines.size();i+=rows){
            StringBuilder part=new StringBuilder();
            for(int j=i;j<Math.min(i+rows,lines.size());j++){
                if(j!=i)part.append('\n');
                part.append(lines.get(j));
            }
            result.add(part.toString());
        }
        return result;
    }
}
