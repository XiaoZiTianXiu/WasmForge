// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChooserParameters.h"
#include "BindableValue/UAFBindableOutputTypes.h"
#include "UAFChooserOutputParameters.generated.h"

USTRUCT(DisplayName = "UAF Bool Output")
struct FUAFBoolOutputParameter : public FChooserParameterBoolBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Output")
	FBindableOutputBool Output;

	virtual bool SetValue(FChooserEvaluationContext& Context, bool Value) const override;
	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual bool HasCompileErrors(FText& OutMessage) const override;
};

USTRUCT(DisplayName = "UAF Float Output")
struct FUAFFloatOutputParameter : public FChooserParameterFloatBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Output")
	FBindableOutputDouble Output;

	virtual bool SetValue(FChooserEvaluationContext& Context, double Value) const override;
	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual bool HasCompileErrors(FText& OutMessage) const override;
};

USTRUCT(DisplayName = "UAF Name Output")
struct FUAFNameOutputParameter : public FChooserParameterNameBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Output")
	FBindableOutputName Output;

	virtual bool SetValue(FChooserEvaluationContext& Context, const FName& Value) const override;
	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual bool HasCompileErrors(FText& OutMessage) const override;
};

USTRUCT(DisplayName = "UAF Enum Output")
struct FUAFEnumOutputParameter : public FChooserParameterEnumBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Output")
	FBindableOutputEnum Output;

	virtual bool SetValue(FChooserEvaluationContext& Context, uint8 Value) const override;
	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual bool HasCompileErrors(FText& OutMessage) const override;
#if WITH_EDITOR
	virtual const UEnum* GetEnum() const override
	{
		return Output.EnumClass;
	}
#endif
};

USTRUCT(DisplayName = "UAF Object Output")
struct FUAFObjectOutputParameter : public FChooserParameterObjectBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Output")
	FBindableOutputObject Output;

	virtual bool SetValue(FChooserEvaluationContext& Context, UObject* Value) const override;
	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual bool HasCompileErrors(FText& OutMessage) const override;
	virtual bool SetValue(FChooserEvaluationContext& Context, const FSoftObjectPath& Value) const override;
};

USTRUCT(DisplayName = "UAF Gameplay Tag Output")
struct FUAFGameplayTagOutputParameter : public FChooserParameterGameplayTagBase
{
	GENERATED_BODY()

	FUAFGameplayTagOutputParameter();

	UPROPERTY(EditAnywhere, Category = "Output")
	FBindableOutputStruct Output;

	virtual bool SetValue(FChooserEvaluationContext& Context, const FGameplayTagContainer& Value) const override;
	virtual void GetDisplayName(FText& OutName) const override;
	virtual void GetContainerName(IHasContextClass* Owner, FText& OutName) const override;
	virtual bool HasCompileErrors(FText& OutMessage) const override;
};
