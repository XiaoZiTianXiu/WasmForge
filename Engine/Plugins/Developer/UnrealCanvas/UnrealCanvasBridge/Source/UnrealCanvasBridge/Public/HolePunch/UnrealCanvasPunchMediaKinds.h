// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
//
// View kinds owned by the punch overlay's 2D MEDIA tier rather than its 3D
// preview scene.
//
// The overlay has two content tiers and exactly one shows at a time: the
// preview-scene viewport (mesh, splat, uasset) and the media surface (video).
// Video is a texture on a brush, so putting it in the preview scene would mean
// a camera, a plane actor, aspect fitting and lighting neutralisation to
// reproduce what FSlateBrush already does.
//
// The 3D client needs this list to know which kinds are not its business.
// Without it a media kind reaches its unknown-view branch, which calls
// MarkContentFailed() and collapses the panel's maximized visibility gate.
//
// Registrable from any module, same pattern as FUnrealCanvasPunchHandlerRegistry.

#pragma once

#include "CoreMinimal.h"

class UNREALCANVASBRIDGE_API FUnrealCanvasPunchMediaKinds
{
public:
	/** A live picture another Unreal process shares on the GPU: the rect's File is the SharedMemoryMedia unique
	 *  name it publishes under, such as an editor's viewport stream (StartViewportStream's shared_memory). */
	static constexpr const TCHAR* LiveViewKind = TEXT("live");

	static void Register(const FString& ViewKind);

	/** Does the media tier own this view kind? */
	static bool Contains(const FString& ViewKind);

	/** Every registered media kind, for the web capability handshake. */
	static TArray<FString> Get();

	/** UnrealCanvasBridge's own media kinds. Idempotent, called from every entry
	 *  point that can run first (the binding's handshake, the widget, the
	 *  viewport client) since there is no ordering between them. */
	static void EnsureBuiltInsRegistered();
};
