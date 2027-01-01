#include "../Mobile.h"
#include <SDL3/SDL_system.h>
#include <cstdlib>
#include <jni.h>

namespace platform {
namespace {
struct Call {
  JNIEnv *env = nullptr;
  jclass type = nullptr;

  Call() {
    env = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
    if (env && env->PushLocalFrame(16) != 0)
      env = nullptr;
    if (!env)
      return;
    jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (activity)
      type = env->GetObjectClass(activity);
  }
  ~Call() {
    if (env)
      env->PopLocalFrame(nullptr);
  }
  jmethodID method(const char *name, const char *signature) {
    return type ? env->GetStaticMethodID(type, name, signature) : nullptr;
  }
  jstring text(const std::string &from) { return env->NewStringUTF(from.c_str()); }
};
}

void pick_file(int what, const std::string &folder, const std::string &kinds, bool many) {
  Call call;
  if (jmethodID id = call.method("pickFile", "(ILjava/lang/String;Ljava/lang/String;Z)V"))
    call.env->CallStaticVoidMethod(call.type, id, what, call.text(folder), call.text(kinds),
                                   static_cast<jboolean>(many));
}

void pick_folder(int what, const std::string &folder, const std::string &kinds) {
  Call call;
  if (jmethodID id = call.method("pickFolder", "(ILjava/lang/String;Ljava/lang/String;)V"))
    call.env->CallStaticVoidMethod(call.type, id, what, call.text(folder), call.text(kinds));
}

void create_file(int what, const std::string &folder, const std::string &name) {
  Call call;
  if (jmethodID id = call.method("createFile", "(ILjava/lang/String;Ljava/lang/String;)V"))
    call.env->CallStaticVoidMethod(call.type, id, what, call.text(folder), call.text(name));
}

bool take_picked(int &what, std::string &path) {
  Call call;
  jmethodID id = call.method("takePicked", "()Ljava/lang/String;");
  if (!id)
    return false;
  jstring got = static_cast<jstring>(call.env->CallStaticObjectMethod(call.type, id));
  if (!got)
    return false;
  const char *chars = call.env->GetStringUTFChars(got, nullptr);
  if (!chars)
    return false;
  const std::string all = chars;
  call.env->ReleaseStringUTFChars(got, chars);
  const size_t split = all.find('\n');
  if (split == std::string::npos)
    return false;
  what = std::atoi(all.substr(0, split).c_str());
  path = all.substr(split + 1);
  return true;
}

void file_written(const std::string &path) {
  Call call;
  if (jmethodID id = call.method("fileWritten", "(Ljava/lang/String;)V"))
    call.env->CallStaticVoidMethod(call.type, id, call.text(path));
}

bool load_image(const std::string &name, int &w, int &h, std::vector<uint32_t> &argb) {
  Call call;
  jmethodID id = call.method("loadImage", "(Ljava/lang/String;)[I");
  if (!id)
    return false;
  jintArray got = static_cast<jintArray>(call.env->CallStaticObjectMethod(call.type, id, call.text(name)));
  if (!got)
    return false;
  const jsize count = call.env->GetArrayLength(got);
  jint size[2] = {0, 0};
  if (count < 2)
    return false;
  call.env->GetIntArrayRegion(got, 0, 2, size);
  w = size[0];
  h = size[1];
  if (w <= 0 || h <= 0 || count - 2 != w * h)
    return false;
  argb.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
  call.env->GetIntArrayRegion(got, 2, w * h, reinterpret_cast<jint *>(argb.data()));
  return true;
}

}
