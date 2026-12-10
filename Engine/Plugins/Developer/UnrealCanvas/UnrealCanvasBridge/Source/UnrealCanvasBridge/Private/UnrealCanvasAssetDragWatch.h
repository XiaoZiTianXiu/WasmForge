// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IModelContextProtocolTool.h"
#include "UnrealCanvasToolList.h"

/**
 * Hands a drag of assets from this editor to Unreal Canvas App, which a Slate drag cannot drop on: the App's window
 * belongs to another process. The App's page asks with its process id and the asset classes it takes, and the call is
 * held until the user lets go of a drag of assets over a window of that process, or until a while passes with none; the
 * page then asks again. While such a drag is over the App, its label says whether the App takes the assets; a drop
 * brings the App's window to the front, where it runs at full rate.
 *
 * Request: {pid, classes: [class paths, "/Script/Engine.StaticMesh"], after: the seq of the last answer read; at
 * first the current time in milliseconds since 1970, which seqs count from, or -1, for drops from then on}.
 * Answers {seq, drops: [{x, y, assets: [{objectPath, classPath, name}]}]}, x and y in desktop pixels. A drop stays in
 * the answers until a call's `after` reaches its seq, so one whose answer was lost comes again.
 */
class FUnrealCanvasWatchAssetDragsTool : public IModelContextProtocolTool
{
public:
	virtual FString GetName() const override
	{
		return TEXT("WatchAssetDrags");
	}
	virtual FString GetDescription() const override;
	virtual TSharedPtr<FJsonObject> GetInputJsonSchema() const override;
	virtual void RunAsync(const FModelContextProtocolToolRequestId& RequestId, const TSharedPtr<FJsonObject>& Params, const FResultCallback& OnComplete) override;
	virtual void CancelAsync(const FModelContextProtocolToolRequestId& RequestId) override;
};

namespace UE::UnrealCanvasBridge
{
	/** A drag from the Content Browser starts in a level editor, so a level editor offers it. */
	void AddAssetDragWatchTools(FUnrealCanvasToolList& OutTools);

	/** Stops watching and lets go of every held call: before the module unloads, while Slate is still up. */
	void ShutdownAssetDragWatch();
}
