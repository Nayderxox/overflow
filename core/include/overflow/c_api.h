#pragma once

#include <stdint.h>

#ifdef _WIN32
  #ifdef OVERFLOW_CORE_EXPORTS
    #define OVERFLOW_CORE_API __declspec(dllexport)
  #elif defined(OVERFLOW_CORE_SHARED)
    #define OVERFLOW_CORE_API __declspec(dllimport)
  #else
    #define OVERFLOW_CORE_API
  #endif
#else
  #if defined(__GNUC__) || defined(__clang__)
    #define OVERFLOW_CORE_API __attribute__((visibility("default")))
  #else
    #define OVERFLOW_CORE_API
  #endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct overflow_sim_handle overflow_sim_handle;

OVERFLOW_CORE_API overflow_sim_handle* overflow_create(uint64_t seed, int autopilot_enabled);
OVERFLOW_CORE_API void overflow_destroy(overflow_sim_handle* handle);
OVERFLOW_CORE_API void overflow_step(overflow_sim_handle* handle, double dt_min);
OVERFLOW_CORE_API void overflow_set_autopilot(overflow_sim_handle* handle, int enabled);
OVERFLOW_CORE_API void overflow_trigger_surge(overflow_sim_handle* handle, double amplitude_per_hr, double sigma_min);

// Returns a pointer to a UTF-8 JSON string owned by the handle (valid until next call on same handle).
OVERFLOW_CORE_API const char* overflow_command_json(overflow_sim_handle* handle, const char* cmd_json);
OVERFLOW_CORE_API const char* overflow_snapshot_json(overflow_sim_handle* handle);
OVERFLOW_CORE_API const char* overflow_run_benchmark_json(uint64_t seed, double duration_hours);

#ifdef __cplusplus
}
#endif
