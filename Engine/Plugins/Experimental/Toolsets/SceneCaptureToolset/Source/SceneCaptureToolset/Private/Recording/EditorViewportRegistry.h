// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Misc/Guid.h"
#include "Templates/SharedPointer.h"

class FSceneViewport;
class SEditorViewport;
struct FSceneCaptureEditorViewport;

namespace UE::SceneCaptureToolset::Recording
{
	/** An editor viewport chosen for recording or capture. */
	struct FResolvedEditorViewport
	{
		TSharedPtr<SEditorViewport> Widget;
		/** What the widget presents: for a level viewport playing PIE in place, the game's viewport. */
		TSharedPtr<FSceneViewport> SceneViewport;
		FString DisplayName;
		/** False for a viewport in a background tab or a hidden or minimized window, which presents no frames. */
		bool bIsShown = false;
	};

	/**
	 * Starts following which editor viewport the user last interacted with, by watching Slate focus changes; the
	 * engine records this only for level viewports. Costs one delegate and a weak pointer. StartupModule; game thread.
	 */
	void StartTrackingEditorViewportInteraction();
	void StopTrackingEditorViewportInteraction();

	/** One entry per editor viewport with a live widget and scene viewport, assigning ids as needed. Game thread. */
	TArray<FSceneCaptureEditorViewport> ListEditorViewports();

	/**
	 * ViewportId's viewport when it is valid, otherwise the active level viewport, either of which may be hidden;
	 * bIsShown says. False with OutError, a complete sentence, when ViewportId is unknown or closed or no viewport
	 * exists. Game thread.
	 */
	bool ResolveEditorViewport(const FGuid& ViewportId, FResolvedEditorViewport& OutViewport, FString& OutError);

#if WITH_DEV_AUTOMATION_TESTS
	/** The live widget with ViewportId from ListEditorViewports, or null. */
	TSharedPtr<SEditorViewport> FindEditorViewportForTesting(const FGuid& ViewportId);
#endif
}

#endif // WITH_EDITOR
