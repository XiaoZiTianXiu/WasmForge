// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "Materials/MaterialExpressionExternalCodeBase.h"
#include "MaterialExpressionPrimitiveData.generated.h"

UCLASS(collapsecategories, hidecategories = Object, DisplayName = "Primitive Data")
class UMaterialExpressionPrimitiveData : public UMaterialExpressionExternalCodeBase
{
	GENERATED_BODY()

public:
	/** The primitive data field to read. Stored by name so adding/reordering entries in BaseMaterialExpressions.ini doesn't break existing materials. */
	UPROPERTY(EditAnywhere, Category=MaterialExpression, DisplayName="Primitive Property", meta=(GetOptions="GetPrimitiveProperties", ShowAsInputPin = "Advanced"))
	FName SelectedPrimitiveProperty;

	/** Gets property array for populating the UI. */
	UFUNCTION()
	TArray<FString> GetPrimitiveProperties() const;

	//~ Begin UMaterialExpression Interface
#if WITH_EDITOR
	virtual void PostInitProperties() override;
	virtual void Build(MIR::FEmitter& Emitter) override;
	virtual int32 Compile(class FMaterialCompiler* Compiler, int32 OutputIndex) override;
	virtual void GetCaption(TArray<FString>& OutCaptions) const override;
#endif
	//~ End UMaterialExpression Interface
};
