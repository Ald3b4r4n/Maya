// Maya - Android helpers
#include "frontend/android.h"
#include <SDL3/SDL.h>
#include <jni.h>

namespace maya::android {

namespace {

// Calls a static method of the running activity's class.
template <class F> auto with_activity(F&& f) -> decltype(f(nullptr, nullptr)) {
    JNIEnv* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    jobject act = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !act) return decltype(f(nullptr, nullptr))();
    jclass cls = env->GetObjectClass(act);
    auto r = f(env, cls);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(act);
    return r;
}

std::string call_string(const char* method) {
    return with_activity([&](JNIEnv* env, jclass cls) -> std::string {
        jmethodID m = env->GetStaticMethodID(cls, method, "()Ljava/lang/String;");
        if (!m) return {};
        auto s = static_cast<jstring>(env->CallStaticObjectMethod(cls, m));
        if (!s) return {};
        const char* c = env->GetStringUTFChars(s, nullptr);
        std::string out = c ? c : "";
        if (c) env->ReleaseStringUTFChars(s, c);
        env->DeleteLocalRef(s);
        return out;
    });
}

}  // namespace

std::string files_dir() {
    if (const char* p = SDL_GetAndroidExternalStoragePath()) return p;
    if (const char* p = SDL_GetAndroidInternalStoragePath()) return p;
    return ".";
}

std::string storage_root() {
    std::string r = call_string("storageRoot");
    return r.empty() ? std::string("/storage/emulated/0") : r;
}

bool has_file_access() {
    return with_activity([](JNIEnv* env, jclass cls) -> bool {
        jmethodID m = env->GetStaticMethodID(cls, "hasFileAccess", "()Z");
        return m && env->CallStaticBooleanMethod(cls, m);
    });
}

bool from_launcher() {
    return with_activity([](JNIEnv* env, jclass cls) -> bool {
        jmethodID m = env->GetStaticMethodID(cls, "fromLauncher", "()Z");
        return m && env->CallStaticBooleanMethod(cls, m);
    });
}

void haptic_tick() {
    with_activity([](JNIEnv* env, jclass cls) -> bool {
        static jmethodID m = nullptr;
        if (!m) m = env->GetStaticMethodID(cls, "hapticTick", "()V");
        if (m) env->CallStaticVoidMethod(cls, m);
        return true;
    });
}

void haptic_event(int ms, int amplitude) {
    with_activity([&](JNIEnv* env, jclass cls) -> bool {
        static jmethodID m = nullptr;
        if (!m) m = env->GetStaticMethodID(cls, "hapticEvent", "(II)V");
        if (m) env->CallStaticVoidMethod(cls, m, jint(ms), jint(amplitude));
        return true;
    });
}

bool publish_picture(const std::string& path, const std::string& name) {
    return with_activity([&](JNIEnv* env, jclass cls) -> bool {
        jmethodID m = env->GetStaticMethodID(cls, "publishPicture", "(Ljava/lang/String;Ljava/lang/String;)Z");
        if (!m) return false;
        jstring jp = env->NewStringUTF(path.c_str()), jn = env->NewStringUTF(name.c_str());
        const bool ok = env->CallStaticBooleanMethod(cls, m, jp, jn);
        env->DeleteLocalRef(jp);
        env->DeleteLocalRef(jn);
        return ok;
    });
}

int battery_temp() {
    return with_activity([](JNIEnv* env, jclass cls) -> int {
        static jmethodID m = nullptr;
        if (!m) m = env->GetStaticMethodID(cls, "batteryTemp", "()I");
        return m ? int(env->CallStaticIntMethod(cls, m)) : -1000;
    });
}

int thermal_status() {
    return with_activity([](JNIEnv* env, jclass cls) -> int {
        static jmethodID m = nullptr;
        if (!m) m = env->GetStaticMethodID(cls, "thermalStatus", "()I");
        return m ? int(env->CallStaticIntMethod(cls, m)) : -1;
    });
}

void update_check(bool manual) {
    with_activity([&](JNIEnv* env, jclass cls) -> bool {
        jmethodID m = env->GetStaticMethodID(cls, "updateCheck", "(Z)V");
        if (m) env->CallStaticVoidMethod(cls, m, jboolean(manual));
        return true;
    });
}

std::string update_status() { return call_string("updateStatus"); }

void update_install() {
    with_activity([](JNIEnv* env, jclass cls) -> bool {
        jmethodID m = env->GetStaticMethodID(cls, "updateInstall", "()V");
        if (m) env->CallStaticVoidMethod(cls, m);
        return true;
    });
}

void request_file_access() {
    with_activity([](JNIEnv* env, jclass cls) -> bool {
        jmethodID m = env->GetStaticMethodID(cls, "requestFileAccess", "()V");
        if (m) env->CallStaticVoidMethod(cls, m);
        return true;
    });
}

}  // namespace maya::android
