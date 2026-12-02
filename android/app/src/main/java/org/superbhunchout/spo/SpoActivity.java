package org.superbhunchout.spo;

import org.libsdl.app.SDLActivity;

/** The game itself: SDL's activity, loading libSDL2.so and libmain.so (the port). */
public class SpoActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "main" };
    }

    /** Command-line options for the port, for testing: adb shell am start -n ... --es args "--frames 3000 --mute" */
    @Override
    protected String[] getArguments() {
        String a = getIntent() == null ? null : getIntent().getStringExtra("args");
        return a == null || a.trim().isEmpty() ? new String[0] : a.trim().split("\\s+");
    }
}
