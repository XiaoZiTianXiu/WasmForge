// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/Delegate.h"
#include "Misc/Optional.h"

/**
 * An asset editor opened into a window of its own in an offscreen editor (-RenderOffscreen),
 * streamed to a client with the popups over it, and driven by the client's mouse and keyboard.
 *
 * MCP: OpenAssetEditorInCard, ResizeSharedWindow, CloseSharedWindow, ListSharedWindows (UnrealCanvasWindowShareTools.h).
 * Console:
 *   UnrealCanvas.WindowShare.Open <AssetPath> <Width> <Height> [DpiScale]   opens the asset's editor in a new shared window
 *   UnrealCanvas.WindowShare.Resize <ShareId> <Width> <Height> [DpiScale]   resizes a share (0: the newest)
 *   UnrealCanvas.WindowShare.Close [ShareId|all]                closes a share (the newest by default)
 *   UnrealCanvas.WindowShare.Status                              logs the stream port and the shares
 *   UnrealCanvas.WindowShare.Shot <ShareId> <File.png>           writes the share's next frame (0: the newest share)
 *   UnrealCanvas.WindowShare.ShotGpu <ShareId> <File.png>        writes the share's next GPU composite
 *
 * The window is routed with a proxy tab manager set only for the open call, placed in a part of the null
 * application's virtual desktop no other window uses, and captured from its back buffer (FUnrealCanvasWindowCapture).
 * Frames and input go over FUnrealCanvasWindowStreamer's port, which the editor registry entry carries as
 * windowSharePort once the first share opens. While a client asks for it, a share is also composited on the GPU and
 * published as a SharedMemoryMedia texture named UnrealCanvasWindow.<pid>.<salt>.<windowId>, which the frames name.
 */
namespace UE::UnrealCanvasBridge::WindowShare
{
	struct FShareInfo
	{
		/** The stream's window id. */
		uint32 WindowId = 0;
		/** The asset's object path, e.g. /Game/Folder/Asset.Asset. */
		FString AssetPath;
		/** What the editor's tab shows: the asset's name. */
		FString Title;
		/** The window's size in pixels, which is the frames' size. */
		int32 Width = 0;
		int32 Height = 0;
		/** Pixels per layout unit of the UI inside. */
		float DpiScale = 1.0f;
	};

	/** Opens AssetPath's editor in a shared window of Width x Height pixels, its UI scaled by DpiScale. An asset that
	 *  is shared already keeps its window, resized to the request. False with a sentence for a user in OutError. */
	bool OpenShare(const FString& AssetPath, int32 Width, int32 Height, float DpiScale, FShareInfo& OutShare, FString& OutError);

	/** Resizes a share's window, and rescales its UI when DpiScale is set. False with a sentence for a user in OutError. */
	bool ResizeShare(uint32 WindowId, int32 Width, int32 Height, TOptional<float> DpiScale, FShareInfo& OutShare, FString& OutError);

	/** Closes a share and its asset editor; false when no share has that id, or when bOutKept: the editor asks about
	 *  changes before it closes (the Material Editor's not applied yet), so it and its window stay open, and opening
	 *  the asset in a card again shows them. bOutUnsaved: the asset had changes not saved, which stay in memory
	 *  (opening it again shows them). */
	bool CloseShare(uint32 WindowId, bool& bOutUnsaved, bool& bOutKept);

	TArray<FShareInfo> ListShares();

	/** The window stream's port, 0 while it is not running. */
	int32 GetStreamPort();

	/** Broadcast on the game thread when the stream starts or stops, so the editor registry can be rewritten. */
	FSimpleMulticastDelegate& OnStreamPortChanged();
}
