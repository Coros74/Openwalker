package org.openwalker.app;

import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.drawable.Drawable;

/** Independently drawn handset-friendly version of the color motifs in
 * the game-reference screens: a green welcome field and a striped teal PC
 * screen. No screenshot or extracted UI pixels are embedded here. */
final class SavePickerBackdrop extends Drawable {
    private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float density;
    private final boolean loaded;
    SavePickerBackdrop(float density,boolean loaded){
        this.density=density;this.loaded=loaded;
    }
    @Override public void draw(Canvas canvas){
        Rect r=getBounds();
        paint.setColor(loaded?0xff69a89c:0xff1ac88c);
        canvas.drawRect(r,paint);
        if(loaded){
            paint.setColor(0xff5e9e92);paint.setStrokeWidth(Math.max(1,density*.6f));
            float gap=Math.max(2,density*3);
            for(float y=r.top+gap/2;y<r.bottom;y+=gap)canvas.drawLine(r.left,y,r.right,y,paint);
        }else{
            float gap=Math.max(5,density*7),radius=Math.max(1.5f,density*1.8f);
            for(int side=0;side<2;side++)for(int col=0;col<3;col++){
                paint.setColor(col==0?0xfff1d874:col==1?0xffb5e27f:0xff70d7a0);
                float x=side==0?r.left+(col+.4f)*gap:r.right-(col+.4f)*gap;
                for(float y=r.top+(col%2)*gap/2+gap/2;y<r.bottom;y+=gap)
                    canvas.drawCircle(x,y,radius,paint);
            }
        }
    }
    @Override public void setAlpha(int alpha){}
    @Override public void setColorFilter(ColorFilter filter){}
    @Override public int getOpacity(){return PixelFormat.OPAQUE;}
}
