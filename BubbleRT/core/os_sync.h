// os_sync.h - atomic reference counts, a mutex and sleeping, without including <windows.h>.
#ifndef FZ_OS_SYNC_H
#define FZ_OS_SYNC_H

#include "typedefs.h"

#ifdef _MSC_VER
// Declared here rather than through <intrin.h>, which clashes with some <windows.h> versions.
extern "C" long __cdecl _InterlockedIncrement(long volatile *);
extern "C" long __cdecl _InterlockedDecrement(long volatile *);
extern "C" long __cdecl _InterlockedCompareExchange(long volatile *, long, long);
#pragma intrinsic(_InterlockedIncrement, _InterlockedDecrement, _InterlockedCompareExchange)
FZ_INLINE long fz_atomic_increment(volatile long *p) { return _InterlockedIncrement(p); }
FZ_INLINE long fz_atomic_decrement(volatile long *p) { return _InterlockedDecrement(p); }
FZ_INLINE long fz_atomic_cas(volatile long *p, long p_exchange, long p_comparand) {
	return _InterlockedCompareExchange(p, p_exchange, p_comparand);
}
#else
FZ_INLINE long fz_atomic_increment(volatile long *p) { return __sync_add_and_fetch(p, 1); }
FZ_INLINE long fz_atomic_decrement(volatile long *p) { return __sync_sub_and_fetch(p, 1); }
FZ_INLINE long fz_atomic_cas(volatile long *p, long p_exchange, long p_comparand) {
	return __sync_val_compare_and_swap(p, p_comparand, p_exchange);
}
#endif

// In a web page, this is when the browser shows frames and takes input.
void os_sleep_msec(int p_msec);

// A thread-safe reference count that never goes below zero.
class SafeRefCount {
	volatile long count;

public:
	SafeRefCount() :
			count(0) {}

	void init(long p_value = 1) { count = p_value; }

	// Increments unless the count is zero. Returns whether it incremented.
	bool ref() {
		for (;;) {
			long c = count;
			if (c == 0) {
				return false;
			}
			if (fz_atomic_cas(&count, c + 1, c) == c) {
				return true;
			}
		}
	}

	// Decrements unless the count is zero. Returns true when it reached zero.
	bool unref() {
		for (;;) {
			long c = count;
			if (c == 0) {
				return false;
			}
			if (fz_atomic_cas(&count, c - 1, c) == c) {
				return c == 1;
			}
		}
	}

	long get() const { return count; }
};

// A recursive mutex (a CRITICAL_SECTION on Windows).
class Mutex {
	void *impl;
	FZ_DISALLOW_COPY(Mutex)

public:
	Mutex();
	~Mutex();
	void lock() const;
	void unlock() const;
};

class MutexLock {
	const Mutex &mutex;
	FZ_DISALLOW_COPY(MutexLock)

public:
	explicit MutexLock(const Mutex &p_mutex) :
			mutex(p_mutex) { mutex.lock(); }
	~MutexLock() { mutex.unlock(); }
};

#endif
