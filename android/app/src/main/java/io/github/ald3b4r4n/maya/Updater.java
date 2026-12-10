// Maya - in-app updates for the Android version.
//
// Looks at the project's GitHub releases for a newer Maya-<ver>-android-arm64.apk,
// downloads it (checked against its .sha256 file when the release has one, and
// against this app's package name and version) and hands it to the system
// installer through a PackageInstaller session. Android asks the user to confirm,
// and refuses an APK signed with another key.
package io.github.ald3b4r4n.maya;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.MessageDigest;
import java.util.Locale;

final class Updater {

    private static final String RELEASES = "https://api.github.com/repos/Ald3b4r4n/Maya/releases?per_page=15";
    private static final String APK_SUFFIX = "-android-arm64.apk";
    private static final String ACTION_STATUS = "io.github.ald3b4r4n.maya.UPDATE_STATUS";

    // States, shared with src/frontend/ui.cpp
    static final int IDLE = 0, CHECKING = 1, CURRENT = 2, AVAILABLE = 3, DOWNLOADING = 4, INSTALLING = 5, ERROR = 6;

    private static final Object lock = new Object();
    private static int state = IDLE;
    private static String version = "";   // newest version on GitHub, e.g. 0.8.3
    private static String message = "";
    private static String notes = "";
    private static String apkUrl = "", shaUrl = "", apkName = "";
    private static long apkSize = 0, received = 0;
    private static File ready;             // downloaded and checked APK
    private static boolean wantInstall;    // waiting for "install unknown apps" to be allowed
    private static boolean receiverOn;

    private Updater() {}

    // "state\nversion\nprogress (0..1000, -1 unknown)\nmessage\nnotes"
    static String status() {
        synchronized (lock) {
            long p = state == DOWNLOADING ? (apkSize > 0 ? Math.min(1000, received * 1000 / apkSize) : -1) : 0;
            return state + "\n" + version + "\n" + p + "\n" + message + "\n" + notes;
        }
    }

    private static void set(int s, String msg) {
        synchronized (lock) {
            state = s;
            message = msg == null ? "" : msg;
        }
    }

    // ------------------------------------------------------------ check

    static void check(final Context ctx, final boolean manual) {
        synchronized (lock) {
            if (state == CHECKING || state == DOWNLOADING || state == INSTALLING) return;
            state = CHECKING;
            message = "Checking for updates...";
        }
        new Thread(() -> {
            try {
                findNewest(ctx.getApplicationContext());
            } catch (Exception e) {
                // The automatic check at start stays quiet when offline.
                set(manual ? ERROR : IDLE, manual ? "Could not check for updates: " + reason(e) : "");
            }
        }, "Maya-update-check").start();
    }

    private static void findNewest(Context ctx) throws Exception {
        final long installed = installedCode(ctx);
        JSONArray releases = new JSONArray(new String(get(RELEASES), "UTF-8"));
        long best = -1;
        JSONObject bestRel = null, bestApk = null, bestSha = null;
        for (int i = 0; i < releases.length(); i++) {
            JSONObject r = releases.getJSONObject(i);
            if (r.optBoolean("draft")) continue;
            long code = versionCode(r.optString("tag_name"));
            if (code <= best) continue;
            JSONArray assets = r.optJSONArray("assets");
            if (assets == null) continue;
            JSONObject apk = null, sha = null;
            for (int k = 0; k < assets.length(); k++) {
                JSONObject a = assets.getJSONObject(k);
                String n = a.optString("name");
                if (n.endsWith(APK_SUFFIX)) apk = a;
                else if (n.endsWith(APK_SUFFIX + ".sha256")) sha = a;
            }
            if (apk == null) continue;
            best = code;
            bestRel = r;
            bestApk = apk;
            bestSha = sha;
        }
        synchronized (lock) {
            if (bestRel == null || best <= installed) {
                state = CURRENT;
                message = "Maya is up to date.";
                return;
            }
            String v = bestRel.optString("tag_name");
            if (v.startsWith("v")) v = v.substring(1);
            if (!v.equals(version)) ready = null;  // a newer one than the APK already fetched
            version = v;
            notes = bestRel.optString("body", "");
            apkUrl = bestApk.optString("browser_download_url");
            apkName = bestApk.optString("name");
            apkSize = bestApk.optLong("size");
            shaUrl = bestSha != null ? bestSha.optString("browser_download_url") : "";
            state = AVAILABLE;
            message = "Version " + v + " is available.";
        }
    }

    // ------------------------------------------------------------ download and install

    // From the menu's "Download and install" (SDL thread).
    static void install(final Activity a) {
        synchronized (lock) {
            if (state == CHECKING || state == DOWNLOADING || state == INSTALLING) return;
            if (apkUrl.isEmpty()) return;
        }
        if (Build.VERSION.SDK_INT >= 26 && !a.getPackageManager().canRequestPackageInstalls()) {
            // Android asks once: allow Maya to install apps. resumed() goes on.
            synchronized (lock) {
                wantInstall = true;
                message = "Allow Maya to install the update, then come back.";
            }
            a.runOnUiThread(() -> {
                try {
                    a.startActivity(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                                               Uri.parse("package:" + a.getPackageName())));
                } catch (Exception e) {
                    set(ERROR, "Could not open the install permission screen: " + reason(e));
                }
            });
            return;
        }
        set(DOWNLOADING, "Downloading...");
        new Thread(() -> {
            try {
                File f;
                synchronized (lock) { f = ready; }
                if (f == null || !f.isFile()) f = download(a);
                synchronized (lock) { ready = f; }
                set(INSTALLING, "Waiting for the installer...");
                commit(a, f);
            } catch (Exception e) {
                set(ERROR, "Update failed: " + reason(e));
            }
        }, "Maya-update").start();
    }

    // Activity resumed: back from the permission screen.
    static void resumed(Activity a) {
        boolean go;
        synchronized (lock) {
            go = wantInstall;
            wantInstall = false;
        }
        if (go) {
            if (a.getPackageManager().canRequestPackageInstalls()) install(a);
            else set(AVAILABLE, "Installing updates needs the permission to install apps from Maya.");
        }
    }

    private static File download(Context ctx) throws Exception {
        String url, sha, name;
        synchronized (lock) {
            url = apkUrl;
            sha = shaUrl;
            name = apkName;
            received = 0;
        }
        File dir = new File(ctx.getCacheDir(), "update");
        File[] old = dir.listFiles();
        if (old != null) for (File o : old) o.delete();
        if (!dir.isDirectory() && !dir.mkdirs()) throw new Exception("no room in the app's cache");
        File out = new File(dir, name.replaceAll("[^A-Za-z0-9._-]", "_"));
        MessageDigest md = MessageDigest.getInstance("SHA-256");

        HttpURLConnection c = open(url);
        try {
            long len = c.getContentLengthLong();
            if (len > 0) synchronized (lock) { apkSize = len; }
            try (InputStream in = c.getInputStream(); OutputStream o = new FileOutputStream(out)) {
                byte[] buf = new byte[1 << 16];
                for (int n; (n = in.read(buf)) > 0;) {
                    o.write(buf, 0, n);
                    md.update(buf, 0, n);
                    synchronized (lock) { received += n; }
                }
            }
        } finally {
            c.disconnect();
        }
        final String got = hex(md.digest());

        if (!sha.isEmpty()) {
            String want = new String(get(sha), "UTF-8").trim().split("\\s+")[0].toLowerCase(Locale.ROOT);
            if (!want.equals(got)) {
                out.delete();
                throw new Exception("the download is damaged (checksum does not match)");
            }
        }
        PackageManager pm = ctx.getPackageManager();
        PackageInfo pi = pm.getPackageArchiveInfo(out.getAbsolutePath(), 0);
        if (pi == null || !ctx.getPackageName().equals(pi.packageName)) {
            out.delete();
            throw new Exception("the file is not a Maya APK");
        }
        if (code(pi) <= installedCode(ctx)) {
            out.delete();
            throw new Exception("the APK is not newer than this version");
        }
        return out;
    }

    private static void commit(Activity a, File apk) throws Exception {
        registerReceiver(a);
        PackageInstaller pi = a.getPackageManager().getPackageInstaller();
        PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        params.setAppPackageName(a.getPackageName());
        params.setSize(apk.length());
        int id = pi.createSession(params);
        PackageInstaller.Session s = pi.openSession(id);
        try {
            try (InputStream in = new FileInputStream(apk); OutputStream out = s.openWrite("base.apk", 0, apk.length())) {
                byte[] buf = new byte[1 << 16];
                for (int n; (n = in.read(buf)) > 0;) out.write(buf, 0, n);
                s.fsync(out);
            }
            Intent i = new Intent(ACTION_STATUS).setPackage(a.getPackageName());
            int flags = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);
            PendingIntent p = PendingIntent.getBroadcast(a, id, i, flags);
            s.commit(p.getIntentSender());
        } catch (Exception e) {
            s.abandon();
            throw e;
        } finally {
            s.close();
        }
    }

    private static void registerReceiver(Activity a) {
        synchronized (lock) {
            if (receiverOn) return;
            receiverOn = true;
        }
        final Context app = a.getApplicationContext();
        BroadcastReceiver r = new BroadcastReceiver() {
            @Override
            public void onReceive(Context ctx, Intent intent) {
                int st = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
                switch (st) {
                case PackageInstaller.STATUS_PENDING_USER_ACTION: {
                    Intent confirm = Build.VERSION.SDK_INT >= 33 ? intent.getParcelableExtra(Intent.EXTRA_INTENT, Intent.class)
                                                                 : intent.getParcelableExtra(Intent.EXTRA_INTENT);
                    if (confirm != null) {
                        confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                        try {
                            ctx.startActivity(confirm);
                        } catch (Exception e) {
                            set(ERROR, "Could not open the installer: " + reason(e));
                        }
                    }
                    break;
                }
                case PackageInstaller.STATUS_SUCCESS:
                    set(CURRENT, "Updated.");  // usually the app has been restarted by then
                    break;
                case PackageInstaller.STATUS_FAILURE_ABORTED:
                    set(AVAILABLE, "Installation canceled.");
                    break;
                default: {
                    String m = intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
                    if (st == PackageInstaller.STATUS_FAILURE_CONFLICT || st == PackageInstaller.STATUS_FAILURE_INCOMPATIBLE)
                        m = "Android refused the update (" + (m == null ? "conflict" : m)
                            + "). An APK signed with another key needs the old app uninstalled first.";
                    set(ERROR, "Installation failed: " + (m == null ? "error " + st : m));
                }
                }
            }
        };
        IntentFilter f = new IntentFilter(ACTION_STATUS);
        if (Build.VERSION.SDK_INT >= 33) app.registerReceiver(r, f, Context.RECEIVER_NOT_EXPORTED);
        else app.registerReceiver(r, f);
    }

    // ------------------------------------------------------------ helpers

    private static long installedCode(Context ctx) throws Exception {
        return code(ctx.getPackageManager().getPackageInfo(ctx.getPackageName(), 0));
    }

    @SuppressWarnings("deprecation")
    private static long code(PackageInfo pi) {
        return Build.VERSION.SDK_INT >= 28 ? pi.getLongVersionCode() : pi.versionCode;
    }

    // "v0.8.2" -> 802, as android/app/build.gradle.kts numbers versions.
    static long versionCode(String tag) {
        if (tag == null) return -1;
        String t = tag.startsWith("v") || tag.startsWith("V") ? tag.substring(1) : tag;
        String[] p = t.split("[.\\-+]");
        if (p.length < 3) return -1;
        try {
            return Long.parseLong(p[0]) * 10000 + Long.parseLong(p[1]) * 100 + Long.parseLong(p[2]);
        } catch (NumberFormatException e) {
            return -1;
        }
    }

    private static HttpURLConnection open(String url) throws Exception {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(15000);
        c.setReadTimeout(30000);
        c.setInstanceFollowRedirects(true);
        c.setRequestProperty("User-Agent", "Maya-Android");
        c.setRequestProperty("Accept", url.startsWith("https://api.github.com/") ? "application/vnd.github+json" : "*/*");
        int code = c.getResponseCode();
        if (code != 200) {
            c.disconnect();
            throw new Exception(code == 403 || code == 429 ? "GitHub is limiting requests, try again later" : "HTTP " + code);
        }
        return c;
    }

    private static byte[] get(String url) throws Exception {
        HttpURLConnection c = open(url);
        try (InputStream in = c.getInputStream()) {
            ByteArrayOutputStream b = new ByteArrayOutputStream();
            byte[] buf = new byte[1 << 14];
            for (int n; (n = in.read(buf)) > 0;) b.write(buf, 0, n);
            return b.toByteArray();
        } finally {
            c.disconnect();
        }
    }

    private static String hex(byte[] d) {
        StringBuilder sb = new StringBuilder(d.length * 2);
        for (byte x : d) sb.append(String.format(Locale.ROOT, "%02x", x));
        return sb.toString();
    }

    private static String reason(Exception e) {
        if (e instanceof java.net.UnknownHostException) return "no internet connection";
        if (e instanceof java.net.SocketTimeoutException) return "the connection timed out";
        String m = e.getMessage();
        return m == null || m.isEmpty() ? e.getClass().getSimpleName() : m;
    }
}
