// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "Containers/ArrayView.h"
#include "HAL/Platform.h"
#include "Provenance/Data/History/ManifestHistory.h"

struct FEngineIdentitySettings;
struct FProvenanceThumbnailSettings;

namespace UE::ProvenanceC2PA { struct FSensitiveDataPlanC2PA; }

/**
 * Turns a recorded history into a builder ready to be signed. The only place a manifest is assembled.
 *
 * Reads and never writes: the history is untouched, so a failed signing attempt has nothing to undo and a retry builds
 * the same manifest again from the same data. That is what replaces the previous design's save-and-restore of a working
 * store archive around every attempt.
 *
 * The order is
 *
 *     c2pa_builder_from_context
 *     c2pa_builder_with_definition       title, the asset and engine assertions, the disclosures, the external references
 *                                        and their context data, the prompt ingredients
 *     c2pa_builder_add_resource          the thumbnail, and each public prompt's text
 *     c2pa_builder_add_ingredient_...    the parent, then every ingredient an action names
 *     c2pa_builder_add_action            the derived c2pa.opened, then each recorded action in order
 *
 * and the assertions are in the definition because there is nowhere else to put them: the C FFI exports nothing that
 * adds an assertion to a builder, so an assertion reaches a manifest through the definition or not at all.
 *
 * **No intent is set.** Create refuses a manifest holding a parentOf ingredient and Edit refuses one without, intent
 * lives on the builder rather than in the claim, and every auto-action setting defaults to off - so leaving it unset
 * means the library generates nothing, and everything the manifest says is something written here. What intent used to
 * discharge is discharged by ValidateHistory and by the derived c2pa.opened instead.
 */
namespace UE::ProvenanceC2PA::ManifestFromHistory
{
/**
 * @return Whether InHistory can be built into a manifest the specification allows, logging everything that is wrong.
 *
 * Four obligations the library used to enforce through intent, and no longer does:
 *
 * - at most one created-or-opened action, so a recorded creation and a parent are mutually exclusive;
 * - every ingredient an action names exists, because an id naming nothing fails the whole claim build rather than being
 *   dropped, and does so at signing rather than where the mistake was made;
 * - every ingredient is named by some action, because one left unreferenced is a manifest the specification forbids and
 *   no validator catches;
 * - every disclosure an action refers to exists, because a label naming one that does not makes the action's hashed URI
 *   point at an assertion the manifest never states.
 *
 * Checked before anything is handed to the library, so a history that cannot be built says so once and clearly instead
 * of failing somewhere inside claim build.
 */
bool ValidateHistory(const FManifestHistory& InHistory, bool bInHasParent);

/**
 * @param InParentIngredientArchive The version this manifest continues, or empty where there is none.
 * @param InThumbnailSettings Decides whether a recorded thumbnail is built in. A history recorded before thumbnails were
 * turned off still holds one, and this is what keeps it out of the manifest.
 * @param InSensitiveData Which values of InHistory are written as external references or left out. Made by
 * SensitiveDataPlanning::MakePlan from InHistory; a plan made from another version is refused.
 * @return The builder, or null with the reason already logged. Free it with c2pa_free.
 */
C2paFFI::FC2paBuilder* BuildManifest(
	C2paFFI::C2paContext& InContext,
	const FManifestHistory& InHistory,
	TConstArrayView<uint8> InParentIngredientArchive,
	const FEngineIdentitySettings& InEngineIdentity,
	const FProvenanceThumbnailSettings& InThumbnailSettings,
	const FSensitiveDataPlanC2PA& InSensitiveData
	);
}

#endif // WITH_C2PA
