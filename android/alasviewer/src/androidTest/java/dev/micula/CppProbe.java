package dev.micula;

/** Test-only access to the JNI protocol; no diagnostic API in the shipped AAR. */
public final class CppProbe {
    public static float[] fieldBounds(MiculaView view,android.widget.EditText edit) throws Exception {
        java.lang.reflect.Field field=edit.getClass().getDeclaredField("node");field.setAccessible(true);
        return Native.bounds(surface(view),field.getInt(edit));
    }
    public static void legacyFrame(MiculaView view) throws Exception {
        java.lang.reflect.Field field=MiculaView.class.getDeclaredField("frame");field.setAccessible(true);
        Runnable frame=(Runnable)field.get(view);view.removeCallbacks(frame);view.postDelayed(frame,16);
    }
    public static void scrollSettingsEnd(MiculaView view) throws Exception {
        float d=view.getResources().getDisplayMetrics().density;
        if(!Native.wheel(surface(view),view.getWidth()*.15f/d,view.getHeight()*.6f/d,-1000,false))
            throw new AssertionError("Settings page did not accept scroll");
        view.invalidate();
    }
    public static float settingsBottomGap(MiculaView view) throws Exception {
        double bottom=-1;double[] nodes=Native.semantics(surface(view));
        for(int i=0;i<nodes.length;i+=10)if((int)nodes[i+1]==50026)bottom=Math.max(bottom,nodes[i+5]);
        if(bottom<0)throw new AssertionError("Settings cards missing");
        return view.getHeight()/view.getResources().getDisplayMetrics().density-(float)bottom;
    }
    private static long surface(MiculaView view) throws Exception {
        java.lang.reflect.Field field=MiculaView.class.getDeclaredField("surface");
        field.setAccessible(true);return field.getLong(view);
    }
    public static void activate(MiculaView view,String label) throws Exception {
        long host=surface(view);double[] nodes=Native.semantics(host);
        for(int i=0;i<nodes.length;i+=10)if(label.equals(Native.label(host,(int)nodes[i]))) {
            Native.activate(host,(int)nodes[i]);view.invalidate();return;
        }
        throw new AssertionError("Missing C++ control: "+label);
    }
}
