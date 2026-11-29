package org.battlerealms.skirmish;

import android.app.Activity;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.widget.*;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Skirmish setup: game folder, map, both clans, AI profile and HUD settings. */
public final class LibraryActivity extends Activity {
    static { System.loadLibrary("SDL2"); System.loadLibrary("main"); }
    private static native String[] mapNames(int fd, long offset, long length);
    private static final int PICK = 7;
    // Enum_ClanType codes for the four playable clans.
    static final String[] CLANS = {"Dragon", "Serpent", "Lotus", "Wolf"};
    static final int[] CLAN_CODES = {0, 3, 2, 5};
    private final ExecutorService io = Executors.newSingleThreadExecutor();
    private Uri root;
    private String rootName;   // GameFolder.LOCAL or the SAF tree URI string
    private TextView state;
    private Spinner maps, clan, enemy, profile;
    private Button play;
    private SeekBar scale;
    private CheckBox left, twist, invertPan;

    private int dp(int n) { return Math.round(n * getResources().getDisplayMetrics().density); }

    private Spinner spinner(LinearLayout parent, String label, String[] items) {
        TextView caption = new TextView(this);
        caption.setText(label); caption.setPadding(0, dp(10), 0, 0);
        parent.addView(caption);
        Spinner s = new Spinner(this);
        s.setContentDescription(label);
        s.setMinimumHeight(dp(48));
        if (items != null) s.setAdapter(new ArrayAdapter<>(this, android.R.layout.simple_spinner_dropdown_item, items));
        parent.addView(s);
        return s;
    }

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        SharedPreferences prefs = getSharedPreferences("settings", MODE_PRIVATE);
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(0xff192824);
        scroll.setFillViewport(true);
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setPadding(dp(28), dp(24), dp(28), dp(24));
        scroll.addView(layout);
        TextView title = new TextView(this);
        title.setText("Battle Realms");
        title.setTextSize(34); title.setTypeface(Typeface.SERIF); title.setTextColor(0xffe8d8ac);
        layout.addView(title);
        TextView mode = new TextView(this);
        mode.setText("Skirmish"); mode.setTextSize(20);
        layout.addView(mode);
        state = new TextView(this);
        state.setPadding(0, dp(10), 0, dp(8));
        state.setText("Choose the Battle Realms folder containing Levels, Terrain, Models and Sound.");
        layout.addView(state);
        Button folder = new Button(this);
        folder.setText("Choose game folder");
        folder.setMinimumHeight(dp(48));
        folder.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE)
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION), PICK));
        layout.addView(folder);
        maps = spinner(layout, "Map", null);
        clan = spinner(layout, "Your clan", CLANS);
        enemy = spinner(layout, "Opponent clan", CLANS);
        enemy.setSelection(1);
        profile = spinner(layout, "Opponent AI profile", new String[]{"Kenji"});

        TextView hud = new TextView(this);
        hud.setPadding(0, dp(12), 0, 0);
        layout.addView(hud);
        scale = new SeekBar(this);
        scale.setMax(50);
        scale.setProgress(prefs.getInt("hudScale", 100) - 80);
        scale.setMinimumHeight(dp(48));
        scale.setContentDescription("HUD scale");
        SeekBar.OnSeekBarChangeListener update = new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar s, int p, boolean user) { hud.setText("HUD scale " + (80 + p) + "%"); }
            @Override public void onStartTrackingTouch(SeekBar s) {}
            @Override public void onStopTrackingTouch(SeekBar s) {}
        };
        scale.setOnSeekBarChangeListener(update);
        update.onProgressChanged(scale, scale.getProgress(), false);
        layout.addView(scale);
        left = new CheckBox(this);
        left.setText("Left-handed layout (minimap right, commands left)");
        left.setChecked(prefs.getBoolean("leftHanded", false)); left.setMinimumHeight(dp(48));
        layout.addView(left);
        twist = new CheckBox(this);
        twist.setText("Two-finger twist rotates the camera");
        twist.setChecked(prefs.getBoolean("twist", false)); twist.setMinimumHeight(dp(48));
        layout.addView(twist);
        invertPan = new CheckBox(this);
        invertPan.setText("Invert Pan (push camera)");
        invertPan.setChecked(prefs.getBoolean("invertPan", false)); invertPan.setMinimumHeight(dp(48));
        layout.addView(invertPan);

        play = new Button(this);
        play.setText("Start skirmish"); play.setEnabled(false);
        play.setMinimumHeight(dp(56));
        play.setOnClickListener(v -> start(false));
        layout.addView(play);
        setContentView(scroll);
        // Prefer files pushed to the app folder (developer override), then files bundled inside the APK.
        String autoSource = null;
        if (GameFolder.local(this) != null) autoSource = GameFolder.LOCAL;
        else if (GameFolder.bundled(this) != null) autoSource = GameFolder.BUNDLED;
        if (autoSource != null) {
            if (!getIntent().getBooleanExtra("autostart", false)) { openMenu(autoSource); return; }
            loadFolder(autoSource); return;
        }
        String existing = prefs.getString("tree", null);
        // Folder grants saved by the earlier map viewer used the activity preferences.
        if (existing == null) existing = getPreferences(MODE_PRIVATE).getString("tree", null);
        if (existing != null) load(Uri.parse(existing));
    }
    /** The native title and setup screens take over once the game folder is known. */
    private void openMenu(String tree) {
        Intent launch = new Intent(this, MapActivity.class);
        launch.putExtra("tree", tree);
        launch.putExtra("menu", true);
        launch.putExtra("map", "[ZE] Crescent Island.bre");
        launch.putExtra("clan", 0); launch.putExtra("enemy", 3); launch.putExtra("profile", "shinja");
        startActivity(launch);
        finish();
    }
    private void loadFolder(String tree) {
        rootName = tree;
        load(null);
    }

    /** Also used by the device gate: autoplay lets the AI command both sides. */
    void start(boolean autoplay) {
        getSharedPreferences("settings", MODE_PRIVATE).edit()
            .putInt("hudScale", 80 + scale.getProgress()).putBoolean("leftHanded", left.isChecked())
            .putBoolean("twist", twist.isChecked()).putBoolean("invertPan", invertPan.isChecked()).apply();
        Intent launch = new Intent(this, MapActivity.class);
        launch.putExtra("tree", rootName);
        launch.putExtra("map", maps.getSelectedItem().toString());
        launch.putExtra("clan", CLAN_CODES[clan.getSelectedItemPosition()]);
        launch.putExtra("enemy", CLAN_CODES[enemy.getSelectedItemPosition()]);
        launch.putExtra("profile", profile.getSelectedItem().toString());
        launch.putExtra("autoplay", autoplay || getIntent().getBooleanExtra("autoplay", false));
        launch.putExtra("speed", getIntent().getIntExtra("speed", 1));
        launch.putExtra("mute", getIntent().getBooleanExtra("mute", false));
        startActivity(launch);
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri selected = data.getData();
        try {
            getContentResolver().takePersistableUriPermission(selected, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            load(selected);
        } catch (SecurityException denied) {
            state.setText("Folder permission was denied. Choose the folder again.");
        }
    }

    private void load(Uri selected) {
        root = selected;
        if (selected != null) rootName = selected.toString();
        final String which = rootName;
        play.setEnabled(false);
        state.setText("Reading multiplayer maps…");
        io.execute(() -> {
            try {
                GameFolder game = GameFolder.from(this, which);
                long[] ref = game.openRange("Levels/Levels_Multi.H2O");
                String[] names = mapNames((int) ref[0], ref[1], ref[2]);
                if (names.length == 0) throw new IllegalStateException("No multiplayer maps found.");
                Arrays.sort(names, String.CASE_INSENSITIVE_ORDER);
                List<String> profiles = new ArrayList<>();
                try {
                    for (String n : game.list("AIProfiles"))
                        if (n.endsWith(".ini")) profiles.add(n.substring(0, n.length() - 4));
                } catch (Exception missing) { profiles.add("kenji"); }
                profiles.sort(String.CASE_INSENSITIVE_ORDER);
                runOnUiThread(() -> {
                    if (isDestroyed() || !which.equals(rootName)) return;
                    if (selected != null) getSharedPreferences("settings", MODE_PRIVATE).edit().putString("tree", which).apply();
                    maps.setAdapter(new ArrayAdapter<>(this, android.R.layout.simple_spinner_dropdown_item, names));
                    maps.setSelection(Math.max(0, Arrays.asList(names).indexOf("[ZE] Crescent Island.bre")));
                    String[] p = profiles.toArray(new String[0]);
                    profile.setAdapter(new ArrayAdapter<>(this, android.R.layout.simple_spinner_dropdown_item, p));
                    profile.setSelection(Math.max(0, profiles.indexOf("shinja")));
                    play.setEnabled(true);
                    String origin = GameFolder.BUNDLED.equals(which) ? " (bundled in APK)" : selected == null ? " (app folder)" : "";
                    state.setText(names.length + " multiplayer maps, " + p.length + " AI profiles" + origin);
                    // Device gate hook: start immediately with the intent's map and clans.
                    if (getIntent().getBooleanExtra("autostart", false)) {
                        String wanted = getIntent().getStringExtra("map");
                        if (wanted != null && Arrays.asList(names).contains(wanted)) maps.setSelection(Arrays.asList(names).indexOf(wanted));
                        start(false);
                    }
                });
            } catch (Exception ex) {
                runOnUiThread(() -> { if (!isDestroyed() && which.equals(rootName)) state.setText(ex.getMessage()); });
            }
        });
    }

    @Override protected void onDestroy() {
        io.shutdownNow();
        super.onDestroy();
    }
}
