// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HolePunch/UnrealCanvasHolePunchBinding.h"
#include "Math/IntPoint.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"

/**
 * A still of 3D content as the punch first shows it, for a card that has no picture of it yet (a mesh just
 * imported, a splat just made). The page asks through UUnrealCanvasHolePunchBinding::RenderStill with the fields of
 * the marker it would punch. The content resolves as the punch resolves it (the conversion cache, waiting out the
 * conversion), and draws offscreen in a preview scene of its own with the punch's look and first framing
 * (UnrealCanvasPunchFraming). The answer carries the camera, which the page keeps with the still and sends back as
 * the rect's `cam`, so the punch opens on the view the still shows.
 */
struct FUnrealCanvasPunchStillRequest
{
	/** "mesh", "splat" or "uasset", as the marker's data-*-native-view. */
	FString View;
	FString File;
	FString Hash;
	/** uasset views only: the artifact behind the asset, for a reference this project cannot load. */
	FString SrcFile;
	/** "Center mesh at ground", as the rect's `recenter`. */
	bool bRecenter = false;
	/** The picture's size in pixels, the card's: a wide picture frames farther, as a wide punch does. */
	FIntPoint Size = FIntPoint(512, 512);
	/** The page's light, as the rect's `light`: unset, the asset viewer profile's. */
	TOptional<FUnrealCanvasPunchLight> Light;

	/** Reads `{"view","file","hash","src"?,"recenter"?,"w"?,"h"?,"light"?}`, clamping the size. False when it names no
	 *  content. */
	static bool Parse(const FString& Json, FUnrealCanvasPunchStillRequest& Out);

	/** Requests with the same key draw the same picture. */
	FString GetKey() const;
};

namespace UE::UnrealCanvas::PunchStill
{
	/** The longest side of a still, in pixels. */
	inline constexpr int32 MaxSize = 1024;
	/** The shortest side of a still, in pixels. */
	inline constexpr int32 MinSize = 16;

	/**
	 * Renders Request's content and calls Done on the game thread with `{"image":<JPEG data URL>,"camera":{"loc",
	 * "rot","look"}}`, or `{"error":<reason>}` when it cannot be shown. One still renders at a time, in the order
	 * asked; a request for a still already waiting joins it. Game thread.
	 */
	void Render(const FUnrealCanvasPunchStillRequest& Request, TFunction<void(const FString&)> Done);

	/** Answers every waiting request with an error and frees the preview scene. Called before the engine exits. */
	void Shutdown();
}
