// Replaces the signal-driven suspend/resume path in ThreadingPOSIX.cpp.
// The Wyzar scheduler spills callee-saved roots on the parked worker's
// stack. Its sole kernel thread cannot run a worker while it is pinned.
bool Thread::signal(int)
{
    return false;
}

auto Thread::suspend(const ThreadSuspendLocker&) -> Expected<void, PlatformSuspendError>
{
    RELEASE_ASSERT(this != &Thread::currentSingleton());
    if (!m_suspendCount) {
        auto* stack = browser_pin_stack(m_handle);
        if (!stack)
            return makeUnexpected(ESRCH);
        RELEASE_ASSERT(m_stack.contains(stack));
        static PlatformRegisters registers[BROWSER_WORKER_SLOTS];
        m_platformRegisters = &registers[m_handle % BROWSER_WORKER_SLOTS];
        m_platformRegisters->stackPointer = stack;
    }
    ++m_suspendCount;
    return { };
}

void Thread::resume(const ThreadSuspendLocker&)
{
    RELEASE_ASSERT(m_suspendCount);
    if (!--m_suspendCount) {
        m_platformRegisters = nullptr;
        browser_unpin_stack(m_handle);
    }
}
