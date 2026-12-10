// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/CriticalSection.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeLock.h"

namespace UE::MediaToolsetVideo
{
	/**
	 * A copy of an FString console variable that any thread can read, since the variable itself cannot be read off
	 * the game thread while the console may be setting it. Refresh it once right after the variable is defined, which
	 * picks up a value the console manager copied in while registering it, and from the variable's change callback.
	 */
	class FStringCVarSnapshot
	{
	public:
		explicit FStringCVarSnapshot(const TCHAR* InValue)
			: Value(InValue)
		{
		}

		void Refresh(const IConsoleVariable& Variable)
		{
			FScopeLock Lock(&ValueLock);
			Value = Variable.GetString();
		}

		FString Get() const
		{
			FScopeLock Lock(&ValueLock);
			return Value;
		}

	private:
		mutable FCriticalSection ValueLock;
		FString Value;
	};
}
