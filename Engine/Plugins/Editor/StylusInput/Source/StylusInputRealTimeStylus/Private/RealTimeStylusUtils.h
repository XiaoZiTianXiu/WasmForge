// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <Containers/UnrealString.h>

namespace UE::StylusInput::RealTimeStylus
{
	void LogCOMError(const FString& Preamble, HRESULT Result);

	inline bool Succeeded(const HRESULT Result, const FString& LogPreamble)
	{
		if (Result >= 0)
		{
			return true;
		}
		LogCOMError(LogPreamble, Result);
		return false;
	}

	inline bool Failed(const HRESULT Result, const FString& LogPreamble)
	{
		if (Result >= 0)
		{
			return false;
		}
		LogCOMError(LogPreamble, Result);
		return true;
	}
}
