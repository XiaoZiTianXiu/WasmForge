// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TestHarness.h"
#include "Online/OnlineResult.h"

namespace UE::Online
{
	class FOnlineError;
}

namespace Catch
{
	template<>
	struct StringMaker<UE::Online::FOnlineError>
	{
		static std::string convert(UE::Online::FOnlineError const& Error);
	};

	template <typename T>
	struct StringMaker<UE::Online::TOnlineResult<T>>
	{
		static std::string convert(UE::Online::TOnlineResult<T> const& Result)
		{
			return StringMaker<FString>::convert(ToLogString(Result));
		}
	};
}

