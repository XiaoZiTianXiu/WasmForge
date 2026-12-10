// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetTypeActions_SequencerPlaylist.h"

#include "SequencerPlaylist.h"
#include "SequencerPlaylistsModule.h"



UClass* FAssetTypeActions_SequencerPlaylist::GetSupportedClass() const
{
	return USequencerPlaylist::StaticClass();
}

void FAssetTypeActions_SequencerPlaylist::OpenAssetEditor(const TArray<UObject*>& InObjects, TSharedPtr<class IToolkitHost> InEditWithinLevelEditor /* = TSharedPtr<IToolkitHost>() */)
{
	for (UObject* PlaylistObj : InObjects)
	{
		if (USequencerPlaylist* Playlist = Cast<USequencerPlaylist>(PlaylistObj))
		{
			FSequencerPlaylistsModule& Module = static_cast<FSequencerPlaylistsModule&>(FSequencerPlaylistsModule::Get());
			Module.SpawnEditorForPlaylist(Playlist);
		}
	}
}
