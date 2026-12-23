package org.openwalker.app;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Rect;
import android.os.Build;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import java.util.ArrayList;
import java.util.List;

/** Read-only, three-button presentation of the same authenticated receive flow.
 * Detailed transport/reward messages are paged, not clipped. */
final class ReceiveLcd {
    static final class Choice {
        final String label;
        final Runnable run;
        Choice(String label,Runnable run){this.label=label;this.run=run;}
    }
    private final Activity activity;
    private final Runnable back;
    private Display display;
    private final Runnable invalidate;
    private List<String> pages=new ArrayList<>();
    private List<Choice> actions=new ArrayList<>(), choices=new ArrayList<>();
    private String digits="",phase="";
    private int page,selected;

    ReceiveLcd(Activity activity,Runnable back){
        this.activity=activity;this.back=back;this.invalidate=()->{draw(display.pixels);display.bitmap.setPixels(display.pixels,0,96,0,0,96,64);display.setContentDescription(description());display.invalidate();};
        LinearLayout layout=new LinearLayout(activity);
        layout.setOrientation(LinearLayout.VERTICAL);
        int padding=dp(8);
        layout.setPadding(padding,padding,padding,padding);
        layout.setOnApplyWindowInsetsListener((view,insets)->{
            if(Build.VERSION.SDK_INT>=30){
                android.graphics.Insets safe=insets.getInsets(android.view.WindowInsets.Type.systemBars()|
                    android.view.WindowInsets.Type.displayCutout());
                view.setPadding(safe.left+padding,safe.top+padding,safe.right+padding,safe.bottom+padding);
            }
            return insets;
        });
        display=new Display();
        layout.addView(display,new LinearLayout.LayoutParams(-1,0,1f));
        LinearLayout keys=new LinearLayout(activity);
        keys.setGravity(Gravity.CENTER_VERTICAL);
        WalkerCaseStyle style=WalkerCaseStyle.fromId(activity.getSharedPreferences("walker-options",Activity.MODE_PRIVATE).getString("case_style",null));
        WalkerCase walkerCase=new WalkerCase(layout,keys,style);
        for(int id=0;id<3;id++){
            final int key=id;
            Button button=new Button(activity);
            button.setText(id==0?"◀":id==2?"▶":"");
            button.setContentDescription(id==0?"Left":id==2?"Right":"Confirm");
            walkerCase.styleKey(button,id==1);
            LinearLayout.LayoutParams size=new LinearLayout.LayoutParams(0,dp(id==1?72:48),1);
            size.setMargins(dp(3),dp(3),dp(3),dp(3));
            keys.addView(button,size);button.setOnClickListener(v->press(key));
        }
        layout.addView(keys);
        activity.setContentView(layout);layout.requestApplyInsets();
        if(Build.VERSION.SDK_INT<35){
            activity.getWindow().setStatusBarColor(style.upper);
            activity.getWindow().setNavigationBarColor(WalkerCase.LOWER);
        }
        if(Build.VERSION.SDK_INT>=30&&activity.getWindow().getInsetsController()!=null)
            activity.getWindow().getInsetsController().setSystemBarsAppearance(0,android.view.WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS);
        else activity.getWindow().getDecorView().setSystemUiVisibility(activity.getWindow().getDecorView().getSystemUiVisibility()&~View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR);
    }

    ReceiveLcd(Activity activity,Runnable back,Runnable invalidate){
        this.activity=activity;this.back=back;this.invalidate=invalidate;
    }
    void show(String phase,String text,String digits,List<Choice> options){
        String previous=selected<choices.size()?choices.get(selected).label:"";
        List<String> next=ReceivePages.paginate(text,2);
        boolean same=this.phase.equals(phase)&&pages.equals(next)&&this.digits.equals(digits);
        this.phase=phase;this.digits=digits;pages=next;actions=new ArrayList<>(options);
        if(!same){page=0;previous="";}
        rebuild(previous,same);
    }
    private void rebuild(String previous,boolean preserve){
        choices=new ArrayList<>();
        if(page+1<pages.size())choices.add(new Choice("NEXT PAGE",()->{++page;rebuild("",false);}));
        else choices.addAll(actions);
        if(page>0)choices.add(new Choice("PREV PAGE",()->{--page;rebuild("",false);}));
        choices.add(new Choice("BACK",back));
        // Never place an irreversible approval under an unintentional extra press.
        selected=page+1<pages.size()||"16".equals(phase)?0:choices.size()-1;
        if(preserve)for(int i=0;i<choices.size();i++)if(choices.get(i).label.equals(previous)){selected=i;break;}
        redraw();
    }
    void press(int button){
        if(choices.isEmpty())return;
        if(button==1)choices.get(selected).run.run();
        else {selected=(selected+(button==0?-1:1)+choices.size())%choices.size();redraw();}
    }
    private void redraw(){invalidate.run();}
    String description(){
        return choices.isEmpty()?"Receive Pokémon":"Receive Pokémon: "+pages.get(page)+". "+digits+". "+choices.get(selected).label;
    }
    void draw(int[] pixels){
        if(choices.isEmpty())return;
        String position=pages.size()>1?(page+1)+"/"+pages.size():"";
        TrainerLcd.nativeDraw(pixels,pages.get(page),choices.get(selected).label,
            choices.size()>1,digits,position,"RECEIVE POKEMON");
    }
    void update(String[] data,WifiWalkActivity.Session session){
        String phase=data[0],message=data[1],digits="";
        java.util.ArrayList<Choice> options=new java.util.ArrayList<>();
        switch(phase){
        case "16":
            options.add(new Choice("WI-FI",()->session.choose(WifiWalkActivity.Session.WIFI)));
            options.add(new Choice("BLUETOOTH",()->session.choose(WifiWalkActivity.Session.BLUETOOTH)));
            break;
        case "1":
            if(!data[2].isEmpty())message+="\nAddress:\n"+data[2];
            break;
        case "5": case "6":
            message="5".equals(phase)?"Match all six digits":"Sender: check code";
            digits=data[3];
            if(!digits.matches("[0-9]{3} [0-9]{3}")){
                message="Invalid link code.";digits="";
            }else if("5".equals(phase))
                options.add(new Choice("CODES MATCH",()->{if(session.isShown(data))session.accept();}));
            break;
        case "11": case "18":
            message=data[4];
            if("18".equals(phase)){
                options.add(new Choice("DISCARD REWARDS",()->{if(session.isShown(data))session.accept();}));
                options.add(new Choice("KEEP REWARDS",session::done));
            }else options.add(new Choice("ACCEPT POKEMON",()->{if(session.isShown(data))session.accept();}));
            break;
        case "10":
            if(message.isEmpty())message="Waiting for game device to finish transfer.";
            break;
        case "12":
            message="Your Pokemon is ready for a stroll!";
            options.add(new Choice("OPEN WALKER",session::done));
            break;
        case "13":
            message="Departure cancelled. No Pokemon was removed.";
            options.add(new Choice("TRY AGAIN",session::start));
            break;
        case "9":
            options.add(new Choice("RECONNECT",session::start));
            options.add(new Choice("CHANGE METHOD",()->session.choose(WifiWalkActivity.Session.CHOOSE)));
            break;
        default:
            if(message.isEmpty())message="Connecting...";
            break;
        }
        show(phase,message,digits,options);
    }
    private int dp(int value){return Math.round(value*activity.getResources().getDisplayMetrics().density);}
    private final class Display extends View {
        final int[] pixels=new int[96*64];
        final Bitmap bitmap=Bitmap.createBitmap(96,64,Bitmap.Config.ARGB_8888);
        final Paint paint=new Paint();
        final Rect target=new Rect();
        Display(){super(activity);paint.setFilterBitmap(false);}
        @Override protected void onDraw(Canvas canvas){
            super.onDraw(canvas);
            int inset=dp(5),width=getWidth()-2*inset,height=getHeight()-2*inset;
            if(width<=0||height<=0)return;
            float scale=Math.min(width/96f,height/64f);
            if(scale>=1)scale=(int)scale;
            int w=Math.round(96*scale),h=Math.round(64*scale);
            int x=(getWidth()-w)/2,y=(getHeight()-h)/2;
            paint.setColor(Color.rgb(36,44,38));
            canvas.drawRoundRect(x-inset,y-inset,x+w+inset,y+h+inset,dp(3),dp(3),paint);
            target.set(x,y,x+w,y+h);
            canvas.drawBitmap(bitmap,null,target,paint);
        }
    }
}
