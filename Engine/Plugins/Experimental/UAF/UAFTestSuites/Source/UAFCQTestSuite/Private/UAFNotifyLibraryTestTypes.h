// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BindableValue/UAFBindableTypes.h"
#include "Containers/Array.h"
#include "Notify/UAFAnimNotify.h"
#include "UAFNotifyLibraryTestTypes.generated.h"

// Nested settings block, mirroring how warp notifies group their bindables in a struct.
USTRUCT()
struct FUAFNotifyLibraryTestSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Test")
	FBindableTransform TargetTransform;

	UPROPERTY(EditAnywhere, Category="Test")
	FBindableBool Disable;
};

// Notify-state carrying bindables at the top level, inside a nested struct, and inside an array.
UCLASS()
class UUAFNotifyLibraryTestNotifyState : public UUAFAnimNotifyState
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Test")
	FBindableTransform AlignTransform;

	UPROPERTY(EditAnywhere, Category="Test")
	FUAFNotifyLibraryTestSettings Settings;

	UPROPERTY(EditAnywhere, Category="Test")
	TArray<FBindableFloat> Weights;
};

// Subclass with no bindables of its own, used to exercise the class filter.
UCLASS()
class UUAFNotifyLibraryTestDerivedNotifyState : public UUAFNotifyLibraryTestNotifyState
{
	GENERATED_BODY()
};

// Unrelated notify-state with its own bindable, used to confirm the class filter excludes it.
UCLASS()
class UUAFNotifyLibraryTestOtherNotifyState : public UUAFAnimNotifyState
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="Test")
	FBindableTransform OtherTransform;
};
