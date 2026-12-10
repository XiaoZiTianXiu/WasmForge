// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tools/BaseAssetToolkit.h"

class UMultiUserReplicationSessionPreset;
struct FConcertObjectReplicationMap;

namespace UE::MultiUserReplicationEditor
{
	class SReplicationStreamEditor;

	class FReplicationSessionPresetEditorToolkit : public FBaseAssetToolkit
	{
	public:
		
		static const FName ContentTabId;

		FReplicationSessionPresetEditorToolkit(UAssetEditor* InOwningAssetEditor);

		//~ Begin FAssetEditorToolkit Interface
		virtual void CreateWidgets();
		virtual void SetEditingObject(UObject* InObject) override;
		virtual void RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
		virtual void UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager) override;
		virtual FName GetToolkitFName() const override { return TEXT("ReplicationStreamEditorToolkit"); }
		//~ End FAssetEditorToolkit Interface

	private:

		/** Root widget editing the asset */
		TSharedPtr<SReplicationStreamEditor> RootWidget;
		
		UMultiUserReplicationSessionPreset* GetEditedStreamAsset() const;
		
		TSharedRef<SDockTab> SpawnTab_Content(const FSpawnTabArgs& SpawnTabArgs);
	};
}

