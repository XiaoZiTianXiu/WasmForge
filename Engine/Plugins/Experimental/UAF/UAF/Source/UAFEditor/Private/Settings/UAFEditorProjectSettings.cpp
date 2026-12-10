// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFEditorProjectSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFEditorProjectSettings)

UUAFEditorProjectSettings::UUAFEditorProjectSettings()
{
	UAFBrowserCategoryConfiguration = "/UAFAnimGraph/Internal/TABC_UAFBrowserDefaultConfig.TABC_UAFBrowserDefaultConfig";

	// Float<->double is a benign precision-only coercion; suppress its warning by default (config can override).
	CoercionWarningExclusions.Add({ EPropertyBagPropertyType::Float, EPropertyBagPropertyType::Double, true });
}

bool UUAFEditorProjectSettings::IsCoercionWarningExcluded(EPropertyBagPropertyType InTargetType, EPropertyBagPropertyType InSourceType) const
{
	for (const FUAFCoercionWarningExclusion& Exclusion : CoercionWarningExclusions)
	{
		const bool bForward = Exclusion.SourceType == InSourceType && Exclusion.TargetType == InTargetType;
		const bool bReverse = Exclusion.bBidirectional && Exclusion.SourceType == InTargetType && Exclusion.TargetType == InSourceType;
		if (bForward || bReverse)
		{
			return true;
		}
	}

	return false;
}
