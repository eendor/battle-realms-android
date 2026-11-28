#pragma once
#include "archive.hpp"
#include <SDL.h>
#include <android/log.h>
#include <jni.h>
#include <unistd.h>
#include <array>
#include <string>
#include <vector>

namespace br {
template<class... A> void logInfo(const char* fmt,A... args) { __android_log_print(ANDROID_LOG_INFO,"BRSkirmish",fmt,args...); }
template<class... A> void logWarn(const char* fmt,A... args) { __android_log_print(ANDROID_LOG_WARN,"BRSkirmish",fmt,args...); }

inline File fileFromFd(int fd) {
    require(fd>=0,"Folder provider could not open archive");
    auto* f=fdopen(fd,"rb");
    if (!f) close(fd);
    require(f,"Could not read archive descriptor");
    return File(f,std::fclose);
}

// JNI bridge to MapActivity.
class Platform {
public:
    Platform() : env_(static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv())),
        activity_(static_cast<jobject>(SDL_AndroidGetActivity())), type_(env_->GetObjectClass(activity_)) {}
    ~Platform() { env_->DeleteLocalRef(type_); env_->DeleteLocalRef(activity_); }
    File open(const std::string& path) {
        auto arg=env_->NewStringUTF(path.c_str());
        int fd=env_->CallIntMethod(activity_,method("openAsset","(Ljava/lang/String;)I"),arg);
        env_->DeleteLocalRef(arg);
        rethrow();
        return fileFromFd(fd);
    }
    std::vector<std::string> list(const std::string& directory) {
        auto arg=env_->NewStringUTF(directory.c_str());
        auto arr=static_cast<jobjectArray>(env_->CallObjectMethod(activity_,method("listAssets","(Ljava/lang/String;)[Ljava/lang/String;"),arg));
        env_->DeleteLocalRef(arg);
        rethrow();
        std::vector<std::string> out;
        if (!arr) return out;
        for (jsize i=0;i<env_->GetArrayLength(arr);++i) {
            auto s=static_cast<jstring>(env_->GetObjectArrayElement(arr,i));
            const char* utf=env_->GetStringUTFChars(s,nullptr);
            out.emplace_back(utf ? utf : "");
            if (utf) env_->ReleaseStringUTFChars(s,utf);
            env_->DeleteLocalRef(s);
        }
        env_->DeleteLocalRef(arr);
        return out;
    }
    float density() { return env_->CallFloatMethod(activity_,method("density","()F")); }
    std::array<int,4> insets() {
        auto arr=static_cast<jintArray>(env_->CallObjectMethod(activity_,method("safeInsets","()[I")));
        std::array<int,4> out{};
        if (arr) { env_->GetIntArrayRegion(arr,0,4,out.data()); env_->DeleteLocalRef(arr); }
        return out;
    }
    std::vector<uint8_t> glyphs(int w,int h) {
        auto arr=static_cast<jbyteArray>(env_->CallObjectMethod(activity_,method("glyphAtlas","(II)[B"),w,h));
        std::vector<uint8_t> out(size_t(env_->GetArrayLength(arr)));
        env_->GetByteArrayRegion(arr,0,jsize(out.size()),reinterpret_cast<jbyte*>(out.data()));
        env_->DeleteLocalRef(arr);
        return out;
    }
    std::array<float,96> advances(int h) {
        auto arr=static_cast<jfloatArray>(env_->CallObjectMethod(activity_,method("glyphAdvances","(I)[F"),h));
        std::array<float,96> out{};
        env_->GetFloatArrayRegion(arr,0,96,out.data());
        env_->DeleteLocalRef(arr);
        return out;
    }
    void saveSettings(int hud,bool left,bool twist) {
        env_->CallVoidMethod(activity_,method("saveSettings","(IZZ)V"),hud,jboolean(left),jboolean(twist));
    }
    void text(const char* name,const std::string& value) {
        auto arg=env_->NewStringUTF(value.c_str());
        env_->CallVoidMethod(activity_,method(name,"(Ljava/lang/String;)V"),arg);
        env_->DeleteLocalRef(arg);
    }
    void leave() { env_->CallVoidMethod(activity_,method("leave","()V")); }
private:
    JNIEnv* env_;
    jobject activity_;
    jclass type_;
    jmethodID method(const char* name,const char* sig) { return env_->GetMethodID(type_,name,sig); }
    void rethrow() {
        auto problem=env_->ExceptionOccurred();
        if (!problem) return;
        env_->ExceptionClear();
        auto klass=env_->GetObjectClass(problem);
        auto toString=env_->GetMethodID(klass,"toString","()Ljava/lang/String;");
        auto desc=static_cast<jstring>(env_->CallObjectMethod(problem,toString));
        std::string detail;
        if (desc) { const char* utf=env_->GetStringUTFChars(desc,nullptr); detail=utf ? utf : ""; if (utf) env_->ReleaseStringUTFChars(desc,utf); }
        env_->DeleteLocalRef(desc); env_->DeleteLocalRef(klass); env_->DeleteLocalRef(problem);
        throw std::runtime_error(detail);
    }
};
}
