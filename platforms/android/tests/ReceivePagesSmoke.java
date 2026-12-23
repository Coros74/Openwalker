package org.openwalker.app;
import java.util.List;
public final class ReceivePagesSmoke {
    public static void main(String[] args){
        List<String> pages=ReceivePages.paginate("Pikachu\nTrainer: Example\nRoute: Refreshing Field\nDiscard old pending rewards first?",2);
        if(pages.size()<3)throw new AssertionError("Review must not be clipped");
        String joined=String.join(" ",pages).replace('\n',' ');
        if(!joined.contains("Discard old pending rewards first?"))throw new AssertionError(joined);
        for(String page:pages){
            String[] rows=page.split("\\n");
            if(rows.length>2)throw new AssertionError(page);
            for(String row:rows)if(row.length()>22)throw new AssertionError(row);
        }
        String endpoint="192.168.255.255:45873";
        if(!String.join(" ",ReceivePages.paginate("Address:\n"+endpoint,2)).contains(endpoint))
            throw new AssertionError("Endpoint clipped");
        System.out.println("Walker receive review pages preserve all text.");
    }
}
