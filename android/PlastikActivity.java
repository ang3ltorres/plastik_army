package com.plastikarmy.game;

import android.os.Build;
import android.os.Bundle;
import android.view.KeyEvent;
import android.window.OnBackInvokedDispatcher;
import org.libsdl.app.SDLActivity;

public final class PlastikActivity extends SDLActivity {
    // Gestures may bypass SDL. A physical Back key can also reach both
    // paths. Use the same key so SDL treats the second down as a repeat.
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_DEFAULT, () -> {
                    onNativeKeyDown(KeyEvent.KEYCODE_BACK);
                    onNativeKeyUp(KeyEvent.KEYCODE_BACK);
                });
        }
    }

    // ADB tests pass a boolean extra instead of changing the game's audio defaults.
    @Override protected String[] getArguments() {
        return getIntent().getBooleanExtra("mute", false)
            ? new String[]{"--mute"} : super.getArguments();
    }
}
