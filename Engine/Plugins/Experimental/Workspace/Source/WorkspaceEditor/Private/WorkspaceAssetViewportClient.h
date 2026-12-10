// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AdvancedPreviewScene.h"
#include "EditorViewportClient.h"

namespace UE::Workspace
{
	class FWorkspaceAssetViewportClient : public FEditorViewportClient
	{
	public:
		FWorkspaceAssetViewportClient(FEditorModeTools* InModeTools, const TSharedPtr<FAdvancedPreviewScene>& InPreviewScene)
			: FEditorViewportClient(InModeTools, InPreviewScene.Get())
			, AdvancedPreviewScene(InPreviewScene)
		{
		}
		
		// FEditorViewportClient interface
		virtual void Tick(float DeltaTime) override;
		
		TSharedPtr<FAdvancedPreviewScene> AdvancedPreviewScene = nullptr;
	};
}