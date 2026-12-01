/* Home screen launcher: registers a web shortcut app whose deeplink opens
 * the Garlic SaveMgr UI in the PS5's own browser, so the console can be
 * used without a phone or PC. */
#include "launcher.h"

#include <errno.h>
#include <pthread.h>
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

#define APP_DIR "/user/app/" GARLIC_LAUNCHER_TITLE_ID
#define SCE_SYS_DIR APP_DIR "/sce_sys"
#define PARAM_PATH SCE_SYS_DIR "/param.json"
#define ICON_PATH SCE_SYS_DIR "/icon0.png"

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
        unlink(tmp);
        return -1;
    }
    return 0;
}

static int make_dir(const char *path, mode_t mode) {
    return (mkdir(path, mode) == 0 || errno == EEXIST) ? 0 : -1;
}

static int register_app(void) {
    /* Prefer installing just this title dir; fall back to rescanning all. */
    int (*install_title_dir)(const char *, const char *, void *) = NULL;
    uint32_t handle;
    if (kernel_dynlib_handle(-1, "libSceAppInstUtil.sprx", &handle) == 0)
        install_title_dir = (void *)kernel_dynlib_resolve(-1, handle, "Wudg3Xe3heE");
    if (install_title_dir)
        return install_title_dir(GARLIC_LAUNCHER_TITLE_ID, "/user/app/", NULL);
    return sceAppInstUtilAppInstallAll(NULL);
}

int garlic_launcher_install(void) {
    struct stat st;
    if (stat(PARAM_PATH, &st) == 0 && stat(ICON_PATH, &st) == 0)
        return 0;

    int err = sceAppInstUtilInitialize();
    if (err) {
        printf("[GarlicMgr] launcher: sceAppInstUtilInitialize failed 0x%08X\n", err);
        return -1;
    }
    if (make_dir("/user/app", 0700) || make_dir(APP_DIR, 0755) || make_dir(SCE_SYS_DIR, 0755)) {
        printf("[GarlicMgr] launcher: mkdir failed (errno=%d)\n", errno);
        return -1;
    }

    int wrote_param = 0, wrote_icon = 0;
    if (stat(PARAM_PATH, &st) != 0) {
        if (write_file(PARAM_PATH, garlic_launcher_param,
                       (size_t)(garlic_launcher_param_end - garlic_launcher_param)))
            goto fail;
        wrote_param = 1;
    }
    if (stat(ICON_PATH, &st) != 0) {
        if (write_file(ICON_PATH, garlic_launcher_icon,
                       (size_t)(garlic_launcher_icon_end - garlic_launcher_icon)))
            goto fail;
        wrote_icon = 1;
    }

    err = register_app();
    if (err) {
        printf("[GarlicMgr] launcher: app install failed 0x%08X\n", err);
        goto fail;
    }
    printf("[GarlicMgr] launcher: home screen shortcut %s installed\n", GARLIC_LAUNCHER_TITLE_ID);
    return 1;

fail:
    /* Remove what we wrote so the next start retries the whole install. */
    if (wrote_param)
        unlink(PARAM_PATH);
    if (wrote_icon)
        unlink(ICON_PATH);
    return -1;
}

static void *launcher_thread(void *arg) {
    (void)arg;
    garlic_launcher_install();
    return NULL;
}

void garlic_launcher_install_async(void) {
    pthread_t tid;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&tid, &attr, launcher_thread, NULL) != 0)
        garlic_launcher_install();
    pthread_attr_destroy(&attr);
}
