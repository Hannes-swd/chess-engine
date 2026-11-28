package de.chessengine.app;

import android.os.Build;
import android.os.Bundle;
import android.view.KeyEvent;
import android.window.OnBackInvokedDispatcher;

import org.libsdl.app.SDLActivity;

/**
 * Startet die C++-Oberflaeche: SDL laedt libSDL2.so und libmain.so (unser Programm) und ruft dort main() auf.
 */
public class ChessActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL2", "main"};
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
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
}
