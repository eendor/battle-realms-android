#include "renderer.hpp"
#include <SDL.h>
#include <android/log.h>
#include <jni.h>
#include <unistd.h>
#include <chrono>
#include <map>

using namespace br;
namespace {
void logInfo(const char* fmt, auto... args) {
    __android_log_print(ANDROID_LOG_INFO,"BRSkirmish",fmt,args...);
}

std::string message(JNIEnv* env, jstring str) {
    if (!str) return {};
    const char* utf=env->GetStringUTFChars(str,nullptr);
    if (!utf) return {};
    std::string result(utf);
    env->ReleaseStringUTFChars(str,utf);
    return result;
}
File fileFromFd(int fd) {
    require(fd>=0,"Folder provider could not open archive");
    auto* f=fdopen(fd,"rb");
    if (!f) close(fd);
    require(f,"Could not read archive descriptor");
    return File(f,std::fclose);
}
class AndroidFolder {
public:
    AndroidFolder() : env_(static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv())),
        activity_(static_cast<jobject>(SDL_AndroidGetActivity())), type_(env_->GetObjectClass(activity_)) {}
    ~AndroidFolder() { env_->DeleteLocalRef(type_); env_->DeleteLocalRef(activity_); }
    File open(const std::string& path) {
        auto method=env_->GetMethodID(type_,"openAsset","(Ljava/lang/String;)I");
        auto arg=env_->NewStringUTF(path.c_str());
        int fd=env_->CallIntMethod(activity_,method,arg);
        env_->DeleteLocalRef(arg);
        if (auto problem=env_->ExceptionOccurred()) {
            env_->ExceptionClear();
            auto klass=env_->GetObjectClass(problem);
            auto toString=env_->GetMethodID(klass,"toString","()Ljava/lang/String;");
            auto desc=static_cast<jstring>(env_->CallObjectMethod(problem,toString));
            auto detail=message(env_,desc);
            env_->DeleteLocalRef(desc); env_->DeleteLocalRef(klass); env_->DeleteLocalRef(problem);
            throw std::runtime_error(detail);
        }
        return fileFromFd(fd);
    }
    void text(const char* methodName,const std::string& value) {
        auto method=env_->GetMethodID(type_,methodName,"(Ljava/lang/String;)V");
        auto arg=env_->NewStringUTF(value.c_str());
        env_->CallVoidMethod(activity_,method,arg);
        env_->DeleteLocalRef(arg);
    }
private:
    JNIEnv* env_;
    jobject activity_;
    jclass type_;
};

class Gestures {
public:
    void handle(const SDL_Event& e,Renderer& view,const std::function<void(int)>& selected) {
        auto& t=e.tfinger;
        if (e.type==SDL_FINGERDOWN) {
            fingers_[t.fingerId]={t.x,t.y};
            if (fingers_.size()==1) { tap_={t.x,t.y}; possible_=true; }
            else possible_=false;
        } else if (e.type==SDL_FINGERMOTION && fingers_.contains(t.fingerId)) {
            bool pair=fingers_.size()==2;
            auto before=pair ? geometry() : Geometry{};
            fingers_[t.fingerId]={t.x,t.y};
            if (pair) {
                auto after=geometry();
                if (before.span>.001f && after.span>.001f)
                    view.panZoom(before.center,after.center,after.span/before.span);
            }
            if (std::hypot((t.x-tap_.x)*aspect_,t.y-tap_.y)>.025f) possible_=false;
        } else if (e.type==SDL_FINGERUP) {
            if (possible_ && fingers_.contains(t.fingerId) && fingers_.size()==1) selected(view.select({t.x,t.y}));
            fingers_.erase(t.fingerId);
            possible_=false;
        }
    }
    void resize(int w,int h) { aspect_=float(w)/std::max(h,1); }
    void reset() { fingers_.clear(); possible_=false; }
private:
    struct Geometry { Vec2 center; float span; };
    Geometry geometry() const {
        auto it=fingers_.begin();
        Vec2 a=it++->second, b=it->second;
        return {{(a.x+b.x)*.5f,(a.y+b.y)*.5f},std::hypot((a.x-b.x)*aspect_,a.y-b.y)};
    }
    std::map<SDL_FingerID,Vec2> fingers_;
    Vec2 tap_{};
    bool possible_{};
    float aspect_{1};
};

void showScene(SDL_Window* window,Scene& scene,AndroidFolder& folder) {
    Renderer view(scene);
    Gestures gestures;
    int w{},h{};
    auto resize=[&] {
        SDL_GL_GetDrawableSize(window,&w,&h);
        view.resize(w,h); gestures.resize(w,h);
    };
    resize();
    auto selected=[&](int index) {
        std::string name=index<0 ? scene.map.name : scene.models[index].label;
        folder.text("showStatus",name);
        logInfo("selection index=%d label=%s",index,name.c_str());
    };
    selected(-1);
    for (const auto& warning : scene.warnings)
        __android_log_print(ANDROID_LOG_WARN,"BRSkirmish","asset_warning %s",warning.c_str());
    logInfo("scene_ready map=%s grid=%dx%d models=%zu layers=%zu viewport=%dx%d",
            scene.map.name.c_str(),scene.map.width,scene.map.height,scene.models.size(),scene.tiles.size(),w,h);
    logInfo("device_gl version=%s renderer=%s",glGetString(GL_VERSION),glGetString(GL_RENDERER));
    bool active=true, done=false;
    using Clock=std::chrono::steady_clock;
    auto previous=Clock::now(), start=previous;
    float time=0;
    auto lastPresent=start;
    std::vector<float> frameTimes;
    frameTimes.reserve(450);
    while (!done) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
            case SDL_QUIT: done=true; break;
            case SDL_KEYDOWN:
                if (event.key.keysym.sym==SDLK_ESCAPE || event.key.keysym.sym==SDLK_AC_BACK) done=true;
                break;
            case SDL_APP_WILLENTERBACKGROUND: active=false; gestures.reset(); break;
            case SDL_APP_DIDENTERFOREGROUND:
                active=true; resize(); previous=Clock::now(); start=previous; lastPresent=start; frameTimes.clear(); break;
            case SDL_WINDOWEVENT:
                if (event.window.event==SDL_WINDOWEVENT_SIZE_CHANGED) resize();
                break;
            case SDL_FINGERDOWN: case SDL_FINGERUP: case SDL_FINGERMOTION:
                gestures.handle(event,view,selected);
                if (event.type==SDL_FINGERUP) {
                    auto p=view.focus();
                    logInfo("camera x=%.3f y=%.3f extent=%.3f",p.x,p.y,view.extent());
                }
                break;
            case SDL_MOUSEBUTTONUP:
                if (event.button.button==SDL_BUTTON_LEFT && event.button.which!=SDL_TOUCH_MOUSEID) {
                    int lw,lh; SDL_GetWindowSize(window,&lw,&lh);
                    selected(view.select({float(event.button.x)/std::max(1,lw),float(event.button.y)/std::max(1,lh)}));
                }
                break;
            default: break;
            }
        }
        if (done) break;
        if (!active) { SDL_Delay(30); continue; }
        auto now=Clock::now();
        time+=std::min(.1f,std::chrono::duration<float>(now-previous).count());
        previous=now;
        view.frame(time); SDL_GL_SwapWindow(window);
        auto present=Clock::now();
        frameTimes.push_back(std::chrono::duration<float,std::milli>(present-lastPresent).count());
        lastPresent=present;
        float elapsed=std::chrono::duration<float>(present-start).count();
        if (elapsed>=5) {
            size_t p95=(frameTimes.size()-1)*95/100;
            std::nth_element(frameTimes.begin(),frameTimes.begin()+p95,frameTimes.end());
            logInfo("frames=%zu seconds=%.2f fps=%.1f p95_ms=%.1f",
                    frameTimes.size(),elapsed,frameTimes.size()/elapsed,frameTimes[p95]);
            frameTimes.clear(); start=present;
        }
    }
}
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_org_battlerealms_skirmish_LibraryActivity_mapNames(JNIEnv* env,jclass,jint fd) {
    try {
        Archive a(fileFromFd(fd));
        std::vector<std::string> names;
        for (auto& e:a.list()) {
            auto k=canonical(e.path);
            if (k.ends_with(".sam") || k.ends_with(".bre")) names.push_back(e.path);
        }
        auto cls=env->FindClass("java/lang/String");
        auto result=env->NewObjectArray(jsize(names.size()),cls,nullptr);
        for (size_t i=0;i<names.size();++i) {
            auto s=env->NewStringUTF(names[i].c_str());
            env->SetObjectArrayElement(result,jsize(i),s); env->DeleteLocalRef(s);
        }
        return result;
    } catch (const std::exception& e) {
        env->ThrowNew(env->FindClass("java/io/IOException"),e.what());
        return nullptr;
    }
}

extern "C" int SDL_main(int argc,char** argv) {
    AndroidFolder folder;
    SDL_Window* window=nullptr;
    SDL_GLContext gl=nullptr;
    try {
        SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS,"0");
        SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS,"0");
        require(SDL_Init(SDL_INIT_VIDEO|SDL_INIT_EVENTS)==0,SDL_GetError());
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
        window=SDL_CreateWindow("Battle Realms",0,0,960,540,SDL_WINDOW_OPENGL|SDL_WINDOW_FULLSCREEN_DESKTOP|SDL_WINDOW_ALLOW_HIGHDPI);
        require(window!=nullptr,SDL_GetError());
        gl=SDL_GL_CreateContext(window);
        require(gl!=nullptr,SDL_GetError());
        SDL_GL_SetSwapInterval(1);
        require(argc>=2,"Choose a Skirmish map");
        auto scene=loadScene([&](const std::string& p){ return folder.open(p); },argv[1]);
        showScene(window,scene,folder);
    } catch (const std::exception& e) {
        __android_log_print(ANDROID_LOG_ERROR,"BRSkirmish","viewer_failed reason=%s",e.what());
        folder.text("showProblem",e.what());
        SDL_Event event;
        while (SDL_WaitEvent(&event) && event.type!=SDL_QUIT) {}
    }
    if (gl) SDL_GL_DeleteContext(gl);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
