// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "MaterialExpressionIO.h"
#include "MaterialValueType.h"
#include "Materials/MaterialExpression.h"
#include "MaterialExpressionEvaluate.generated.h"

struct FPropertyChangedEvent;

UENUM()
enum class EMaterialExpressionEvaluateType
{
	Unknown,

	Bool1,
	Bool2,
	Bool3,
	Bool4,
	
	UInt1,
	UInt2,
	UInt3,
	UInt4,

	Float1,
	Float2,
	Float3,
	Float4,
	
	Double1,
	Double2,
	Double3,
	Double4,

	MaterialAttributes,

	Texture,           // Generic texture: accepts any texture type.
	Texture2D,
	TextureCube,
	Texture2DArray,
	TextureCubeArray,
	Texture3D,
	TextureExternal,
	VirtualTexture,
	MeshPaintVirtualTexture
};

USTRUCT()
struct FMaterialExpressionEvaluateInput
{
	GENERATED_USTRUCT_BODY()

	UPROPERTY(EditAnywhere, Category=EvaluateInput)
	FName Name;

	UPROPERTY(EditAnywhere, Category=EvaluateInput)
	EMaterialExpressionEvaluateType Type = EMaterialExpressionEvaluateType::Unknown;

	UPROPERTY()
	FExpressionInput Input;
};

UCLASS(MinimalAPI, meta=(NewMaterialTranslator, DevelopmentStatus="Experimental"))
class UMaterialExpressionEvaluate : public UMaterialExpression
{
	GENERATED_UCLASS_BODY()

	UPROPERTY(EditAnywhere, Category=MaterialExpressionEvaluate, meta=(MultiLine=true))
	FString Code;

	UPROPERTY(EditAnywhere, Category=MaterialExpressionEvaluate)
	FString Description;

	UPROPERTY(EditAnywhere, Category=MaterialExpressionEvaluate)
	TArray<FMaterialExpressionEvaluateInput> Inputs;

	UPROPERTY(EditAnywhere, Category=MaterialExpressionEvaluate, meta=(ClampMin=1))
	int32 NumOutputs = 1;

	UPROPERTY()
	bool ShowCode = true;

	//~ Begin UMaterialExpression Interface
#if WITH_EDITOR
	virtual void Build(MIR::FEmitter& Em) override;
	virtual void GetCaption(TArray<FString>& OutCaptions) const override;
	virtual FText GetCreationName() const override { return FText::FromString(TEXT("Evaluate")); }
	UE_DEPRECATED_OVERRIDE(5.5, "Use FExpressionInputIterator instead or GetInput() directly.")
	virtual TArrayView<FExpressionInput*> GetInputsView() override;
	virtual FExpressionInput* GetInput(int32 InputIndex) override;
	virtual FName GetInputName(int32 InputIndex) const override;
	virtual EMaterialValueType GetInputValueType(int32 InputIndex) override;
	virtual TSharedPtr<class SGraphNodeMaterialBase> CreateCustomGraphNodeWidget() override;
	virtual int32 GetWidth() const override;
	virtual TArray<FExpressionOutput>& GetOutputs() override;
	virtual EMaterialValueType GetOutputValueType(int32 OutputIndex) override;
	virtual bool CanDeletePin(EEdGraphPinDirection PinDirection, int32 PinIndex) const override;
	virtual void DeletePin(EEdGraphPinDirection PinDirection, int32 PinIndex) override;
#endif // WITH_EDITOR
	//~ End UMaterialExpression Interface
	
	//~ Begin UObject Interface.
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif // WITH_EDITOR
	//~ End UObject Interface.
};
