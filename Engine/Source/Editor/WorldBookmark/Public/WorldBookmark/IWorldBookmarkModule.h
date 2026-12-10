// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Internationalization/Text.h"
#include "Misc/NotNull.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointerFwd.h"
#include "Textures/SlateIcon.h"
#include "UObject/NameTypes.h"

#define UE_API WORLDBOOKMARK_API

class SWidget;
class UWorldBookmark;

namespace UE::WorldBookmark
{

class UE_INTERNAL IWorldBookmarkModule
{
public:
	virtual ~IWorldBookmarkModule() = default;

	struct FColumnContext
	{
		TNotNull<UWorldBookmark*> WorldBookmark;
	};
	struct FColumnEntry
	{
		/** Id of the column. Should be unique. */
		FName Id;
		/** Default label of the column */
		FText DefaultLabel;
		/** Tooltip of the column */
		FText ToolTipText;
		/** If set, the icon to use instead of the default label. */
		FSlateIcon HeaderIcon;
		/** If set, the width to fix the column, which means it won't be resizable. */
		TOptional<float> FixedWidth;
		/** Delegate to call to create the column content for a row. */
		TDelegate<TSharedRef<SWidget>(const FColumnContext&)> CreateWidget;
	};
	/** Registers a new column to show in the world bookmark's browser. */
	virtual void RegisterColumn(FColumnEntry InColumnEntry) = 0;

	/** Removes a column previously added by RegisterColumn. */
	virtual void UnregisterColumn(FName InColumnId) = 0;
};

UE_INTERNAL UE_API IWorldBookmarkModule* LoadWorldBookmarkModule();
UE_INTERNAL UE_API IWorldBookmarkModule* GetWorldBookmarkModule();

} // UE::WorldBookmark

#undef UE_API
