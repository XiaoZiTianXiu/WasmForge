// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "NearestNeighborScriptingSubsystem.generated.h"

class UMLDeformerAsset;

/** Runs legacy processing with owned sampler lifetimes and structured results. */
UCLASS()
class NEARESTNEIGHBORMODELEDITOR_API UNearestNeighborScriptingSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** Operations are update_neighbors, extract_poses and neighbor_usage. Settings are copied before the next tick. */
	UFUNCTION(BlueprintCallable, Category = "ML Deformer")
	FString StartProcessing(
		UMLDeformerAsset* Asset,
		FName Operation,
		UObject* Settings = nullptr,
		bool bSaveOutput = false);

	/** Returns completion, full source mappings and numerical results without starting training. */
	UFUNCTION(BlueprintCallable, Category = "ML Deformer")
	FString GetJobStatus(const FString& JobId) const;

	virtual void Deinitialize() override;

private:
	TMap<FString, FString> Results;
	FString ActiveJob;
	FTSTicker::FDelegateHandle ActiveTicker;
};
