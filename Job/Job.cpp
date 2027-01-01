#include "Job.h"

namespace Upp {
    
#define LLOG(x) //  RLOG("Worker #" << this << ": " << x)

thread_local JobWorker *JobWorker::ptr = nullptr;

JobWorker::JobWorker()
{
    cb  = Null;
    exc = nullptr;
    cancel = false;
    shutdown = false;
    
    if(!work.RunNice([this]{ ptr = this; Loop(); }))
        throw Exc("Couldn't create new job.");
    
    LLOG("Initialized.");
}

JobWorker::~JobWorker()
{
    lock.Enter();
    exc = nullptr;
    cancel = true;
    shutdown = true;
    lock.Leave();
    
    ready.Signal();
    work.Wait();
    
    LLOG("Shut down and joined.");
}

bool JobWorker::Start(Event<>&& fn)
{
    lock.Enter();
    
    if(cb || shutdown || cancel) {  // Reject if canceled
        lock.Leave();
        LLOG("Couldn't start working. Worker is busy, shutting down, or canceled.");
        return false;
    }
    
    cb = pick(fn);
    exc = nullptr;
    
    LLOG("Starting to work...");
    
    lock.Leave();
    ready.Signal();
    
    return true;
}

void JobWorker::Stop()
{
    Cancel();
}

void JobWorker::Loop()
{
    for(;;) {
        lock.Enter();
        
        // Reset cancel when waiting for new work
        if(!cb) {
            cancel = false;
        }
        
        while(!cb && !shutdown) {
            LLOG("Waiting for work");
            ready.Wait(lock);
        }
        
        if(shutdown) {
            LLOG("Shut down signal received. Shutting down...");
            lock.Leave();
            return;
        }
        
        if(cancel) {
            LLOG("Job canceled before start");
            cb = Null;
            done.Signal();
            lock.Leave();
            continue;
        }
        
        Event<> fn = cb;
        lock.Leave();
        
        try {
            fn();
        }
        catch(...) {
            LLOG("Exception raised");
            Mutex::Lock __(lock);
            exc = std::current_exception();
        }
        
        lock.Enter();
        cb = Null;
        done.Signal();
        lock.Leave();
    }
}

void JobWorker::Wait()
{
    Mutex::Lock __(lock);
    while(cb) {
        LLOG("Waiting for the worker to finish its job...");
        done.Wait(lock);
    }
}

}