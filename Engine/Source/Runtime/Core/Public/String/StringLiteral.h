// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/CharType.h"
#include "CoreTypes.h"

namespace UE
{

/**
 * Wraps a string literal to be used as a template parameter.
 *
 * Templates can pattern-match on a literal using partial specialization or
 * capture it through decltype on a parameter pack because the characters
 * are part of the type.
 */
template <CCharType CharType, SIZE_T N>
struct TStringLiteral
{
	/**
	 * Data is the string literal including the trailing null.
	 */
	CharType Data[N]{};

	/**
	 * Size is the character count excluding the trailing null (i.e. N - 1) and
	 * is a static constant that can be accessed as Type::Size or Instance.Size.
	 */
	constexpr static SIZE_T Size = N - 1;

	constexpr TStringLiteral(const CharType (&Str)[N])
	{
		for (SIZE_T Index = 0; Index < N; ++Index)
		{
			Data[Index] = Str[Index];
		}
	}
};

template <CCharType CharType, SIZE_T N>
TStringLiteral(const CharType (&)[N]) -> TStringLiteral<CharType, N>;

} // UE
