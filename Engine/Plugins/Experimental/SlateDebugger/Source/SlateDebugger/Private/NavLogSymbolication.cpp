// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "NavLogSymbolication.h"
#include "NavLogTypes.h"
#include "HAL/PlatformStackWalk.h"
#include "GenericPlatform/GenericPlatformStackWalk.h"

namespace NavLogSymbolication
{
	static bool IsRecorderFrame(const FString& Name)
	{
		return Name.Contains(TEXT("FSlateNavigationRecorder"))
			|| Name.Contains(TEXT("CaptureStackBackTrace"))
			|| Name.Contains(TEXT("NavLogSymbolication"));
	}

	void SymbolicateInPlace(FNavLogRecord& R)
	{
		if (R.CallstackAddrs.Num() == 0 || R.Callstack.Num() > 0)
		{
			return; // nothing to do, or already symbolicated
		}
		for (uint64 Addr : R.CallstackAddrs)
		{
			if (Addr == 0) { continue; }
			FProgramCounterSymbolInfo Info;
			FPlatformStackWalk::ProgramCounterToSymbolInfo(Addr, Info);
			FString Name = ANSI_TO_TCHAR(Info.FunctionName);
			if (Name.IsEmpty())
			{
				Name = FString::Printf(TEXT("0x%016llx"), Addr);
			}
			R.Callstack.Add(MoveTemp(Name));
		}
		// Trim leading frames that are our own capture/handler machinery so the
		// first meaningful frame (e.g. FSlateApplication::SetUserFocus) leads.
		while (R.Callstack.Num() > 0 && IsRecorderFrame(R.Callstack[0]))
		{
			R.Callstack.RemoveAt(0);
		}
	}
}
