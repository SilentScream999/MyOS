#pragma once
#include <bits/c++config.h>
// The header provider targets Linux. Its futex and POSIX semaphore backends
// cannot be used here. Never emit raw Linux system calls in the guest.
#undef _GLIBCXX_HAVE_LINUX_FUTEX
#undef _GLIBCXX_HAVE_POSIX_SEMAPHORE
#undef _GLIBCXX_USE_PTHREAD_MUTEX_CLOCKLOCK
