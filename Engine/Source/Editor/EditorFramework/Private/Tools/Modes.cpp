// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/Modes.h"

#include "Containers/UnrealString.h"
#include "UObject/UnrealNames.h"

FEditorModeInfo::FEditorModeInfo()
	: ID(NAME_None)
	, PriorityOrder(MAX_int32)
	, Visibility(false)
{
}

FEditorModeInfo::FEditorModeInfo(
	FEditorModeID InID,
	FText InName,
	FSlateIcon InIconBrush,
	TAttribute<bool> InVisibility,
	int32 InPriorityOrder
	)
	: ID(InID)
	, ToolbarCustomizationName(*(InID.ToString() + TEXT("Toolbar")))
	, Name(InName)
	, IconBrush(InIconBrush)
	, PriorityOrder(InPriorityOrder)
	, Visibility(InVisibility)
{
}

bool FEditorModeInfo::IsVisible() const
{
	return Visibility.Get(false);
}