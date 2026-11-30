package org.battlerealms.skirmish;

import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.view.DisplayCutout;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.RelativeLayout;
import android.widget.TextView;
import java.io.IOException;
import org.libsdl.app.SDLActivity;

/** Hosts the native Skirmish match. Native code calls the public methods through JNI. */
public final class MapActivity extends SDLActivity {
    private GameFolder folder;
    private TextView status;

    @Override protected void onNewIntent(Intent intent) {
        // Launcher re-entry must resume the existing native window, not create a
        // second SDL instance or replace the active match's launch arguments.
        super.onNewIntent(intent);
        android.util.Log.i("BRSkirmish", "existing_match_activity_resumed");
    }

    @Override protected void onCreate(Bundle saved) {
        String source = getIntent().getStringExtra("tree");
        if (source == null) {
            if (GameFolder.local(this) != null) source = GameFolder.LOCAL;
            else if (GameFolder.bundled(this) != null) source = GameFolder.BUNDLED;
        }
        android.util.Log.i("BRSkirmish", "asset_source=" + source);
        try { folder = GameFolder.from(this, source); }
        catch (IOException missing) { folder = new GameFolder(this, Uri.parse("content://missing")); }
        super.onCreate(saved);
        if (Build.VERSION.SDK_INT >= 28) {
            WindowManager.LayoutParams params = getWindow().getAttributes();
            params.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
            getWindow().setAttributes(params);
        }
        if (mLayout == null) return;
        status = new TextView(this);
        status.setTextColor(0xfff7eed5); status.setBackgroundColor(0xc028302b);
        int pad = Math.round(10 * getResources().getDisplayMetrics().density);
        status.setPadding(pad,pad/2,pad,pad/2);
        status.setText("Loading " + getIntent().getStringExtra("map"));
        RelativeLayout.LayoutParams lp = new RelativeLayout.LayoutParams(-2,-2);
        lp.addRule(RelativeLayout.CENTER_IN_PARENT);
        status.setGravity(Gravity.CENTER);
        mLayout.addView(status,lp);
    }

    @Override protected String[] getArguments() {
        SharedPreferences prefs = getSharedPreferences("settings", MODE_PRIVATE);
        return new String[]{
            "map=" + getIntent().getStringExtra("map"),
            "clan=" + getIntent().getIntExtra("clan",0),
            "enemy=" + getIntent().getIntExtra("enemy",3),
            "profile=" + getIntent().getStringExtra("profile"),
            "autoplay=" + (getIntent().getBooleanExtra("autoplay",false) ? 1 : 0),
            "speed=" + getIntent().getIntExtra("speed",1),
            "hud=" + prefs.getInt("hudScale",100),
            "left=" + (prefs.getBoolean("leftHanded",false) ? 1 : 0),
            "twist=" + (prefs.getBoolean("twist",false) ? 1 : 0),
            "invertPan=" + (prefs.getBoolean("invertPan",false) ? 1 : 0),
            "audio=" + (getIntent().getBooleanExtra("mute",false) ? 0 : 1),
            "menu=" + (getIntent().getBooleanExtra("menu",false) ? 1 : 0),
        };
    }

    public int openAsset(String path) throws IOException { return folder.open(path); }

    public long[] openAssetRange(String path) throws IOException { return folder.openRange(path); }

    public String[] listAssets(String directory) throws IOException { return folder.list(directory); }

    public float density() { return getResources().getDisplayMetrics().density; }

    /** Physical display cutout only: the immersive landscape surface already hides system bars. */
    public int[] safeInsets() {
        int[] out = new int[4];
        View decor = getWindow().getDecorView();
        if (Build.VERSION.SDK_INT >= 23) {
            WindowInsets insets = decor.getRootWindowInsets();
            if (insets != null) {
                if (Build.VERSION.SDK_INT >= 30) {
                    android.graphics.Insets cut = insets.getInsetsIgnoringVisibility(WindowInsets.Type.displayCutout());
                    out[0] = cut.left; out[1] = cut.top; out[2] = cut.right; out[3] = cut.bottom;
                } else if (Build.VERSION.SDK_INT >= 28) {
                    DisplayCutout cut = insets.getDisplayCutout();
                    if (cut != null) {
                        out[0] = cut.getSafeInsetLeft(); out[1] = cut.getSafeInsetTop();
                        out[2] = cut.getSafeInsetRight(); out[3] = cut.getSafeInsetBottom();
                    }
                }
            }
        }
        return out;
    }

    /** ASCII 32..127 in a 16 x 6 grid of white glyph coverage, one byte per pixel. */
    public byte[] glyphAtlas(int cellW, int cellH) {
        Bitmap bitmap = Bitmap.createBitmap(cellW * 16, cellH * 6, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap);
        Paint paint = glyphPaint(cellH);
        Paint.FontMetrics m = paint.getFontMetrics();
        for (int i = 0; i < 96; ++i) {
            char c = (char)(32 + i);
            float x = (i % 16) * cellW + 1, y = (i / 16) * cellH - m.ascent + (cellH - (m.descent - m.ascent)) / 2;
            canvas.drawText(String.valueOf(c), x, y, paint);
        }
        int[] pixels = new int[bitmap.getWidth() * bitmap.getHeight()];
        bitmap.getPixels(pixels, 0, bitmap.getWidth(), 0, 0, bitmap.getWidth(), bitmap.getHeight());
        bitmap.recycle();
        byte[] alpha = new byte[pixels.length];
        for (int i = 0; i < pixels.length; ++i) alpha[i] = (byte)(pixels[i] >>> 24);
        return alpha;
    }

    public float[] glyphAdvances(int cellH) {
        Paint paint = glyphPaint(cellH);
        float[] out = new float[96];
        for (int i = 0; i < 96; ++i) out[i] = paint.measureText(String.valueOf((char)(32 + i)));
        return out;
    }

    private static Paint glyphPaint(int cellH) {
        Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        paint.setColor(Color.WHITE);
        paint.setTypeface(Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD));
        paint.setTextSize(cellH * 0.72f);
        return paint;
    }

    public void saveSettings(int hudScale, boolean leftHanded, boolean twist, boolean invertPan) {
        getSharedPreferences("settings", MODE_PRIVATE).edit()
            .putInt("hudScale", hudScale).putBoolean("leftHanded", leftHanded).putBoolean("twist", twist).putBoolean("invertPan", invertPan).apply();
    }

    public void showStatus(String text) {
        runOnUiThread(() -> {
            if (status == null) return;
            status.setText(text);
            status.setVisibility(text.isEmpty() ? View.GONE : View.VISIBLE);
        });
    }

    public void leave() { runOnUiThread(this::finish); }

    public void showProblem(String text) {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) return;
            new AlertDialog.Builder(this).setTitle("Could not start the match").setMessage(text)
                .setPositiveButton("Back to setup",(dialog,which) -> finish())
                .setOnCancelListener(dialog -> finish()).show();
        });
    }
}
