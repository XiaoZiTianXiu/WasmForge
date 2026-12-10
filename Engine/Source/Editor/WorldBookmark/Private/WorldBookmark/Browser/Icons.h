// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Templates/SharedPointer.h"
#include "Textures/SlateIcon.h"

class SWidget;

namespace UE::WorldBookmark::Browser
{
	FSlateIcon GetFavoriteWorldBookmarkIcon(bool bIsFavorite);
	FSlateIcon GetRecentlyUsedWorldBookmarkIcon();
	FSlateIcon GetFolderIcon(bool bIsExpanded);
	FSlateIcon GetWorldBookmarkIcon();
	TSharedRef<SWidget> CreateIconWidget(const FSlateIcon& SlateIcon, const FText& ToolTip = FText());
}