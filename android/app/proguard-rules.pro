# ProGuard rules for FreeSerf
# Keep native methods
-keepclasseswithmembernames class * {
    native <methods>;
}

# Keep Activity
-keep class com.freeserf.MainActivity {
    public native void initializeGame(java.lang.String, android.content.res.AssetManager);
    public native void nativeShutdown();
}

# Keep all classes that might be accessed via JNI
-keep class com.freeserf.** { *; }
