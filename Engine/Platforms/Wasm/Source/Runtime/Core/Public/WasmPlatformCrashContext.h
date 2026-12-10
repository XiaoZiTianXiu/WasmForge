// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Crash contexts on Wasm: the standard CrashContext.runtime-xml (FGenericCrashContext's serialization) with the wasm call
// stack. There is no crash reporter process and no signal handler: a fatal error writes the context into a static block the
// page reads once the module has stopped, and the page uploads it in the CrashReportClient format (Docs/CrashReporting.md).

#pragma once

#include "GenericPlatform/GenericPlatformCrashContext.h"

struct FWasmCrashContext : public FGenericCrashContext
{
	FWasmCrashContext(ECrashContextType InType, const TCHAR* InErrorMessage)
		: FGenericCrashContext(InType, InErrorMessage)
	{
	}

	/**
	 * The calling thread's call stack (emscripten_get_callstack, the JavaScript stack of the wasm frames): its lines for
	 * <CallStack>, and each wasm frame with a code offset as a portable frame (the module's file name, base 0, the frame's byte
	 * offset in the module), which symbolize.py names offline. IgnoreCount: innermost wasm frames to leave out (the crash path's)
	 */
	CORE_API void CaptureWasmCallStack(int32 IgnoreCount);

	/** The session template (UpdateSessionTemplate): <CallStack> holds Text as given (a placeholder), and the properties of
	 *  the moment of a crash (the crashing thread, the heap) are left out, as the page completes it for a crash it saw */
	void SetSessionTemplate(const FString& CallStackPlaceholder)
	{
		CallStackText = CallStackPlaceholder;
		bSessionTemplate = true;
	}

	/** The serialized context (SerializeContentToBuffer) with the command line removed: it holds the page's ?args= and the
	 *  tokens a portal adds, which no report may carry (the page's masking rule) */
	CORE_API FString SerializeForPage() const;

protected:
	CORE_API virtual const TCHAR* GetCallstackProperty() const override;
	CORE_API virtual void AddPlatformSpecificProperties() const override;
	/** Every portable frame (all are the game module's; the generic rule compares the executable's name, which a wasm frame
	 *  never has) makes up PCallStackHash, so a context the engine wrote has the hash of its frames rather than that of none */
	CORE_API virtual bool ShouldIncludeInPortableCallStackHash(const FCrashStackFrame& Frame) const override;

private:
	/** <CallStack>'s text, XML-escaped */
	FString CallStackText;
	bool bSessionTemplate = false;
};

typedef FWasmCrashContext FPlatformCrashContext;

namespace UE::Wasm::CrashReport
{
	/** PlatformPreInit: tells the page where the crash block is (Module.ueCrash) and hooks ensures */
	CORE_API void Initialize();

	/** Writes the session template, a crash context with placeholders for the message and the call stack, which the page
	 *  completes for a crash that never reaches C++ (a wasm trap, an Emscripten abort). Game thread; again when the engine
	 *  has started (the template then has the engine's data) */
	CORE_API void UpdateSessionTemplate();

	/** The fatal path (FWasmErrorOutputDevice), any thread, before the module aborts: the context of the error into the crash
	 *  block. Only the first fatal error is written; a second one (or one while it is written) leaves the block as it is */
	CORE_API void WriteFatalContext(const TCHAR* ErrorMessage, int32 IgnoreFrames);
}
