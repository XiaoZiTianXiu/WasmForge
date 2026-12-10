// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFEditorUserSettings.h"

#include "EdGraphSchema_K2.h"
#include "Param/ParamType.h"
#include "UncookedOnlyUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFEditorUserSettings)

UUAFEditorUserSettings::UUAFEditorUserSettings()
{
	// Initialize hidden columns. Asset browser doesn't support an allow-list  
	// since the columns that asset(s) may have aren't known ahead of time.
	UAFBrowserHiddenColumns =
	{
		"ItemDiskSize",
		"bUseNormalizedRootMotionScale",
		"Compressed Size (KB)",
		"ImportFileFramerate",
		"ImportResampleFramerate",
		"Interpolation",
		"Number of Frames",
		"Number of Keys",
		"NumberOfSampledKeys",
		"ParentAsset",
		"PreviewSkeletalMesh",
		"RetargetSource",
		"RetargetSourceAsset",
		"Skeleton",
		"Target Frame Rate",
		"Class"
	};
}

FSlateColor UUAFEditorUserSettings::GetCoercionGlyphColor(const FAnimNextParamType& InSourceType) const
{
	if (bColorCoercionBySourceType && InSourceType.IsValid())
	{
		const FEdGraphPinType SourcePinType = UE::UAF::UncookedOnly::FUtils::GetPinTypeFromParamType(InSourceType);
		return GetDefault<UEdGraphSchema_K2>()->GetPinTypeColor(SourcePinType);
	}
	
	return FSlateColor::UseForeground();
}
