// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Types/ISlateMetaData.h"

struct FSlateIMWidgetActivationMetadata : ISlateMetaData
{
	SLATE_METADATA_TYPE(FSlateIMWidgetActivationMetadata, ISlateMetaData);

	FSlateIMWidgetActivationMetadata(const FName& RootName, int32 ContainerIndex, int32 WidgetIndex)
		: RootName(RootName)
		, ContainerIndex(ContainerIndex)
		, WidgetIndex(WidgetIndex)	
	{}
	
	FName RootName = NAME_None;
	int32 ContainerIndex = INDEX_NONE;
	int32 WidgetIndex = INDEX_NONE;
};