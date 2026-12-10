// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "CrossRig/RigMapperCrossRigTypes.h"

#define UE_API RIGMAPPEREDITOR_API

class URigMapperDefinition;

/** One existing RigMapperDefinition asset considered for a rig pair, with how well it fits. */
struct FRigMapperDefinitionMatch
{
	TSoftObjectPtr<URigMapperDefinition> Definition;

	// Fraction of the definition's Inputs found among the source rig's drivable element names.
	double SourceCoverage = 0.0;

	// Fraction of the definition's Outputs found among the target rig's drivable element names.
	double TargetCoverage = 0.0;

	/**
	 * min(SourceCoverage, TargetCoverage).
	 *
	 * Conservative on purpose: a definition whose Inputs line up perfectly with the source rig but whose
	 * Outputs share almost nothing with the target rig was very likely built for a different target, no
	 * matter how good the source side looks. The weaker side is what should decide relevance.
	 */
	double OverallCoverage = 0.0;
};

/**
 * FRigMapperCrossRigPairFinder
 *
 * Finds existing RigMapperDefinition assets that already fit a rig pair, or creates a draft one. This is
 * the "find-or-create" half of the Pair Launcher; FRigMapperRigDescriptorBuilder supplies the descriptors
 * it scores against.
 */
class FRigMapperCrossRigPairFinder
{
public:
	/**
	 * Score every URigMapperDefinition asset in the project against this pair, sorted by OverallCoverage
	 * descending. Scans the whole project rather than a folder, because a RigMapperDefinition carries no
	 * location convention tying it to particular meshes.
	 *
	 * @param InMinOverallCoverage	Matches at or below this are dropped. The default already excludes
	 *								true zero - a definition sharing no name with either side is not a
	 *								match, it is every unrelated definition in the project.
	 */
	static UE_API TArray<FRigMapperDefinitionMatch> FindDefinitionsForPair(
		const FRigMapperRigDescriptor& SourceRig,
		const FRigMapperRigDescriptor& TargetRig,
		double InMinOverallCoverage = 0.0);

	/**
	 * Fraction of InNames found in InAvailableNames. 0.0 when InNames is empty: nothing to cover is not
	 * full coverage, it is undefined, and 0.0 is the safer reading for sorting and thresholding.
	 *
	 * FRigMapperNameSet, not TSet<FString>: the latter compares case-insensitively and would report a
	 * definition as covering a rig it merely case-folds onto. See FRigMapperNameKeyFuncs.
	 */
	static UE_API double ComputeCoverage(const TArray<FString>& InNames, const FRigMapperNameSet& InAvailableNames);

	// "<SourceMeshName>_<TargetMeshName>_RigMapper", with characters illegal in an asset name removed.
	static UE_API FString BuildDraftAssetName(const FRigMapperRigDescriptor& SourceRig, const FRigMapperRigDescriptor& TargetRig);

	/**
	 * Create a new URigMapperDefinition asset under InPackagePath, named via BuildDraftAssetName, with
	 * Inputs/Outputs populated from each rig's drivable element names via the existing
	 * LoadInputsFromSkeletalMesh/LoadOutputsFromSkeletalMesh API - the same call the "Populate from Mesh"
	 * toolbar buttons make, so a draft definition is indistinguishable from one a human populated by hand.
	 *
	 * Features are left empty. Wiring an Input to an Output is a graph edit, and the transactional patch
	 * service that performs graph edits for both the user and the AI does not exist yet (Chunk 4) - this
	 * function only ever produces the same raw, unwired starting point LoadInputsFromSkeletalMesh does.
	 *
	 * @return The new asset, or nullptr if either rig is invalid or asset creation failed (for example,
	 *         an asset already exists at the resulting name and path).
	 */
	static UE_API URigMapperDefinition* CreateDraftDefinition(
		const FRigMapperRigDescriptor& SourceRig,
		const FRigMapperRigDescriptor& TargetRig,
		const FString& InPackagePath);
};

#undef UE_API
