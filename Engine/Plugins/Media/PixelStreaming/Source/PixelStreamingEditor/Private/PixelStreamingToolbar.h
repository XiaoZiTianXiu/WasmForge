// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/UIAction.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "LevelEditor.h"
#include "ToolMenus.h"
#include "IPixelStreamingModule.h"

namespace UE::EditorPixelStreaming
{
	class FPixelStreamingToolbar
	{
	public:
		FPixelStreamingToolbar();
		virtual ~FPixelStreamingToolbar();
		void StartStreaming();
		void StopStreaming();
		static TSharedRef<SWidget> GeneratePixelStreamingMenuContent(TSharedPtr<FUICommandList> InCommandList);
		static FText GetActiveViewportName();
		static const FSlateBrush* GetActiveViewportIcon();

	private:
		void RegisterMenus();
		void RegisterEmbeddedSignallingServerConfig(FMenuBuilder& MenuBuilder);
		void RegisterRemoteSignallingServerConfig(FMenuBuilder& MenuBuilder);
		void RegisterSignallingServerURLs(FMenuBuilder& MenuBuilder);
		void RegisterStreamerControls(FMenuBuilder& MenuBuilder);
		void RegisterVCamControls(FMenuBuilder& MenuBuilder);
		void RegisterCodecConfig(FMenuBuilder& MenuBuilder);

		TSharedPtr<class FUICommandList> PluginCommands;
	};
} // namespace UE::EditorPixelStreaming
