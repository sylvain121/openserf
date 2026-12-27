package com.freeserf;

import android.content.res.AssetManager;
import android.os.Bundle;
import android.util.Log;
import android.view.WindowManager;

import org.libsdl.app.SDLActivity;

/**
 * FreeSerfActivity extends SDLActivity to integrate with SDL2.
 *
 * SDLActivity handles:
 *   - Creating the OpenGL surface
 *   - Loading native libraries (libSDL2.so, libmain.so)
 *   - Starting the native thread that calls SDL_main()
 *   - Touch/keyboard input forwarding
 *
 * We add:
 *   - Asset extraction setup (paths to JNI)
 *   - Fullscreen immersive mode
 *   - Keep screen on
 */
public class FreeSerfActivity extends SDLActivity {
    private static final String TAG = "FreeSerf";

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        Log.d(TAG, "FreeSerfActivity.onCreate");

        // Set up paths BEFORE SDL starts (SDLActivity.onCreate calls loadLibraries)
        // We need our JNI bridge loaded first to set up asset manager
        try {
            System.loadLibrary("freeserf-jni");
            Log.d(TAG, "Loaded freeserf-jni library for path setup");
        } catch (UnsatisfiedLinkError e) {
            // Will be loaded by SDLActivity later, that's fine
            Log.d(TAG, "freeserf-jni not loaded separately (will be loaded by SDL)");
        }

        // Set up internal path and asset manager for native code
        String internalPath = getFilesDir().getAbsolutePath();
        AssetManager assetManager = getAssets();
        nativeSetupPaths(internalPath, assetManager);
        Log.d(TAG, "Paths configured: " + internalPath);

        // Call SDLActivity.onCreate which will:
        // 1. Load libraries (libSDL2.so, libmain.so)
        // 2. Create SDL surface
        // 3. Start native thread calling SDL_main()
        super.onCreate(savedInstanceState);

        // Keep screen on during gameplay
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    /**
     * Override getLibraries to load our native libraries.
     * SDLActivity loads these in order.
     */
    @Override
    protected String[] getLibraries() {
        return new String[] {
            "SDL2",
            "freeserf-jni"  // Our game library containing SDL_main
        };
    }

    /**
     * Override getArguments to pass data directory to SDL_main.
     */
    @Override
    protected String[] getArguments() {
        String dataDir = getFilesDir().getAbsolutePath();
        return new String[] { "-g", dataDir };
    }

    @Override
    protected void onDestroy() {
        Log.d(TAG, "FreeSerfActivity.onDestroy");
        nativeCleanup();
        super.onDestroy();
    }

    // Native methods implemented in jni_bridge.cc
    private native void nativeSetupPaths(String internalPath, AssetManager assetManager);
    private native void nativeCleanup();
}
