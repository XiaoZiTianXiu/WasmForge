// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnalyticsEventAttribute.h"

namespace NiagaraAnalytics
{
	NIAGARA_API void RecordEvent(FString&& EventName, const TArray<FAnalyticsEventAttribute>& Attributes = TArray<FAnalyticsEventAttribute>());
	
	NIAGARA_API void RecordEvent(FString&& EventName, const FString& AttributeName, const FString& AttributeValue);

	// Checks if the provided object is part of a Niagara plugin and can safely be reported on (e.g. the asset name)
	NIAGARA_API bool IsPluginAsset(const UObject* Obj);

	// Checks if the provided class is part of a Niagara plugin and can safely be reported on (e.g. the asset name)
	NIAGARA_API bool IsPluginClass(const UClass* Class);
};