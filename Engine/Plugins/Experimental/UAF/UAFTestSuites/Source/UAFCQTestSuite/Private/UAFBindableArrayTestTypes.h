// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"
#include "Module/AnimNextModule.h"

#include "UAFBindableArrayTestTypes.generated.h"

// Container element holding an object pointer next to plain values.
USTRUCT(meta = (Hidden))
struct FUAFContainerElementStruct
{
	GENERATED_BODY()

	UPROPERTY()
	FName Label;

	UPROPERTY()
	TObjectPtr<UObject> Target;

	UPROPERTY()
	float Weight = 0.f;

	bool operator==(const FUAFContainerElementStruct& Other) const
	{
		return Label == Other.Label && Target == Other.Target && Weight == Other.Weight;
	}
};

// Two owners of the same container member declared as different types, as when a node changes its Make<> type. Data saved
// from one and loaded into the other shows which type wins.
USTRUCT(meta = (Hidden))
struct FUAFFloatContainerOwner
{
	GENERATED_BODY()

	UPROPERTY()
	FBindableContainer Values = FBindableContainer::Make<TArray<float>>();
};

USTRUCT(meta = (Hidden))
struct FUAFDoubleContainerOwner
{
	GENERATED_BODY()

	UPROPERTY()
	FBindableContainer Values = FBindableContainer::Make<TArray<double>>();
};

// Container element that holds a bindable of its own, so element text carries its own __Binding.
USTRUCT(meta = (Hidden))
struct FUAFBindableElementStruct
{
	GENERATED_BODY()

	UPROPERTY()
	FBindableFloat Weight;
};

// Sub-property source for container tests: array members plus a scalar object member that must never be
// copied over an array target.
USTRUCT(meta = (Hidden))
struct FUAFArrayBindingSourceStruct
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<float> Floats;

	UPROPERTY()
	TObjectPtr<UObject> SingleObject;

	UPROPERTY()
	TArray<TObjectPtr<UObject>> Objects;

	UPROPERTY()
	TArray<FUAFContainerElementStruct> Elements;
};

// Larger than its base, so a binding that copies it into its base at full size would write past the end.
USTRUCT(meta = (Hidden))
struct FUAFDerivedArrayBindingSourceStruct : public FUAFArrayBindingSourceStruct
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<float> ExtraFloats;
};

// One member per conversion case, so a sub-property binding can read the same value a variable or a function holds.
USTRUCT(meta = (Hidden))
struct FUAFConversionSourceStruct
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Int32 = 0;

	UPROPERTY()
	int64 Int64 = 0;

	UPROPERTY()
	float Float = 0.f;

	UPROPERTY()
	double Double = 0.0;

	UPROPERTY()
	bool Bool = false;

	UPROPERTY()
	TArray<float> Floats;

	UPROPERTY()
	TArray<double> Doubles;

	UPROPERTY()
	TObjectPtr<UUAFSystem> System;

	UPROPERTY()
	TArray<TObjectPtr<UUAFSystem>> Systems;

	UPROPERTY()
	TArray<TObjectPtr<UObject>> Objects;

	UPROPERTY()
	FUAFDerivedArrayBindingSourceStruct DerivedStruct;
};

// Counts its live instances, so a test can tell when a value is constructed over without being destroyed first.
USTRUCT(meta = (Hidden))
struct FUAFLiveCountTestStruct
{
	GENERATED_BODY()

	FUAFLiveCountTestStruct()
	{
		++NumLive;
	}

	FUAFLiveCountTestStruct(const FUAFLiveCountTestStruct& Other)
		: Value(Other.Value)
	{
		++NumLive;
	}

	FUAFLiveCountTestStruct& operator=(const FUAFLiveCountTestStruct& Other) = default;

	~FUAFLiveCountTestStruct()
	{
		--NumLive;
	}

	UPROPERTY()
	int32 Value = 0;

	static inline int32 NumLive = 0;
};

// Property layouts saved before containers existed. Serialized with tagged properties and loaded into
// FUAFBindableArrayLayoutStruct, whose same-named members are containers.
USTRUCT(meta = (Hidden))
struct FUAFLegacyArrayLayoutStruct
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<TObjectPtr<UObject>> Databases;

	UPROPERTY()
	TArray<FBindableObject> BindableDatabases;

	UPROPERTY()
	TArray<float> Floats;

	UPROPERTY()
	TArray<FUAFContainerElementStruct> Elements;
};

USTRUCT(meta = (Hidden))
struct FUAFBindableArrayLayoutStruct
{
	GENERATED_BODY()

	UPROPERTY()
	FBindableContainer Databases = FBindableContainer::Make<TArray<TObjectPtr<UObject>>>();

	UPROPERTY()
	FBindableContainer BindableDatabases = FBindableContainer::Make<TArray<TObjectPtr<UObject>>>();

	UPROPERTY()
	FBindableContainer Floats = FBindableContainer::Make<TArray<float>>();

	UPROPERTY()
	FBindableContainer Elements = FBindableContainer::Make<TArray<FUAFContainerElementStruct>>();
};
