// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

struct FUnrealCanvasDecodedImage;
struct FSlateDynamicImageBrush;

/**
 * One Slate texture per (file, display size), shared by everything showing it.
 *
 * Two reasons this has to exist rather than each widget making its own brush:
 *
 *  - Correctness. Slate keys dynamic texture resources by name, and destroying one brush releases
 *    the resource for that name -- so two brushes sharing a name means the first one destroyed
 *    blanks the other. Ensuring at most one live brush per name is what makes the name safe to
 *    derive from the file rather than from a counter.
 *  - Cost. The same result appears in the node body, the details panel and the versions strip at
 *    once, and a canvas of a hundred image nodes would otherwise upload a hundred textures per
 *    surface.
 *
 * Entries are weak: a brush lives as long as some widget holds it and the texture goes back to
 * Slate's free list when the last one lets go. That means the cache is bounded by what is actually
 * on screen, with no eviction policy to tune and no way for it to pin memory a user cannot see.
 *
 * Game thread only.
 */
class UNREALCANVASVIEWERS_API FUnrealCanvasImageBrushCache
{
public:
	static FUnrealCanvasImageBrushCache& Get();

	/**
	 * The resource name for a file at a display size.
	 *
	 * Includes the file's modification time so a regenerated result at the same path -- which
	 * happens every time a node re-runs into an existing version directory -- is a different
	 * resource rather than a stale texture that never refreshes.
	 */
	static FName MakeResourceName(const FString& AbsolutePath, int32 MaxDim);

	/** The live brush for a resource name, or null when nothing is showing it. */
	TSharedPtr<FSlateDynamicImageBrush> Find(FName ResourceName) const;

	/**
	 * Uploads the pixels and caches the resulting brush.
	 *
	 * Returns the existing brush instead when one is already live under this name -- two widgets can
	 * ask for the same file in the same frame, and the second decode is wasted work rather than a
	 * conflict.
	 */
	TSharedPtr<FSlateDynamicImageBrush> Store(FName ResourceName, const FUnrealCanvasDecodedImage& Image);

	/** Live entries, for diagnostics and for the agent-facing test surface. */
	int32 NumLive() const;

private:
	/** Drops entries whose brushes have been destroyed. */
	void RemoveDeadEntries();

	TMap<FName, TWeakPtr<FSlateDynamicImageBrush>> Brushes;
};
