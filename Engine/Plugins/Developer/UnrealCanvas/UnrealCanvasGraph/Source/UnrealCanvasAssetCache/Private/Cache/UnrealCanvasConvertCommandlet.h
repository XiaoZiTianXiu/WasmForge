// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Commandlets/Commandlet.h"

#include "UnrealCanvasConvertCommandlet.generated.h"

/**
 * The conversion cache's converter (-run=UnrealCanvasConvert): imports the jobs an editor writes into its job folder and
 * saves their packages, so the editor's game thread never holds an import (FUnrealCanvasConverterProcess starts it).
 * It exits when that editor does, or after a few minutes without a job.
 */
UCLASS()
class UUnrealCanvasConvertCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UUnrealCanvasConvertCommandlet();

	virtual int32 Main(const FString& Params) override;
};
