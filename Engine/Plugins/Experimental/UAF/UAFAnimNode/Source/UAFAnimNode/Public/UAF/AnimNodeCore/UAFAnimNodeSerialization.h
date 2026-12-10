// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Templates/Function.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"

#include "UAFAnimNodeSerialization.generated.h"

#define UE_API UAFANIMNODE_API

class FArchive;

/**
 * A captured anim node tree state, as written by SaveAnimNodeState.
 *
 * The layout belongs to the build that produced it, so this is a token to hand back to the same build,
 * not something to inspect or keep. A node marked not portable writes values that mean nothing outside
 * the process that captured them.
 */
USTRUCT(BlueprintType)
struct FUAFAnimNodeStateSnapshot
{
	GENERATED_BODY()

	// The captured descs, tree topology and node state, written through FUAFNetArchive
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Snapshot")
	TArray<uint8> NodeData;

	bool IsValid() const { return !NodeData.IsEmpty(); }
};

namespace UE::UAF
{
	// Bumped whenever the layout written by SaveAnimNodeState changes, so an older buffer is rejected
	// rather than read as though it were current. A mismatched buffer is rejected whole: a partial restore
	// would produce a plausible tree that is wrong.
	inline constexpr uint32 UAFAnimNodeSnapshotVersion = 13;

	/**
	 * Whether Count could describe that many more records in what is left of Ar.
	 *
	 * Every record costs at least one byte, so a larger count cannot be honest, and sizing a container
	 * from it would let a corrupt buffer ask for an allocation of any size. Anything reading a count out
	 * of a snapshot passes it through here first and calls Ar.SetError() when it does not hold. Bounded by
	 * the buffer rather than a fixed maximum so it cannot start rejecting trees that grow wider later.
	 * Always true while saving, or for an archive that cannot report its size.
	 */
	[[nodiscard]] UE_API bool IsPlausibleSnapshotCount(FArchive& Ar, int64 Count);

	// Writes the snapshot version, the descs RootNode and every node below it were built from, then their
	// state and topology
	UE_API void SaveAnimNodeState(FUAFNetArchive& NetAr, FUAFAnimNode& RootNode);

	// Reads state written by SaveAnimNodeState back into RootNode and every node below it
	// The descs read back go into OutDescs, and nodes that restore a desc pointer are left pointing into it,
	// so it must outlive the tree. Returns false when the buffer does not describe this tree, in which case
	// the tree is left partially written and the caller must discard it rather than run it
	[[nodiscard]] UE_API bool LoadAnimNodeState(FUAFNetArchive& NetAr, FUAFAnimNode& RootNode, TArray<TInstancedStruct<FUAFAnimNodeDesc>>& OutDescs);

	// Reports that a node in the captured tree writes state that only means something in the process that
	// wrote it, so a snapshot containing it can be restored into that process and nowhere else
	UE_API void ReportAnimNodeStateNotPortable(const TCHAR* InAnimNodeName);

	/**
	 * Builds a deep clone of a captured tree, reading node types and their state out of the archive.
	 *
	 * Each record names a node type, that type is built through its clone factory, reads its own state
	 * back, and has its children attached from the records that follow. The descs read back go into
	 * OutDescs, which the clone points into and so must outlive it.
	 *
	 * Returns an invalid pointer when the buffer names a type that has not registered a clone factory, or
	 * when a record does not read back cleanly. The half built tree is released before returning, so this
	 * has to be called with a live update context.
	 */
	[[nodiscard]] UE_API FUAFAnimNodePtr CloneAnimNodeTree(FUAFNetArchive& NetAr, FUAFAnimGraphUpdateContext& Context, TArray<TInstancedStruct<FUAFAnimNodeDesc>>& OutDescs);

	// Calls ProcessDescriptor on the desc Key names and on every desc nested inside it, depth first
	UE_API void IterateDescriptors(const FUAFAnimNodeDescKey& Key, const TFunction<void(const FUAFAnimNodeDescKey&)>& ProcessDescriptor);

	// Constructs a default node of a registered type. Deliberately not reflection's InitializeStruct:
	// nodes are released with delete, so they have to come from a typed new or the allocators disagree.
	using FUAFAnimNodeCloneFactory = FUAFAnimNode* (*)();

	// Self-registering helper behind UAF_IMPLEMENT_ANIMNODE_CLONE. The id is a compile time constant, so
	// registration can happen during static initialisation.
	struct FUAFAnimNodeCloneRegistrar
	{
		UE_API FUAFAnimNodeCloneRegistrar(FUAFAnimNodeTypeId InTypeId, FUAFAnimNodeCloneFactory InFactory);
	};
}

/**
 * Marks a node's NetSerialize as writing state that is only meaningful in the process that wrote it,
 * such as an FObjectKey or a reference to a runtime spawned object. The snapshot still round trips in
 * place, which is what a rollback needs, but read anywhere else it restores something quietly different.
 */
#define UAF_ANIMNODE_STATE_NOT_PORTABLE(AnimNodeName) UE::UAF::ReportAnimNodeStateNotPortable(TEXT(#AnimNodeName));

/**
 * Declares that a node type can be rebuilt from a buffer that names it.
 *
 * Goes in the node's .cpp, once per concrete node type, and needs an EForceInit constructor. Without it
 * a snapshot containing the node still captures, but cloning refuses it.
 *
 * The type name may be namespace qualified and so cannot form an identifier; the registrar gets a unique
 * name instead, which also lets one file register several node types. The name is unique per translation
 * unit rather than per line, so two files a unity build merges cannot collide.
 */
#define UAF_IMPLEMENT_ANIMNODE_CLONE(AnimNodeName) \
	static const UE::UAF::FUAFAnimNodeCloneRegistrar ANONYMOUS_VARIABLE(UAFAnimNodeCloneRegistrar_)( \
		AnimNodeName::AnimNodeTypeId, \
		[]() -> UE::UAF::FUAFAnimNode* { return new AnimNodeName(ForceInit); })

#undef UE_API
