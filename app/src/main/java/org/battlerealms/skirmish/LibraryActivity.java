package org.battlerealms.skirmish;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.widget.*;
import java.util.Arrays;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public final class LibraryActivity extends Activity {
    static { System.loadLibrary("SDL2"); System.loadLibrary("main"); }
    private static native String[] mapNames(int fd);
    private static final int PICK = 7;
    private final ExecutorService io = Executors.newSingleThreadExecutor();
    private Uri root;
    private TextView state;
    private Spinner maps;
    private Button play;

    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(0xff192824);
        scroll.setFillViewport(true);
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER_VERTICAL);
        layout.setPadding(dp(28), dp(36), dp(28), dp(36));
        scroll.addView(layout);
        TextView title = new TextView(this);
        title.setText("Battle Realms");
        title.setTextSize(36); title.setTypeface(Typeface.SERIF); title.setTextColor(0xffe8d8ac);
        layout.addView(title);
        TextView mode = new TextView(this);
        mode.setText("Skirmish map viewer"); mode.setTextSize(20);
        layout.addView(mode);
        state = new TextView(this);
        state.setPadding(0,dp(14),0,dp(12));
        state.setText("Choose the Battle Realms folder containing Levels, Terrain and Models.");
        layout.addView(state);
        Button folder = new Button(this);
        folder.setText("Choose game folder");
        folder.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE)
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION), PICK));
        layout.addView(folder);
        maps = new Spinner(this);
        maps.setContentDescription("Multiplayer map");
        maps.setMinimumHeight(dp(48));
        layout.addView(maps);
        play = new Button(this);
        play.setText("Open map"); play.setEnabled(false);
        play.setOnClickListener(v -> {
            Intent launch = new Intent(this,MapActivity.class);
            launch.putExtra("tree",root.toString());
            launch.putExtra("map",maps.getSelectedItem().toString());
            startActivity(launch);
        });
        layout.addView(play);
        setContentView(scroll);
        String existing = getPreferences(MODE_PRIVATE).getString("tree",null);
        if (existing!=null) load(Uri.parse(existing));
    }

    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if (request!=PICK || result!=RESULT_OK || data==null || data.getData()==null) return;
        Uri selected = data.getData();
        try {
            getContentResolver().takePersistableUriPermission(selected,Intent.FLAG_GRANT_READ_URI_PERMISSION);
            load(selected);
        } catch (SecurityException denied) {
            state.setText("Folder permission was denied. Choose the folder again.");
        }
    }

    private void load(Uri selected) {
        root=selected;
        play.setEnabled(false);
        maps.setVisibility(View.GONE);
        state.setText("Reading multiplayer maps…");
        io.execute(() -> {
            try {
                String[] names=mapNames(new GameFolder(this,selected).open("Levels/Levels_Multi.H2O"));
                if (names.length==0) throw new IllegalStateException("No multiplayer maps found.");
                Arrays.sort(names,String.CASE_INSENSITIVE_ORDER);
                runOnUiThread(() -> {
                    if (isDestroyed() || !selected.equals(root)) return;
                    getPreferences(MODE_PRIVATE).edit().putString("tree",selected.toString()).apply();
                    ArrayAdapter<String> adapter=new ArrayAdapter<>(this,android.R.layout.simple_spinner_dropdown_item,names);
                    maps.setAdapter(adapter);
                    int crescent=Arrays.asList(names).indexOf("[ZE] Crescent Island.bre");
                    maps.setSelection(Math.max(0,crescent));
                    maps.setVisibility(View.VISIBLE); play.setEnabled(true);
                    state.setText(names.length+" multiplayer maps available");
                });
            } catch (Exception ex) {
                runOnUiThread(() -> { if (!isDestroyed() && selected.equals(root)) state.setText(ex.getMessage()); });
            }
        });
    }

    @Override protected void onDestroy() {
        io.shutdownNow();
        super.onDestroy();
    }
}
