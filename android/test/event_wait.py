#!/usr/bin/env python3
"""Check the patched SDL queue wakes for real events, never poll sentinels."""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
source=(root/'deps/SDL/src/events/SDL_events.c').read_text()
start=source.index('static int SDL_PeepEventsInternal(')
end=source.index('\n}\n',start)+2
function=source[start:end]
harness=r'''
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
typedef unsigned Uint32;
typedef struct { Uint32 type; } SDL_Event;
typedef enum { SDL_ADDEVENT, SDL_PEEKEVENT, SDL_GETEVENT } SDL_EventAction;
#define SDL_EVENT_POLL_SENTINEL 0x7F00
#define CHECK_PARAM(x) if (x)
#define SDL_copyp(a,b) memcpy(a,b,sizeof(*(a)))
typedef struct SDL_EventEntry { SDL_Event event; struct SDL_EventEntry *next; } SDL_EventEntry;
static struct { bool active; int lock; SDL_EventEntry *head; } SDL_EventQ = {true,0,NULL};
static int SDL_sentinel_pending, wakes, reject;
static void SDL_LockMutex(int x) { (void)x; }
static void SDL_UnlockMutex(int x) { (void)x; }
static void SDL_SetError(const char *x) { (void)x; }
static void SDL_InvalidParamError(const char *x) { (void)x; }
static int SDL_AddEvent(SDL_Event *e) { (void)e; return !reject; }
static void SDL_CutEvent(SDL_EventEntry *e) { (void)e; }
static int SDL_GetAtomicInt(int *x) { return *x; }
static void SDL_SendWakeupEvent(void) { ++wakes; }
'''
main=r'''
int main(void) {
 SDL_Event events[]={{SDL_EVENT_POLL_SENTINEL},{1234}};
 assert(SDL_PeepEventsInternal(events,1,SDL_ADDEVENT,0,0,false)==1);
 assert(wakes==0);
 assert(SDL_PeepEventsInternal(events+1,1,SDL_ADDEVENT,0,0,false)==1);
 assert(wakes==1);
 assert(SDL_PeepEventsInternal(events,2,SDL_ADDEVENT,0,0,false)==2);
 assert(wakes==2);
 reject=1;
 assert(SDL_PeepEventsInternal(events+1,1,SDL_ADDEVENT,0,0,false)==0);
 assert(wakes==2);
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='luna-event-wait-') as directory:
 p=Path(directory);(p/'test.c').write_text(harness+function+main)
 subprocess.run(['cc','-std=c11',str(p/'test.c'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
print('SDL event queue wake tests passed')
