/* compat.c - C functions that Mac OS X 10.6 lacks, for builds that run on it (see compat.sh). They
 * are linked into each library and program, and used in place of the system's on newer ones too.
 */
#include <errno.h>
#include <mach/mach_time.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

/* Since 10.7. */
char *strndup(const char *text, size_t most) {
	const char *end = (const char *)memchr(text, 0, most);
	size_t length = end ? (size_t)(end - text) : most;
	char *copy = (char *)malloc(length + 1);
	if (!copy) return NULL;
	memcpy(copy, text, length);
	copy[length] = 0;
	return copy;
}

/* Since 10.12. All that is asked for is a clock that only goes forward, or the time of day. */
uint64_t clock_gettime_nsec_np(clockid_t clock) {
	static mach_timebase_info_data_t base;
	struct timeval now;
	uint64_t t;
	if (clock == CLOCK_REALTIME) {
		gettimeofday(&now, NULL);
		return (uint64_t)now.tv_sec * 1000000000u + (uint64_t)now.tv_usec * 1000u;
	}
	if (!base.denom) mach_timebase_info(&base);
	t = mach_absolute_time();
	/* In two parts, as the product could overflow. */
	return t / base.denom * base.numer + t % base.denom * base.numer / base.denom;
}

int clock_gettime(clockid_t clock, struct timespec *out) {
	uint64_t t = clock_gettime_nsec_np(clock);
	out->tv_sec = (time_t)(t / 1000000000u);
	out->tv_nsec = (long)(t % 1000000000u);
	return 0;
}

/* Since 10.15. */
void *aligned_alloc(size_t alignment, size_t size) {
	void *p = NULL;
	int error = posix_memalign(&p, alignment < sizeof(void *) ? sizeof(void *) : alignment, size);
	if (error) errno = error;
	return error ? NULL : p;
}

/* Since 10.10. Before, SDL's thread keeps the priority it has. */
int pthread_set_qos_class_self_np(int qos, int relative_priority) {
	return 0;
}

/* Since 10.7, and the rules in embed.cpp are for later sandboxes. An app of a web page must not run
 * outside one, so --embed fails. */
int sandbox_init_with_parameters(const char *profile, uint64_t flags, const char *const parameters[], char **error) {
	*error = strdup("this version of BubbleRT, for old versions of Mac OS X, has none");
	return -1;
}
