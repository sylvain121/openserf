package com.freeserf;

import android.app.Activity;
import android.content.res.AssetManager;
import android.os.Bundle;
import android.util.Log;
import android.view.WindowManager;

/**
 * MainActivity for FreeSerf Android
 *
 * Initializes the game and manages lifecycle.
 */
public class MainActivity extends Activity {
    private static final String TAG = "FreeSerf";

    // Load the JNI bridge library
    static {
        try {
            System.loadLibrary("freeserf-jni");
            Log.d(TAG, "Successfully loaded freeserf-jni library");
        } catch (UnsatisfiedLinkError e) {
            Log.e(TAG, "Failed to load freeserf-jni library", e);
            throw new RuntimeException("Failed to load native library", e);
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        Log.d(TAG, "MainActivity.onCreate");
        super.onCreate(savedInstanceState);

        // Force landscape orientation
        setRequestedOrientation(android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE);

        // Hide action bar
        if (getActionBar() != null) {
            getActionBar().hide();
        }

        // Keep screen on during gameplay
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        // Immersive mode (hide nav bar)
        int flags = android.view.View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                  | android.view.View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                  | android.view.View.SYSTEM_UI_FLAG_FULLSCREEN
                  | android.view.View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY;
        getWindow().getDecorView().setSystemUiVisibility(flags);

        // Get path to app's files directory (for extracting assets if needed)
        String assetsPath = getFilesDir().getAbsolutePath();
        AssetManager assetManager = getAssets();

        Log.d(TAG, "Assets path: " + assetsPath);

        // Get internal storage path for extracting assets
        String internalPath = getFilesDir().getAbsolutePath();

        // Initialize and start game (this blocks until game exits)
        initializeGame(assetsPath, assetManager, internalPath);

        // When game exits, finish activity
        finish();
    }

    @Override
    protected void onDestroy() {
        Log.d(TAG, "MainActivity.onDestroy");
        nativeShutdown();
        super.onDestroy();
    }

    @Override
    protected void onPause() {
        Log.d(TAG, "MainActivity.onPause");
        super.onPause();
    }

    @Override
    protected void onResume() {
        Log.d(TAG, "MainActivity.onResume");
        super.onResume();
    }

    /**
     * Native method to initialize the game
     * Implemented in jni_bridge.cc
     */
    public native void initializeGame(String assetsPath, AssetManager assetManager, String internalPath);

    /**
     * Native method to shutdown the game
     * Implemented in jni_bridge.cc
     */
    public native void nativeShutdown();
}
