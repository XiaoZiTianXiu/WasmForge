// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;

/**
 * One result, several pictures: render passes.
 *
 * An Unreal Render produces Beauty, Depth and Normal in a single run, and they land in one version
 * as three files. Nothing about the version says which is "the" result -- so a body that draws
 * `Files[0]` draws Beauty forever and the other two are unreachable, which is exactly what the user
 * reported after using the web UI's pass tabs on the same node.
 *
 * The rules below are a transliteration of the web's `src/lib/nodes/resultUtils.ts`, not a
 * paraphrase, because the two clients read the same documents and any drift shows up as one UI
 * showing a picture the other cannot find. Two of them look arbitrary and are not:
 *
 *  - **A pass is identified by its file's BASENAME, never by a pin name.** The producer names the
 *    files (`Beauty.exr`, `Depth.png`); pin names are a property of the graph and drift from them.
 *  - **`_original` webm files are excluded.** A video result stores `foo.webm` beside a sidecar
 *    `foo_original.mp4`; both share a stem, so admitting the sidecar invents a phantom second pass
 *    on every ordinary video and turns the picker on where there is nothing to pick.
 */
namespace UnrealCanvasResultPasses
{
	/** Filename without directory or extension -- the pass id itself. */
	UNREALCANVASCLIENT_API FString PassIdForFile(const FString& Path);

	/** Is this file one of the pictures a pass picker offers? Images always; `.webm` unless its stem
	 *  ends in `_original` (see above). Everything else -- meshes, `.npy`, sidecar `.mp4` -- never. */
	UNREALCANVASCLIENT_API bool IsPassFile(const FString& Path);

	/** The passes a result offers, in producer order, deduplicated. Fewer than two means there is
	 *  nothing to choose and no picker should appear. */
	UNREALCANVASCLIENT_API TArray<FString> ListPassIds(const TArray<FString>& Files);

	/** The file for a pass id, or the first pass file when the id is empty or names nothing. Falling
	 *  back rather than returning nothing is deliberate: a stale selection (a re-run that renamed its
	 *  passes) must still draw something. */
	UNREALCANVASCLIENT_API FString ResolvePassFile(const TArray<FString>& Files, const FString& PassId);

	/**
	 * Which pass a container's output pin is showing.
	 *
	 * Several of a container's outputs resolve to the same inner producer and the same result -- the
	 * pin is the only thing that tells Beauty from Depth -- and the mapping lives in the version's
	 * `metadata._outputValues`, written by the adapter that ran the node.
	 *
	 * The NAME key is preferred over the pin-id key, and that order is load-bearing: the id key can
	 * hold a stale sentinel from a run whose pins were rebuilt, while the name key is the one the
	 * web's stem-healing keeps current. Falls back to the pin name, which is what an
	 * `unrealRender` writes as its own pass label anyway.
	 */
	UNREALCANVASCLIENT_API FString ResolvePassIdForPin(
		const TSharedPtr<FJsonObject>& VersionJson,
		const FString& PinId,
		const FString& PinName);
}
