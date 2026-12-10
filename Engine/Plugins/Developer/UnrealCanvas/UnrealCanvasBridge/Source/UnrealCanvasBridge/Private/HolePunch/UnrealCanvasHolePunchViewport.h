// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// Hole-punch native viewer: an editor preview viewport mounted in the rect
// the web canvas tracks (see UnrealCanvasHolePunchBinding). Content-driven — the
// punched surface's artifact (gaussian splat, static or skeletal mesh, or a
// referenced /Game uasset) resolves through the conversion cache and displays
// via the per-view-kind handler registry (UnrealCanvasPunchContentHandler.h).
// Navigation is the standard editor viewport (RMB+WASD fly, orbit, wheel).
//
// `UnrealCanvas.HolePunch.MeshPath` swaps only the NO-TARGET placeholder mesh, for
// 1:1 comparison against the same asset opened in its asset editor.

#pragma once

#include "CoreMinimal.h"
#include "SEditorViewport.h"
#include "UObject/WeakObjectPtr.h"

class FUnrealCanvasHolePunchViewportClient;
class FUnrealCanvasPunchPreviewScene;
class UUnrealCanvasHolePunchBinding;

namespace UE::UnrealCanvas::HolePunch
{
	/** Registers the built-in content handlers (splat, static and skeletal mesh) with
	 *  FUnrealCanvasPunchHandlerRegistry, once. Every scene that shows punch content
	 *  calls it before it builds its handlers. */
	void EnsureBuiltInContentHandlersRegistered();
}

class SUnrealCanvasHolePunchViewport : public SEditorViewport
{
public:
	SLATE_BEGIN_ARGS(SUnrealCanvasHolePunchViewport)
		: _Slot(0)
	{}
		/** Rect/bg source, used to match the preview background to the web canvas. */
		SLATE_ARGUMENT(TWeakObjectPtr<UUnrealCanvasHolePunchBinding>, Binding)
		/** Where non-navigation keystrokes go (the web browser): the punch
		 *  owns the keyboard only while a mouse button is held (WASD flight);
		 *  everything else belongs to the web (spacebar-maximize etc.). */
		SLATE_ARGUMENT(TSharedPtr<SWidget>, KeyForwardTarget)
		/** 0: the punch's viewport. 1: a mesh wipe's B side, which shows the
		 *  rect's second artifact, follows slot 0's camera, has no toolbar
		 *  and leaves the binding's content state to slot 0. */
		SLATE_ARGUMENT(int32, Slot)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SUnrealCanvasHolePunchViewport() override;

	/** The newest viewport of slot 0 while a panel is open, for the debug
	 *  commands. A panel reads its own viewports, not these. */
	static TSharedPtr<SUnrealCanvasHolePunchViewport> GetLiveLeader() { return GetLive(0); }

	/** The live viewport of a slot (0 the punch, 1 a wipe's B side, 2+ the
	 *  extra surfaces), for the debug commands. */
	static TSharedPtr<SUnrealCanvasHolePunchViewport> GetLive(int32 InSlot)
	{
		const TWeakPtr<SUnrealCanvasHolePunchViewport>* Found = LiveBySlot.Find(InSlot);
		return Found ? Found->Pin() : nullptr;
	}

	/** Where the rendered image sits inside this widget: the toolbar takes a
	 *  band above it. A mesh wipe's slot 1 pads itself by the same amount so
	 *  both sides render the same rect and their horizons line up. */
	FMargin GetRenderInsets() const;

	/** Typed client access for the toolbar's skeleton/mesh toggles. */
	TSharedPtr<FUnrealCanvasHolePunchViewportClient> GetPunchClient() const { return Client; }

	/** For the client's TrackingStopped: where keyboard focus returns when
	 *  navigation ends. */
	TSharedPtr<SWidget> GetKeyForwardTarget() const { return KeyForwardTarget.Pin(); }

	/** Keyboard policy: the punch consumes keys only while navigating (a
	 *  mouse button held); otherwise they forward to the web browser so its
	 *  shortcuts keep working with the cursor over the punch. */
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnKeyChar(const FGeometry& MyGeometry, const FCharacterEvent& InCharacterEvent) override;

	/** Also while the client's new content waits for its first frame: the editor ticks and draws only visible
	 *  viewports, and the punch stays hidden until that frame is drawn. */
	virtual bool IsVisible() const override;

protected:
	virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override;

	/** Standard slim viewport toolbar (Camera submenu with the regular camera
	 *  speed controls, view modes, preview-scene settings) — same pattern as
	 *  SNiagaraGaussianSplatViewport. */
	virtual TSharedPtr<SWidget> BuildViewportToolbar() override;

	/** F / Focus Selected: reframe on the punch's content — the way back
	 *  after flying off into the void. */
	virtual void OnFocusViewportToSelection() override;

private:
	TSharedPtr<FUnrealCanvasPunchPreviewScene> PreviewScene;
	TSharedPtr<FUnrealCanvasHolePunchViewportClient> Client;
	TWeakObjectPtr<UUnrealCanvasHolePunchBinding> Binding;
	TWeakPtr<SWidget> KeyForwardTarget;
	int32 Slot = 0;
	static inline TMap<int32, TWeakPtr<SUnrealCanvasHolePunchViewport>> LiveBySlot;
};
