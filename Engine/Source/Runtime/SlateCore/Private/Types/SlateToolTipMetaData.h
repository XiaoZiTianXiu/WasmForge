// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/IToolTip.h"


/** Metadata that holds the tool tip content for a widget. */
class FSlateToolTipMetaData : public ISlateMetaData
{
public:
	SLATE_METADATA_TYPE(FSlateToolTipMetaData, ISlateMetaData)
	
	TAttribute<TSharedPtr<IToolTip>> ToolTip;
};
