// Zygisk module: loads libAML.so into the unmodified GTA SA DE, right after libUE4.so,
// in the same linker namespace as libUE4 (what loader/patch_apk_aml.sh does with smali).
#include <android/dlext.h>
#include <android/log.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <jni.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include "zygisk.hpp"

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "AMLZygisk", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "AMLZygisk", __VA_ARGS__)

static const char kPackage[] = "com.rockstargames.gtasa.de";

static JavaVM* g_vm;
static char* g_aml;     // libAML.so bytes, read from the module dir before the app drops privileges
static size_t g_amlSize;
static std::atomic<bool> g_done{false};
static void* (*orig_dlopen_ext)(const char*, int, const android_dlextinfo*);

static bool EndsWith(const char* s, const char* suffix)
{
    size_t n = strlen(s), m = strlen(suffix);
    return n >= m && strcmp(s + n - m, suffix) == 0;
}

static void LoadAML(const android_dlextinfo* ueInfo)
{
    int fd = memfd_create("libAML.so", MFD_CLOEXEC);
    if (fd < 0 || write(fd, g_aml, g_amlSize) != (ssize_t)g_amlSize) { LOGE("memfd failed"); if (fd >= 0) close(fd); return; }
    android_dlextinfo info{};
    if (ueInfo) info = *ueInfo;  // keeps libUE4's classloader namespace
    info.flags |= ANDROID_DLEXT_USE_LIBRARY_FD;
    info.library_fd = fd;
    void* h = orig_dlopen_ext("libAML.so", RTLD_NOW, &info);
    close(fd);
    free(g_aml); g_aml = nullptr;
    if (!h) { LOGE("dlopen libAML.so: %s", dlerror()); return; }
    auto onLoad = (jint (*)(JavaVM*, void*))dlsym(h, "JNI_OnLoad");
    if (!onLoad) { LOGE("libAML.so has no JNI_OnLoad"); return; }
    onLoad(g_vm, nullptr);
    LOGI("AML loaded");
}

static void* my_dlopen_ext(const char* name, int flags, const android_dlextinfo* info)
{
    void* h = orig_dlopen_ext(name, flags, info);
    if (h && name && g_aml && EndsWith(name, "/libUE4.so") && !g_done.exchange(true)) LoadAML(info);
    return h;
}

static bool FindLib(const char* suffix, dev_t* dev, ino_t* inode)
{
    FILE* f = fopen("/proc/self/maps", "re");
    if (!f) return false;
    char line[512];
    bool found = false;
    while (!found && fgets(line, sizeof(line), f))
    {
        unsigned maj, min; unsigned long ino; char path[256] = "";
        if (sscanf(line, "%*s %*s %*s %x:%x %lu %255s", &maj, &min, &ino, path) == 4 && EndsWith(path, suffix))
        {
            *dev = makedev(maj, min); *inode = ino; found = true;
        }
    }
    fclose(f);
    return found;
}

class AMLModule : public zygisk::ModuleBase
{
public:
    void onLoad(zygisk::Api* api, JNIEnv* env) override { api_ = api; env->GetJavaVM(&g_vm); }

    void preAppSpecialize(zygisk::AppSpecializeArgs* args) override
    {
        const char* name = args->nice_name ? env_()->GetStringUTFChars(args->nice_name, nullptr) : nullptr;
        bool target = name && strcmp(name, kPackage) == 0;
        if (name) env_()->ReleaseStringUTFChars(args->nice_name, name);
        if (!target || !ReadAML()) api_->setOption(zygisk::DLCLOSE_MODULE_LIBRARY);
    }

    void postAppSpecialize(const zygisk::AppSpecializeArgs*) override
    {
        if (!g_aml) return;
        dev_t dev; ino_t inode;
        if (!FindLib("/libnativeloader.so", &dev, &inode)) { LOGE("libnativeloader.so not mapped"); return; }
        api_->pltHookRegister(dev, inode, "android_dlopen_ext", (void*)my_dlopen_ext, (void**)&orig_dlopen_ext);
        if (!api_->pltHookCommit() || !orig_dlopen_ext) LOGE("hook on android_dlopen_ext failed");
    }

    void preServerSpecialize(zygisk::ServerSpecializeArgs*) override { api_->setOption(zygisk::DLCLOSE_MODULE_LIBRARY); }

private:
    zygisk::Api* api_ = nullptr;
    JNIEnv* env_() { JNIEnv* e = nullptr; g_vm->GetEnv((void**)&e, JNI_VERSION_1_6); return e; }

    bool ReadAML()
    {
        int fd = openat(api_->getModuleDir(), "libAML.so", O_RDONLY | O_CLOEXEC);
        struct stat st;
        if (fd < 0 || fstat(fd, &st) != 0 || st.st_size <= 0) { LOGE("libAML.so missing in module dir"); if (fd >= 0) close(fd); return false; }
        g_aml = (char*)malloc(st.st_size);
        g_amlSize = st.st_size;
        size_t got = 0;
        while (g_aml && got < g_amlSize)
        {
            ssize_t r = read(fd, g_aml + got, g_amlSize - got);
            if (r <= 0) break;
            got += r;
        }
        close(fd);
        if (got != g_amlSize) { free(g_aml); g_aml = nullptr; LOGE("read libAML.so failed"); return false; }
        return true;
    }
};

REGISTER_ZYGISK_MODULE(AMLModule)
