// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Settings/MetaHumanCalibrationGeneratorSettings.h"

#include "Framework/Docking/TabManager.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/NamePermissionList.h"
#include "UObject/UnrealType.h"

namespace UE::MetaHuman::Private
{

/** Returns why the number at InValue breaks InRangeProperty's ClampMin/ClampMax, or an empty string if it doesn't. */
static FString CheckClampRange(const FProperty& InRangeProperty, const FString& InName, const FNumericProperty& InNumericProperty, const void* InValue)
{
	static const FName ClampMinKey = TEXT("ClampMin");
	static const FName ClampMaxKey = TEXT("ClampMax");

	const bool bHasMin = InRangeProperty.HasMetaData(ClampMinKey);
	const bool bHasMax = InRangeProperty.HasMetaData(ClampMaxKey);
	if (!bHasMin && !bHasMax)
	{
		return FString();
	}

	const FString& MinText = InRangeProperty.GetMetaData(ClampMinKey);
	const FString& MaxText = InRangeProperty.GetMetaData(ClampMaxKey);

	const double Value = InNumericProperty.IsInteger()
		? static_cast<double>(InNumericProperty.GetSignedIntPropertyValue(InValue))
		: InNumericProperty.GetFloatingPointPropertyValue(InValue);

	// NaN fails no comparison, so a value that isn't a finite number is out of range by definition.
	const bool bNotFinite = !FMath::IsFinite(Value);
	const bool bBelowMin = bHasMin && Value < FCString::Atod(*MinText);
	const bool bAboveMax = bHasMax && Value > FCString::Atod(*MaxText);
	if (!bNotFinite && !bBelowMin && !bAboveMax)
	{
		return FString();
	}

	const FString ValueText = InNumericProperty.GetNumericPropertyValueToString(InValue);
	if (bHasMin && bHasMax)
	{
		return FString::Printf(TEXT("%s must be %s to %s, not %s"), *InName, *MinText, *MaxText, *ValueText);
	}

	return bHasMin
		? FString::Printf(TEXT("%s must be at least %s, not %s"), *InName, *MinText, *ValueText)
		: FString::Printf(TEXT("%s must be at most %s, not %s"), *InName, *MaxText, *ValueText);
}

}

UMetaHumanCalibrationGeneratorSettings* UMetaHumanCalibrationGeneratorSettings::GetMetaHumanCalibrationGeneratorSettings()
{
	return GetMutableDefault<UMetaHumanCalibrationGeneratorSettings>();
}

void UMetaHumanCalibrationGeneratorSettings::SaveSettings()
{
	using namespace UE::MetaHuman::Private;

	const auto Raise = [](const FString& InReason)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("SaveSettings: %s"), *InReason));
	};

	// Saving is something the Project Settings tab does, so a script can't save where that tab is hidden (UEFN).
	if (!FGlobalTabmanager::Get()->GetTabPermissionList()->PassesFilter(FName(TEXT("ProjectSettings"))))
	{
		Raise(TEXT("Project Settings aren't available in this editor"));
		return;
	}

	const FString Error = FindOutOfRangeSetting();
	if (!Error.IsEmpty())
	{
		Raise(Error);
		return;
	}

	SaveConfig();
}

FString UMetaHumanCalibrationGeneratorSettings::FindOutOfRangeSetting(TConstArrayView<FName> InPropertyNames) const
{
	using namespace UE::MetaHuman::Private;

	// The ranges are the ones Project Settings clamps to, read from each property's ClampMin/ClampMax.
	for (TFieldIterator<FProperty> It(GetClass()); It; ++It)
	{
		const FProperty* Property = *It;
		if (!Property->HasAllPropertyFlags(CPF_Config | CPF_Edit))
		{
			continue;
		}

		if (!InPropertyNames.IsEmpty() && !InPropertyNames.Contains(Property->GetFName()))
		{
			continue;
		}

		const FString Name = Property->GetDisplayNameText().ToString();
		FString Error;

		if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(Property))
		{
			Error = CheckClampRange(*Property, Name, *NumericProperty, Property->ContainerPtrToValuePtr<void>(this));
		}
		else if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			// A struct property's clamp applies to each of its numbers, e.g. both X and Y of a coverage map.
			const void* StructValue = StructProperty->ContainerPtrToValuePtr<void>(this);
			for (TFieldIterator<FNumericProperty> MemberIt(StructProperty->Struct); MemberIt && Error.IsEmpty(); ++MemberIt)
			{
				Error = CheckClampRange(*Property, Name + TEXT(" ") + MemberIt->GetName(), **MemberIt, MemberIt->ContainerPtrToValuePtr<void>(StructValue));
			}
		}

		if (!Error.IsEmpty())
		{
			return Error;
		}
	}

	return FString();
}
