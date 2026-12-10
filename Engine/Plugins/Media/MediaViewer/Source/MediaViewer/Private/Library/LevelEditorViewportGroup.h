// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Library/MediaViewerLibraryDynamicGroup.h"

namespace UE::MediaViewer::Private
{

/**
 * A group that generates entries based on available level editor viewports.
 */
struct FLevelEditorViewportGroup : public FMediaViewerLibraryDynamicGroup
{
	FLevelEditorViewportGroup(const TSharedRef<IMediaViewerLibrary>& InLibrary);
	FLevelEditorViewportGroup(const TSharedRef<IMediaViewerLibrary>& InLibrary, const FGuid& InId);

	virtual ~FLevelEditorViewportGroup() override = default;

protected:
	static TArray<TSharedRef<FMediaViewerLibraryItem>> GetLevelEditorViewportItems();
};

} // UE::MediaViewer::Private
