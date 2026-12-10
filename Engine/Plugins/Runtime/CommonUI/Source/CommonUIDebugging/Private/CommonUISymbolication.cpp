// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "CommonUISymbolication.h"
#include "CommonUIDebuggingTypes.h"
#include "HAL/PlatformStackWalk.h"
#include "GenericPlatform/GenericPlatformStackWalk.h"

namespace CommonUISymbolication
{
	static bool IsEventLoggerFrame(const FString& Name)
	{
		return Name.Contains(TEXT("FCommonUIEventLogger"))
			|| Name.Contains(TEXT("CaptureStackBackTrace"))
			|| Name.Contains(TEXT("CommonUISymbolication"));
	}

	void SymbolicateInPlace(FCommonUIEvent& E)
	{
		if (E.CallstackAddrs.Num() == 0 || E.Callstack.Num() > 0)
		{
			return; // nothing to do, or already symbolicated
		}
		for (uint64 Addr : E.CallstackAddrs)
		{
			if (Addr == 0) { continue; }
			FProgramCounterSymbolInfo Info;
			FPlatformStackWalk::ProgramCounterToSymbolInfo(Addr, Info);
			FString Name = ANSI_TO_TCHAR(Info.FunctionName);
			if (Name.IsEmpty())
			{
				Name = FString::Printf(TEXT("0x%016llx"), Addr);
			}
			E.Callstack.Add(MoveTemp(Name));
		}
		// Trim leading frames that are our own capture/handler machinery so the
		// first meaningful frame (e.g. the game code calling ActivateWidget) leads.
		while (E.Callstack.Num() > 0 && IsEventLoggerFrame(E.Callstack[0]))
		{
			E.Callstack.RemoveAt(0);
		}
	}
}
