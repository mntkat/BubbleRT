// message_queue.h - deferred calls (call_deferred, CONNECT_DEFERRED), run by flush() once a
// frame from the main loop.
#ifndef FZ_MESSAGE_QUEUE_H
#define FZ_MESSAGE_QUEUE_H

#include "callable.h"

class MessageQueue {
public:
	static void push_callp(const Callable &p_callable, const Variant **p_args, int p_argcount);
	static void push_callv(const Callable &p_callable, const Array &p_args);
	// Runs the queued calls, including calls they queue, up to a safety limit.
	static void flush();
	static int get_size();
	static void clear();
};

#endif
