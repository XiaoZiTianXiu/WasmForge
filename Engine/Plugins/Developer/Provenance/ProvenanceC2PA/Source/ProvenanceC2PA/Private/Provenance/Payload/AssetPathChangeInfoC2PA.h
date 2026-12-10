// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/Unreal/UnrealAssetInfo.h"
#include "UObject/ObjectMacros.h"
#include "UObject/SoftObjectPath.h"

#if WITH_C2PA
#include "C2pa/C2paFFI.h"
#endif

#include "AssetPathChangeInfoC2PA.generated.h"

/**
 * What the com.epicgames.unreal.assetPathChanged action carries: the path the asset has now.
 *
 * Exported as struct text, which is legible in any C2PA viewer and lets a payload written by a different build still
 * read. Which build wrote it is stated once per manifest, by the com.epicgames.unreal.engine assertion.
 */
USTRUCT()
struct FAssetPathChangeInfoC2PA
{
	GENERATED_BODY()

	/**
	 * Where the asset is now, not where it was.
	 *
	 * The path it changed from is deliberately not kept. Actions accumulate while the assertion naming the asset is
	 * replaced, so a chain of these reads as the path the asset took - the one it started at is lost, which costs
	 * nothing worth having.
	 */
	UPROPERTY()
	FSoftObjectPath AssetPath;
};

#if WITH_C2PA

/**
 * Records that an Unreal asset is no longer at the path its manifest says it is.
 *
 * A custom action because the specification has none that fits. Its 33 predefined actions all concern content, format
 * or distribution; searching 2.4 for rename, relocate, move, filename and path turns up nothing in the actions
 * chapter. The nearest is c2pa.edited.metadata, "Modifications to asset metadata or a metadata assertion but not the
 * asset's digital content", which correctly says the content is untouched but is silent on identity.
 *
 * Named for what was observed rather than what happened. A rename, a move to another folder and a duplicate are
 * indistinguishable from inside the manifest, so an action called "moved" would claim a cause we cannot see - and for
 * a duplicate it would simply be false, the original still being where it was.
 */
namespace UE::ProvenanceC2PA::AssetPathChange
{
/**
 * @return Whether InNew names a different asset than InRecorded already did.
 *
 * Nothing recorded is not a change: an asset whose store predates being told what it is has no previous path to differ
 * from, and every one of them would otherwise read as having changed on the first look.
 */
bool HasAssetPathChanged(const AssetProvenance::FUnrealAssetInfo& InRecorded, const AssetProvenance::FUnrealAssetInfo& InNew);

/**
 * Records the change into the manifest InBuilder is building.
 *
 * Appends, like every action. That is what makes it the record of the change - the assertion naming the asset is
 * replaced on every update, so without this nothing would show that the path had ever been anything else.
 *
 * @return Whether the action was recorded. The reason for a failure is already logged.
 */
bool AddAssetPathChangedAction(C2paFFI::FC2paBuilder& InBuilder, const FSoftObjectPath& InNewAssetPath);
}

#endif // WITH_C2PA
