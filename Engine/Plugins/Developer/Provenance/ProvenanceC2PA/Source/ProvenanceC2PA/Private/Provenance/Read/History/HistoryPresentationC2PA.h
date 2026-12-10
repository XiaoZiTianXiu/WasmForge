// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "Misc/CoreMiscDefines.h"
#include "Provenance/Data/Generic/EProvenanceActionType.h"
#include "Provenance/Data/History/ManifestHistory.h"

namespace UE::ProvenanceC2PA
{
/** One action as a reader reports it, which is not quite one action as it was recorded. */
struct FPresentedActionC2PA
{
	/** What kind of action a reader says this is. */
	AssetProvenance::EProvenanceActionType Type = AssetProvenance::EProvenanceActionType::Unknown;

	/**
	 * Where it sits in the history, or INDEX_NONE for the c2pa.opened that having a parent implies.
	 *
	 * That action is not recorded anywhere - it follows from there being an earlier version - so it has no entry to point
	 * at and carries nothing a caller supplied.
	 */
	int32 RecordedIndex = INDEX_NONE;
};

/**
 * Puts a recorded history in the order a manifest states it.
 *
 * The two are not the same, and the difference is the library's rather than ours. A c2pa.created or c2pa.opened is moved
 * to the front of a claim whatever position it arrived in, and the specification permits at most one of the two. So a
 * reader that reported the recorded order would have the work-in-progress manifest and the signed one disagree about
 * which action came first - and the tests that ask for the first action would mean different things either side of a
 * signature.
 *
 * @param bInHasParent Whether the asset continues an earlier version, which is what puts a c2pa.opened at the front.
 */
TArray<FPresentedActionC2PA> MakePresentedActions(const FManifestHistory& InHistory, bool bInHasParent);
}
