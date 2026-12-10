// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Templates/Function.h"
#include "UObject/Object.h"
#include "UnrealCanvasHostBinding.generated.h"

/**
 * JS-callable CEF->host channel for embedded Unreal Canvas web UI-initiated requests.
 * Bound on the panel's SWebBrowser as `window.ue.<PageBindingName>.<method>`.
 *
 * The object's presence IS the capability probe: a plain browser has no
 * `window.ue`, an older plugin build has no `window.ue.<PageBindingName>`, and the web UI
 * checks for the method before offering the affordance.
 *
 * Methods only raise delegates. SUnrealCanvasPanel owns the binding and decides what
 * each request means, so this class knows nothing about Slate or the module.
 * CEF pumps its message loop from the game thread, so the UFUNCTIONs run there;
 * `Dispatch` re-hops defensively in case that ever changes.
 */
UCLASS()
class UUnrealCanvasHostBinding : public UObject
{
	GENERATED_BODY()

public:
	/** JS: `window.ue.<PageBindingName>.restart()`. Restart the server and reload the
	 *  page once it serves again - the "apply plugin changes" path. */
	UFUNCTION()
	void Restart();

	/** JS: `window.ue.<PageBindingName>.setfullscreen(bool)`. Enter or leave the panel's
	 *  true display-filling fullscreen. Replaces the fullscreen
	 *  console sentinel, which the panel still accepts from older web builds. */
	UFUNCTION()
	void SetFullscreen(bool bEnabled);

	/** Fires on the game thread when the page asks for a server restart. */
	FSimpleMulticastDelegate OnRestartRequested;

	/** Fires on the game thread with the requested fullscreen state. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnFullscreenRequested, bool /*bEnabled*/);
	FOnFullscreenRequested OnFullscreenRequested;

private:
	/** Run `Fn` on the game thread: inline when already there, else hopped
	 *  through a weak self so a binding released mid-hop is a safe no-op. */
	void Dispatch(TFunction<void(UUnrealCanvasHostBinding&)> Fn);
};
