package org.battlerealms.skirmish;

import android.app.Activity;
import android.app.Instrumentation;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Rect;
import android.os.Bundle;
import android.os.SystemClock;
import android.util.Log;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.util.concurrent.Callable;
import java.util.concurrent.FutureTask;

/** Exercises the normal saved-folder launch and injects two independent touch contacts. */
public final class ViewerGate extends Instrumentation {
    private String runId;
    @Override public void onCreate(Bundle args) {
        super.onCreate(args);
        runId=args.getString("runId","manual");
        start();
    }

    private <T> T ui(Callable<T> task) throws Exception {
        FutureTask<T> result = new FutureTask<>(task);
        runOnMainSync(result);
        return result.get();
    }

    private View find(View root, Class<?> type, String label) {
        if (type.isInstance(root) && (label == null ||
                root instanceof TextView && label.contentEquals(((TextView)root).getText()))) return root;
        if (root instanceof ViewGroup) {
            ViewGroup group = (ViewGroup)root;
            for (int i=0; i<group.getChildCount(); ++i) {
                View found = find(group.getChildAt(i),type,label);
                if (found != null) return found;
            }
        }
        return null;
    }

    private View await(Activity activity, Class<?> type, String text) throws Exception {
        long end=SystemClock.uptimeMillis()+120000;
        do {
            View view=ui(() -> find(activity.getWindow().getDecorView(),type,text));
            if (view!=null && ui(view::isEnabled)) return view;
            SystemClock.sleep(100);
        } while (SystemClock.uptimeMillis()<end);
        throw new AssertionError("Timed out waiting for "+text);
    }

    private void touch(long down, int action, float... xy) {
        int count = xy.length / 2;
        MotionEvent.PointerProperties[] properties = new MotionEvent.PointerProperties[count];
        MotionEvent.PointerCoords[] coords = new MotionEvent.PointerCoords[count];
        for (int i=0; i<count; ++i) {
            properties[i]=new MotionEvent.PointerProperties();
            properties[i].id=i; properties[i].toolType=MotionEvent.TOOL_TYPE_FINGER;
            coords[i]=new MotionEvent.PointerCoords();
            coords[i].x=xy[2*i]; coords[i].y=xy[2*i+1]; coords[i].pressure=1; coords[i].size=.05f;
        }
        MotionEvent e=MotionEvent.obtain(down,SystemClock.uptimeMillis(),action,count,properties,coords,
                0,0,1,1,0,0,InputDevice.SOURCE_TOUCHSCREEN,0);
        try {
            if (!getUiAutomation().injectInputEvent(e,true)) throw new AssertionError("Touch injection failed");
        } finally { e.recycle(); }
    }

    private void pair(Rect rect, float pan, float scale) {
        float cy=rect.exactCenterY(), cx=rect.exactCenterX(), span=rect.width()*.12f;
        long down=SystemClock.uptimeMillis();
        touch(down,MotionEvent.ACTION_DOWN,cx-span,cy);
        touch(down,MotionEvent.ACTION_POINTER_DOWN | (1<<MotionEvent.ACTION_POINTER_INDEX_SHIFT),
                cx-span,cy,cx+span,cy);
        for (int i=1; i<=8; ++i) {
            float f=i/8f, mid=cx+pan*rect.width()*f, dist=span*(1+(scale-1)*f);
            touch(down,MotionEvent.ACTION_MOVE,mid-dist,cy,mid+dist,cy);
            SystemClock.sleep(24);
        }
        cx+=pan*rect.width(); span*=scale;
        touch(down,MotionEvent.ACTION_POINTER_UP | (1<<MotionEvent.ACTION_POINTER_INDEX_SHIFT),
                cx-span,cy,cx+span,cy);
        touch(down,MotionEvent.ACTION_UP,cx-span,cy);
        SystemClock.sleep(250);
    }

    private Bitmap capture(String name) throws Exception {
        Bitmap bitmap=getUiAutomation().takeScreenshot();
        if (bitmap==null) throw new AssertionError("No device screenshot");
        File file=new File(getTargetContext().getExternalFilesDir(null),name+".png");
        try (FileOutputStream out=new FileOutputStream(file)) {
            if (!bitmap.compress(Bitmap.CompressFormat.PNG,100,out)) throw new AssertionError("Capture failed");
        }
        Bitmap sample=Bitmap.createScaledBitmap(bitmap,96,54,true);
        bitmap.recycle();
        return sample;
    }

    private int changedPixels(Bitmap a,Bitmap b,int left,int top,int right,int bottom) {
        int changed=0;
        for (int y=top; y<bottom; ++y) for (int x=left; x<right; ++x) {
            int p=a.getPixel(x,y), q=b.getPixel(x,y);
            int delta=Math.abs(((p>>16)&255)-((q>>16)&255))+Math.abs(((p>>8)&255)-((q>>8)&255))
                    +Math.abs((p&255)-(q&255));
            if (delta>32) ++changed;
        }
        return changed;
    }

    private void requireChange(Bitmap a, Bitmap b) {
        if (changedPixels(a,b,4,8,92,48)<350) throw new AssertionError("Camera gesture did not change the scene");
    }

    @Override public void onStart() {
        Bundle results=new Bundle();
        try {
            ActivityMonitor monitor=addMonitor(MapActivity.class.getName(),null,false);
            Intent start=new Intent(getTargetContext(),LibraryActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            Activity library=startActivitySync(start);
            View play=await(library,Button.class,"Open map");
            runOnMainSync(play::performClick);
            Activity map=waitForMonitorWithTimeout(monitor,60000);
            if (map==null) throw new AssertionError("Map activity did not launch");
            await(map,TextView.class,"[ZE] Crescent Island");
            View surface=await(map,SurfaceView.class,null);
            Rect bounds=ui(() -> {
                Rect r=new Rect();
                if (!surface.getGlobalVisibleRect(r)) throw new AssertionError("No visible SDL surface");
                return r;
            });
            long down=SystemClock.uptimeMillis();
            float x=bounds.exactCenterX(), y=bounds.exactCenterY()-bounds.height()*.035f;
            touch(down,MotionEvent.ACTION_DOWN,x,y); touch(down,MotionEvent.ACTION_UP,x,y);
            await(map,TextView.class,"Dragon Peasant");
            Bitmap selected=capture("selected");
            SystemClock.sleep(400);
            Bitmap animated=capture("animated");
            if (changedPixels(selected,animated,34,16,62,38)<4)
                throw new AssertionError("The units did not move on the stationary camera");
            animated.recycle();
            pair(bounds,.13f,1);
            Bitmap panned=capture("panned");
            requireChange(selected,panned);
            pair(bounds,0,1.65f);
            Bitmap zoomed=capture("zoomed");
            requireChange(panned,zoomed);
            selected.recycle(); panned.recycle(); zoomed.recycle();
            Log.i("BRViewerGate","gestures_passed "+runId);
            SystemClock.sleep(26000);
            Log.i("BRViewerGate","sample_complete "+runId);
            results.putString("viewer","Crescent Island rendered with moving units, Peasant selection, two-contact pan and pinch");
            finish(Activity.RESULT_OK,results);
        } catch (Throwable failure) {
            results.putString("failure",failure.toString());
            finish(Activity.RESULT_CANCELED,results);
        }
    }
}
