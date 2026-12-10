// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CodeGen/WebAPICodeGenerator.h"

#include "WebAPILiquidJSCodeGenerator.generated.h"

/**
 * 
 */
UCLASS()
class WEBAPILIQUIDJS_API UWebAPILiquidJSCodeGenerator
	: public UWebAPICodeGeneratorBase
{
	GENERATED_BODY()
	
public:
	virtual TFuture<bool> IsAvailable() override;
	virtual TFuture<EWebAPIGenerationResult> GenerateFile(const TWeakObjectPtr<UWebAPIDefinition>& InDefinition, const TSharedPtr<FWebAPICodeGenFile>& InFile) override;
};
