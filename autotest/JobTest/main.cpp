#include <Core/Core.h>
#include <Job/Job.h>
using namespace Upp;

CONSOLE_APP_MAIN
{
	StdLogSetup(LOG_FILE|LOG_COUT);

	auto Test = [](const String& name, Function<void()> fn) {
		String txt = "---" + name + ": ";
		try {
			fn();
			txt << "PASSED";
		}
		catch(...) {
			txt << "FAILED";
		}
		LOG(txt);
	};

	// Existing tests...
	Test("Basic execution", [] {
		Job<int> job;
		job.Do([]{ return 42; });
		ASSERT(~job == 42);
	});

	Test("Void jobs", [] {
		Job<void> job;
		bool executed = false;
		job.Do([&]{ executed = true; });
		~job;
		ASSERT(executed);
	});

	Test("Exception handling", [] {
		Job<void> job;
		job.Do([]{ throw Exc("test"); });
		try { ~job; NEVER(); }
		catch(const Exc& e) { ASSERT(e == "test"); }
	});

	Test("Cancellation", [] {
		Job<void> job;
		bool canceled = false;
		job.Do([&]{ while(!Job<void>::IsCanceled()) Sleep(1); canceled = true; });
		Sleep(100);
		job.Cancel();
		ASSERT(canceled);
	});

	Test("Automatic scope cancellation", [] {
		bool canceled = false;
		{
			Job<void> job;
			job.Do([&]{ while(!Job<void>::IsCanceled()) Sleep(1); canceled = true; });
			Sleep(100);
		}
		ASSERT(canceled);
	});

	Test("Move semantics", [] {
		Job<int> job1;
		job1.Do([]{ return 123; });

		Job<int> job2 = pick(job1);
		ASSERT(~job2 == 123);
		ASSERT(job1.IsFinished());
	});

	Test("Cancellation during execution", [] {
		std::atomic<int> progress(0);
		Job<void> job;
		job.Do([&]{
			for(int i = 0; i < 10; i++) {
				if(Job<int>::IsCanceled()) break;
				progress = i + 1;
				Sleep(100);
			}
		});
		Sleep(250);
		job.Cancel();
		ASSERT(progress > 0 && progress < 10);
	});

	Test("Immediate cancellation", [] {
		Job<void> job;
		job.Cancel();
		job.Do([]{ NEVER(); }); // Should never execute
		ASSERT(job.IsFinished());
	});

	// NEW CORNER CASE TESTS

	Test("Multiple Wait() calls", [] {
		Job<void> job;
		std::atomic<bool> executed(false);
		job.Do([&]{ Sleep(100); executed = true; });
		job.Get();
		job.Get();  // Second wait should be safe
		job.Get();  // Third wait should be safe
		ASSERT(executed);
	});

	Test("Wait on finished job", [] {
		Job<int> job;
		job.Do([]{ return 99; });
		ASSERT(~job == 99);
		// Job is finished, wait again
		ASSERT(~job == 99);
		ASSERT(job.IsFinished());
	});

	Test("Rapid job submission", [] {
		Job<int> job;
		// Try to start while previous is running - should fail
		ASSERT(job.Do([]{ Sleep(200); return 1; }));
		Sleep(50);
		ASSERT(!job.Do([]{ return 2; }));  // Should fail, job running
		ASSERT(~job == 1);
		ASSERT(job.IsFinished());
	});

	Test("Sequential jobs on same worker", [] {
		Job<int> job;
		job.Do([]{ return 10; });
		ASSERT(~job == 10);

		job.Do([]{ return 20; });
		ASSERT(~job == 20);

		job.Do([]{ return 30; });
		ASSERT(~job == 30);
	});

	Test("Cancel then immediate reuse", [] {
		Job<void> job;
		std::atomic<int> counter(0);

		job.Do([&]{
			while(!Job<void>::IsCanceled()) Sleep(1);
			counter++;
		});
		Sleep(50);
		job.Cancel();
		ASSERT(counter == 1);

		// Immediate reuse after cancel
		counter = 0;
		ASSERT(job.Do([&]{ counter = 42; }));
		~job;
		ASSERT(counter == 42);
	});

	Test("Exception preservation across Wait", [] {
		Job<void> job;
		job.Do([]{ throw Exc("error1"); });

		// Exception should be preserved across multiple Gets
		try { ~job; NEVER(); } catch(const Exc& e) { ASSERT(e == "error1"); }
		try { ~job; NEVER(); } catch(const Exc& e) { ASSERT(e == "error1"); }
	});

	Test("IsFinished accuracy", [] {
		Job<void> job;
		ASSERT(job.IsFinished());  // No job started

		std::atomic<bool> running(false);
		job.Do([&]{ running = true; Sleep(100); });
		Sleep(20);
		ASSERT(!job.IsFinished());  // Job should be running
		ASSERT(running);

		~job;
		ASSERT(job.IsFinished());  // Job completed
	});

	Test("Pick vs Get", [] {
		Job<String> job;
		job.Do([]{ return String("movable"); });
		String result = job.Pick();
		ASSERT(result == "movable");
	});

//	Test("Concurrent Cancel and Wait", [] {
//		Job<void> job;
//		std::atomic<bool> started(false);
//		std::atomic<bool> finished(false);
//
//		job.Do([&]{
//			started = true;
//			while(!Job<void>::IsCanceled()) Sleep(1);
//			finished = true;
//		});
//
//		while(!started) Sleep(1);
//
//		// Simulate concurrent operations
//		Thread t1, t2;
//		std::atomic<bool> cancel_done(false);
//		std::atomic<bool> wait_done(false);
//
//		t1.Run([&]{ job.Cancel(); cancel_done = true; });
//		t2.Run([&]{ job.Get(); wait_done = true; });
//
//		t1.Wait();
//		t2.Wait();
//
//		ASSERT(cancel_done && wait_done && finished);
//	});

	Test("Exception during cancellation", [] {
		Job<void> job;
		std::atomic<bool> threw(false);

		job.Do([&]{
			while(!Job<void>::IsCanceled()) Sleep(1);
			threw = true;
			throw Exc("canceled exception");
		});

		Sleep(50);
		try {
			job.Cancel();
			NEVER();  // Should rethrow
		}
		catch(const Exc& e) {
			ASSERT(e == "canceled exception");
			ASSERT(threw);
		}
	});

	Test("Very fast job completion", [] {
		Job<int> job;
		// Job that completes almost instantly
		job.Do([]{ return 1; });
		// Should still be able to get result
		ASSERT(~job == 1);
	});

	Test("IsCanceled from non-job thread", [] {
		// IsCanceled should return false when called outside job
		ASSERT(!Job<void>::IsCanceled());
	});

	Test("Stress test - many sequential jobs", [] {
		Job<int> job;
		for(int i = 0; i < 100; i++) {
			job.Do([i]{ return i; });
			ASSERT(~job == i);
		}
	});

	Test("Cancel already finished job", [] {
		Job<void> job;
		job.Do([]{ /* finishes immediately */ });
		~job;
		ASSERT(job.IsFinished());

		// Cancel on finished job should be safe
		job.Cancel();
		ASSERT(job.IsFinished());
	});

	Test("Zero-duration job", [] {
		Job<int> job;
		job.Do([]{ return 0; });
		ASSERT(~job == 0);
	});

	Test("Job with arguments capture", [] {
		Job<int> job;
		int x = 5, y = 10;
		job.Do([x, y]{ return x + y; });
		ASSERT(~job == 15);
	});

	Test("Nested job cancellation", [] {
		std::atomic<bool> outer_canceled(false);
		std::atomic<bool> inner_executed(false);

		Job<void> outer;
		outer.Do([&]{
			Job<void> inner;
			inner.Do([&]{
				Sleep(50);
				inner_executed = true;
			});

			while(!Job<void>::IsCanceled()) Sleep(1);
			outer_canceled = true;
		});

		Sleep(100);
		outer.Cancel();

		ASSERT(outer_canceled);
		// Inner job may or may not execute depending on timing
	});

//	CheckLogEtalon();
}