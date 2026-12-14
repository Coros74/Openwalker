package org.openwalker.app;

import android.content.res.ColorStateList;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.graphics.drawable.StateListDrawable;
import android.widget.Button;
import android.widget.LinearLayout;

/** Device-local case colors and decorations; never composited into LCD pixels. */
final class WalkerCase extends Drawable {
    static final int LOWER=0xfff6f3eb, INK=0xff282b31;
    private static final int SEAM=0xff202228;
    private final Paint paint=new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float density;
    private final LinearLayout keys;
    private WalkerCaseStyle style;
    private LinearGradient topGradient;
    private float gradientTop,gradientBottom;

    WalkerCase(LinearLayout shell,LinearLayout keys,WalkerCaseStyle style) {
        this.keys=keys;
        this.style=style;
        density=shell.getResources().getDisplayMetrics().density;
        keys.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob)->invalidateSelf());
        shell.setBackground(this);
    }

    void select(WalkerCaseStyle style) {
        this.style=style;
        topGradient=null;
        invalidateSelf();
    }

    private GradientDrawable buttonShape(int fill,int stroke,float radius) {
        GradientDrawable shape=new GradientDrawable();
        shape.setCornerRadius(density*radius);
        shape.setColor(fill);
        shape.setStroke(Math.max(1,Math.round(density)),stroke);
        return shape;
    }

    private void button(Button button,int fill,int stroke,int selectedStroke,int ink,int ripple,float radius) {
        StateListDrawable surface=new StateListDrawable();
        surface.addState(new int[]{android.R.attr.state_focused},buttonShape(fill,selectedStroke,radius));
        surface.addState(new int[0],buttonShape(fill,stroke,radius));
        button.setBackgroundTintList(null);
        button.setBackground(new RippleDrawable(ColorStateList.valueOf(ripple),surface,null));
        button.setTextColor(ink);
    }

    void styleKey(Button button,boolean confirm) {
        button(button,confirm?LOWER:0xff30343b,confirm?0xff6b6e73:0xff555b63,
                0xffd0993a,confirm?INK:LOWER,confirm?0x33000000:0x45ffffff,24);
        button.setIncludeFontPadding(false);
        button.setPadding(0,0,0,0);
        button.setMinWidth(0);
    }

    void styleUtility(Button button,boolean primary) {
        button(button,primary?INK:0xffe7e3db,primary?0xff494e57:0xffb9b5ad,
                0xffa76a13,primary?LOWER:INK,primary?0x45ffffff:0x33000000,15);
    }

    @Override public void draw(Canvas canvas) {
        Rect b=getBounds();
        if(b.isEmpty())return;
        // The band follows the actual key row, even after rotation, font
        // scaling or system-bar insets. Never assume a fixed screen height.
        float seam=b.top+(keys.getHeight()>0?keys.getTop()+keys.getHeight()/2f:b.height()*0.72f);
        seam=Math.max(b.top,Math.min(seam,b.bottom));
        float half=7*density;
        if(seam>b.top) {
            if(topGradient==null || gradientTop!=b.top || gradientBottom!=seam) {
                gradientTop=b.top;gradientBottom=seam;
                topGradient=new LinearGradient(0,b.top,0,seam,style.upper,style.upperEdge,Shader.TileMode.CLAMP);
            }
            paint.setShader(topGradient);
            canvas.drawRect(b.left,b.top,b.right,seam,paint);
            paint.setShader(null);
            drawMarkings(canvas,b,Math.max(b.top,seam-half));
        }
        paint.setColor(LOWER);
        canvas.drawRect(b.left,seam,b.right,b.bottom,paint);
        paint.setColor(SEAM);
        canvas.drawRect(b.left,Math.max(b.top,seam-half),b.right,Math.min(b.bottom,seam+half),paint);
    }

    private void drawMarkings(Canvas canvas,Rect b,float lowerEdge) {
        float width=b.width(),height=lowerEdge-b.top;
        if(height<=0 || width<=0)return;
        // Small, originally drawn marks give each palette its own silhouette.
        canvas.save();
        canvas.clipRect(b.left,b.top,b.right,lowerEdge);
        paint.setColor(style.marking);
        float inset=Math.min(12*density,width/8);
        switch(style) {
        case GREAT:
            paint.setStrokeWidth(Math.min(9*density,width/28));
            canvas.drawLine(b.left+inset,b.top+height*.19f,b.left+inset+width*.07f,b.top,paint);
            canvas.drawLine(b.right-inset,b.top+height*.19f,b.right-inset-width*.07f,b.top,paint);
            break;
        case ULTRA:
            float line=Math.min(6*density,width/24);
            canvas.drawRect(b.left+inset,b.top,b.left+inset+line,lowerEdge,paint);
            canvas.drawRect(b.right-inset-line,b.top,b.right-inset,lowerEdge,paint);
            break;
        case MASTER:
            float radius=Math.min(18*density,width*.07f);
            canvas.drawCircle(b.left+inset,b.top+radius,radius,paint);
            canvas.drawCircle(b.right-inset,b.top+radius,radius,paint);
            break;
        default:
            paint.setAlpha(110);
            canvas.drawRoundRect(b.left+inset,b.top+6*density,b.right-inset,
                    b.top+8*density,density,density,paint);
            paint.setAlpha(255);
        }
        canvas.restore();
    }

    @Override public void setAlpha(int alpha) { /* Always draws opaque case panels. */ }
    @Override public void setColorFilter(ColorFilter filter) { /* Case colors are fixed. */ }
    @SuppressWarnings("deprecation")
    @Override public int getOpacity() { return PixelFormat.OPAQUE; }
}
