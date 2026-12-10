// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVMViewModelBase.h"
#include "UObject/SoftObjectPtr.h"
#include "MVVMTestFixtures.generated.h"

class UTexture2D;

UENUM()
enum class EMVVMTestConversionMode : uint8
{
	First,
	Second,
};

/**
 * Minimal ViewModel for use as a custom parent class in CreateViewModel tests.
 * Lets tests verify that CreateViewModel respects a non-default parent class
 * without depending on any game-specific Blueprint assets.
 */
UCLASS(Transient, Hidden)
class UMVVMTestBaseViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()
};

/**
 * ViewModel exposing one plain (non-notify) property, one notify-capable property, and one
 * genuinely write-only property, for testing MVVM bindable-field enumeration
 * (UMVVMToolset::ListClassBindableFields / ListPropertyPathBindableFields).
 */
UCLASS(Transient, Hidden)
class UMVVMTestBindableFieldsViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	/** Plain, non-notify, readable+writable field. */
	UPROPERTY(BlueprintReadWrite, Category = "Test")
	float PlainFloat = 0.f;

	/** Notify-capable, readable+writable field. */
	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "Test")
	FText NotifyText;

	/** Genuinely write-only field: a setter-only UFUNCTION with no paired getter. */
	UFUNCTION(BlueprintCallable, Category = "Test")
	void SetWriteOnlyBool(bool bNewValue)
	{
		bWriteOnlyBoolValue = bNewValue;
	}

protected:
	/** Native protected field. */
	UPROPERTY(BlueprintReadWrite, Category = "Test")
	float ProtectedFloat = 0.f;

private:
	bool bWriteOnlyBoolValue = false;

	/** Native private field. */
	UPROPERTY(BlueprintReadWrite, Category = "Test", meta = (AllowPrivateAccess = "true"))
	float PrivateFloat = 0.f;
};

/**
 * ViewModel exposing an array of item ViewModels, for binding the items of a Viewmodel Extension
 * (UMVVMToolset::AddPanelViewModelExtension) to <Panel>_Viewmodel_Extension.BP_SetItems.
 */
UCLASS(Transient, Hidden)
class UMVVMTestItemsViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	/** One entry widget per item. */
	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "Test")
	TArray<TObjectPtr<UMVVMTestBaseViewModel>> Items;
};

/**
 * ViewModel exposing binding sources whose type a conversion function's input accepts only in part, for testing which named
 * conversion functions CreateViewBinding takes for a setter destination.
 */
UCLASS(Transient, Hidden)
class UMVVMTestConversionSourcesViewModel : public UMVVMViewModelBase
{
	GENERATED_BODY()

public:
	/** An array whose element type matches a node's int input, which the graph can't connect it to. */
	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "Test")
	TArray<int32> Numbers;

	/** An object of a class derived from the UObject input of Conv_ObjectToText. */
	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "Test")
	TObjectPtr<UTexture2D> Icon;

	/** The input of K2Node_LoadAssets, whose array result can't feed a setter of one object. */
	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "Test")
	TArray<TSoftObjectPtr<UObject>> SoftObjects;

	/** An enum class, which no one-input conversion function takes but K2Node_GenericToText converts to text. */
	UPROPERTY(BlueprintReadWrite, FieldNotify, Category = "Test")
	EMVVMTestConversionMode Mode = EMVVMTestConversionMode::First;
};
