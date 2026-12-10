// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/ConfigCacheIni.h"

class FString;

class FSubmitToolCoreUtils
{
public:
	static FString GetLocalAppDataPath();

	static void CopyDiagnosticFilesToClipboard(TConstArrayView<FString> Files);

	static bool IsFileInHierarchy(const FString& InWildcard, const FString& InPath);

	/** Converts a FConfigSection into the parenthesized property string that UScriptStruct::ImportText expects. */
	static FString SectionToText(const FConfigSection& InSection);

	template <int32 BufferSize = 256, typename RangeType>
	static FString StringBuilderJoin(const RangeType& InRange, const FString&& Delimiter)
	{
		TStringBuilder<BufferSize> Builder;
		Builder.Join(InRange, Delimiter);
		return Builder.ToString();
	}

private:
	static TMap<FString, TMap<bool, TSet<FString>>> HierarchyWildcardsCache;
};
