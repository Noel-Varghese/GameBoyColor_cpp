package io.github.noelvarghese.learnboy;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.widget.Toast;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

public class LearnBoyActivity extends SDLActivity {
    private static final int OPEN = 0x5100;
    private static final int CREATE = 0x5200;
    private static final int TREE = 0x5300;
    private static final int MOST_FILES = 2000;
    private static final int DEEPEST_FOLDER = 3;
    private static final long BIGGEST_FILE = 64L * 1024 * 1024;
    private static final ArrayDeque<String> picked = new ArrayDeque<>();

    private static String folder = "";
    private static String kinds = "";
    private static boolean many;
    private static String exportPath = "";
    private static Uri exportTarget;

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        getWindow().getDecorView().setBackgroundColor(Color.BLACK);
    }

    public static void pickFile(int what, String into, String types, boolean multiple) {
        folder = into;
        kinds = types;
        many = multiple;
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, multiple);
        launch(intent, OPEN + what);
    }

    public static void pickFolder(int what, String into, String types) {
        folder = into;
        kinds = types;
        many = true;
        launch(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), TREE + what);
    }

    public static void createFile(int what, String into, String name) {
        new File(into).mkdirs();
        exportPath = new File(into, name).getPath();
        exportTarget = null;
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("application/octet-stream");
        intent.putExtra(Intent.EXTRA_TITLE, name);
        launch(intent, CREATE + what);
    }

    public static String takePicked() {
        synchronized (picked) {
            return picked.poll();
        }
    }

    public static void fileWritten(String path) {
        final Activity activity = mSingleton;
        if (activity == null || exportTarget == null || !path.equals(exportPath)) {
            return;
        }
        try (InputStream in = new FileInputStream(path);
             OutputStream out = activity.getContentResolver().openOutputStream(exportTarget, "wt")) {
            copy(in, out);
        } catch (IOException | RuntimeException e) {
            say("Could not write the exported file");
        }
        exportTarget = null;
        new File(path).delete();
    }

    public static int[] loadImage(String name) {
        final Activity activity = mSingleton;
        if (activity == null) {
            return null;
        }
        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inPremultiplied = false;
        try (InputStream in = activity.getAssets().open(name)) {
            Bitmap bitmap = BitmapFactory.decodeStream(in, null, options);
            if (bitmap == null) {
                return null;
            }
            final int width = bitmap.getWidth();
            final int height = bitmap.getHeight();
            if (width > 1024 || height > 1024) {
                return null;
            }
            final int[] out = new int[2 + width * height];
            out[0] = width;
            out[1] = height;
            bitmap.getPixels(out, 2, width, 0, 0, width, height);
            bitmap.recycle();
            return out;
        } catch (IOException | RuntimeException e) {
            return null;
        }
    }

    private static void launch(Intent intent, int request) {
        if (mSingleton == null) {
            return;
        }
        try {
            mSingleton.startActivityForResult(intent, request);
        } catch (ActivityNotFoundException e) {
            say("This phone has no file picker");
        }
    }

    private static void say(final String text) {
        final Activity activity = mSingleton;
        if (activity != null) {
            activity.runOnUiThread(() -> Toast.makeText(activity, text, Toast.LENGTH_LONG).show());
        }
    }

    private static void give(int what, String path) {
        synchronized (picked) {
            picked.add(what + "\n" + path);
        }
    }

    private static void copy(InputStream in, OutputStream out) throws IOException {
        if (in == null || out == null) {
            throw new IOException("no stream");
        }
        byte[] buffer = new byte[65536];
        long total = 0;
        int got;
        while ((got = in.read(buffer)) > 0) {
            total += got;
            if (total > BIGGEST_FILE) {
                throw new IOException("file too big");
            }
            out.write(buffer, 0, got);
        }
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        final int kind = request & 0xFF00;
        if (kind != OPEN && kind != CREATE && kind != TREE) {
            super.onActivityResult(request, result, data);
            return;
        }
        if (result != Activity.RESULT_OK || data == null) {
            return;
        }
        final int what = request & 0xFF;
        if (kind == TREE) {
            final Uri tree = data.getData();
            if (tree != null) {
                new Thread(() -> bringInFolder(what, tree)).start();
            }
            return;
        }
        if (kind == CREATE) {
            exportTarget = data.getData();
            if (exportTarget != null) {
                give(what, exportPath);
            }
            return;
        }
        final List<Uri> files = new ArrayList<>();
        ClipData several = data.getClipData();
        if (several != null) {
            for (int i = 0; i < several.getItemCount(); i++) {
                files.add(several.getItemAt(i).getUri());
            }
        } else if (data.getData() != null) {
            files.add(data.getData());
        }
        new Thread(() -> bringIn(what, files)).start();
    }

    private void bringIn(int what, List<Uri> files) {
        final String into = folder;
        new File(into).mkdirs();
        String last = null;
        int refused = 0;
        for (Uri uri : files) {
            String name = nameOf(uri);
            if (name == null || !wanted(name)) {
                refused++;
                continue;
            }
            File part = new File(into, name + ".part");
            File done = new File(into, name);
            try (InputStream in = getContentResolver().openInputStream(uri);
                 OutputStream out = new FileOutputStream(part)) {
                copy(in, out);
            } catch (IOException | RuntimeException e) {
                part.delete();
                refused++;
                continue;
            }
            if (part.renameTo(done)) {
                last = done.getPath();
            } else {
                part.delete();
                refused++;
            }
        }
        if (refused > 0) {
            say("Skipped " + refused + " file(s). Pick " + kinds.replace(";", ", ") + " files.");
        }
        if (last != null) {
            give(what, many ? into : last);
        }
    }

    private void bringInFolder(int what, Uri tree) {
        final List<Uri> games = new ArrayList<>();
        final List<Uri> saves = new ArrayList<>();
        try {
            look(tree, DocumentsContract.getTreeDocumentId(tree), 0, games, saves);
        } catch (RuntimeException e) {
            say("Could not read that folder");
            return;
        }
        if (games.isEmpty()) {
            say("No " + kinds.replace(";", ", ") + " games in that folder");
            return;
        }
        keepSaves(saves);
        bringIn(what, games);
    }

    private void look(Uri tree, String id, int depth, List<Uri> games, List<Uri> saves) {
        Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, id);
        String[] wantedColumns = {DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME, DocumentsContract.Document.COLUMN_MIME_TYPE};
        try (Cursor cursor = getContentResolver().query(children, wantedColumns, null, null, null)) {
            while (cursor != null && cursor.moveToNext() && games.size() + saves.size() < MOST_FILES) {
                String child = cursor.getString(0);
                String name = cursor.getString(1);
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(cursor.getString(2))) {
                    if (depth < DEEPEST_FOLDER) {
                        look(tree, child, depth + 1, games, saves);
                    }
                } else if (name != null && wanted(name)) {
                    games.add(DocumentsContract.buildDocumentUriUsingTree(tree, child));
                } else if (name != null && name.toLowerCase(Locale.ROOT).endsWith(".sav")) {
                    saves.add(DocumentsContract.buildDocumentUriUsingTree(tree, child));
                }
            }
        }
    }

    private void keepSaves(List<Uri> saves) {
        new File(folder).mkdirs();
        for (Uri uri : saves) {
            String name = nameOf(uri);
            if (name == null) {
                continue;
            }
            File done = new File(folder, name);
            if (done.exists()) {
                continue;
            }
            File part = new File(folder, name + ".part");
            try (InputStream in = getContentResolver().openInputStream(uri);
                 OutputStream out = new FileOutputStream(part)) {
                copy(in, out);
            } catch (IOException | RuntimeException e) {
                part.delete();
                continue;
            }
            if (!part.renameTo(done)) {
                part.delete();
            }
        }
    }

    private String nameOf(Uri uri) {
        String name = null;
        try (Cursor cursor = getContentResolver().query(uri, new String[] {OpenableColumns.DISPLAY_NAME},
                null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                name = cursor.getString(0);
            }
        } catch (RuntimeException e) {
            return null;
        }
        if (name == null) {
            name = uri.getLastPathSegment();
        }
        if (name == null) {
            return null;
        }
        name = new File(name).getName().replaceAll("[\\x{10000}-\\x{10FFFF}\\p{Cntrl}]", "_");
        return name.isEmpty() || name.startsWith(".") ? null : name;
    }

    private static boolean wanted(String name) {
        String lower = name.toLowerCase(Locale.ROOT);
        for (String kind : kinds.split(";")) {
            if (lower.endsWith("." + kind)) {
                return true;
            }
        }
        return false;
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (isFinishing()) {
            System.exit(0);
        }
    }
}
