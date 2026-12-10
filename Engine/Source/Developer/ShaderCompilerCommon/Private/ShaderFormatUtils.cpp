// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ShaderFormatUtils.h"
#include "Hash/xxhash.h"

namespace UE::ShaderCompilerCommon
{

bool StartsWithAny(FStringView S, TArrayView<FStringView> Prefixes)
{
	for (FStringView Prefix : Prefixes)
	{
		if (S.StartsWith(Prefix))
		{
			return true;
		}
	}
	return false;
}

bool EndsWithAny(FStringView S, TArrayView<FStringView> Suffixes)
{
	for (FStringView Suffix : Suffixes)
	{
		if (S.EndsWith(Suffix))
		{
			return true;
		}
	}
	return false;
}


FStringView SkipUntilNextLine(FStringView Source)
{
	int32 Index = INDEX_NONE;
	if (Source.FindChar('\n', Index))
	{
		return Source.Mid(Index + 1);
	}
	else
	{
		return FStringView{};
	}
}

FStringView ExtractWordAtOffset(FStringView Str, int32 Offset)
{
	int32 OffsetStart = Offset;
	for (;;)
	{
		if (OffsetStart == 0 || FChar::IsWhitespace(Str.GetData()[OffsetStart - 1]))
		{
			break;
		}
		--OffsetStart;
	};

	int32 OffsetEnd = Offset;

	for (;;)
	{
		if (OffsetEnd == Str.Len() || FChar::IsWhitespace(Str.GetData()[OffsetEnd]))
		{
			break;
		}
		++OffsetEnd;
	}

	return Str.Mid(OffsetStart, OffsetEnd - OffsetStart);
}

uint64 XxHash64String(FStringView Input)
{
	return FXxHash64::HashBuffer(Input.GetData(), Input.NumBytes()).Hash;
}

FShaderFingerprint::EShaderType ShaderTypeFromString(FStringView S)
{
	using EShaderType = FShaderFingerprint::EShaderType;

	if (S.Equals(TEXTVIEW("vs"), ESearchCase::IgnoreCase))
	{
		return EShaderType::VS;
	}
	else if (S.Equals(TEXTVIEW("ps"), ESearchCase::IgnoreCase))
	{
		return EShaderType::PS;
	}
	else if (S.Equals(TEXTVIEW("cs"), ESearchCase::IgnoreCase))
	{
		return EShaderType::CS;
	}
	else
	{
		return EShaderType::Unknown;
	}
}

} // namespace UE::ShaderCompilerCommon

