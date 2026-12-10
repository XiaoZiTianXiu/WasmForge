// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SMediaPlateEditorPlaylist.h"
#include "MediaPlateComponent.h"
#include "MediaPlaylist.h"

#define LOCTEXT_NAMESPACE "SMediaPlateEditorPlaylist"

void SMediaPlateEditorPlaylist::Construct(const FArguments& InArgs, UMediaPlateComponent& InMediaPlate, const TSharedRef<ISlateStyle>& InStyle)
{
	MediaPlate = &InMediaPlate;

	SMediaPlaylistEditorTracks::Construct(SMediaPlaylistEditorTracks::FArguments(), MediaPlate->GetMediaPlaylist(), InStyle);
}

void SMediaPlateEditorPlaylist::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	// Call parent.
	SMediaPlaylistEditorTracks::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	if (MediaPlate != nullptr)
	{
		// Did the playlist change?
		UMediaPlaylist* MediaPlaylist = MediaPlaylistPtr.Get();
		if (MediaPlaylist != MediaPlate->GetMediaPlaylist())
		{
			// Refresh.
			MediaPlaylistPtr = MediaPlate->GetMediaPlaylist();
			RefreshPlaylist();
		}
	}
}

#undef LOCTEXT_NAMESPACE
