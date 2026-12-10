// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "EaseCurveTangents.h"
#include "Templates/SharedPointer.h"
#include "UObject/Class.h"
#include "UObject/TextProperty.h"
#include "EaseCurvePreset.generated.h"

/** Store category and name as a handle to pass around for preset identification */
struct FEaseCurvePresetHandle
{
	FEaseCurvePresetHandle() {}
	FEaseCurvePresetHandle(const FText& InCategory, const FText& InName)
		: Category(InCategory), Name(InName)
	{
		ensureMsgf(Category.IsEmpty() == false, TEXT("Category cannot be empty"));
		ensureMsgf(Name.IsEmpty() == false, TEXT("Name cannot be empty"));
	}

	FORCEINLINE bool operator==(const FEaseCurvePresetHandle& InRhs) const
	{
		return Name.EqualToCaseIgnored(InRhs.Name) && Category.EqualToCaseIgnored(InRhs.Category);
	}

	FText Category;
	FText Name;
};

/** A named ease in a preset library, identified by its category and name compared without regard to case */
USTRUCT(meta = (PythonType))
struct FEaseCurvePreset
{
	GENERATED_BODY()

	FEaseCurvePreset() {}
	FEaseCurvePreset(const FText& InCategory, const FText& InName, const FEaseCurveTangents& InTangents)
		: Category(InCategory), Name(InName), Tangents(InTangents)
	{}
	FEaseCurvePreset(const FEaseCurvePresetHandle& InHandle, const FEaseCurveTangents& InTangents)
		: Category(InHandle.Category), Name(InHandle.Name), Tangents(InTangents)
	{}

	FORCEINLINE bool operator==(const FEaseCurvePresetHandle& InRhs) const
	{
		return GetHandle() == InRhs;
	}
	FORCEINLINE bool operator==(const FEaseCurvePreset& InRhs) const
	{
		return GetHandle() == InRhs.GetHandle();
	}

	FORCEINLINE bool operator<(const FEaseCurvePreset& InRhs) const
	{
		// Order from soft to hard based on curve length
		return Category.CompareToCaseIgnored(InRhs.Category) < 0
			&& Name.CompareToCaseIgnored(InRhs.Name) < 0
			&& Tangents.CalculateCurveLength() < InRhs.Tangents.CalculateCurveLength();
	}

	/** @return True when InOther holds the same category, name and tangents, the fields compared as the property system compares
	 * them, so a write from Python that changes only the tangents or the case of a name is seen as a change. The equality
	 * operators stay the library's lookup by name alone. */
	FORCEINLINE bool Identical(const FEaseCurvePreset* const InOther, const uint32 InPortFlags) const
	{
		return FTextProperty::Identical_Implementation(Category, InOther->Category, InPortFlags)
			&& FTextProperty::Identical_Implementation(Name, InOther->Name, InPortFlags)
			&& Tangents == InOther->Tangents;
	}

	FEaseCurvePresetHandle GetHandle() const
	{
		return FEaseCurvePresetHandle(Category, Name);
	}

	UPROPERTY(Config, EditAnywhere, Category = "EaseCurvePreset")
	FText Category;

	UPROPERTY(Config, EditAnywhere, Category = "EaseCurvePreset")
	FText Name;

	UPROPERTY(Config, EditAnywhere, Category = "EaseCurvePreset")
	FEaseCurveTangents Tangents;
};

/** Compared field by field through Identical, so Python and the property system see value equality */
template <>
struct TStructOpsTypeTraits<FEaseCurvePreset> : public TStructOpsTypeTraitsBase2<FEaseCurvePreset>
{
	enum
	{
		WithIdentical = true
	};
};
