// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "UObject/Class.h"
#include "UObject/ObjectPtr.h"

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"

#define UE_API INTERCHANGEANALYTICS_API

class FInterchangeAnalyticsAssetTypeTracker
{
public:
	UE_API static void RegisterAssetType(UClass* AssetClass, const FString& DisplayName);

	UE_API static TMap<FString, int32> GetAssetTypeFrequenceMap(const TArray<TObjectPtr<UObject>>& InObjects, bool bIncludeUntrackedClasses = false);

	UE_API static void AppendAssetTypeFrequenceMap(const TArray<TObjectPtr<UObject>>& InObjects, TMap<FString, int32>& OutFreqMap, bool bIncludeUntrackedClasses = false);

private:
    static TSet<UClass*> RegisteredAssetClasses;
    static TMap<UClass*, FString> AssetClassPathToDisplayNameMap;
};


#undef UE_API