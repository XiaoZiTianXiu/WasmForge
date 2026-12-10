// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ITerminalSession.h"

#if PLATFORM_WINDOWS
#include "ConPTYSession.h"
#elif PLATFORM_UNIX || PLATFORM_MAC
#include "PosixPTYSession.h"
#endif

TSharedPtr<ITerminalSession> ITerminalSession::CreateForCurrentPlatform(FString& OutError)
{
#if PLATFORM_WINDOWS
	if (FConPTYSession::IsConPTYAvailable())
	{
		return MakeShared<FConPTYSession>();
	}
	OutError = TEXT("ConPTY API is not available on this system.");
	return nullptr;
#elif PLATFORM_UNIX || PLATFORM_MAC
	return MakeShared<FPosixPTYSession>();
#else
	OutError = TEXT("Terminal is not supported on this platform.");
	return nullptr;
#endif
}
