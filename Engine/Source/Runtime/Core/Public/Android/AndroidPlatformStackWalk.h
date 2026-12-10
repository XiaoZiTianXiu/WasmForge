// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


/*=============================================================================================
	AndroidPlatformStackWalk.h: Android platform stack walk functions
==============================================================================================*/

#pragma once
#include "GenericPlatform/GenericPlatformStackWalk.h"

struct FAsyncThreadBackTrace
{
	std::atomic<int32> Flag;		//0 or 1 to indicate if stack capture has been finished
	int32 Depth;
	static constexpr int StackTraceMaxDepth = 100;
	uint64 BackTrace[StackTraceMaxDepth];
	uint32 ThreadID;
	static constexpr int MaxThreadName = 20;
	char ThreadName[MaxThreadName];
};

// Signature for the signal-context backtrace routine; see FAndroidPlatformStackWalk::Get/SetSignalBacktrace.
using FSignalBacktraceFn = int(*)(void* SigContext, uint64* Buffer, int MaxDepth);

/**
* Android platform stack walking
*/
struct FAndroidPlatformStackWalk : public FGenericPlatformStackWalk
{
	typedef FGenericPlatformStackWalk Parent;

	static CORE_API void ProgramCounterToSymbolInfo(uint64 ProgramCounter, FProgramCounterSymbolInfo& out_SymbolInfo);
	static CORE_API uint32 CaptureStackBackTrace(uint64* BackTrace, uint32 MaxDepth, void* Context = nullptr);
	// Fast stack backtrace, only for tracing.
	// Will NOT work from signal handlers, is NOT suitable for crashreporting. Will not see inline functions.
	static CORE_API uint32 CaptureStackBackTraceViaFramePointerWalking(uint64* BackTrace, uint32 MaxDepth);
	static CORE_API bool SymbolInfoToHumanReadableString(const FProgramCounterSymbolInfo& SymbolInfo, ANSICHAR* HumanReadableString, SIZE_T HumanReadableStringSize);

	static CORE_API uint32 CaptureThreadStackBackTrace(uint64 ThreadId, uint64* BackTrace, uint32 MaxDepth, void* Context = nullptr);
	static CORE_API int CaptureThreadStackBackTraceAsync(FAsyncThreadBackTrace* BackTrace);

	static CORE_API void HandleBackTraceSignal(siginfo* Info, void* Context);

	static CORE_API bool InitStackWalking();

	// Backtrace routine used by the signal-context capture path. Defaults to this
	// arch's built-in walker (null where unsupported). Access is atomic; a call
	// already running through a previous value is unaffected.
	static CORE_API FSignalBacktraceFn GetSignalBacktrace();
	static CORE_API void SetSignalBacktrace(FSignalBacktraceFn Fn);

	// Reserved marker the walker may write into a backtrace buffer when it aborts on
	// an address it cannot safely read. the following entry, when present, is that address.
	static constexpr uint64 SafeReadFailSentinel = 0xDEAD5AFE5AFE5AFEull;

private:
	// Override installed via SetSignalBacktrace; null means "use this arch's built-in
	// walker", which GetSignalBacktrace resolves. Inline so there is no out-of-line definition.
	inline static std::atomic<FSignalBacktraceFn> SignalBacktrace{ nullptr };
	static_assert(std::atomic<FSignalBacktraceFn>::is_always_lock_free,
		"SignalBacktrace must be lock-free to be read from a signal handler");
};

typedef FAndroidPlatformStackWalk FPlatformStackWalk;
