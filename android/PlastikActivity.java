package com.plastikarmy.game;

import android.os.Build;
import android.os.Bundle;
import android.view.KeyEvent;
import android.window.OnBackInvokedDispatcher;
import org.libsdl.app.SDLActivity;

public final class PlastikActivity extends SDLActivity {
    // On recent Android versions system back gestures bypass SDL's key handler.
    // Send the same Escape that closes a desktop dialog or pauses a match.
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (Build.VERSION.SDK_INT >= 33) {
            getOnBackInvokedDispatcher().registerOnBackInvokedCallback(
                OnBackInvokedDispatcher.PRIORITY_DEFAULT, () -> {
                    onNativeKeyDown(KeyEvent.KEYCODE_ESCAPE);
                    onNativeKeyUp(KeyEvent.KEYCODE_ESCAPE);
                });
        }
    }

    // ADB tests pass a boolean extra instead of changing the game's audio defaults.
    @Override protected String[] getArguments() {
        return getIntent().getBooleanExtra("mute", false)
            ? new String[]{"--mute"} : super.getArguments();
    }
}
