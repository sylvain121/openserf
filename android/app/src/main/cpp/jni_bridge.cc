/*
 * jni_bridge.cc - JNI bridge for Android
 *
 * With SDL2, SDLActivity handles the native thread and calls SDL_main().
 * This file provides:
 *   - Global accessors for AAssetManager and internal storage path
 *   - JNI function called from Java to set up paths before SDL_main runs
 */

#include <jni.h>
#include <android/log.h>
#include <android/asset_manager.h>
#include <android/asset_manager_jni.h>
#include <string>

#define LOG_TAG "FreeSerf"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

static AAssetManager* g_asset_manager = nullptr;
static std::string g_assets_path;
static std::string g_internal_path;

// Global accessors used by DataSourceAndroid and GameStore
AAssetManager* get_asset_manager() {
    return g_asset_manager;
}

const char* get_assets_path() {
    return g_assets_path.c_str();
}

const char* get_internal_path() {
    return g_internal_path.c_str();
}

extern "C" {

/*
 * Called from FreeSerfActivity.onCreate() before SDL starts.
 * Sets up the asset manager and internal path for native code.
 */
JNIEXPORT void JNICALL
Java_com_freeserf_FreeSerfActivity_nativeSetupPaths(
    JNIEnv *env,
    jobject thiz,
    jstring internal_path,
    jobject asset_manager)
{
    LOGD("nativeSetupPaths called");

    // Store asset manager
    g_asset_manager = AAssetManager_fromJava(env, asset_manager);
    if (!g_asset_manager) {
        LOGE("Failed to get AssetManager");
        return;
    }

    // Store internal files path
    const char *path = env->GetStringUTFChars(internal_path, nullptr);
    if (path) {
        g_internal_path = path;
        g_assets_path = path;
        LOGD("Internal path: %s", g_internal_path.c_str());
        env->ReleaseStringUTFChars(internal_path, path);
    }
}

/*
 * Called when activity is destroyed to clean up.
 */
JNIEXPORT void JNICALL
Java_com_freeserf_FreeSerfActivity_nativeCleanup(
    JNIEnv *env,
    jobject thiz)
{
    LOGD("nativeCleanup called");
    g_asset_manager = nullptr;
    g_assets_path.clear();
    g_internal_path.clear();
}

}  // extern "C"
