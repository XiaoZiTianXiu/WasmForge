// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Types/KnowledgeBaseInfo.h"

namespace UE::KnowledgeBase::Marker
{
	constexpr const TCHAR* FileName = TEXT("knowledgebase.json");
	constexpr const TCHAR* RootDirectoryName = TEXT("KnowledgeBases");

	/** What a marker file declares about the directory it sits in. */
	struct FMarker
	{
		FString Alias;
		FString Description;
		TArray<FKnowledgeBaseConsumerInfo> Consumers;
	};

	/** Reads a marker file. A problem is logged against MarkerPath and returns false; a malformed consumer is skipped rather than failing the marker. */
	bool ReadMarker(const FString& MarkerPath, FMarker& OutMarker);

	/** Writes a marker declaring alias and description. Consumers are a fact about code, so they are never written. */
	bool WriteMarker(const FString& MarkerPath, const FString& Alias, const FString& Description);
}
