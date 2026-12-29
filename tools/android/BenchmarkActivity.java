package com.plastikarmy.benchmark;

import org.libsdl.app.SDLActivity;

// Isolate profiling runs from saved games and the normal launcher.
public final class BenchmarkActivity extends SDLActivity {
    @Override protected String[] getArguments() {
        String scenario = getIntent().getStringExtra("scenario");
        return scenario == null ? new String[0] : scenario.split(":");
    }
}
