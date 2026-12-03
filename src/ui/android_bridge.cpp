#include "ui/android_bridge.hpp"

#ifdef __ANDROID__
#include <SDL.h>
#include <jni.h>
#endif

namespace chess::ui::android {

#ifdef __ANDROID__
namespace {

// Statische Methode von ChessActivity aufrufen (Klasse ueber das Objekt holen, das geht in jedem Thread)
template <class F>
void withActivity(F&& f) {
    JNIEnv* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    jobject act = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!env || !act) return;
    jclass cls = env->GetObjectClass(act);
    f(env, cls);
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(act);
}

}  // namespace

bool available() { return true; }

void vibrate(int ms) {
    withActivity([&](JNIEnv* env, jclass cls) {
        if (jmethodID m = env->GetStaticMethodID(cls, "vibrate", "(I)V")) env->CallStaticVoidMethod(cls, m, static_cast<jint>(ms));
    });
}

bool shareText(const std::string& subject, const std::string& text) {
    bool ok = false;
    withActivity([&](JNIEnv* env, jclass cls) {
        jmethodID m = env->GetStaticMethodID(cls, "shareText", "(Ljava/lang/String;Ljava/lang/String;)V");
        if (!m) return;
        jstring js = env->NewStringUTF(subject.c_str());
        jstring jt = env->NewStringUTF(text.c_str());
        env->CallStaticVoidMethod(cls, m, js, jt);
        ok = !env->ExceptionCheck();
        env->DeleteLocalRef(js);
        env->DeleteLocalRef(jt);
    });
    return ok;
}
#else
bool available() { return false; }
void vibrate(int) {}
bool shareText(const std::string&, const std::string&) { return false; }
#endif

}  // namespace chess::ui::android
