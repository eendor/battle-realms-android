#pragma once
#include "archive.hpp"
#include <SDL.h>
#include <SDL_system.h>
#include <android/log.h>
#include <jni.h>
#include <unistd.h>
#include <array>
#include <cerrno>
#include <string>
#include <vector>

namespace br {
template<class... A> void logInfo(const char* fmt,A... args) { __android_log_print(ANDROID_LOG_INFO,"BRSkirmish",fmt,args...); }
template<class... A> void logWarn(const char* fmt,A... args) { __android_log_print(ANDROID_LOG_WARN,"BRSkirmish",fmt,args...); }

// New, independently authored mission text is shipped as an app asset;
// saved journals/progress stay in private Android storage.
inline std::string missionAsset() {
    auto* file=SDL_RWFromFile("missions/operations.mission","rb");
    require(file,"Cannot open packaged independent mission definitions");
    auto close=[](SDL_RWops* f){SDL_RWclose(f);};
    std::unique_ptr<SDL_RWops,decltype(close)> handle(file,close);
    Sint64 size=SDL_RWsize(file); require(size>0 && size<=1<<20,"Invalid mission asset size");
    std::string text(size_t(size),'\0');
    require(SDL_RWread(file,text.data(),1,text.size())==text.size(),"Short mission asset read");
    return text;
}
inline std::string missionStorage(const std::string& id={}) {
    const char* root=SDL_AndroidGetInternalStoragePath(); require(root && *root,"No private mission storage");
    require(id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==std::string::npos,"Invalid mission storage key");
    return std::string(root)+(id.empty()?"/mission-progress.txt":"/mission-"+id+".save");
}
inline std::string privateStorage(const char* leaf) {
    const char* root=SDL_AndroidGetInternalStoragePath();
    require(root && *root,"No private app storage");
    return std::string(root)+"/"+leaf;
}

inline File fileFromFd(int fd) {
    require(fd>=0,"Folder provider could not open archive");
    auto* f=fdopen(fd,"rb");
    if (!f) close(fd);
    require(f,"Could not read archive descriptor");
    return File(f,std::fclose);
}

struct SubFile {
    int fd;
    int64_t base;
    int64_t length;
    int64_t pos{0};
};

inline int subRead(void* cookie, char* buf, int n) {
    auto* s = static_cast<SubFile*>(cookie);
    if (n <= 0 || s->pos >= s->length) return 0;
    int64_t left = s->length - s->pos;
    size_t want = static_cast<size_t>(std::min<int64_t>(n, left));
    ssize_t got;
    do {
        got = pread64(s->fd, buf, want, static_cast<off64_t>(s->base + s->pos));
    } while (got < 0 && errno == EINTR);
    if (got < 0) return -1;
    s->pos += got;
    return static_cast<int>(got);
}

inline fpos64_t subSeek(void* cookie, fpos64_t offset, int whence) {
    auto* s = static_cast<SubFile*>(cookie);
    int64_t target = 0;
    if (whence == SEEK_SET) target = static_cast<int64_t>(offset);
    else if (whence == SEEK_CUR) target = s->pos + static_cast<int64_t>(offset);
    else if (whence == SEEK_END) target = s->length + static_cast<int64_t>(offset);
    else { errno = EINVAL; return -1; }
    if (target < 0) { errno = EINVAL; return -1; }
    s->pos = target;
    return static_cast<fpos64_t>(s->pos);
}

inline int subClose(void* cookie) {
    auto* s = static_cast<SubFile*>(cookie);
    int rc = close(s->fd);
    delete s;
    return rc;
}

inline File fileFromRange(int fd, int64_t offset, int64_t length) {
    if (length < 0) return fileFromFd(fd);
    require(fd >= 0 && offset >= 0, "Invalid bundled asset descriptor");
    auto* s = new SubFile{fd, offset, length, 0};
    FILE* f = funopen64(s, subRead, nullptr, subSeek, subClose);
    if (!f) {
        close(fd);
        delete s;
    }
    require(f, "Could not open bundled asset stream");
    return File(f, std::fclose);
}

// JNI bridge to MapActivity.
class Platform {
public:
    Platform() : env_(static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv())),
        activity_(static_cast<jobject>(SDL_AndroidGetActivity())), type_(env_->GetObjectClass(activity_)) {}
    ~Platform() { env_->DeleteLocalRef(type_); env_->DeleteLocalRef(activity_); }
    File open(const std::string& path) {
        auto arg=env_->NewStringUTF(path.c_str());
        auto arr=static_cast<jlongArray>(env_->CallObjectMethod(activity_,method("openAssetRange","(Ljava/lang/String;)[J"),arg));
        env_->DeleteLocalRef(arg);
        rethrow();
        require(arr && env_->GetArrayLength(arr)==3,"Asset provider returned invalid descriptor");
        jlong ref[3]{-1,0,-1};
        env_->GetLongArrayRegion(arr,0,3,ref);
        env_->DeleteLocalRef(arr);
        return fileFromRange(static_cast<int>(ref[0]),static_cast<int64_t>(ref[1]),static_cast<int64_t>(ref[2]));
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
    void saveSettings(int hud,bool left,bool twist,bool invertPan) {
        env_->CallVoidMethod(activity_,method("saveSettings","(IZZZ)V"),hud,jboolean(left),jboolean(twist),jboolean(invertPan));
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
