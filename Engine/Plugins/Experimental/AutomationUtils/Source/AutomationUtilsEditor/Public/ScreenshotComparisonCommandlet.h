// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Commandlets/Commandlet.h"
#include "ScreenshotComparisonCommandlet.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogScreenshotComparison, Log, All);

UCLASS(config = Editor)
class UScreenshotComparisonCommandlet : public UCommandlet
{
	GENERATED_UCLASS_BODY()

public:

	//~ Begin UCommandlet Interface
	virtual int32 Main(const FString& CmdLineParams) override;
	//~ End UCommandlet Interface
};
