package org.battlerealms.skirmish;

import android.content.Context;
import android.content.res.AssetFileDescriptor;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.system.ErrnoException;
import android.system.Os;
import android.system.OsConstants;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

final class GameFolder {
    private final Context context;
    private final Uri tree;
    private final File base;   // app-specific external folder (adb push target), or null for SAF/bundled
    private final boolean bundled;
    private final Map<String, Map<String,String>> directories = new HashMap<>();
    private final Map<String, Map<String,String>> assetDirs = new HashMap<>();
    static final String LOCAL = "local";
    static final String BUNDLED = "bundled";
    private static final String BUNDLED_ROOT = "game";

    GameFolder(Context context, Uri tree) {
        this.context = context;
        this.tree = tree;
        this.base = null;
        this.bundled = false;
    }
    private GameFolder(Context context, File base) {
        this.context = context;
        this.tree = null;
        this.base = base;
        this.bundled = false;
    }
    private GameFolder(Context context) {
        this.context = context;
        this.tree = null;
        this.base = null;
        this.bundled = true;
    }

    /** The app's own external files folder when it holds a Battle Realms install, else null. */
    static GameFolder local(Context context) {
        File dir = context.getExternalFilesDir(null);
        if (dir == null) return null;
        GameFolder folder = new GameFolder(context, dir);
        return folder.resolve("Levels/Levels_Multi.H2O") != null ? folder : null;
    }
    /** Game files packaged directly inside the APK under assets/game/, else null. */
    static GameFolder bundled(Context context) {
        GameFolder folder = new GameFolder(context);
        try {
            return folder.resolveBundled("Levels/Levels_Multi.H2O") != null ? folder : null;
        } catch (IOException ignored) {
            return null;
        }
    }
    static GameFolder from(Context context, String tree) throws IOException {
        if (BUNDLED.equals(tree)) {
            GameFolder folder = bundled(context);
            if (folder == null) throw new IOException("This APK does not contain bundled game files.");
            return folder;
        }
        if (LOCAL.equals(tree)) {
            GameFolder folder = local(context);
            if (folder == null) throw new IOException("The app folder no longer holds the game files.");
            return folder;
        }
        return new GameFolder(context, Uri.parse(tree));
    }

    /** Case-insensitive directory listing inside APK assets. */
    private Map<String,String> assetChildren(String dir) throws IOException {
        Map<String,String> cached = assetDirs.get(dir);
        if (cached != null) return cached;
        Map<String,String> result = new HashMap<>();
        String[] entries = context.getAssets().list(dir);
        if (entries != null) {
            for (String name : entries) result.put(name.toLowerCase(Locale.ROOT), name);
        }
        assetDirs.put(dir, result);
        return result;
    }

    /** Case-insensitive path inside assets/game/. */
    private String resolveBundled(String path) throws IOException {
        String at = BUNDLED_ROOT;
        for (String part : path.split("/")) {
            if (part.isEmpty()) continue;
            String actual = assetChildren(at).get(part.toLowerCase(Locale.ROOT));
            if (actual == null) return null;
            at = at + "/" + actual;
        }
        return at;
    }

    /** Case-insensitive path inside the local folder. */
    private File resolve(String path) {
        File at = base;
        for (String part : path.split("/")) {
            File[] entries = at.listFiles();
            if (entries == null) return null;
            File next = null;
            for (File e : entries) if (e.getName().equalsIgnoreCase(part)) { next = e; break; }
            if (next == null) return null;
            at = next;
        }
        return at;
    }

    private Map<String,String> children(String parent) throws IOException {
        if (directories.containsKey(parent)) return directories.get(parent);
        Map<String,String> result = new HashMap<>();
        Uri list = DocumentsContract.buildChildDocumentsUriUsingTree(tree, parent);
        String[] columns = { DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_DOCUMENT_ID };
        try (Cursor cursor = context.getContentResolver().query(list, columns, null, null, null)) {
            if (cursor == null) throw new IOException("The folder provider did not respond");
            while (cursor.moveToNext()) result.put(cursor.getString(0).toLowerCase(Locale.ROOT), cursor.getString(1));
        }
        directories.put(parent, result);
        return result;
    }

    /** Lower-case names inside a folder of the selected tree, for example AIProfiles. */
    String[] list(String path) throws IOException {
        if (bundled) {
            String dir = resolveBundled(path);
            if (dir == null) throw new IOException("Missing folder " + path);
            return assetChildren(dir).keySet().toArray(new String[0]);
        }
        if (base != null) {
            File dir = resolve(path);
            String[] names = dir == null ? null : dir.list();
            if (names == null) throw new IOException("Missing folder " + path);
            for (int i = 0; i < names.length; ++i) names[i] = names[i].toLowerCase(Locale.ROOT);
            return names;
        }
        String id = DocumentsContract.getTreeDocumentId(tree);
        for (String part : path.split("/")) {
            id = children(id).get(part.toLowerCase(Locale.ROOT));
            if (id == null) throw new IOException("Missing folder " + path);
        }
        return children(id).keySet().toArray(new String[0]);
    }

    /** Returns { fd, startOffset, length }; length < 0 means the whole fd starts at 0. */
    long[] openRange(String path) throws IOException {
        if (bundled) {
            String assetPath = resolveBundled(path);
            if (assetPath == null) throw new IOException("Missing bundled " + path);
            try (AssetFileDescriptor afd = context.getAssets().openFd(assetPath)) {
                try (ParcelFileDescriptor dup = ParcelFileDescriptor.dup(afd.getFileDescriptor())) {
                    return new long[]{ dup.detachFd(), afd.getStartOffset(), afd.getLength() };
                }
            } catch (FileNotFoundException compressed) {
                File copy = File.createTempFile("asset-", ".tmp", context.getCacheDir());
                try {
                    try (InputStream input = context.getAssets().open(assetPath);
                         FileOutputStream output = new FileOutputStream(copy)) {
                        byte[] chunk = new byte[65536];
                        int read;
                        while ((read = input.read(chunk)) != -1) output.write(chunk, 0, read);
                    }
                    try (ParcelFileDescriptor seekable = ParcelFileDescriptor.open(copy, ParcelFileDescriptor.MODE_READ_ONLY)) {
                        return new long[]{ seekable.detachFd(), 0L, -1L };
                    }
                } finally {
                    copy.delete();
                }
            }
        }
        return new long[]{ open(path), 0L, -1L };
    }

    int open(String path) throws IOException {
        if (base != null) {
            File file = resolve(path);
            if (file == null || !file.isFile()) throw new IOException("Missing " + path + " in " + base);
            try (ParcelFileDescriptor fd = ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY)) {
                return fd.detachFd();
            }
        }
        String id = DocumentsContract.getTreeDocumentId(tree);
        for (String part : path.split("/")) {
            id = children(id).get(part.toLowerCase(Locale.ROOT));
            if (id == null) throw new IOException("Missing " + path + ". Choose the game folder containing Levels, Models and Terrain.");
        }
        Uri doc = DocumentsContract.buildDocumentUriUsingTree(tree, id);
        try (ParcelFileDescriptor file = context.getContentResolver().openFileDescriptor(doc, "r")) {
            if (file == null) throw new IOException("Could not open " + path);
            try {
                Os.lseek(file.getFileDescriptor(), 0, OsConstants.SEEK_SET);
                return file.detachFd();
            } catch (ErrnoException pipe) {
                if (pipe.errno != OsConstants.ESPIPE) throw new IOException(pipe);
                // A streaming SAF provider needs a seekable backing file for H2O.
                File copy = File.createTempFile("archive-", ".tmp", context.getCacheDir());
                try {
                    try (InputStream input = new ParcelFileDescriptor.AutoCloseInputStream(file);
                         FileOutputStream output = new FileOutputStream(copy)) {
                        byte[] chunk = new byte[65536];
                        int read;
                        while ((read = input.read(chunk)) != -1) output.write(chunk, 0, read);
                    }
                    try (ParcelFileDescriptor seekable = ParcelFileDescriptor.open(copy, ParcelFileDescriptor.MODE_READ_ONLY)) {
                        return seekable.detachFd();
                    }
                } finally {
                    copy.delete();
                }
            }
        }
    }
}
