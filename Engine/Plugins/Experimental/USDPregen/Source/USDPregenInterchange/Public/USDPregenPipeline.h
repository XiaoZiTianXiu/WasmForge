// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "InterchangePipelineBase.h"

#include "CoreMinimal.h"

#include "USDPregenPipeline.generated.h"

/**
 * Pipeline that handles managing the produced assets for USD Pregen
 */
UCLASS(BlueprintType)
class USDPREGENINTERCHANGE_API UUSDPregenPipeline : public UInterchangePipelineBase
{
	GENERATED_BODY()

protected:
	virtual void ExecutePipeline(
		UInterchangeBaseNodeContainer* BaseNodeContainer,
		const TArray<UInterchangeSourceData*>& SourceDatas,
		const FString& ContentBasePath
	) override;
};
