// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"
#include "Containers/StringFwd.h"
#include "Experimental/BuildServerInterface.h"
#include "IO/IoStatus.h"
#include "Logging/LogMacros.h"
#include "ZenBuildUtils.h"

// Log category shared across the build-selection UI code.
DECLARE_LOG_CATEGORY_EXTERN(LogBuildSelection, Log, All);

namespace UE::BuildSelection::Internal
{

struct FArtifact
{
	TSet<FName> Configurations;
	UE::Zen::Build::FBuildServiceInstance::FBuildRecord BuildRecord;
};

// Pairs a single namespace's build-query results with the status of that query, so the
// build-selection UI can surface a per-namespace failure. The status is intentionally kept
// here (in the consumer) rather than on the shared Zen FBuildState, which other consumers
// of the fan-out helper don't need.
struct FBuildStateWithStatus
{
	UE::Zen::Build::FBuildState State;
	FIoStatus Status;
};

void ConformSelection(TSharedPtr<FString>& SelectedItem, const TArray<TSharedPtr<FString>>& SelectionList);

bool WriteSetting(FStringView InSectionName, FStringView InKeyName, FStringView InValue);
bool WriteSetting(FStringView InKeyName, FStringView InValue);
bool ReadSetting(FStringView InSectionName, FStringView InKeyName, FString& OutValue);
bool ReadSetting(FStringView InKeyName, FString& OutValue);

} // namespace UE::BuildSelection::Internal