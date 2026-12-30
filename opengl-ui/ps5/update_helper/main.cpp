// ps5-native-app-boilerplate - The self-update helper, a payload for the console's loader.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The app sends this program to the payload loader (loopback port 9021). The
// loader starts it and hands it the same connection as its standard input and
// output, where it speaks self_update_protocol.h. It stays alive after the
// app has closed, which is when it puts the new files in place.
#include "updater.hpp"
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <sys/mount.h>
#include <sys/param.h>
#include <unistd.h>

extern "C"
{
    int sceKernelSendNotificationRequest(int device, void *request, std::size_t size, int blocking);
    int klog_puts(const char *text);
}

namespace
{
struct NotificationRequest
{
    std::uint8_t reserved[45];
    char message[3075];
};

void notify(const std::string &message)
{
    static NotificationRequest request;
    std::memset(&request, 0, sizeof(request));
    std::snprintf(request.message, sizeof(request.message), "%s", message.c_str());
    (void)sceKernelSendNotificationRequest(0, &request, sizeof(request), 0);
}

bool free_space(const std::string &path, std::uint64_t &bytes)
{
    struct statfs info
    {
    };
    if (statfs(path.c_str(), &info) != 0 || info.f_bavail < 0)
        return false;
    bytes = static_cast<std::uint64_t>(info.f_bavail) * static_cast<std::uint64_t>(info.f_bsize);
    return true;
}
void append_log_file(const char *path, const std::string &line)
{
    const int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0)
        return;
    const std::string out = "[self-update] " + line + "\n";
    (void)write(fd, out.data(), out.size());
    (void)fsync(fd);
    (void)close(fd);
}

void write_log(const std::string &line)
{
    (void)klog_puts(("[self-update] " + line).c_str());
    append_log_file("/data/apazplayer-update.log", line);
    append_log_file("/data/homebrew/PPSA88127/dev/update.log", line);
}

void relaunch_app(const std::string &title)
{
    struct LncAppParam
    {
        std::uint32_t size;
        std::int32_t user_id;
        std::uint32_t app_attr;
        std::uint32_t enable_crash_report;
        std::uint64_t check_flag;
    };

    void *user_lib = dlopen("libSceUserService.sprx", RTLD_LAZY);
    void *sys_lib = dlopen("libSceSystemService.sprx", RTLD_LAZY);
    if (!sys_lib)
    {
        write_log("relaunch skipped: libSceSystemService.sprx unavailable");
        if (user_lib)
            dlclose(user_lib);
        return;
    }

    using InitUserFn = int (*)(const int *);
    using GetUserFn = int (*)(std::int32_t *);
    using LaunchAppFn = int (*)(const char *, const char **, const LncAppParam *);

    auto launch_fn = reinterpret_cast<LaunchAppFn>(dlsym(sys_lib, "sceSystemServiceLaunchApp"));
    if (!launch_fn)
    {
        write_log("relaunch skipped: sceSystemServiceLaunchApp missing");
        dlclose(sys_lib);
        if (user_lib)
            dlclose(user_lib);
        return;
    }

    std::int32_t user_id = 0x10000000;
    if (user_lib)
    {
        auto init_fn = reinterpret_cast<InitUserFn>(dlsym(user_lib, "sceUserServiceInitialize"));
        auto get_fn = reinterpret_cast<GetUserFn>(dlsym(user_lib, "sceUserServiceGetForegroundUser"));
        if (init_fn)
            (void)init_fn(nullptr);
        if (get_fn)
        {
            const int urc = get_fn(&user_id);
            char ubuf[96];
            std::snprintf(ubuf, sizeof(ubuf), "relaunch user rc=0x%x uid=0x%x",
                          static_cast<unsigned>(urc), static_cast<unsigned>(user_id));
            write_log(ubuf);
        }
    }

    LncAppParam param{};
    param.size = sizeof(param);
    param.user_id = user_id;
    const int rc = launch_fn(title.c_str(), nullptr, &param);
    char buf[96];
    std::snprintf(buf, sizeof(buf), "relaunch %s rc=0x%x", title.c_str(),
                  static_cast<unsigned>(rc));
    write_log(buf);

    dlclose(sys_lib);
    if (user_lib)
        dlclose(user_lib);
}
} // namespace

int main()
{
    std::signal(SIGPIPE, SIG_IGN);
    write_log("helper started");
    self_update::Environment environment;
    environment.roots = self_update::default_roots();
    environment.drives = self_update::default_drives();
    environment.space = free_space;
    environment.notify = notify;
    environment.log = write_log;
    environment.relaunch = relaunch_app;
    const self_update::Io io{[](void *data, std::size_t size)
                             { return static_cast<long>(read(STDIN_FILENO, data, size)); },
                             [](const void *data, std::size_t size)
                             { return static_cast<long>(write(STDOUT_FILENO, data, size)); }};
    const int rc = self_update::run(environment, io);
    write_log("helper exit rc=" + std::to_string(rc));
    return rc;
}
