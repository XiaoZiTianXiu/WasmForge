// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
/**
 * What an action recorded in a manifest says was done to the asset.
 *
 * Covers what Unreal itself records, which is a small part of what a manifest may hold: a provenance standard defines
 * many more, and any entity may invent its own. Everything else reads as Unknown rather than failing, so a manifest
 * another tool wrote stays readable.
 */
enum class EProvenanceActionType : uint8
{
	/** The asset was created here, rather than derived from anything. */
	Created,

	/** An existing asset was opened as the basis of this work. */
	Opened,

	/** An ingredient was placed into the content. */
	Placed,

	/** The content was edited, and nothing more specific applies. */
	Edited,

	/** The content was carried into a different file format. */
	Converted,

	/**
	 * The asset's object path is no longer the one the manifest recorded.
	 *
	 * Unreal's own, and named for what was observed rather than for a cause: a rename, a move between folders and a
	 * duplicate are indistinguishable from inside a manifest.
	 */
	AssetPathChanged,

	/**
	 * Everything recorded before this point was recorded by an earlier build of the engine.
	 *
	 * Unreal's own. A manifest states which build recorded it, and these mark where in its history that answer changed.
	 */
	EngineVersionChanged,

	/** An action this build does not model, whether the standard defines it or some other entity invented it. */
	Unknown,

	Count
};
}
