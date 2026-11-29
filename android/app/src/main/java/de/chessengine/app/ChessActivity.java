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

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL2", "main"};
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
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

    @Override
    protected void onDestroy() {
        if (lanLock != null && lanLock.isHeld()) lanLock.release();
        super.onDestroy();
    }
}
