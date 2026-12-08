// The public global-lock API uses a native, nonrecursive mutex. Locked AML
// fields already own the firmware lock, so an EC handler must not reacquire it.
// Keep this version-specific query in C; uACPI's internal headers are C-only.
#include <uacpi/internal/context.h>
#include <uacpi/internal/mutex.h>
uacpi_bool wyzar_acpi_owns_global_lock(void) {
    return uacpi_this_thread_owns_aml_mutex(g_uacpi_rt_ctx.global_lock_mutex);
}
