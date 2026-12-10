// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/ObjectMacros.h"

#include "ERecordedActionType.generated.h"

/**
 * Which kind of action a history entry records, and so which details struct sits beside it.
 *
 * One value per way a caller can record something through IManifestBuilder or IProvenanceStandard, plus the one kind
 * nobody asks for: an engine upgrade, which is noticed when the asset is loaded.
 *
 * In particular there is no Opened: whether a manifest states c2pa.opened follows from it having a parent ingredient,
 * so recording it as well would be a second source of truth that could disagree with the first.
 *
 * Reflected so that the value's *name* is what reaches the archive rather than its number, which makes reordering
 * these harmless. @see AssetDataSerializationUtils
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
UENUM()
enum class EProvenanceC2PA_RecordedActionType : uint8
{
	/** A person made this asset in Unreal. Legal only where the history has no parent. */
	CreatedByHuman,

	/** A model made this asset, naming what it was given. Legal only where the history has no parent. */
	CreatedByAI,

	/** Something was brought into this asset. Carries the ingredients it consumed. */
	Placed,

	/** A person changed the asset. Names no ingredients - bringing something in is a placement of its own. */
	EditedByHuman,

	/** A model changed the asset, naming what it was given. */
	EditedByAI,

	/** The content became something else - what importing does, and what exporting does. */
	Converted,

	/** The asset is no longer at the path a previous manifest recorded. */
	AssetPathChanged,

	/**
	 * The engine recording into this history is no longer the one that recorded what came before.
	 *
	 * Not something a caller records: it is noticed when the asset is loaded. @see EngineIdentityUpdate.
	 */
	EngineVersionChanged,

	Count UMETA(Hidden)
};

namespace UE::ProvenanceC2PA
{
using ERecordedActionType = EProvenanceC2PA_RecordedActionType;
}
