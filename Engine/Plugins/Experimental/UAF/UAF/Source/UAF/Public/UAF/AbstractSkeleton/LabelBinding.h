// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LabelReference.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "UAF/Attributes/EngineAttributes.h"

#include "LabelBinding.generated.h"

USTRUCT(BlueprintType)
struct FUAFLabelBinding
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category=Default)
	FUAFLabelReference LabelReference;

	UPROPERTY(EditAnywhere, Category=Default)
	TObjectPtr<const UScriptStruct> LabelRequiredType;
};

USTRUCT(BlueprintType)
struct FUAFFloatLabelBinding : public FUAFLabelBinding
{
	GENERATED_BODY()
	
	using FAttributeType = FFloatAnimationAttribute;

	FUAFFloatLabelBinding()
	{
		LabelRequiredType = FAttributeType::StaticStruct();
	}
};

USTRUCT(BlueprintType)
struct FUAFIntegerLabelBinding : public FUAFLabelBinding
{
	GENERATED_BODY()

	using FAttributeType = FIntegerAnimationAttribute;

	FUAFIntegerLabelBinding()
	{
		LabelRequiredType = FAttributeType::StaticStruct();
	}
};

USTRUCT(BlueprintType)
struct FUAFTransformLabelBinding : public FUAFLabelBinding
{
	GENERATED_BODY()

	using FAttributeType = FTransformAnimationAttribute;

	FUAFTransformLabelBinding()
	{
		LabelRequiredType = FAttributeType::StaticStruct();
	}
};

USTRUCT(BlueprintType)
struct FUAFVectorLabelBinding : public FUAFLabelBinding
{
	GENERATED_BODY()

	using FAttributeType = FVectorAnimationAttribute;

	FUAFVectorLabelBinding()
	{
		LabelRequiredType = FAttributeType::StaticStruct();
	}
};

USTRUCT(BlueprintType)
struct FUAFQuaternionLabelBinding : public FUAFLabelBinding
{
	GENERATED_BODY()

	using FAttributeType = FQuaternionAnimationAttribute;

	FUAFQuaternionLabelBinding()
	{
		LabelRequiredType = FAttributeType::StaticStruct();
	}
};

USTRUCT(BlueprintType)
struct FUAFBoneTransformLabelBinding : public FUAFLabelBinding
{
	GENERATED_BODY()

	using FAttributeType = FBoneTransformAnimationAttribute;

	FUAFBoneTransformLabelBinding()
	{
		LabelRequiredType = FAttributeType::StaticStruct();
	}
};