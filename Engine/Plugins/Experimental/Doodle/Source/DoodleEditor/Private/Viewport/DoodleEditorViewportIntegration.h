// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/IDelegateInstance.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtrTemplates.h"

class FName;
class SEditorViewport;
class UUnrealEdViewportToolbarContext;
struct FToolMenuContext;

namespace UE::Doodle
{

class SEditorOverlay;
struct FToggleOverlayButtonArgs;

/** Adds the ability for the doodle editor overlay to be summoned in the editor viewport */
class FEditorViewportIntegration : public TSharedFromThis<FEditorViewportIntegration>
{
	/** Struct describing an active overlay and the viewport it lives in */
	struct FActiveOverlay
	{
		/** Viewport the overlay lives in */
		TWeakPtr<SEditorViewport> ViewportWeak;
		/** Overlay widget that is added */
		TWeakPtr<SEditorOverlay> OverlayWeak;
	};

public:
	/** Starts adding the open doodle canvas entry to every viewport toolbar that is not disallowed, as they get generated */
	void Register();

	/** Stops extending viewport toolbars and removes the open doodle canvas entry from the toolbars extended so far */
	void Unregister();

	/** Close all active overlays */
	void CloseAllActiveOverlays();

	/** Finds the overlay associated with a viewport, if any. */
	TSharedPtr<SEditorOverlay> FindOverlay(TSharedPtr<const SEditorViewport> InEditorViewport) const;

	/** Opens the doodle overlay in the given viewport. Returns the already open overlay, if any */
	TSharedPtr<SEditorOverlay> OpenOverlay(TSharedPtr<SEditorViewport> InEditorViewport);

private:
	/** Called before any tool menu widget is generated. Extends the menu if it is an allowed viewport toolbar */
	void OnPreGenerateMenuWidget(const FName InMenuName, const FToolMenuContext& InMenuContext);

	/** Adds the open doodle canvas to the viewport toolbar with the given name */
	void AddExtension(FName InViewportToolbarName);

	/** Removes the open doodle canvas from the viewport toolbar with the given name */
	void RemoveExtension(FName InViewportToolbarName);

	/** Makes the args of the button toggling the doodle overlay in the viewport of the given toolbar */
	FToggleOverlayButtonArgs MakeToggleOverlayButtonArgs(UUnrealEdViewportToolbarContext* InContext);

	/** Toggle opens the doodle overlay */
	void ToggleOpenOverlay(TWeakObjectPtr<UUnrealEdViewportToolbarContext> InContextWeak);

	/** Creates the doodle overlay for the given context and adds it as a viewport overlay */
	TSharedRef<SEditorOverlay> OpenOverlay(TSharedRef<SEditorViewport> InEditorViewport, UUnrealEdViewportToolbarContext* InContext);

	/** Finds the active doodle overlay opened in the given editor viewport */
	const FActiveOverlay* FindActiveOverlay(TSharedPtr<const SEditorViewport> InEditorViewport) const;

	/** Closes the active overlay (if any) in the given viewport */
	void CloseOverlay(TSharedPtr<SEditorViewport> InEditorViewport, TSharedRef<SEditorOverlay> InOverlay);

	/** Removes all the stale entries from ActiveOverlays */
	void CleanupStaleActiveOverlays();

	/** All the active overlays in the session */
	TArray<FActiveOverlay> ActiveOverlays;

	/** Names of the viewport toolbars that have been extended */
	TArray<FName> ExtendedToolbarNames;

	FDelegateHandle PreGenerateWidgetHandle;
};

} // UE::Doodle
