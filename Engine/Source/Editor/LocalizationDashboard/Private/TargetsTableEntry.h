// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "LocalizationTargetTypes.h"
#include "PropertyHandle.h"

struct FTargetsTableEntry
{
	TSharedPtr<IPropertyHandle> TargetObjectPropertyHandle;
	int32 CultureIndex;

	FTargetsTableEntry()
		: CultureIndex(INDEX_NONE)
	{}

	FTargetsTableEntry(const TSharedPtr<IPropertyHandle>& InTargetObjectPropertyHandle, const int32 InCultureIndex = INDEX_NONE)
		: TargetObjectPropertyHandle(InTargetObjectPropertyHandle)
		, CultureIndex(InCultureIndex)
	{}

	ULocalizationTarget* GetTarget()
	{
		if (TargetObjectPropertyHandle.IsValid() && TargetObjectPropertyHandle->IsValidHandle())
		{
			UObject* Value = nullptr;
			TargetObjectPropertyHandle->GetValue(Value);
			return Cast<ULocalizationTarget>(Value);
		}
		return nullptr;
	}
};