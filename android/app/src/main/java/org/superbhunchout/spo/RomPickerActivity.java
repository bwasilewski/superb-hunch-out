package org.superbhunchout.spo;

import android.app.Activity;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.security.MessageDigest;
import java.util.Arrays;

/**
 * First-run screen. The game is built from your own ROM, which is not part of this app: pick the file, it is
 * checked against the expected SHA-1 (the recompiled code only matches that exact ROM), and a private copy is kept
 * in the app's own storage as spo_usa.sfc. The native code reads that file.
 */
public class RomPickerActivity extends Activity {
    static final String ROM_SHA1 = "3604c855790f37db567e9b425252625045f86697";
    static final String ROM_NAME = "spo_usa.sfc";
    private static final int REQ_PICK = 1;
    private TextView status;
    private Button pickButton;

    private File romFile() { return new File(getFilesDir(), ROM_NAME); }

    private static String sha1(byte[] b, int off, int len) throws Exception {
        MessageDigest md = MessageDigest.getInstance("SHA-1");
        md.update(b, off, len);
        StringBuilder sb = new StringBuilder();
        for (byte x : md.digest()) sb.append(String.format("%02x", x));
        return sb.toString();
    }

    /** The ROM bytes without a 512-byte copier header, if there is one. */
    private static int headerLen(int total) { return (total & 0x3FF) == 0x200 ? 0x200 : 0; }

    private boolean installedRomIsValid() {
        File f = romFile();
        if (!f.isFile()) return false;
        try (FileInputStream in = new FileInputStream(f)) {
            byte[] b = new byte[(int) f.length()];
            int n = 0, r;
            while (n < b.length && (r = in.read(b, n, b.length - n)) > 0) n += r;
            return n == b.length && sha1(b, 0, n).equals(ROM_SHA1);
        } catch (Exception e) {
            return false;
        }
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (installedRomIsValid()) { startGame(); return; }
        romFile().delete();

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setGravity(Gravity.CENTER);
        root.setPadding(48, 48, 48, 48);
        TextView title = new TextView(this);
        title.setText("Superb Hunch Out");
        title.setTextSize(28);
        title.setGravity(Gravity.CENTER);
        TextView help = new TextView(this);
        help.setText("This app does not contain the game. Choose your own copy of the Super Punch-Out!! (USA) ROM.\n"
                + "It is checked, then copied into this app's private storage.");
        help.setGravity(Gravity.CENTER);
        help.setPadding(0, 24, 0, 24);
        final Button pick = new Button(this);
        pickButton = pick;
        pick.setText("Choose ROM file");
        pick.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                i.addCategory(Intent.CATEGORY_OPENABLE);
                i.setType("*/*");
                startActivityForResult(i, REQ_PICK);
            }
        });
        status = new TextView(this);
        status.setGravity(Gravity.CENTER);
        status.setPadding(0, 24, 0, 0);
        root.addView(title);
        root.addView(help);
        root.addView(pick);
        root.addView(status);
        setContentView(root);
    }

    @Override
    protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (req != REQ_PICK || res != RESULT_OK || data == null || data.getData() == null) return;
        final Uri uri = data.getData();
        status.setText("Checking the file...");
        pickButton.setEnabled(false);
        // Reading, hashing and copying a few megabytes can take a while on slow storage: not on the UI thread.
        new Thread(new Runnable() {
            @Override public void run() {
                String result = null;
                boolean ok = false;
                try {
                    result = importRom(uri);
                    ok = result == null;
                } catch (Exception e) {
                    result = "Could not read that file: " + e.getMessage();
                }
                final String msg = result;
                final boolean done = ok;
                runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (isFinishing()) return;
                        if (done) { startGame(); return; }
                        status.setText(msg);
                        pickButton.setEnabled(true);
                    }
                });
            }
        }, "rom-import").start();
    }

    /** Reads the chosen file, checks it, and stores it. Returns null on success, else a message for the user. */
    private String importRom(Uri uri) throws Exception {
        try (InputStream in = getContentResolver().openInputStream(uri)) {
            if (in == null) throw new Exception("the file could not be opened.");
            ByteArrayOutputStream bo = new ByteArrayOutputStream(3 << 20);
            byte[] buf = new byte[1 << 16];
            int r;
            while ((r = in.read(buf)) > 0) {
                bo.write(buf, 0, r);
                if (bo.size() > (8 << 20)) return "That file is too big to be the ROM.";
            }
            byte[] all = bo.toByteArray();
            int skip = headerLen(all.length);
            byte[] rom = Arrays.copyOfRange(all, skip, all.length);
            if (!sha1(rom, 0, rom.length).equals(ROM_SHA1))
                return "That is not the expected ROM (SHA-1 does not match the USA release). Nothing was kept.";
            File tmp = new File(getFilesDir(), ROM_NAME + ".tmp");
            try (FileOutputStream out = new FileOutputStream(tmp)) { out.write(rom); out.getFD().sync(); }
            if (!tmp.renameTo(romFile())) { tmp.delete(); return "Could not store the ROM."; }
            return null;
        }
    }

    private void startGame() {
        Intent i = new Intent(this, SpoActivity.class);
        if (getIntent() != null && getIntent().hasExtra("args")) i.putExtra("args", getIntent().getStringExtra("args"));
        startActivity(i);
        finish();
    }
}
