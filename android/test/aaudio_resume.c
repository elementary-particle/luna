// Compile the pinned SDL backend's actual resume/error/play functions with a
// fake AAudio driver. No device, Android headers, or working speaker is needed.
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

typedef int aaudio_result_t;
typedef int AAudioStream;
typedef unsigned char Uint8;
struct SDL_PrivateAudioData {
    AAudioStream *stream;
    int error_callback_triggered;
    int *semaphore;
    int processed_bytes;
};
typedef struct { struct SDL_PrivateAudioData *hidden; } SDL_AudioDevice;
#define AAUDIO_OK 0
#define LOGI(...) ((void)0)
#define SDL_SetError(...) ((void)0)
#define SDL_LogError(...) ((void)0)
#define SDL_MemoryBarrierRelease() ((void)0)
static void SDL_SetAtomicInt(int *p, int v) { *p = v; }
static int SDL_GetAtomicInt(int *p) { return *p; }
static void SDL_SignalSemaphore(int *p) { ++*p; }
static int restart_result, starts, recoveries;
static bool recover_ok;
static int request_start(AAudioStream *stream) { assert(stream); ++starts; return restart_result; }
static struct { int (*AAudioStream_requestStart)(AAudioStream *); } ctx = { request_start };
static bool RecoverAAudioDevice(SDL_AudioDevice *device) {
    ++recoveries;
    if (recover_ok) device->hidden->error_callback_triggered = 0;
    return recover_ok;
}

#include "aaudio_under_test.inc"

int main(void) {
    int wakes = 0;
    AAudioStream stream = 1;
    struct SDL_PrivateAudioData hidden = { &stream, 0, &wakes, 0 };
    SDL_AudioDevice device = { &hidden };
    assert(!ResumeOneDevice(&device, NULL));
    assert(starts == 1 && wakes == 0 && hidden.error_callback_triggered == 0);
    assert(AAUDIO_PlayDevice(&device, NULL, 64));
    assert(hidden.processed_bytes == 64 && recoveries == 0);

    // The real phone returned -895 without an asynchronous error callback.
    restart_result = -895;
    assert(!ResumeOneDevice(&device, NULL));
    assert(wakes == 1 && hidden.error_callback_triggered == -895);
    recover_ok = true;
    assert(AAUDIO_PlayDevice(&device, NULL, 64));
    assert(recoveries == 1 && hidden.error_callback_triggered == 0);
    assert(AAUDIO_PlayDevice(&device, NULL, 64));
    assert(hidden.processed_bytes == 128);

    // A terminal reopen failure must reach SDL's disconnect/silent path.
    assert(!ResumeOneDevice(&device, NULL));
    recover_ok = false;
    assert(!AAUDIO_PlayDevice(&device, NULL, 64));
    assert(wakes == 2 && recoveries == 2);

    hidden.stream = NULL;
    assert(!ResumeOneDevice(&device, NULL));
    device.hidden = NULL;
    assert(!ResumeOneDevice(&device, NULL));
    assert(starts == 3 && wakes == 2);
    puts("AAudio resume recovery tests passed");
}
