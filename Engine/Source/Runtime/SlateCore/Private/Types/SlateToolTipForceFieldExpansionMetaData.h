// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Layout/SlateRect.h"
#include "Misc/Attribute.h"
#include "Misc/Optional.h"
#include "Types/ISlateMetaData.h"

/** 
* Metadata that holds the tool tip force field expansion for a widget 
* Used to extend tooltip repel zone
*/
class FSlateToolTipForceFieldExpansionMetaData : public ISlateMetaData
{
public:
	SLATE_METADATA_TYPE(FSlateToolTipForceFieldExpansionMetaData, ISlateMetaData)

	TAttribute<TOptional<FSlateRect>> Attribute;
};
