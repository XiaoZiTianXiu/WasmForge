// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * What a file IS, as far as the editor is concerned.
 *
 * Every capability decision downstream keys off this rather than off a node kind: a preview factory
 * accepts "Image", not "imageGenerator", so a node kind invented next month lights up with no change
 * anywhere. That is the project's "generalize, don't specialize" rule expressed as an enum.
 */
enum class EUnrealCanvasMediaKind : uint8
{
	Unknown,
	Image,
	Video,
	Audio,
	Mesh,
	Splat,
	Text,
};

/**
 * Extension -> capability, the C++ answer to the web UI's `FILE_TYPES` registry
 * (`src/lib/nodes/fileTypes.ts`).
 *
 * The family half of that registry is a product fact both clients must agree on, and the honest
 * long-term home for it is the generated node-kind manifest, next to the kinds -- worth doing when
 * a third consumer appears, and noted here rather than silently duplicated.
 *
 * The *renderable* half is deliberately NOT ported. The web's `renderablePattern` answers "can
 * Chromium paint this with an <img>", which is why `webp` is in it and `exr` is not; UE's answer is
 * whatever `IImageWrapper` can decode, which is the reverse on both counts. Copying the web's list
 * would have produced an editor that claims to show webp previews and cannot.
 */
namespace UnrealCanvasFileTypes
{
	/** The extension of a path, lower-cased, without the dot. Empty when there is none. */
	UNREALCANVASCLIENT_API FString GetExtension(const FString& Path);

	/** The family an extension belongs to. Unknown is a normal answer -- `.npy` and `.lsnap` are
	 *  real result files that no viewer will ever show. */
	UNREALCANVASCLIENT_API EUnrealCanvasMediaKind KindFromExtension(const FString& Extension);

	/** Convenience: the family of a path. */
	UNREALCANVASCLIENT_API EUnrealCanvasMediaKind KindFromPath(const FString& Path);

	/** True when `IImageWrapper` can turn this extension into pixels in this build.
	 *
	 *  Notably false for `webp`, which the engine has no decoder for -- it matters because the web UI
	 *  stores its instant-paint node preview as a `data:image/webp` URL inside the canvas document,
	 *  so that field is unreadable here and the on-disk result file is the only source. */
	UNREALCANVASCLIENT_API bool IsDecodableImageExtension(const FString& Extension);

	/** Lower-case name of a kind ("image", "video", ...), matching Unreal Canvas's own output-type strings
	 *  so it can be compared against a service schema's declared output type. */
	UNREALCANVASCLIENT_API FString ToString(EUnrealCanvasMediaKind Kind);

	/**
	 * The family a WIRE data type belongs to -- a pin's `dataType`, a schema input's declared type.
	 *
	 * Not the same question as `KindFromExtension`: this one reads a declaration ("image", "video"),
	 * not a filename. Unknown for every non-media type a pin can carry -- `choice`, `float`, `int`,
	 * `boolean`, `objectRef`, `any` are all real and all correctly nothing, because a param pin has no
	 * media family and callers key media behaviour off this.
	 *
	 * Here rather than private to a parser because the third caller has appeared: routing a service
	 * run's pins, minting a characteristic's pins, and picking the images out of an LLM call all have
	 * to agree on what "image" is, and a private copy per caller is how they would stop.
	 */
	UNREALCANVASCLIENT_API EUnrealCanvasMediaKind KindFromDataType(FName DataType);
}
