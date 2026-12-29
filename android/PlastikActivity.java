package com.plastikarmy.game;

import android.content.Context;
import android.os.Build;
import android.os.Bundle;
import android.view.KeyEvent;
import android.widget.RelativeLayout;
import android.window.OnBackInvokedDispatcher;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

public final class PlastikActivity extends SDLActivity {
    // Some tablet and split-screen windows stay tall even in sensorLandscape.
    // Fit the 940 x 640 command layout inside the window. Sizing the actual
    // SDL surface keeps the framebuffer and touch coordinates in sync.
    @Override protected SDLSurface createSDLSurface(Context context) {
        return new SDLSurface(context) {
            @Override protected void onMeasure(int widthSpec, int heightSpec) {
                super.onMeasure(widthSpec, heightSpec);
                int width = getMeasuredWidth();
                setMeasuredDimension(width, Math.min(getMeasuredHeight(), width * 640 / 940));
            }
        };
    }

    // Gestures may bypass SDL. A physical Back key can also reach both
    // paths. Use the same key so SDL treats the second down as a repeat.
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (mSurface != null) {
            RelativeLayout.LayoutParams layout = new RelativeLayout.LayoutParams(
                RelativeLayout.LayoutParams.MATCH_PARENT, RelativeLayout.LayoutParams.WRAP_CONTENT);
            layout.addRule(RelativeLayout.CENTER_VERTICAL);
            mSurface.setLayoutParams(layout);
        }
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
