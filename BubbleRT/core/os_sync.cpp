#include "os_sync.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

void os_sleep_msec(int p_msec) {
	Sleep((DWORD)(p_msec > 0 ? p_msec : 0));
}

Mutex::Mutex() {
	CRITICAL_SECTION *cs = new CRITICAL_SECTION;
	InitializeCriticalSection(cs);
	impl = cs;
}

Mutex::~Mutex() {
	CRITICAL_SECTION *cs = (CRITICAL_SECTION *)impl;
	DeleteCriticalSection(cs);
	delete cs;
}

void Mutex::lock() const {
	EnterCriticalSection((CRITICAL_SECTION *)impl);
}

void Mutex::unlock() const {
	LeaveCriticalSection((CRITICAL_SECTION *)impl);
}

#else
#include <pthread.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#else
#include <unistd.h>
#endif

void os_sleep_msec(int p_msec) {
#ifdef __EMSCRIPTEN__
	emscripten_sleep(p_msec > 0 ? (unsigned)p_msec : 0);
#else
	usleep((useconds_t)(p_msec > 0 ? p_msec : 0) * 1000);
#endif
}

Mutex::Mutex() {
	pthread_mutexattr_t attr;
	pthread_mutexattr_init(&attr);
	pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
	pthread_mutex_t *m = new pthread_mutex_t;
	pthread_mutex_init(m, &attr);
	pthread_mutexattr_destroy(&attr);
	impl = m;
}

Mutex::~Mutex() {
	pthread_mutex_t *m = (pthread_mutex_t *)impl;
	pthread_mutex_destroy(m);
	delete m;
}

void Mutex::lock() const {
	pthread_mutex_lock((pthread_mutex_t *)impl);
}

void Mutex::unlock() const {
	pthread_mutex_unlock((pthread_mutex_t *)impl);
}
#endif
