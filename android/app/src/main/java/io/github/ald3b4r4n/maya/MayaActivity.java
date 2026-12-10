// Maya - Android activity: SDL's activity plus file access for the game folder
package io.github.ald3b4r4n.maya;

import android.Manifest;
import android.app.Activity;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.BatteryManager;
import android.os.Build;
import android.os.Environment;
import android.os.PowerManager;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.provider.MediaStore;
import android.provider.Settings;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

import org.libsdl.app.SDLActivity;

public class MayaActivity extends SDLActivity {

    // SDL is linked into the program itself (libmain.so).
    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    @Override
    protected void onResume() {
        super.onResume();
        Updater.resumed(this);
    }

    // Called from C++ (src/frontend/android.cpp).

    // In-app updates (Updater.java): check GitHub, then download and install.
    public static void updateCheck(boolean manual) {
        final Activity a = mSingleton;
        if (a != null) Updater.check(a, manual);
    }

    public static String updateStatus() {
        return Updater.status();
    }

    public static void updateInstall() {
        final Activity a = mSingleton;
        if (a != null) Updater.install(a);
    }

    // Power saver (src/frontend/sdl_frontend.cpp): how hot the phone is.
    // Battery temperature in tenths of a degree Celsius, -1000 if unknown.
    public static int batteryTemp() {
        final Activity a = mSingleton;
        if (a == null) return -1000;
        try {
            IntentFilter f = new IntentFilter(Intent.ACTION_BATTERY_CHANGED);
            Intent i = Build.VERSION.SDK_INT >= 33 ? a.registerReceiver(null, f, Context.RECEIVER_NOT_EXPORTED)
                                                   : a.registerReceiver(null, f);
            return i == null ? -1000 : i.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, -1000);
        } catch (Exception e) {
            return -1000;
        }
    }

    // PowerManager.THERMAL_STATUS_*: 0 none, 1 light, 2 moderate, 3 severe ... -1 if unknown.
    public static int thermalStatus() {
        final Activity a = mSingleton;
        if (a == null || Build.VERSION.SDK_INT < 29) return -1;
        try {
            PowerManager pm = (PowerManager) a.getSystemService(Context.POWER_SERVICE);
            return pm == null ? -1 : pm.getCurrentThermalStatus();
        } catch (Exception e) {
            return -1;
        }
    }

    // RecompLauncher (recomplauncher.com) opens Maya with the extra RECOMPLAUNCHER = "1".
    public static boolean fromLauncher() {
        final Activity a = mSingleton;
        if (a == null || a.getIntent() == null || a.getIntent().getExtras() == null) return false;
        final Object v = a.getIntent().getExtras().get("RECOMPLAUNCHER");
        return v != null && ("1".equals(v.toString()) || "true".equalsIgnoreCase(v.toString()));
    }

    public static String storageRoot() {
        return Environment.getExternalStorageDirectory().getAbsolutePath();
    }

    public static boolean hasFileAccess() {
        if (Build.VERSION.SDK_INT >= 30) return Environment.isExternalStorageManager();
        final Activity a = mSingleton;
        return a != null && a.checkSelfPermission(Manifest.permission.READ_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    private static Vibrator sVibrator;

    private static Vibrator vibrator() {
        Vibrator v = sVibrator;
        if (v != null) return v;
        final Activity a = mSingleton;
        if (a == null) return null;
        if (Build.VERSION.SDK_INT >= 31) {
            VibratorManager vm = (VibratorManager) a.getSystemService(Context.VIBRATOR_MANAGER_SERVICE);
            if (vm != null) v = vm.getDefaultVibrator();
        } else {
            v = (Vibrator) a.getSystemService(Context.VIBRATOR_SERVICE);
        }
        if (v == null || !v.hasVibrator()) return null;
        sVibrator = v;
        return v;
    }

    // A longer buzz for game events: a game event.
    public static void hapticEvent(int ms, int amplitude) {
        try {
            Vibrator v = vibrator();
            if (v == null) return;
            int amp = v.hasAmplitudeControl() ? Math.max(1, Math.min(255, amplitude)) : VibrationEffect.DEFAULT_AMPLITUDE;
            v.vibrate(VibrationEffect.createOneShot(Math.max(1, ms), amp));
        } catch (Exception e) {
            // no vibrator, or not allowed: stay quiet
        }
    }

    // Copies a PNG into the gallery, under Pictures/Maya.
    public static boolean publishPicture(String path, String name) {
        final Activity a = mSingleton;
        if (a == null) return false;
        try {
            if (Build.VERSION.SDK_INT >= 29) {
                ContentResolver cr = a.getContentResolver();
                ContentValues cv = new ContentValues();
                cv.put(MediaStore.Images.Media.DISPLAY_NAME, name);
                cv.put(MediaStore.Images.Media.MIME_TYPE, "image/png");
                cv.put(MediaStore.Images.Media.RELATIVE_PATH, Environment.DIRECTORY_PICTURES + "/Maya");
                cv.put(MediaStore.Images.Media.IS_PENDING, 1);
                Uri uri = cr.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, cv);
                if (uri == null) return false;
                try (InputStream in = new FileInputStream(path); OutputStream out = cr.openOutputStream(uri)) {
                    if (out == null) return false;
                    copy(in, out);
                }
                cv.clear();
                cv.put(MediaStore.Images.Media.IS_PENDING, 0);
                cr.update(uri, cv, null, null);
                return true;
            }
            File dir = new File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_PICTURES), "Maya");
            if (!dir.isDirectory() && !dir.mkdirs()) return false;
            try (InputStream in = new FileInputStream(path); OutputStream out = new FileOutputStream(new File(dir, name))) {
                copy(in, out);
            }
            return true;
        } catch (Exception e) {
            return false;
        }
    }

    private static void copy(InputStream in, OutputStream out) throws java.io.IOException {
        byte[] buf = new byte[65536];
        int n;
        while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
    }

    // A short click for the touch controls (called on the SDL thread).
    public static void hapticTick() {
        try {
            Vibrator v = vibrator();
            if (v == null) return;
            if (Build.VERSION.SDK_INT >= 29) v.vibrate(VibrationEffect.createPredefined(VibrationEffect.EFFECT_CLICK));
            else v.vibrate(VibrationEffect.createOneShot(15, VibrationEffect.DEFAULT_AMPLITUDE));
        } catch (Exception e) {
            // no vibrator, or not allowed: stay quiet
        }
    }

    public static void requestFileAccess() {
        final Activity a = mSingleton;
        if (a == null) return;
        a.runOnUiThread(() -> {
            if (Build.VERSION.SDK_INT >= 30) {
                try {
                    a.startActivity(new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION,
                                               Uri.parse("package:" + a.getPackageName())));
                } catch (Exception e) {
                    a.startActivity(new Intent(Settings.ACTION_MANAGE_ALL_FILES_ACCESS_PERMISSION));
                }
            } else {
                a.requestPermissions(new String[] { Manifest.permission.READ_EXTERNAL_STORAGE,
                                                    Manifest.permission.WRITE_EXTERNAL_STORAGE }, 0x7417);
            }
        });
    }
}
