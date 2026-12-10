// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "MaterialExpressionIO.h"
#include "Materials/MaterialExpression.h"
#include "MaterialExpressionPostVolumeUserFlagTest.generated.h"

UCLASS(MinimalAPI)
class UMaterialExpressionPostVolumeUserFlagTest : public UMaterialExpression
{
	GENERATED_UCLASS_BODY()

	UPROPERTY(meta = (RequiredInput = "false", ToolTip = "Defaults to 'ConstBitIndex' if not specified"))
	FExpressionInput BitIndex;

	/** only used if Input is not hooked up */
	UPROPERTY(EditAnywhere, Category=MaterialExpressionPostVolumeUserFlagTest, meta=(OverridingInputProperty = "BitIndex"))
	int32 ConstBitIndex;


	//~ Begin UMaterialExpression Interface
#if WITH_EDITOR
	virtual FText GetCreationName() const override { return FText::FromString(TEXT("TestPostVolumeUserFlag")); }
	virtual void Build(MIR::FEmitter& Emitter) override;
	virtual int32 Compile(class FMaterialCompiler* Compiler, int32 OutputIndex) override;
	virtual void GetCaption(TArray<FString>& OutCaptions) const override { OutCaptions.Add(FString("TestPostVolumeUserFlag")); }
#endif // WITH_EDITOR
	//~ End UMaterialExpression Interface
};
