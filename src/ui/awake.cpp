#include "ui/awake.hpp"

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#elif defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace awake {

#if defined(__APPLE__)

namespace {
IOPMAssertionID assertion = kIOPMNullAssertionID;
}

void hold() {
    if (assertion != kIOPMNullAssertionID) return;
    // Lo schermo acceso tiene sveglio anche il sistema
    IOPMAssertionCreateWithName(kIOPMAssertionTypePreventUserIdleDisplaySleep, kIOPMAssertionLevelOn,
                                CFSTR("Studify: i timer della run corrono"), &assertion);
}

void release() {
    if (assertion == kIOPMNullAssertionID) return;
    IOPMAssertionRelease(assertion);
    assertion = kIOPMNullAssertionID;
}

#elif defined(_WIN32)

void hold() { SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED); }
void release() { SetThreadExecutionState(ES_CONTINUOUS); }

#else

namespace {
pid_t inhibitor = -1;
}

// systemd-inhibit tiene il blocco finché vive il suo comando: un ciclo che finisce da solo se l'app muore
void hold() {
    if (inhibitor > 0) return;
    std::string watch = "while kill -0 " + std::to_string(getpid()) + " 2>/dev/null; do sleep 20; done";
    const char* argv[] = {"systemd-inhibit", "--what=idle:sleep", "--who=Studify", "--why=I timer della run corrono",
                          "--mode=block",    "sh",                "-c",            watch.c_str(), nullptr};
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid;
    if (posix_spawnp(&pid, "systemd-inhibit", &fa, nullptr, const_cast<char* const*>(argv), environ) == 0) inhibitor = pid;
    posix_spawn_file_actions_destroy(&fa);
}

void release() {
    if (inhibitor <= 0) return;
    kill(inhibitor, SIGTERM);
    waitpid(inhibitor, nullptr, 0);
    inhibitor = -1;
}

#endif

} // namespace awake
