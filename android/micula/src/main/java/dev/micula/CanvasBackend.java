package dev.micula;

import android.graphics.*;
import android.text.Layout;
import android.text.StaticLayout;
import android.text.TextPaint;
import java.util.LinkedHashMap;
import java.util.Map;

/** Android system graphics and shaping, with optional app-provided font files. */
final class CanvasBackend {
    Canvas canvas;
    Matrix base = new Matrix();
    Matrix nativeBase = new Matrix();
    MiculaView owner;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint textPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG);
    private static final Map<String, Typeface> fonts = new LinkedHashMap<String, Typeface>(32, .75f, true) {
        @Override protected boolean removeEldestEntry(Map.Entry<String, Typeface> e) { return size() > 64; }
    };
    void begin(Canvas target, float density, MiculaView view) {
        canvas = target;
        owner = view;
        nativeBase.set(canvas.getMatrix());
        canvas.translate(view.getPaddingLeft(), view.getPaddingTop());
        canvas.scale(density, density);
        base.set(canvas.getMatrix());
    }
    void nativeView(int id) {
        int state=canvas.save(); canvas.setMatrix(nativeBase);
        owner.drawNativeField(canvas,id);
        canvas.restoreToCount(state);
    }
    void nativeText(int id,long revision,String body,String hint,String family,String file,int[] runs,float[] state){
        owner.syncCppField(id,revision,body,hint,family,file,runs,state);
        nativeView(id);
    }
    private Paint ink(int color, float stroke) {
        paint.reset(); paint.setAntiAlias(true); paint.setColor(color);
        paint.setStyle(stroke > 0 ? Paint.Style.STROKE : Paint.Style.FILL);
        paint.setStrokeWidth(stroke); paint.setStrokeCap(Paint.Cap.BUTT);
        return paint;
    }
    int save() { return canvas.save(); }
    void restore(int state) { canvas.restoreToCount(state); }
    void origin(float x, float y) { canvas.setMatrix(base); canvas.translate(x, y); }
    void rotate(float degrees, float x, float y) { canvas.rotate(degrees, x, y); }
    void scale(float x, float y, float cx, float cy) { canvas.scale(x, y, cx, cy); }
    void clip(float l,float t,float r,float b,float tl,float tr,float br,float bl) {
        canvas.save();
        if (tl+tr+br+bl == 0) canvas.clipRect(l,t,r,b);
        else canvas.clipPath(path(l,t,r,b,tl,tr,br,bl));
    }
    void pop() { canvas.restore(); }
    void opacity(float alpha) { canvas.saveLayerAlpha(null, Math.round(Math.max(0,Math.min(1,alpha))*255)); }
    void fill(float l,float t,float r,float b,int color) { canvas.drawRect(l,t,r,b,ink(color,0)); }
    void round(float l,float t,float r,float b,float radius,int color,float stroke) {
        if (r >= l && b >= t) canvas.drawRoundRect(l,t,r,b,radius,radius,ink(color,stroke));
    }
    void ellipse(float x,float y,float rx,float ry,int color,float stroke) { canvas.drawOval(x-rx,y-ry,x+rx,y+ry,ink(color,stroke)); }
    void line(float x,float y,float x1,float y1,int color,float stroke) { canvas.drawLine(x,y,x1,y1,ink(color,stroke)); }
    void arc(float x,float y,float radius,float start,float sweep,int color,float stroke) {
        Paint p=ink(color,stroke); p.setStrokeCap(Paint.Cap.ROUND);
        canvas.drawArc(x-radius,y-radius,x+radius,y+radius,start,sweep,false,p);
    }
    private static Path path(float l,float t,float r,float b,float tl,float tr,float br,float bl) {
        Path p=new Path();
        p.addRoundRect(l,t,r,b,new float[]{tl,tl,tr,tr,br,br,bl,bl},Path.Direction.CW);
        return p;
    }
    void panel(float l,float t,float r,float b,float tl,float tr,float br,float bl,int fill,int border,int edges,float width) {
        Path p=path(l,t,r,b,tl,tr,br,bl);
        canvas.drawPath(p,ink(fill,0));
        if (Color.alpha(border)==0 || width<=0 || edges==0) return;
        float half=width/2;
        Path inset=path(l+half,t+half,r-half,b-half,Math.max(0,tl-half),Math.max(0,tr-half),Math.max(0,br-half),Math.max(0,bl-half));
        if (edges==15) { canvas.drawPath(inset,ink(border,width)); return; }
        // Clip the single contour to requested edges; adjacent edges share one stroke.
        Path band=new Path();
        if ((edges&1)!=0) band.addRect(l,t,r,t+Math.max(tl,tr)+width,Path.Direction.CW);
        if ((edges&2)!=0) band.addRect(r-Math.max(tr,br)-width,t,r,b,Path.Direction.CW);
        if ((edges&4)!=0) band.addRect(l,b-Math.max(bl,br)-width,r,b,Path.Direction.CW);
        if ((edges&8)!=0) band.addRect(l,t,l+Math.max(tl,bl)+width,b,Path.Direction.CW);
        canvas.save(); canvas.clipPath(band); canvas.drawPath(inset,ink(border,width)); canvas.restore();
    }
    static synchronized Typeface typeface(String family,String file,int weight,boolean italic) {
        String key=family+"|"+file+"|"+weight+"|"+italic;
        Typeface hit=fonts.get(key);
        if (hit!=null) return hit;
        Typeface base;
        try { base=file.isEmpty()?Typeface.create(family,Typeface.NORMAL):Typeface.createFromFile(file); }
        catch (RuntimeException ex) { base=Typeface.DEFAULT; }
        int style=weight>=600?(italic?Typeface.BOLD_ITALIC:Typeface.BOLD):(italic?Typeface.ITALIC:Typeface.NORMAL);
        Typeface result=android.os.Build.VERSION.SDK_INT>=28?Typeface.create(base,weight,italic):Typeface.create(base,style);
        fonts.put(key,result); return result;
    }
    // Validate explicitly supplied icon fonts before changing the native host.
    static synchronized void loadIconFont(String file) {
        Typeface face=new Typeface.Builder(new java.io.File(file)).build();
        if (face==null) throw new IllegalArgumentException("Cannot load icon font: "+file);
        fonts.put("micula-icons|"+file+"|400|false",face);
    }
    private static TextPaint font(TextPaint p,float size,int weight,boolean italic,String family,String file) {
        p.reset(); p.setAntiAlias(true); p.setTextSize(size); p.setTypeface(typeface(family,file,weight,italic));
        return p;
    }
    static float measure(String text,float size,int weight,boolean italic,String family,String file,float width,boolean wrap) {
        if (family.equals("micula-icons") && file.isEmpty()) return size;
        TextPaint p=font(new TextPaint(),size,weight,italic,family,file);
        if (!wrap) return p.measureText(text);
        return layout(text,p,width,false).getHeight();
    }
    private static StaticLayout layout(String s,TextPaint p,float width,boolean centered) {
        return StaticLayout.Builder.obtain(s,0,s.length(),p,Math.max(1,(int)Math.ceil(width)))
            .setIncludePad(false).setAlignment(centered?Layout.Alignment.ALIGN_CENTER:Layout.Alignment.ALIGN_NORMAL)
            .setBreakStrategy(android.graphics.text.LineBreaker.BREAK_STRATEGY_HIGH_QUALITY).build();
    }
    float text(String s,float l,float t,float r,float b,float size,int weight,boolean italic,String family,String file,int color,int mode) {
        if (r<=l || b<=t) return 0;
        boolean isIcon=family.equals("micula-icons");
        if (isIcon && file.isEmpty()) {
            float x=mode==2?(l+r-size)/2:l;
            icon(s,x,t,Math.min(r,x+size),b,size,color); return size;
        }
        TextPaint p=font(textPaint,size,weight,italic,family,file); p.setColor(color);
        if (mode==0 || isIcon) {
            canvas.save(); canvas.clipRect(l,t,r,b);
            Paint.FontMetrics f=p.getFontMetrics();
            // Painter.Text is left-aligned, including icons. Callers such as
            // SideNav already inset the left edge by half the measured glyph.
            float x=mode==2?(l+r-p.measureText(s))/2:l;
            canvas.drawText(s,x,(t+b-f.ascent-f.descent)/2,p);
            canvas.restore(); return f.descent-f.ascent;
        }
        StaticLayout text=layout(s,p,r-l,mode==2);
        canvas.save(); canvas.translate(l,mode==2?t+(b-t-text.getHeight())/2:t); text.draw(canvas); canvas.restore();
        return text.getHeight();
    }
    private void icon(String s,float l,float t,float r,float b,float size,int color) {
        if (s.isEmpty()) return;
        int cp=s.codePointAt(0);
        float cx=(l+r)/2,cy=(t+b)/2,k=Math.min(size,Math.min(r-l,b-t))*.35f;
        Paint p=ink(color,Math.max(1,size/12)); p.setStrokeCap(Paint.Cap.ROUND); p.setStrokeJoin(Paint.Join.ROUND);
        Path path=new Path();
        if (cp==0xe73e) {path.moveTo(cx-k,cy);path.lineTo(cx-k/3,cy+k*.6f);path.lineTo(cx+k,cy-k*.7f);}
        else if(cp==0xe70d||cp==0xe70e||cp==0xe76b||cp==0xe76c||cp==0xeddb||cp==0xeddc) {
            int save=canvas.save();
            float angle=(cp==0xe70e||cp==0xeddb)?180:cp==0xe76b?90:cp==0xe76c?-90:0;
            canvas.rotate(angle,cx,cy);path.moveTo(cx-k,cy-k/2);path.lineTo(cx,cy+k/2);path.lineTo(cx+k,cy-k/2);
            canvas.drawPath(path,p);canvas.restoreToCount(save);return;
        } else if(cp==0xe700) {for(int i=-1;i<=1;i++){path.moveTo(cx-k,cy+i*k*.65f);path.lineTo(cx+k,cy+i*k*.65f);}}
        else if(cp==0xe711) {path.moveTo(cx-k,cy-k);path.lineTo(cx+k,cy+k);path.moveTo(cx+k,cy-k);path.lineTo(cx-k,cy+k);}
        else if(cp==0xe80f) {
            path.moveTo(cx-k,cy);path.lineTo(cx,cy-k);path.lineTo(cx+k,cy);
            path.moveTo(cx-k*.7f,cy-k*.2f);path.lineTo(cx-k*.7f,cy+k);path.lineTo(cx+k*.7f,cy+k);path.lineTo(cx+k*.7f,cy-k*.2f);
        } else if(cp==0xe713) {
            canvas.drawCircle(cx,cy,k*.7f,p);canvas.drawCircle(cx,cy,k*.25f,p);
            for(int i=0;i<8;i++) {
                double a=i*Math.PI/4;
                path.moveTo(cx+(float)Math.cos(a)*k*.75f,cy+(float)Math.sin(a)*k*.75f);
                path.lineTo(cx+(float)Math.cos(a)*k,cy+(float)Math.sin(a)*k);
            }
        } else if(cp==0xe787) {
            canvas.drawRoundRect(cx-k,cy-k*.8f,cx+k,cy+k,1,1,p);
            path.moveTo(cx-k,cy-k*.25f);path.lineTo(cx+k,cy-k*.25f);
            for(int i=-1;i<=1;i+=2) {path.moveTo(cx+i*k*.5f,cy-k);path.lineTo(cx+i*k*.5f,cy-k*.6f);}
            for(int i=-1;i<=1;i++) {path.moveTo(cx+i*k*.5f,cy+k*.35f);path.lineTo(cx+i*k*.5f+.1f,cy+k*.35f);}
        } else if(cp==0xe8b7) {
            path.moveTo(cx-k,cy+k);path.lineTo(cx-k,cy-k);path.lineTo(cx-k*.15f,cy-k);
            path.lineTo(cx+k*.1f,cy-k*.5f);path.lineTo(cx+k,cy-k*.5f);path.lineTo(cx+k,cy+k);path.close();
        } else if(cp==0xe946) {
            canvas.drawCircle(cx,cy,k,p);
            path.moveTo(cx,cy-k*.5f);path.lineTo(cx,cy-k*.48f);
            path.moveTo(cx,cy);path.lineTo(cx,cy+k*.55f);
        }
        else { // Unknown glyph in the built-in vector subset.
            canvas.drawRoundRect(cx-k,cy-k,cx+k,cy+k,2,2,p); return;
        }
        canvas.drawPath(path,p);
    }
}
