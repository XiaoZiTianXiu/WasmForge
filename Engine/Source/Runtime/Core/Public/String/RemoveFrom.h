// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/StringFwd.h"
#include "Misc/CString.h"

namespace UE::String
{
	template <typename CharType>
	[[nodiscard]] inline TStringView<CharType> RemoveFromStart(const TStringView<CharType> View, const TStringView<CharType> Prefix, ESearchCase::Type SearchCase = ESearchCase::CaseSensitive)
	{
		return View.StartsWith(Prefix, SearchCase) ? View.RightChop(Prefix.Len()) : View;
	}

	template <typename CharType>
	[[nodiscard]] inline TStringView<CharType> RemoveFromEnd(const TStringView<CharType> View, const TStringView<CharType> Prefix, ESearchCase::Type SearchCase = ESearchCase::CaseSensitive)
	{
		return View.EndsWith(Prefix, SearchCase) ? View.LeftChop(Prefix.Len()) : View;
	}
} // UE::String
