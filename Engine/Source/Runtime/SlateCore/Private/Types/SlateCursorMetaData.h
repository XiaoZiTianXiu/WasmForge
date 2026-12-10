// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GenericPlatform/ICursor.h"
#include "Misc/Attribute.h"
#include "Types/ISlateMetaData.h"
#include "Widgets/IToolTip.h"


/** Metadata that holds the cursor content for a widget. */
class FSlateCursorMetaData : public ISlateMetaData
{
public:
	SLATE_METADATA_TYPE(FSlateCursorMetaData, ISlateMetaData)
	
	/** The cursor to show when the mouse is hovering over this widget. */
	TAttribute<TOptional<EMouseCursor::Type>> Cursor;
};
