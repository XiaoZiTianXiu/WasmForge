// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Setup for the Wasm platform (WebAssembly through Emscripten, pthreads).
// Modelled on Unix/UnixPlatform.h. Ported from UE's own Wasm platform (D15) when its code is readable; until then written
// from the 5.8 Unix files.

#pragma once

// HEADER_UNIT_SKIP - Not included directly

#include <emscripten/emscripten.h>
#include "Clang/ClangPlatform.h"

struct FGenericPlatformTypes;

/**
* Wasm specific types
**/
struct FWasmPlatformTypes : public FGenericPlatformTypes
{
	typedef unsigned int		DWORD;
	typedef __SIZE_TYPE__		SIZE_T;
	typedef decltype(__null)	TYPE_OF_NULL;
	typedef char16_t			WIDECHAR;
	typedef WIDECHAR			TCHAR;
};

typedef FWasmPlatformTypes FPlatformTypes;

#define WASM_MAX_PATH 4096
// The shared Unix platform file code (Core/Private/Unix) is compiled for Wasm and sizes its path buffers with this
#define UNIX_MAX_PATH WASM_MAX_PATH

#define PLATFORM_DESKTOP								0
// Low-quality lightmaps, as on desktop, iOS and Android: the mobile tier (ES3_1) reads them, and SceneManagement.h compiles
// their coefficient scales and adds in only for those platforms by default. Without them every lightmap decoded to black.
#define ALLOW_LQ_LIGHTMAPS								1
#define PLATFORM_CAN_SUPPORT_EDITORONLY_DATA			0

#define PLATFORM_SEH_EXCEPTIONS_DISABLED				1
#define PLATFORM_LITTLE_ENDIAN							1
#define PLATFORM_SUPPORTS_UNALIGNED_LOADS				1
#define PLATFORM_COMPILER_DISTINGUISHES_INT_AND_LONG	1
#define PLATFORM_SUPPORTS_PRAGMA_PACK					1
#define PLATFORM_USE_LS_SPEC_FOR_WIDECHAR				1
#define PLATFORM_WCHAR_IS_4_BYTES						1
#define PLATFORM_TCHAR_IS_CHAR16						1
#define PLATFORM_HAS_BSD_TIME							1
#define PLATFORM_USE_PTHREADS							1
#define PLATFORM_MAX_FILEPATH_LENGTH_DEPRECATED			WASM_MAX_PATH
#define PLATFORM_HAS_NO_EPROCLIM						1
#ifndef PLATFORM_SUPPORTS_STACK_SYMBOLS
#define PLATFORM_SUPPORTS_STACK_SYMBOLS					0
#endif
#define PLATFORM_IS_ANSI_MALLOC_THREADSAFE				1
#define PLATFORM_USE_ANSI_POSIX_MALLOC					1
#define PLATFORM_SUPPORTS_BINDLESS_RENDERING			0
#define PLATFORM_SUPPORTS_MESH_SHADERS					0
// The most frames of occlusion queries the renderer's occlusion history can hold (4 elsewhere). Browsers return query results
// 4-6 frames after their submit, so BaseWasmEngine.ini reads them 8 frames late (r.NumBufferedOcclusionQueries=8), which
// needs this cap (and sets r.Occlusion.ResetHoldsBufferedFrames=1): with 4, every query would be reused before its result
// arrived
#define PLATFORM_MAX_BUFFERED_OCCLUSION_FRAMES			8
#ifndef PLATFORM_SUPPORTS_LLM
#define PLATFORM_SUPPORTS_LLM							0
#endif
// No sockets in the browser
#define PLATFORM_HAS_BSD_SOCKETS						0
// GuardedMain from Launch.cpp (LaunchWasm.cpp's main calls it)
#define PLATFORM_USE_GENERIC_LAUNCH_IMPLEMENTATION		1
#define PLATFORM_HAS_BSD_IPV6_SOCKETS					0
// No virtual memory in WebAssembly: the linear allocators fall back to blocks from malloc
#define PLATFORM_HAS_FPlatformVirtualMemoryBlock		0
// PROXY_TO_PTHREAD: static initialization runs on the browser main thread, the game thread is the pthread running main()
#define IS_RUNNING_GAMETHREAD_ON_EXTERNAL_THREAD		1
#define PLATFORM_HAS_128BIT_ATOMICS						0
#define PLATFORM_CACHE_LINE_SIZE						64
#define PLATFORM_ALLOW_ALLOCATIONS_IN_FASYNCWRITER_SERIALIZEBUFFERTOARCHIVE 0
#define PLATFORM_SUPPORTS_VIRTUAL_TEXTURE_STREAMING		0
#define PLATFORM_USES_FIXED_GMalloc_CLASS				0
// No libogg on Wasm, so SignalProcessing's Ogg-based file encoders are off; the Opus codec stays on for voice
#define PLATFORM_SUPPORTS_VORBIS_CODEC					0
#define PLATFORM_SUPPORTS_OPUS_ENCODE					0
// A web stage keeps the desktop tier's shader libraries, and the mobile deferred tier's wherever its own container does not
// hold them, outside the paks and containers (WasmPlatform.Automation.cs StageTierLoose, PostStagingFileCopy), so a player
// of another tier never downloads them; those tiers open them as loose files (HAL/Platform.h)
#define PLATFORM_STAGES_LOOSE_SHADER_LIBRARIES			1
// Shader types build their root parameter metadata on first use instead of at startup registration (RenderCore Shader.h):
// a cooked web game compiles no shaders at run time, so start-up skips walking every shader parameter struct
#ifndef UE_SHADER_TYPE_DEFERRED_ROOT_PARAMETERS
	#define UE_SHADER_TYPE_DEFERRED_ROOT_PARAMETERS		(!WITH_EDITOR)
#endif
// UE's SSE vector math on Emscripten's SSE4.1 headers, which map to WebAssembly SIMD128 (-msimd128 -msse4.1, WasmToolChain; WasmTargetRules.bSseEmulation):
// the scalar fallback (UnrealMathFPU) lacks functions Chaos and VectorVM use. x86-only code stays off: PLATFORM_CPU_X86_FAMILY 0.
#ifndef WASM_SSE_EMULATION
	#define WASM_SSE_EMULATION							0
#endif
#define PLATFORM_ENABLE_VECTORINTRINSICS				WASM_SSE_EMULATION
#define PLATFORM_ALWAYS_HAS_SSE4_1						WASM_SSE_EMULATION
#define PLATFORM_ALWAYS_HAS_SSE4_2						0
#define PLATFORM_ALWAYS_HAS_AVX							0
#define PLATFORM_ALWAYS_HAS_AVX_2						0
#define PLATFORM_ALWAYS_HAS_FMA3						0

#define PLATFORM_RETURN_ADDRESS_FOR_CALLSTACKTRACING	PLATFORM_RETURN_ADDRESS
#define PLATFORM_BREAK()								__builtin_trap()
// A store to a small address does not fault in WebAssembly (it overwrites the bottom of the main thread's stack): trap instead.
// The trap sits in a function that is not declared noreturn, as the store is an ordinary statement on other platforms, so code
// after a forced crash stays reachable to the compiler (unreachable code is an error in engine modules). Always inlined, so
// the trap stays in the caller, as before
namespace UE::Wasm::Private
{
	__attribute__((always_inline)) inline void ForceCrashTrap()
	{
		__builtin_trap();
	}
}
#define UE_FORCE_CRASH_AT_OFFSET(x)						::UE::Wasm::Private::ForceCrashTrap()
#define PLATFORM_CODE_SECTION(Name)

// Function type macros.
#define VARARGS
#define CDECL
#define STDCALL
#if UE_BUILD_DEBUG
	#define FORCEINLINE inline
#else
	#define FORCEINLINE inline __attribute__ ((always_inline))
#endif
#define FORCENOINLINE __attribute__((noinline))
#define FUNCTION_CHECK_RETURN_END __attribute__ ((warn_unused_result))
#define FUNCTION_NO_RETURN_END __attribute__ ((noreturn))

#define PRAGMA_DISABLE_OPTIMIZATION_ACTUAL _Pragma("clang optimize off")
#define PRAGMA_ENABLE_OPTIMIZATION_ACTUAL  _Pragma("clang optimize on")

#define ABSTRACT abstract

// DLL export and import definitions (monolithic only)
#define DLLEXPORT			__attribute__((visibility("default")))
#define DLLIMPORT			__attribute__((visibility("default")))

// Alignment.
#define GCC_PACK(n)			__attribute__((packed,aligned(n)))
#define GCC_ALIGN(n)		__attribute__((aligned(n)))

// operator new/delete operators
#define OPERATOR_NEW_THROW_SPEC
#define OPERATOR_DELETE_THROW_SPEC noexcept
#define OPERATOR_NEW_NOTHROW_SPEC  noexcept
#define OPERATOR_DELETE_NOTHROW_SPEC  noexcept
