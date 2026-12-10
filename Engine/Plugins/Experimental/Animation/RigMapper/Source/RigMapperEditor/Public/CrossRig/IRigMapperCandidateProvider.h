// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "CrossRig/RigMapperCrossRigTypes.h"

/**
 * IRigMapperCandidateProvider
 *
 * A source of proposed source-curve -> target-curve relationships for a rig pair.
 *
 * Implementations are internal editor C++ classes - name matching, the deformation-field solver, and
 * whatever comes next - so this is a plain abstract class rather than a UINTERFACE. Nothing here is
 * reflected: providers are selected in C++, and their output (FRigMapperCandidateSet) is the reflected
 * part that crosses into Blueprint, the review UI and the MCP surface.
 *
 * Providers propose; they never mutate a definition. Keeping generation and application separate is what
 * lets every provider share one review pipeline and one transactional applier, and is why a solver whose
 * precision is still improving can be plugged in without touching the authoring flow.
 *
 * Providers are expected to be pure with respect to the editor: GenerateCandidates must not modify assets
 * or the graph. It may be expensive, so callers should assume it can take seconds.
 */
class IRigMapperCandidateProvider
{
public:
	virtual ~IRigMapperCandidateProvider() = default;

	// Display name used in the review UI and in candidate provenance. Stable across sessions.
	virtual FString GetProviderName() const = 0;

	// Which provider category the edges from this provider are tagged with.
	virtual ERigMapperCandidateProvider GetProviderType() const = 0;

	// Whether this provider can say anything useful about the pair. A solver returns false for rigs it has
	// no fingerprint for, letting the caller fall back instead of collecting an empty set.
	virtual bool SupportsRigPair(const FRigMapperRigDescriptor& SourceRig, const FRigMapperRigDescriptor& TargetRig) const = 0;

	// Propose edges for the pair. Returns an empty set rather than failing when nothing was found.
	// Callers should check SupportsRigPair first; implementations must still tolerate being called anyway.
	virtual FRigMapperCandidateSet GenerateCandidates(const FRigMapperRigDescriptor& SourceRig, const FRigMapperRigDescriptor& TargetRig) = 0;
};
