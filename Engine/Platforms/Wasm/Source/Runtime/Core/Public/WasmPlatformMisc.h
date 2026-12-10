// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Misc OS functions on Wasm, mostly the generic ones.

#pragma once

#include "CoreTypes.h"
#include "GenericPlatform/GenericPlatformMisc.h"
#include "WasmSystemIncludes.h"

#define UE_DEBUG_BREAK_IMPL() PLATFORM_BREAK()

struct FWasmPlatformMisc : public FGenericPlatformMisc
{
	static CORE_API void PlatformPreInit();
	static CORE_API void PlatformInit();
	static CORE_API int32 NumberOfCores();
	static CORE_API int32 NumberOfCoresIncludingHyperthreads();
	static CORE_API int32 NumberOfWorkerThreadsToSpawn();
	static CORE_API int32 NumberOfIOWorkerThreadsToSpawn();
	static CORE_API const TCHAR* GetDefaultDeviceProfileName();
	static CORE_API void LocalPrint(const TCHAR* Str);
	static CORE_API void LowLevelOutputDebugString(const TCHAR* Message);
	static CORE_API void RequestExit(bool Force, const TCHAR* CallSite = nullptr);
	static CORE_API void RequestExitWithStatus(bool Force, uint8 ReturnCode, const TCHAR* CallSite = nullptr);
	static CORE_API bool HasOverriddenReturnCode(uint8* OverriddenReturnCodeToUsePtr);
	/** The browser shows no dialog: logs the box and answers as the generic version does (OkCancel: Cancel), and keeps its text
	 *  for GetExitMessage */
	static CORE_API EAppReturnType::Type MessageBoxExt(EAppMsgType::Type MsgType, const TCHAR* Text, const TCHAR* Caption);
	/** Why the engine is exiting, for the page's end card: the text of the message box answered in the frame that requested the
	 *  exit (a map that is not packaged: the box returns Cancel and UGameInstance::StartGameInstance exits), else empty.
	 *  bOutQuestion: the box asked a question (any type but Ok) that nobody could answer */
	static CORE_API FString GetExitMessage(bool* bOutQuestion = nullptr);
	/** The display's refresh rate the page measured (window.ueDisplayHz), as the default when GameUserSettings sets no frame rate
	 *  limit; 0 when the page reports none. A run whose command line sets t.MaxFPS=N (-dpcvars, -ini:) gets N */
	static CORE_API float GetDefaultFrameRateLimit();
	static CORE_API FString GetOSVersion();
	static CORE_API FString GetCPUBrand();
	static CORE_API FString GetCPUVendor();
	static CORE_API int32 GetMaxPathLength();
	static CORE_API const TCHAR* GetNullRHIShaderFormat();
	static CORE_API void CreateGuid(struct FGuid& Result);
	/** The device has a touch screen (the browser reports touch points) */
	static CORE_API bool SupportsTouchInput();
	/** Touch is the device's primary pointer (a phone or a tablet): text boxes need the on-screen keyboard there */
	static CORE_API bool HasTouchPrimaryPointer();
	/** HasTouchPrimaryPointer without -joystick, so the player controller shows its touch interface */
	static CORE_API bool GetUseVirtualJoysticks();

	/** No debugger to break into: ensures log and continue (the generic answer, true, turns each ensure into a trap) */
	FORCEINLINE static bool IsDebuggerPresent()
	{
		return false;
	}

	/** A page can't bind fixed UDP/TCP ports, join multicast or accept connections, so no message bus transport can start */
	FORCEINLINE static bool SupportsMessaging()
	{
		return false;
	}

	UE_FORCEINLINE_HINT static void MemoryBarrier()
	{
		__atomic_thread_fence(__ATOMIC_SEQ_CST);
	}

	// WebAssembly has no prefetch instruction. The generic versions crash on purpose (they write to address 3, which in
	// wasm silently corrupts the bottom of the main stack), so all three are replaced.
	FORCEINLINE static void Prefetch(const void* Ptr)
	{
	}

	FORCEINLINE static void Prefetch(const void* Ptr, int32 Offset)
	{
	}

	FORCEINLINE static void PrefetchBlock(const void* Ptr, int32 NumBytes)
	{
	}
};

typedef FWasmPlatformMisc FPlatformMisc;
