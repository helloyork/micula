package dev.micula;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import java.io.File;

/** Check the Painter.Text contract without introducing a public test API. */
public final class CanvasBackendChecks {
    private static float inkCenter(CanvasBackend backend, String file, float right) {
        Bitmap bitmap=Bitmap.createBitmap(64,40,Bitmap.Config.ARGB_8888);
        try {
            backend.canvas=new Canvas(bitmap);
            float advance=CanvasBackend.measure("\ue700",16,400,false,"micula-icons",file,0,false);
            backend.text("\ue700",24-advance/2,0,right,36,16,400,false,"micula-icons",file,Color.BLACK,0);
            double weight=0, sum=0;
            for(int y=0;y<40;y++)for(int x=0;x<64;x++) {
                int alpha=Color.alpha(bitmap.getPixel(x,y));
                weight+=alpha;sum+=(x+.5)*alpha;
            }
            if(weight==0)throw new AssertionError("Menu glyph was not drawn");
            return (float)(sum/weight);
        } finally {bitmap.recycle();}
    }
    public static void run(File optionalFont) {
        CanvasBackend backend=new CanvasBackend();
        String[] files=optionalFont.isFile()?new String[]{"",optionalFont.getAbsolutePath()}:new String[]{""};
        for(String file:files) {
            if(!file.isEmpty())CanvasBackend.loadIconFont(file);
            float advance=CanvasBackend.measure("\ue700",16,400,false,"micula-icons",file,0,false);
            float narrow=inkCenter(backend,file,24+advance/2);
            float wide=inkCenter(backend,file,42);
            if(Math.abs(narrow-wide)>.5f)
                throw new AssertionError("Icon was centered twice: "+narrow+" vs "+wide);
        }
    }
}
