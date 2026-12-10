// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/ScopeRWLock.h"

class FLoreSourceControlGuidCache
{
public:
	FLoreSourceControlGuidCache();
	~FLoreSourceControlGuidCache();

public:
	void AddOrUpdate(const FString& Guid, const FString& Value);
	void AddOrUpdate(const FString& Guid, const uint64& Value);
	void AddOrUpdate(const FString& Guid, const int64& Value);

	void AddOrUpdate(const TArray<FString>& Guids, const TArray<FString>& Values);
	void AddOrUpdate(const TArray<FString>& Guids, const TArray<uint64>& Values);
	void AddOrUpdate(const TArray<FString>& Guids, const TArray<int64>& Values);

	void AddOrUpdate(const TMap<FString, FString>& Entries);
	void AddOrUpdate(const TMap<FString, uint64>& Entries);
	void AddOrUpdate(const TMap<FString, int64>& Entries);

	FString Get(const FString& Guid, const FString& Default = TEXT(""));
	uint64  Get(const FString& Guid, const uint64& Default = 0);
	int64   Get(const FString& Guid, const int64& Default = 0);

private:
	FRWLock Lock;

	TMap<FString, FString> Cache;
};