#pragma once

// Verbose S3/EC/HKEY diagnostics are opt-in. Keep expressions inside this
// macro: disabled diagnostics must not read ports or evaluate firmware AML.
#ifndef POWER_DIAGNOSTICS
#define POWER_DIAGNOSTICS 0
#endif
#if POWER_DIAGNOSTICS
#define POWER_DETAIL(...) do { __VA_ARGS__; } while (0)
#else
#define POWER_DETAIL(...) do {} while (0)
#endif
