package de.chessengine.app;

import android.content.Context;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.Bundle;
import android.view.KeyEvent;
import android.window.OnBackInvokedDispatcher;

import org.libsdl.app.SDLActivity;

/**
 * Startet die C++-Oberflaeche: SDL laedt libSDL2.so und libmain.so (unser Programm) und ruft dort main() auf.
 */
public class ChessActivity extends SDLActivity {
    private WifiManager.MulticastLock lanLock;
    private static ChessActivity self;

    // Fortschritt des Update-Downloads (liest C++ in jedem Bild)
    private static volatile long dlDone = 0, dlTotal = 0;

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL2", "main"};
    }

    // ---------------------------------------------------------------------------------------------
    // Update in der App: APK selbst laden, pruefen und den Installer von Android oeffnen.
    // Android verlangt immer ein "Installieren" vom Nutzer – stiller Einbau geht nur mit Root.
    // ---------------------------------------------------------------------------------------------

    /** Kurzes Ruckeln (Zug, Schlag, Schach, Partieende). */
    @SuppressWarnings("deprecation")
    public static void vibrate(int ms) {
        ChessActivity a = self;
        if (a == null || ms <= 0) return;
        try {
            android.os.Vibrator v = (android.os.Vibrator) a.getSystemService(Context.VIBRATOR_SERVICE);
            if (v == null || !v.hasVibrator()) return;
            v.vibrate(android.os.VibrationEffect.createOneShot(ms, android.os.VibrationEffect.DEFAULT_AMPLITUDE));
        } catch (Exception ignored) {
        }
    }

    /** "Teilen"-Menue von Android mit einem Text (z. B. die Partie als PGN fuer WhatsApp, Mail, Lichess). */
    public static void shareText(String subject, String text) {
        ChessActivity a = self;
        if (a == null) return;
        a.runOnUiThread(() -> {
            try {
                android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_SEND);
                i.setType("text/plain");
                i.putExtra(android.content.Intent.EXTRA_SUBJECT, subject);
                i.putExtra(android.content.Intent.EXTRA_TEXT, text);
                a.startActivity(android.content.Intent.createChooser(i, subject));
            } catch (Exception ignored) {
            }
        });
    }

    public static long updateDone() { return dlDone; }
    public static long updateTotal() { return dlTotal; }

    /** Laedt die APK in den Cache. Rueckgabe: null = ok, sonst Fehlertext (deutsch). */
    public static String downloadUpdate(String url) {
        ChessActivity a = self;
        if (a == null) return "App nicht bereit";
        dlDone = 0;
        dlTotal = 0;
        java.io.File apk = UpdateProvider.apkFile(a);
        apk.getParentFile().mkdirs();
        java.net.HttpURLConnection c = null;
        try {
            // GitHub leitet Downloads auf einen Datei-Server um; HttpURLConnection folgt https->https selbst
            c = (java.net.HttpURLConnection) new java.net.URL(url).openConnection();
            c.setRequestProperty("User-Agent", "ChessEngine-Updater");
            c.setConnectTimeout(15000);
            c.setReadTimeout(30000);
            c.setInstanceFollowRedirects(true);
            if (c.getResponseCode() != 200) return "Antwort " + c.getResponseCode();
            dlTotal = c.getContentLengthLong();
            try (java.io.InputStream in = c.getInputStream();
                 java.io.FileOutputStream out = new java.io.FileOutputStream(apk)) {
                byte[] buf = new byte[65536];
                int n;
                while ((n = in.read(buf)) > 0) {
                    out.write(buf, 0, n);
                    dlDone += n;
                }
            }
        } catch (Exception e) {
            return "Download abgebrochen";
        } finally {
            if (c != null) c.disconnect();
        }
        // Nur installieren, was wirklich ChessEngine ist und neuer als die laufende Version
        try {
            android.content.pm.PackageManager pm = a.getPackageManager();
            android.content.pm.PackageInfo got = pm.getPackageArchiveInfo(apk.getPath(), 0);
            android.content.pm.PackageInfo now = pm.getPackageInfo(a.getPackageName(), 0);
            if (got == null) return "keine gültige APK";
            if (!a.getPackageName().equals(got.packageName)) return "falsche App im Release";
            if (got.getLongVersionCode() <= now.getLongVersionCode()) return "APK ist nicht neuer";
        } catch (Exception e) {
            return "APK nicht lesbar";
        }
        return null;
    }

    /** Darf die App Installationen anstossen? (Einstellung "Unbekannte Apps installieren") */
    public static boolean canInstallUpdates() {
        ChessActivity a = self;
        return a != null && a.getPackageManager().canRequestPackageInstalls();
    }

    /** Oeffnet die Einstellung, in der man ChessEngine das Installieren erlaubt (einmalig). */
    public static void openInstallPermission() {
        ChessActivity a = self;
        if (a == null) return;
        a.runOnUiThread(() -> {
            try {
                android.content.Intent i = new android.content.Intent(android.provider.Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                        android.net.Uri.parse("package:" + a.getPackageName()));
                a.startActivity(i);
            } catch (Exception ignored) {
            }
        });
    }

    /** Oeffnet den Installer mit der geladenen APK. Danach zeigt Android "Installieren" und "Oeffnen". */
    public static boolean installUpdate() {
        ChessActivity a = self;
        if (a == null || !UpdateProvider.apkFile(a).exists()) return false;
        a.runOnUiThread(() -> {
            try {
                android.content.Intent i = new android.content.Intent(android.content.Intent.ACTION_VIEW);
                i.setDataAndType(android.net.Uri.parse("content://" + UpdateProvider.AUTHORITY + "/update.apk"),
                        "application/vnd.android.package-archive");
                i.addFlags(android.content.Intent.FLAG_GRANT_READ_URI_PERMISSION | android.content.Intent.FLAG_ACTIVITY_NEW_TASK);
                a.startActivity(i);
            } catch (Exception ignored) {
            }
        });
        return true;
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        self = this;
        // Viele Handys verwerfen WLAN-Rundrufe, um Akku zu sparen. Ohne diese Sperre sehen sich zwei
        // Apps im selben WLAN nicht ("In der Naehe" bliebe leer). Spielen per Link/QR-Code geht auch ohne.
        try {
            WifiManager wm = (WifiManager) getApplicationContext().getSystemService(Context.WIFI_SERVICE);
            if (wm != null) {
                lanLock = wm.createMulticastLock("chessengine-lan");
                lanLock.setReferenceCounted(false);
                lanLock.acquire();
            }
        } catch (Exception e) {
            lanLock = null;
        }
        // Ab Android 13 (und mit der Zurueck-Geste ab Android 16) kommt die Zurueck-Taste nicht mehr ueber
        // onBackPressed an. Wir geben sie selbst an das Programm weiter: Es geht eine Ebene zurueck
        // (Menue zu, Variante zu, zur Startseite) und beendet sich erst auf der Startseite.
        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT, () -> {
                SDLActivity.onNativeKeyDown(KeyEvent.KEYCODE_BACK);
                SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_BACK);
            });
        }
    }

    /**
     * HTTPS-Abruf fuer die Update-Pruefung (GitHub-Releases). Wird aus C++ in einem Hintergrund-Thread
     * aufgerufen. Liefert die Antwort als Bytes (UTF-8) oder null bei Fehler bzw. Status != 200.
     */
    public static byte[] httpGet(String url) {
        java.net.HttpURLConnection c = null;
        try {
            c = (java.net.HttpURLConnection) new java.net.URL(url).openConnection();
            c.setRequestProperty("User-Agent", "ChessEngine-Updater");
            c.setRequestProperty("Accept", "application/vnd.github+json");
            c.setConnectTimeout(10000);
            c.setReadTimeout(15000);
            if (c.getResponseCode() != 200) return null;
            try (java.io.InputStream in = c.getInputStream();
                 java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream()) {
                byte[] buf = new byte[16384];
                int n;
                while ((n = in.read(buf)) > 0) {
                    out.write(buf, 0, n);
                    if (out.size() > 4_000_000) return null;
                }
                return out.toByteArray();
            }
        } catch (Exception e) {
            return null;
        } finally {
            if (c != null) c.disconnect();
        }
    }

    @Override
    protected void onDestroy() {
        if (lanLock != null && lanLock.isHeld()) lanLock.release();
        super.onDestroy();
    }
}
