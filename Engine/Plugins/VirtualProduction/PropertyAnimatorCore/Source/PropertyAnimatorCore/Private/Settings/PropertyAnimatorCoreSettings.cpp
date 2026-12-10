// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Settings/PropertyAnimatorCoreSettings.h"

#include "Subsystems/PropertyAnimatorCoreSubsystem.h"

UPropertyAnimatorCoreSettings* UPropertyAnimatorCoreSettings::Get()
{
	return GetMutableDefault<UPropertyAnimatorCoreSettings>();
}

UPropertyAnimatorCoreSettings::UPropertyAnimatorCoreSettings()
{
	CategoryName = TEXT("Motion Design");
	SectionName = TEXT("Property Animator Core");

	if (const UPropertyAnimatorCoreSubsystem* AnimatorSubsystem = UPropertyAnimatorCoreSubsystem::Get())
	{
		// Apply default time source
		const TArray<FName> TimeSourceNames = AnimatorSubsystem->GetTimeSourceNames();
		DefaultTimeSourceName = !TimeSourceNames.IsEmpty() ? TimeSourceNames[0] : NAME_None;
	}
}

FName UPropertyAnimatorCoreSettings::GetDefaultTimeSourceName() const
{
	const TArray<FName> TimeSources = GetTimeSourceNames();

	if (TimeSources.Contains(DefaultTimeSourceName))
	{
		return DefaultTimeSourceName;
	}

	return !TimeSources.IsEmpty() ? TimeSources[0] : NAME_None;
}

TArray<FName> UPropertyAnimatorCoreSettings::GetTimeSourceNames() const
{
	TArray<FName> TimeSourceNames;

	if (const UPropertyAnimatorCoreSubsystem* AnimatorSubsystem = UPropertyAnimatorCoreSubsystem::Get())
	{
		TimeSourceNames = AnimatorSubsystem->GetTimeSourceNames();
	}

	return TimeSourceNames;
}

