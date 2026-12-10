// ue_tint: Tint (SPIR-V -> WGSL, and WGSL validation) as an in-process shared library with a C API,
// for Unreal Engine's WGSL shader format. One call per shader, in memory: no process launch and no
// temp files.
//
// The text a call returns is the text the tint executable of the same build prints for the same
// input and options: out_text is what it writes to stdout, err_text what it writes to stderr, and
// status 0 / 1 matches its exit code 0 / 1. An internal compiler error, which terminates the
// executable, returns UETINT_STATUS_ICE with the ICE text the executable writes to stderr.
//
// Thread safety: calls on different threads are independent. Each call allocates and frees its own
// state. The only state kept between calls is per thread: the WGSL writer's table of short names
// (UETINT_FLAG_SHORT_INTERNAL_NAMES), the same for every module, which grows to the longest
// sequence a module on that thread has needed.
//
// Stack: a call runs on the calling thread. Deeply nested shaders need a large stack; see
// UETint_RecommendedStackBytes.
//
// This header is plain C and includes no Tint or SPIRV-Tools header, so a UE translation unit can
// include it next to ShaderConductor's SPIRV-Headers. The library exports only the UETint_*
// functions below.

#ifndef SRC_TINT_UE_UE_TINT_H_
#define SRC_TINT_UE_UE_TINT_H_

#include <stddef.h>
#include <stdint.h>

#if defined(UETINT_STATIC)
#define UETINT_API  // linked into the caller (libue_tint.a / ue_tint.lib)
#elif defined(_WIN32)
#if defined(UETINT_IMPLEMENTATION)
#define UETINT_API __declspec(dllexport)
#else
#define UETINT_API __declspec(dllimport)
#endif
#else
#define UETINT_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/// The C API version. A loader checks UETint_ApiVersion() == UETINT_API_VERSION.
/// 2: UETINT_FLAG_SHORT_INTERNAL_NAMES; a flag bit the library does not know is rejected
/// (UETINT_STATUS_INTERNAL) instead of ignored.
/// 3: UETINT_FLAG_SKIP_REDUNDANT_IR_VALIDATION.
#define UETINT_API_VERSION 3

/// The kit this header ships with: the Dawn release and the patch sets the library was built from. Every kit
/// update that changes the library edits it, so whatever includes this header rebuilds with the new library.
#define UETINT_KIT_VERSION "chromium/8059 + dawn-tint 0001-0032 + dawn-spirv-tools 0001"

/// Option flags (UETintOptions::flags)
/// --allow-non-uniform-derivatives true
#define UETINT_FLAG_ALLOW_NON_UNIFORM_DERIVATIVES (1u << 0)
/// --allow-non-uniform-subgroups true (dawn-tint-0003): the desktop tier; off for the mobile tier
#define UETINT_FLAG_ALLOW_NON_UNIFORM_SUBGROUPS (1u << 1)
/// --disable-ir-validation-asserts true
#define UETINT_FLAG_DISABLE_IR_VALIDATION_ASSERTS (1u << 2)
/// Validation only: skip the WGSL print the executable does after a successful parse (UE discards
/// that output). The status can differ from the executable's only if that print fails.
#define UETINT_FLAG_VALIDATE_SKIP_GENERATE (1u << 3)
/// --short-internal-names true (dawn-tint-0018): parameters, locals and private helpers get the
/// shortest free names
#define UETINT_FLAG_SHORT_INTERNAL_NAMES (1u << 4)
/// Translate only, --skip-redundant-ir-validation true (dawn-tint-0032): the WGSL writer does not
/// validate the IR the SPIR-V reader hands it. The reader validates its output either way; the
/// skipped check only re-validates that IR after the writer's own raise transforms, about a tenth
/// of the translate time. The result is the same as without the flag unless those transforms
/// produce IR that is not valid (a Tint bug), which then ends in another error or an ICE.
#define UETINT_FLAG_SKIP_REDUNDANT_IR_VALIDATION (1u << 5)
/// Every flag this version of the library knows
#define UETINT_KNOWN_FLAGS                                                                         \
    (UETINT_FLAG_ALLOW_NON_UNIFORM_DERIVATIVES | UETINT_FLAG_ALLOW_NON_UNIFORM_SUBGROUPS |          \
     UETINT_FLAG_DISABLE_IR_VALIDATION_ASSERTS | UETINT_FLAG_VALIDATE_SKIP_GENERATE |               \
     UETINT_FLAG_SHORT_INTERNAL_NAMES | UETINT_FLAG_SKIP_REDUNDANT_IR_VALIDATION)

typedef struct UETintOptions {
    /// sizeof(UETintOptions), for forward compatibility
    uint32_t struct_size;
    /// UETINT_FLAG_* bits
    uint32_t flags;
    /// A cooperative deadline in milliseconds from the start of the call; 0 for none. Checked at
    /// Tint's allocation points and between stages; SPIRV-Tools' validator and optimizer passes
    /// are not interruptible, so a call can overrun by the longest such pass.
    uint32_t deadline_ms;
    uint32_t reserved;
} UETintOptions;

/// UETintResult::status
#define UETINT_STATUS_OK 0
/// Tint rejected the input (the executable exits with 1); out_text / err_text hold its text
#define UETINT_STATUS_ERROR 1
/// Internal compiler error (the executable traps); err_text holds the ICE text
#define UETINT_STATUS_ICE 2
/// The deadline passed; err_text holds "Tint deadline of N ms exceeded"
#define UETINT_STATUS_DEADLINE 3
/// Bad arguments (a flag outside UETINT_KNOWN_FLAGS included), or the library caught something it
/// does not expect (std::bad_alloc, ...)
#define UETINT_STATUS_INTERNAL 4

typedef struct UETintResult {
    int32_t status;
    /// The WGSL (status OK), without a terminating NUL in wgsl_len; NUL-terminated
    char* wgsl;
    size_t wgsl_len;
    /// What the executable writes to stdout (NUL-terminated)
    char* out_text;
    size_t out_len;
    /// What the executable writes to stderr (NUL-terminated)
    char* err_text;
    size_t err_len;
    /// Call wall time in nanoseconds, measured inside the library
    uint64_t elapsed_ns;
    /// With a deadline: the longest interval between two deadline checks in this call, in
    /// nanoseconds (how late the call can notice its deadline). 0 without a deadline.
    uint64_t max_poll_gap_ns;
} UETintResult;

/// @returns UETINT_API_VERSION of the library
UETINT_API uint32_t UETint_ApiVersion(void);

/// @returns a NUL-terminated stamp naming the Dawn revision and the patches built in, for the
/// shader format's version hash
UETINT_API const char* UETint_Version(void);

/// @returns the stack size a calling thread should have for the deepest shaders measured
UETINT_API size_t UETint_RecommendedStackBytes(void);

/// Translates a SPIR-V module to WGSL: `tint in.spv --format wgsl [flags] -o out.wgsl`.
/// @param words the SPIR-V words
/// @param num_words the number of words
/// @param options the options (NULL: all flags off, no deadline)
/// @param result receives the result; release it with UETint_FreeResult
/// @returns result->status
UETINT_API int32_t UETint_SpirvToWgsl(const uint32_t* words,
                                      size_t num_words,
                                      const UETintOptions* options,
                                      UETintResult* result);

/// Parses and validates WGSL: `tint <file_name> --format wgsl -o out.wgsl`.
/// @param text the WGSL text (UTF-8)
/// @param text_len its length in bytes
/// @param file_name the name diagnostics quote (the executable quotes its input path)
/// @param options the options (NULL: all flags off, no deadline)
/// @param result receives the result (wgsl is the reprinted module unless
/// UETINT_FLAG_VALIDATE_SKIP_GENERATE); release it with UETint_FreeResult
/// @returns result->status
UETINT_API int32_t UETint_ValidateWgsl(const char* text,
                                       size_t text_len,
                                       const char* file_name,
                                       const UETintOptions* options,
                                       UETintResult* result);

/// Frees the buffers of a result and zeroes it.
UETINT_API void UETint_FreeResult(UETintResult* result);

#ifdef __cplusplus
}  // extern "C"
#endif

#endif  // SRC_TINT_UE_UE_TINT_H_
