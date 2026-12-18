#include "message_queue.h"

#include "error_macros.h"
#include "os_sync.h"

#include <vector>

namespace {

struct Message {
	Callable callable;
	std::vector<Variant> args;
};

std::vector<Message> &queue() {
	static std::vector<Message> q;
	return q;
}

Mutex &queue_mutex() {
	static Mutex m;
	return m;
}

const int MAX_FLUSH_ROUNDS = 64;

} // namespace

void MessageQueue::push_callp(const Callable &p_callable, const Variant **p_args, int p_argcount) {
	Message m;
	m.callable = p_callable;
	for (int i = 0; i < p_argcount; i++) {
		m.args.push_back(*p_args[i]);
	}
	MutexLock lock(queue_mutex());
	queue().push_back(m);
}

void MessageQueue::push_callv(const Callable &p_callable, const Array &p_args) {
	Message m;
	m.callable = p_callable;
	for (int i = 0; i < p_args.size(); i++) {
		m.args.push_back(p_args[i]);
	}
	MutexLock lock(queue_mutex());
	queue().push_back(m);
}

void MessageQueue::flush() {
	for (int round = 0; round < MAX_FLUSH_ROUNDS; round++) {
		std::vector<Message> batch;
		{
			MutexLock lock(queue_mutex());
			batch.swap(queue());
		}
		if (batch.empty()) {
			return;
		}
		for (size_t i = 0; i < batch.size(); i++) {
			Message &m = batch[i];
			std::vector<const Variant *> argptrs;
			for (size_t j = 0; j < m.args.size(); j++) {
				argptrs.push_back(&m.args[j]);
			}
			Variant ret;
			CallError err;
			m.callable.callp(argptrs.empty() ? NULL : &argptrs[0], (int)argptrs.size(), ret, err);
			if (err.error != CallError::CALL_OK && m.callable.is_valid()) {
				ERR_PRINT("Error calling deferred method: " +
						Variant::get_call_error_text(m.callable.get_object(), m.callable.get_method(),
								argptrs.empty() ? NULL : &argptrs[0], (int)argptrs.size(), err));
			}
		}
	}
	WARN_PRINT("Deferred calls keep queueing more deferred calls; the rest run next flush.");
}

int MessageQueue::get_size() {
	MutexLock lock(queue_mutex());
	return (int)queue().size();
}

void MessageQueue::clear() {
	std::vector<Message> old;
	MutexLock lock(queue_mutex());
	old.swap(queue());
}
