package com.plastikarmy.game;

import android.content.Context;
import android.os.Build;
import android.os.Bundle;
import android.view.KeyEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.RelativeLayout;
import android.window.OnBackInvokedDispatcher;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

public final class PlastikActivity extends SDLActivity {
    // Both SDLActivity.onCreate and SDL_CreateWindow request windowed mode
    // before GameSession requests fullscreen. Resizing the surface under the
    // first EGL buffer can freeze the Mali driver on Android 13.
    private boolean startingFullscreen = true;

    @Override protected boolean sendCommand(int command, Object data) {
        if (command == COMMAND_CHANGE_WINDOW_STYLE && startingFullscreen) {
            if (Integer.valueOf(0).equals(data)) return true;
            startingFullscreen = false;
        }
        return super.sendCommand(command, data);
    }

    // Match SDL's immersive layout before Android measures the first surface.
    // Later fullscreen changes (including F11) still go through SDL.
    @SuppressWarnings("deprecation")
    private void startFullscreen() {
        Window window = getWindow();
        if (Build.VERSION.SDK_INT >= 30) {
            WindowManager.LayoutParams params = window.getAttributes();
            params.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS;
            window.setAttributes(params);
        }
        window.getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
            | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }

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
            startFullscreen();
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
