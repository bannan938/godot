/**************************************************************************/
/*  test_worker_thread_pool.cpp                                           */
/**************************************************************************/
/*                         This file is part of:                          */
/*                             GODOT ENGINE                               */
/*                        https://godotengine.org                         */
/**************************************************************************/
/* Copyright (c) 2014-present Godot Engine contributors (see AUTHORS.md). */
/* Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur.                  */
/*                                                                        */
/* Permission is hereby granted, free of charge, to any person obtaining  */
/* a copy of this software and associated documentation files (the        */
/* "Software"), to deal in the Software without restriction, including    */
/* without limitation the rights to use, copy, modify, merge, publish,    */
/* distribute, sublicense, and/or sell copies of the Software, and to     */
/* permit persons to whom the Software is furnished to do so, subject to  */
/* the following conditions:                                              */
/*                                                                        */
/* The above copyright notice and this permission notice shall be         */
/* included in all copies or substantial portions of the Software.        */
/*                                                                        */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,        */
/* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF     */
/* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. */
/* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY   */
/* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,   */
/* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE      */
/* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.                 */
/**************************************************************************/

#include "tests/test_macros.h"
#include "tests/test_tools.h"

TEST_FORCE_LINK(test_worker_thread_pool)

#include "core/object/callable_mp.h"
#include "core/object/worker_thread_pool.h"
#include "core/os/os.h"

namespace TestWorkerThreadPool {

static LocalVector<SafeNumeric<int>> counter;
static SafeFlag exit;

static void static_test(void *p_arg) {
	counter[(uint64_t)p_arg].increment();
	counter[0].add(2);
}
static void static_callable_test() {
	counter[0].sub(2);
}
TEST_CASE("[WorkerThreadPool] Process threads using individual tasks") {
	for (int iterations = 0; iterations < 500; iterations++) {
		const int count = Math::pow(2.0f, Math::random(0.0f, 5.0f));
		const bool low_priority = Math::rand() % 2;

		LocalVector<WorkerThreadPool::TaskID> tasks1;
		LocalVector<WorkerThreadPool::TaskID> tasks2;
		tasks1.resize(count);
		tasks2.resize(count);

		counter.clear();
		counter.resize(count);
		for (int i = 0; i < count; i++) {
			tasks1[i] = WorkerThreadPool::get_singleton()->add_native_task(static_test, (void *)(uintptr_t)i, low_priority);
			tasks2[i] = WorkerThreadPool::get_singleton()->add_task(callable_mp_static(static_callable_test), !low_priority);
		}
		for (int i = 0; i < count; i++) {
			WorkerThreadPool::get_singleton()->wait_for_task_completion(tasks1[i]);
			WorkerThreadPool::get_singleton()->wait_for_task_completion(tasks2[i]);
		}

		bool all_run_once = true;
		for (int i = 0; i < count; i++) {
			//Reduce number of check messages
			all_run_once &= counter[i].get() == 1;
		}
		CHECK(all_run_once);
	}
}

static void static_group_test(void *p_arg, uint32_t p_index) {
	counter[p_index].increment();
	counter[0].add((uintptr_t)p_arg);
}
static void static_callable_group_test(uint32_t p_index) {
	counter[p_index].increment();
	counter[0].sub(2);
}
TEST_CASE("[WorkerThreadPool] Process elements using group tasks") {
	for (int iterations = 0; iterations < 500; iterations++) {
		const int count = Math::pow(2.0f, Math::random(0.0f, 5.0f));
		const int tasks = Math::pow(2.0f, Math::random(0.0f, 5.0f));
		const bool low_priority = Math::rand() % 2;

		counter.clear();
		counter.resize(count);
		WorkerThreadPool::GroupID group1 = WorkerThreadPool::get_singleton()->add_native_group_task(static_group_test, (void *)2, count, tasks, !low_priority);
		WorkerThreadPool::GroupID group2 = WorkerThreadPool::get_singleton()->add_group_task(callable_mp_static(static_callable_group_test), count, tasks, low_priority);
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group1);
		WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group2);

		bool all_run_once = true;
		for (int i = 0; i < count; i++) {
			//Reduce number of check messages
			all_run_once &= counter[i].get() == 2;
		}
		CHECK(all_run_once);
	}
}

static void static_test_daemon(void *p_arg) {
	while (!exit.is_set()) {
		counter[0].add(1);
		WorkerThreadPool::get_singleton()->yield();
	}
}

static void static_busy_task(void *p_arg) {
	while (!exit.is_set()) {
		OS::get_singleton()->delay_usec(1);
	}
}

static void static_legit_task(void *p_arg) {
	*((bool *)p_arg) = counter[0].get() > 0;
	counter[1].add(1);
}

struct ShutdownTestData {
	WorkerThreadPool *pool = nullptr;
	SafeFlag finished;
	SafeFlag timed_out;
};

static void static_shutdown_task(void *p_userdata) {
	SafeFlag *started = (SafeFlag *)p_userdata;
	started->set();
	OS::get_singleton()->delay_usec(200000);
}

static void static_noop_task(void *) {
}

static void static_shutdown_watchdog(void *p_userdata) {
	ShutdownTestData *data = (ShutdownTestData *)p_userdata;
	uint64_t deadline = OS::get_singleton()->get_ticks_msec() + 2000;
	while (!data->finished.is_set() && OS::get_singleton()->get_ticks_msec() < deadline) {
		OS::get_singleton()->delay_usec(1000);
	}

	if (!data->finished.is_set()) {
		// Unblock a regressed pool so the test can fail without hanging the test runner.
		data->timed_out.set();
		WorkerThreadPool::TaskID wake_task = data->pool->add_native_task(static_noop_task, nullptr, true);
		data->pool->wait_for_task_completion(wake_task);
	}
}

TEST_CASE("[WorkerThreadPool] Wake idle threads when exiting languages with queued low-priority tasks") {
	WorkerThreadPool pool(false);
	// Keep only one of the two worker threads eligible for low-priority work.
	pool.init(2, 0.5);

	SafeFlag started;
	pool.add_native_task(static_shutdown_task, &started, false);
	while (!started.is_set()) {
		OS::get_singleton()->delay_usec(1000);
	}
	for (int i = 0; i < 3; i++) {
		pool.add_native_task(static_shutdown_task, &started, false);
	}

	ShutdownTestData data;
	data.pool = &pool;
	Thread watchdog_thread;
	watchdog_thread.start(static_shutdown_watchdog, &data);
	pool.exit_languages_threads();
	data.finished.set();
	watchdog_thread.wait_to_finish();

	CHECK_MESSAGE(!data.timed_out.is_set(), "All worker threads should report idle without an additional task notification.");
}

struct GroupWaitTestData {
	WorkerThreadPool *pool = nullptr;
	int thread_count = 0;
	bool high_priority_groups = false;
	SafeNumeric<int> started;
	SafeNumeric<int> elements_run;
};

static void static_group_wait_element(void *p_userdata, uint32_t p_index) {
	GroupWaitTestData *data = (GroupWaitTestData *)p_userdata;
	data->elements_run.increment();
}

static void static_group_wait_task(void *p_userdata) {
	GroupWaitTestData *data = (GroupWaitTestData *)p_userdata;
	data->started.increment();
	// Wait until every thread of the pool runs one of these tasks.
	while (data->started.get() < data->thread_count) {
		OS::get_singleton()->delay_usec(100);
	}
	WorkerThreadPool::GroupID group = data->pool->add_native_group_task(static_group_wait_element, data, 8, -1, data->high_priority_groups);
	data->pool->wait_for_group_task_completion(group);
}

TEST_CASE("[WorkerThreadPool] Wait for a group in every thread of the pool") {
	for (int i = 0; i < 2; i++) {
		const int thread_count = 4;
		// Both are leaked if the pool gets stuck, since its threads can't be stopped then.
		WorkerThreadPool *pool = memnew(WorkerThreadPool(false));
		pool->init(thread_count, 0.3);
		GroupWaitTestData *data = memnew(GroupWaitTestData);
		data->pool = pool;
		data->thread_count = thread_count;
		data->high_priority_groups = i == 0;

		WorkerThreadPool::TaskID tasks[thread_count];
		for (int j = 0; j < thread_count; j++) {
			tasks[j] = pool->add_native_task(static_group_wait_task, data, true);
		}

		bool all_completed = false;
		uint64_t deadline = OS::get_singleton()->get_ticks_msec() + 10000;
		while (!all_completed && OS::get_singleton()->get_ticks_msec() < deadline) {
			OS::get_singleton()->delay_usec(1000);
			all_completed = true;
			for (int j = 0; j < thread_count; j++) {
				all_completed = all_completed && pool->is_task_completed(tasks[j]);
			}
		}

		CHECK_MESSAGE(all_completed, "Threads waiting for their groups should run them when no other thread can.");
		if (!all_completed) {
			break;
		}
		for (int j = 0; j < thread_count; j++) {
			pool->wait_for_task_completion(tasks[j]);
		}
		CHECK(data->elements_run.get() == thread_count * 8);

		// Low-priority tasks have to run as before afterwards.
		WorkerThreadPool::TaskID low_priority_tasks[thread_count];
		for (int j = 0; j < thread_count; j++) {
			low_priority_tasks[j] = pool->add_native_task(static_noop_task, nullptr, false);
		}
		for (int j = 0; j < thread_count; j++) {
			pool->wait_for_task_completion(low_priority_tasks[j]);
		}

		memdelete(pool);
		memdelete(data);
	}
}

TEST_CASE("[WorkerThreadPool] Run a yielding daemon as the only hope for other tasks to run") {
	exit.clear();
	counter.clear();
	counter.resize(2);

	WorkerThreadPool::TaskID daemon_task_id = WorkerThreadPool::get_singleton()->add_native_task(static_test_daemon, nullptr, true);

	int num_threads = WorkerThreadPool::get_singleton()->get_thread_count();

	// Keep all the other threads busy.
	LocalVector<WorkerThreadPool::TaskID> task_ids;
	for (int i = 0; i < num_threads - 1; i++) {
		task_ids.push_back(WorkerThreadPool::get_singleton()->add_native_task(static_busy_task, nullptr, true));
	}

	LocalVector<bool> legit_task_needed_yield;
	int legit_tasks_count = num_threads * 4;
	legit_task_needed_yield.resize(legit_tasks_count);
	for (int i = 0; i < legit_tasks_count; i++) {
		legit_task_needed_yield[i] = false;
		task_ids.push_back(WorkerThreadPool::get_singleton()->add_native_task(static_legit_task, &legit_task_needed_yield[i], i >= legit_tasks_count / 2));
	}

	while (counter[1].get() != legit_tasks_count) {
		OS::get_singleton()->delay_usec(1);
	}

	exit.set();
	for (uint32_t i = 0; i < task_ids.size(); i++) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_ids[i]);
	}
	WorkerThreadPool::get_singleton()->notify_yield_over(daemon_task_id);
	WorkerThreadPool::get_singleton()->wait_for_task_completion(daemon_task_id);

	CHECK_MESSAGE(counter[0].get() > 0, "Daemon task should have looped at least once.");
	CHECK_MESSAGE(counter[1].get() == legit_tasks_count, "All legit tasks should have been able to run.");

	bool all_needed_yield = true;
	for (int i = 0; i < legit_tasks_count; i++) {
		if (!legit_task_needed_yield[i]) {
			all_needed_yield = false;
			break;
		}
	}
	CHECK_MESSAGE(all_needed_yield, "All legit tasks should have needed the daemon yielding to run.");
}

struct NestedYieldTestData {
	WorkerThreadPool *pool = nullptr;
	SafeFlag started[2];
};

static void static_nested_yield_first(void *p_userdata) {
	NestedYieldTestData *data = static_cast<NestedYieldTestData *>(p_userdata);
	data->started[0].set();
	data->pool->yield();
}

static void static_nested_yield_second(void *p_userdata) {
	NestedYieldTestData *data = static_cast<NestedYieldTestData *>(p_userdata);
	data->started[1].set();
	data->pool->yield();
}

TEST_CASE("[WorkerThreadPool] Yield in a task that runs on top of a yielding task") {
	// A pool of its own with one thread, so that the second task can only run on top of the first one.
	WorkerThreadPool *pool = memnew(WorkerThreadPool(false));
	pool->init(1, 0.3);

	NestedYieldTestData data;
	data.pool = pool;
	WorkerThreadPool::TaskID first = pool->add_native_task(static_nested_yield_first, &data, true);
	while (!data.started[0].is_set()) {
		OS::get_singleton()->delay_usec(100);
	}
	WorkerThreadPool::TaskID second = pool->add_native_task(static_nested_yield_second, &data, true);
	while (!data.started[1].is_set()) {
		OS::get_singleton()->delay_usec(100);
	}

	// The second task must not use up the notification for the first one.
	pool->notify_yield_over(first);
	OS::get_singleton()->delay_usec(100000);
	CHECK_MESSAGE(!pool->is_task_completed(second), "The second task should keep yielding until it is notified itself.");
	pool->notify_yield_over(second);

	uint64_t start = OS::get_singleton()->get_ticks_msec();
	while (!pool->is_task_completed(first) && OS::get_singleton()->get_ticks_msec() - start < 10000) {
		OS::get_singleton()->delay_usec(1000);
	}
	bool completed = pool->is_task_completed(first);
	CHECK_MESSAGE(completed, "Both tasks should end once each of them was notified.");
	if (!completed) {
		// Lets the first task end, so that the pool can be freed.
		pool->notify_yield_over(first);
	}
	pool->wait_for_task_completion(second);
	pool->wait_for_task_completion(first);

	memdelete(pool);
}

static BinaryMutex needed_mutex;
static SafeNumeric<uint32_t> blocked_threads;

static void static_locking_task(void *p_arg) {
	blocked_threads.increment();
	MutexLock lock(needed_mutex);
}

TEST_CASE("[WorkerThreadPool] Help with a group while all pool threads wait for a lock") {
	const int num_threads = WorkerThreadPool::get_singleton()->get_thread_count();
	const int element_count = 20;
	counter.clear();
	counter.resize(element_count);
	blocked_threads.set(0);

	LocalVector<WorkerThreadPool::TaskID> task_ids;
	needed_mutex.lock();
	for (int i = 0; i < num_threads; i++) {
		task_ids.push_back(WorkerThreadPool::get_singleton()->add_native_task(static_locking_task, nullptr, true));
	}
	while (blocked_threads.get() != (uint32_t)num_threads) {
		OS::get_singleton()->delay_usec(1);
	}

	WorkerThreadPool::GroupID group_id = WorkerThreadPool::get_singleton()->add_native_group_task(static_group_test, nullptr, element_count, -1, true);
	WorkerThreadPool::get_singleton()->help_with_group_task(group_id);

	bool all_run_once = true;
	for (int i = 0; i < element_count; i++) {
		all_run_once &= counter[i].get() == 1;
	}
	CHECK_MESSAGE(all_run_once, "The calling thread should have processed every element once.");
	CHECK(WorkerThreadPool::get_singleton()->is_group_task_completed(group_id));

	WorkerThreadPool::get_singleton()->wait_for_group_task_completion(group_id);
	needed_mutex.unlock();
	for (WorkerThreadPool::TaskID task_id : task_ids) {
		WorkerThreadPool::get_singleton()->wait_for_task_completion(task_id);
	}
}

// Returns whether the pool still knows the task. Asking for a freed task prints an error.
static bool task_exists(WorkerThreadPool::TaskID p_task_id) {
	ErrorDetector error_detector;
	ERR_PRINT_OFF;
	WorkerThreadPool::get_singleton()->is_task_completed(p_task_id);
	ERR_PRINT_ON;
	return !error_detector.has_error;
}

TEST_CASE("[WorkerThreadPool] Released tasks are freed without waiting for them") {
	WorkerThreadPool *pool = WorkerThreadPool::get_singleton();

	// Released after it has completed.
	WorkerThreadPool::TaskID completed_task_id = pool->add_native_task(static_noop_task, nullptr, true);
	while (!pool->is_task_completed(completed_task_id)) {
		OS::get_singleton()->delay_usec(100);
	}
	pool->release_task(completed_task_id);
	CHECK_FALSE(task_exists(completed_task_id));

	// Released while it runs.
	exit.clear();
	WorkerThreadPool::TaskID running_task_id = pool->add_native_task(static_busy_task, nullptr, true);
	pool->release_task(running_task_id);
	CHECK(task_exists(running_task_id));
	exit.set();
	bool freed = false;
	for (int i = 0; i < 100000 && !freed; i++) {
		OS::get_singleton()->delay_usec(100);
		freed = !task_exists(running_task_id);
	}
	CHECK_MESSAGE(freed, "A released task should be freed when it completes.");
}

} // namespace TestWorkerThreadPool
