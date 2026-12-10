// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
CustomizableObjectMeshUpdate.h: Helpers to stream in skeletal mesh LODs.
=============================================================================*/

#pragma once

#include "CoreMinimal.h"
#include "Streaming/SkeletalMeshUpdate.h"

#include "MuR/MutableTaskGraph.h"
#include "MuR/System.h"
#include "MuR/Mesh.h"

struct FModelStreamableBulkData;
struct FMutableMeshContext;
class UCustomizableObjectSkeletalMesh;

namespace UE::Mutable::Private 
{ 
	class FLOD;
	class FSkeletalMesh;
}


/** Runtime data used during a mutable mesh LOD update */
struct FMutableMeshUpdateContext
{
	/** Mesh update context */
	TSharedPtr<FMutableMeshContext> MeshContext;

	// SkeletalMeshes generated per LOD
	TArray<UE::Mutable::Private::TManagedPtr<const UE::Mutable::Private::FSkeletalMesh>> SkeletalMeshes;

	/** SkeletalMesh */
	/** The resident first LOD resource index.With domain = [0, ResourceState.NumLODs[.NOT THE ASSET LOD INDEX! */
	int32 CurrentFirstLODIdx = INDEX_NONE;

	/** The requested first LOD resource index. With domain = [0, ResourceState.NumLODs[. NOT THE ASSET LOD INDEX! */
	int32 PendingFirstLODIdx = INDEX_NONE;

	int32 AssetLODBias = 0;

	/** Value to pass as bClearRoms when ending the update. */
	bool bClearWorkingMemoryOnUpdateEnd = true;

	/** Absolute index of the first LOD that failed to generate. INDEX_NONE if none failed. */
	int32 FailedLODIndex = INDEX_NONE;
};

extern template class TRenderAssetUpdate<FSkelMeshUpdateContext>;

/** 
* This class provides a framework for loading the LODs of CustomizableObject skeletal meshes.
* Each thread essentially calls Tick() until the job is done.
* The object can be safely deleted when IsCompleted() returns true.
*/
class FCustomizableObjectMeshStreamIn : public FSkeletalMeshStreamIn
{
public:
	/** @param bInClearWorkingMemoryOnUpdateEnd Value to pass as bClearRoms when ending the update.
	  *
	  * This is policy owned by the CustomizableObject system and is passed in so that the stream in
	  * itself only depends on the Mutable Runtime.
	  *
	  * Note that streaming LODs in is not gated on Mutable being enabled: once a SkeletalMesh has been
	  * created its LOD updates must keep working. Disabling Mutable guards the initial instance update
	  * instead, in UCustomizableObjectSystem::EnqueueUpdateSkeletalMesh. */
	FCustomizableObjectMeshStreamIn(
		const UCustomizableObjectSkeletalMesh* InMesh,
		EThreadType CreateResourcesThread,
		bool bInClearWorkingMemoryOnUpdateEnd);

	void OnUpdateMeshFinished();

	// Decrement TaskSynchronization counter and cancel pending low-priority tasks.
	virtual void Abort() override;

private:

	void DoInitiate(const FContext& Context);

	void DoConvertResources(const FContext& Context);

	void DoCreateBuffers(const FContext& Context);

	/** Creates a MeshUpdate task to generate the meshes for the LODs to stream in. */
	void RequestMeshUpdate(const FContext& Context);

	/** Converts from UE::Mutable::Private::FMesh to FSkeletalMeshLODRenderData. */
	void ConvertMesh(const FContext& Context, bool& bOutMarkRenderStateDirty);

	void MarkRenderStateDirty(const FContext& Context);

	static void CancelLODStreamingFrom(const UCustomizableObjectSkeletalMesh* Mesh, int32 FailedLODIdx);

	/** Data of the MeshUpdate. */
	TSharedPtr<FMutableMeshUpdateContext> UpdateContext;
};
