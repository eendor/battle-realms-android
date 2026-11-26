package org.battlerealms.skirmish;

import android.app.AlertDialog;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.widget.RelativeLayout;
import android.widget.TextView;
import java.io.IOException;
import org.libsdl.app.SDLActivity;

public final class MapActivity extends SDLActivity {
    private GameFolder folder;
    private TextView status;
    @Override protected void onCreate(Bundle saved) {
        folder = new GameFolder(this, Uri.parse(getIntent().getStringExtra("tree")));
        super.onCreate(saved);
        if (mLayout == null) return;
        status = new TextView(this);
        status.setTextColor(0xfff7eed5); status.setBackgroundColor(0xb028302b);
        int pad = Math.round(8 * getResources().getDisplayMetrics().density);
        status.setPadding(pad,pad/2,pad,pad/2);
        status.setText("Loading " + getIntent().getStringExtra("map"));
        RelativeLayout.LayoutParams lp = new RelativeLayout.LayoutParams(-2,-2);
        lp.addRule(RelativeLayout.ALIGN_PARENT_TOP);
        lp.setMargins(pad,pad,pad,pad);
        status.setGravity(Gravity.CENTER_VERTICAL);
        mLayout.addView(status,lp);
    }
    @Override protected String[] getArguments() { return new String[]{getIntent().getStringExtra("map")}; }

    public int openAsset(String path) throws IOException { return folder.open(path); }

    public void showStatus(String text) {
        runOnUiThread(() -> { if (status != null) status.setText(text); });
    }

    public void showProblem(String text) {
        runOnUiThread(() -> {
            if (isFinishing() || isDestroyed()) return;
            new AlertDialog.Builder(this).setTitle("Could not open map").setMessage(text)
                .setPositiveButton("Back to maps",(dialog,which) -> finish())
                .setOnCancelListener(dialog -> finish()).show();
        });
    }
}
