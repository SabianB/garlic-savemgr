/* Home screen launcher: registers a web shortcut app whose deeplink opens
 * the Garlic SaveMgr UI in the PS5's own browser, so the console can be
 * used without a phone or PC. */
#include "launcher.h"

#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <ps5/kernel.h>

#define GARLIC_EMBED(sym, file)                     \
    __asm__(".section .rodata\n"                    \
            ".global " #sym "\n"                    \
            ".global " #sym "_end\n"                \
            ".balign 16\n" #sym ":\n"               \
            ".incbin \"" file "\"\n" #sym "_end:\n" \
            ".previous\n");                         \
    extern const uint8_t sym[];                     \
    extern const uint8_t sym##_end[];

GARLIC_EMBED(garlic_launcher_param, "assets/launcher/param.json")
GARLIC_EMBED(garlic_launcher_icon, "assets/launcher/icon0.png")

int sceAppInstUtilInitialize(void);
int sceAppInstUtilAppInstallAll(void *);

/* Provided by main.c */
void logprintf(const char *fmt, ...);
void notify(const char *fmt, ...);

#define APP_DIR "/user/app/" GARLIC_LAUNCHER_TITLE_ID
#define SCE_SYS_DIR APP_DIR "/sce_sys"
#define PARAM_PATH SCE_SYS_DIR "/param.json"
#define ICON_PATH SCE_SYS_DIR "/icon0.png"

static pthread_mutex_t g_launcher_mtx = PTHREAD_MUTEX_INITIALIZER;
static char g_launcher_status[256] = "not run";

static void set_status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void set_status(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_launcher_status, sizeof(g_launcher_status), fmt, ap);
    va_end(ap);
    logprintf("[GarlicMgr] launcher: %s\n", g_launcher_status);
}

static int write_file(const char *path, const uint8_t *data, size_t size) {
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return -1;
    int ok = fwrite(data, 1, size, f) == size;
    if (fclose(f) != 0)
        ok = 0;
    if (!ok || rename(tmp, path) != 0) {
        int saved = errno;
        unlink(tmp);
        errno = saved;
        return -1;
    }
    return 0;
}

static int make_dir(const char *path, mode_t mode) {
    return (mkdir(path, mode) == 0 || errno == EEXIST) ? 0 : -1;
}

static int register_app(const char **how) {
    /* Prefer installing just this title dir; fall back to rescanning all. */
    int (*install_title_dir)(const char *, const char *, void *) = NULL;
    uint32_t handle;
    if (kernel_dynlib_handle(-1, "libSceAppInstUtil.sprx", &handle) == 0)
        install_title_dir = (void *)kernel_dynlib_resolve(-1, handle, "Wudg3Xe3heE");
    if (install_title_dir) {
        *how = "InstallTitleDir";
        return install_title_dir(GARLIC_LAUNCHER_TITLE_ID, "/user/app/", NULL);
    }
    *how = "InstallAll";
    return sceAppInstUtilAppInstallAll(NULL);
}

static int launcher_install_locked(int force) {
    struct stat st;
    if (!force && stat(PARAM_PATH, &st) == 0 && stat(ICON_PATH, &st) == 0) {
        set_status("already installed (%s exists)", PARAM_PATH);
        return 0;
    }

    /* /user/app is owned by root; same elevation the request handlers use. */
    kernel_set_ucred_uid(getpid(), 0);

    int err = sceAppInstUtilInitialize();
    if (err) {
        set_status("sceAppInstUtilInitialize failed 0x%08X", err);
        return -1;
    }
    const char *dirs[] = {"/user/app", APP_DIR, SCE_SYS_DIR};
    for (int i = 0; i < 3; i++) {
        if (make_dir(dirs[i], i == 0 ? 0700 : 0755)) {
            set_status("mkdir %s failed (errno=%d)", dirs[i], errno);
            return -1;
        }
    }

    int wrote_param = 0, wrote_icon = 0;
    if (stat(PARAM_PATH, &st) != 0) {
        if (write_file(PARAM_PATH, garlic_launcher_param,
                       (size_t)(garlic_launcher_param_end - garlic_launcher_param))) {
            set_status("write %s failed (errno=%d)", PARAM_PATH, errno);
            goto fail;
        }
        wrote_param = 1;
    }
    if (stat(ICON_PATH, &st) != 0) {
        if (write_file(ICON_PATH, garlic_launcher_icon,
                       (size_t)(garlic_launcher_icon_end - garlic_launcher_icon))) {
            set_status("write %s failed (errno=%d)", ICON_PATH, errno);
            goto fail;
        }
        wrote_icon = 1;
    }

    const char *how = "?";
    err = register_app(&how);
    if (err) {
        set_status("app install (%s) failed 0x%08X", how, err);
        goto fail;
    }
    set_status("home screen shortcut %s installed (%s)", GARLIC_LAUNCHER_TITLE_ID, how);
    return 1;

fail:
    /* Remove what we wrote so the next start retries the whole install. */
    if (wrote_param)
        unlink(PARAM_PATH);
    if (wrote_icon)
        unlink(ICON_PATH);
    return -1;
}

int garlic_launcher_install(int force) {
    pthread_mutex_lock(&g_launcher_mtx);
    int r = launcher_install_locked(force);
    pthread_mutex_unlock(&g_launcher_mtx);
    return r;
}

void garlic_launcher_status(char *buf, size_t len) {
    pthread_mutex_lock(&g_launcher_mtx);
    snprintf(buf, len, "%s", g_launcher_status);
    pthread_mutex_unlock(&g_launcher_mtx);
}

static void *launcher_thread(void *arg) {
    (void)arg;
    if (garlic_launcher_install(0) < 0) {
        char status[256];
        garlic_launcher_status(status, sizeof(status));
        notify("Garlic SaveMgr: home shortcut failed\n%s", status);
    }
    return NULL;
}

void garlic_launcher_install_async(void) {
    pthread_t tid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&tid, &attr, launcher_thread, NULL) != 0)
        launcher_thread(NULL);
    pthread_attr_destroy(&attr);
}
