// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MaterialValueType.h"
#include "Materials/MaterialExpression.h"
#include "UObject/ObjectMacros.h"
#include "MaterialExpressionDistanceFieldsRenderingSwitch.generated.h"

/** Material output expression to switch logic according to whether distance fields renderering is supported on this project and feature level. */
UCLASS(collapsecategories, hidecategories = Object, meta=(MIR_OnDemandInputRequest))
class UMaterialExpressionDistanceFieldsRenderingSwitch : public UMaterialExpression
{
	GENERATED_BODY()

public:

	/** Used if distance fields renderering is not supported. */
	UPROPERTY()
	FExpressionInput No;

	/** Used if distance fields renderering is supported. */
	UPROPERTY()
	FExpressionInput Yes;

	//~ Begin UMaterialExpression Interface
#if WITH_EDITOR
	virtual void Build(MIR::FEmitter& Emitter) override;
	virtual int32 Compile(class FMaterialCompiler* Compiler, int32 OutputIndex) override;
	virtual bool IsResultMaterialAttributes(int32 OutputIndex) override;
	virtual EMaterialValueType GetInputValueType(int32 InputIndex) override { return MCT_Unknown; }
	virtual EMaterialValueType GetOutputValueType(int32 OutputIndex) override { return MCT_Unknown; }
	virtual void GetCaption(TArray<FString>& OutCaptions) const override;

#endif
	//~ End UMaterialExpression Interface
};
