// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "Misc/Attribute.h"
#include "Provenance/Read/ManifestStoreReaderC2PA.h"
#include "Provenance/Settings/EngineIdentitySettings.h"

// Declared outside the namespace because a USTRUCT cannot live in one.
struct FAssetDataC2PA;

namespace UE::ProvenanceC2PA
{
/**
 * Reads every version of an asset its provenance describes, the one being recorded among them.
 *
 * Two sources rather than one, because an asset's versions no longer live in a single place. Everything behind the
 * current version has been signed, and travels inside the archive naming the version this asset continues. The current
 * version has not been signed and has no manifest at all - it is the history, and is answered from that directly.
 *
 * That the active version is the one still being recorded rather than the one last signed is the difference from reading
 * a file. @see IProvenanceStandard::ReadEmbedded for what a file says about itself.
 */
class FWorkingStoreReaderC2PA : public FManifestStoreReaderC2PA
{
public:

	/**
	 * @param InAssetData The state of the asset being read. Must outlive this object.
	 * @param InEngineIdentitySettings How much the readers below may say about the builds the history recorded. Handed
	 * on rather than read here; only the version being recorded has anything left to decide. @see FHistoryUnrealReaderC2PA
	 */
	FWorkingStoreReaderC2PA(FAssetDataC2PA& InAssetData, TAttribute<FEngineIdentitySettings> InEngineIdentitySettings);

protected:

	//~ Begin FManifestStoreReaderC2PA Interface
	virtual void RefreshManifests() const override;
	//~ End FManifestStoreReaderC2PA Interface

private:

	FAssetDataC2PA& AssetData;

	/** Handed to each reader over the recorded version as it is built. */
	TAttribute<FEngineIdentitySettings> EngineIdentitySettings;

	/**
	 * What the asset looked like when the readers were last built, so that a rebuild happens exactly when one is needed.
	 *
	 * Only these two matter, because the readers answering the recorded version hold the history by reference and so see
	 * everything else the moment it changes. What they do not see is the order the actions are presented in, which is
	 * settled when they are built, and the chain behind them, which comes from the archive.
	 *
	 * Two counts are enough to catch both: recording changes the number of actions, and the only thing that ever replaces
	 * the parent archive is a signature - which clears the actions in the same breath.
	 *
	 * Mutable along with the readers they guard, because a rebuild reports what the asset already says rather than
	 * changing it.
	 */
	mutable int32 ReadActionCount = INDEX_NONE;

	mutable int32 ReadParentArchiveSize = INDEX_NONE;
};
}
