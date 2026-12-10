// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#include "Misc/ConfigCacheIni.h"
#include "Parameters/SubmitToolParameters.h"

class FSubmitToolParametersBuilder
{
public:
	FSubmitToolParametersBuilder();
	FSubmitToolParameters LoadConfigFromFiles();

	FGeneralParameters ReadGeneralParametersFromLocalConfig();

private:
	TArray<FConfigLayer> ConfigHierarchy;
private:
	FGeneralParameters BuildGeneralParameters(const FConfigFile& InConfigFile);
	FJiraParameters BuildJiraParameters(const FConfigFile& InConfigFile);
	FTelemetryParameters GetTelemetryParameters(const FConfigFile& InConfigFile);
	FIntegrationParameters BuildIntegrationParameters(const FConfigFile& InConfigFile);
	TArray<FTagDefinition> BuildAvailableTags(const FConfigFile& InConfigFile);
	TMap<FString, FString> BuildValidators(const FConfigFile& InConfigFile);
	TMap<FString, FString> BuildPresubmitOperations(const FConfigFile& InConfigFile);
	FCopyLogParameters BuildCopyLogParameters(const FConfigFile& InConfigFile);
	FP4LockdownParameters BuildP4LockdownParameters(const FConfigFile& InConfigFile);
	FOAuthTokenParams BuildOAuthParameters(const FConfigFile& InConfigFile);
	FIncompatibleFilesParams BuildIncompatibleFilesParameters(const FConfigFile& InConfigFile);
	FHordeParameters BuildHordeParameters(const FConfigFile& InConfigFile);
	FAutoUpdateParameters BuildAutoUpdateParameters(const FConfigFile& InConfigFile);

};

