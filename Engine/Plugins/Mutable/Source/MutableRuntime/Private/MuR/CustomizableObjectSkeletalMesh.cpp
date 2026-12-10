// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/CustomizableObjectSkeletalMesh.h"
#include "MuR/CustomizableObjectMeshUpdate.h"

#include "MuR/SkeletalMesh.h"
#include "MuR/LOD.h"

#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkinWeightProfile.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CustomizableObjectSkeletalMesh)


void FMutableMeshContext::AddPendingRenderStateDirtyLODs(uint32 LODMask)
{
	PendingRenderStateDirtyLODs |= LODMask;
}

bool FMutableMeshContext::HasPendingRenderStateDirtyLODs() const
{
	return PendingRenderStateDirtyLODs != 0;
}

void FMutableMeshContext::ClearPendingRenderStateDirtyLODs()
{
	PendingRenderStateDirtyLODs = 0;
}


void UCustomizableObjectSkeletalMesh::InitMutableStreamingData(const TSharedPtr<UE::Mutable::Private::FLiveInstance>& InLiveInstance, const TSharedPtr<UE::Mutable::Private::FSystem>& InMutableSystem,
	const UE::Mutable::Private::FSkeletalMesh& InSkeletalMesh, bool bInClearWorkingMemoryOnUpdateEnd)
{
	// Init properties
	check(InLiveInstance.IsValid());
	MeshContext = MakeShared<FMutableMeshContext>(InLiveInstance.ToSharedRef());
	MeshContext->System = InMutableSystem;
	MeshContext->SkeletalMeshAddress = InSkeletalMesh.SkeletalMeshAddress;
	MeshContext->bClearWorkingMemoryOnUpdateEnd = bInClearWorkingMemoryOnUpdateEnd;
	
	const int32 LODCount = InSkeletalMesh.LODs.Num();
	MeshContext->SurfaceIDs.SetNum(LODCount);

	for (int32 LODIndex = InSkeletalMesh.FirstLODAvailable; LODIndex < LODCount; ++LODIndex)
	{
		if (const UE::Mutable::Private::TManagedPtr<const UE::Mutable::Private::FLOD> LOD = InSkeletalMesh.LODs[LODIndex])
		{
			// Initial mesh generation has all surfaces within a single mesh, while streaming does have one surface per mesh. Update once the initial generation uses the same approach.
			check(LOD->Meshes.Num() == 1);

			// LOD with single mesh and surface or merged mesh with multiple surfaces (Legacy).
			if (UE::Mutable::Private::TManagedPtr<const UE::Mutable::Private::FMesh> Mesh = LOD->Meshes[0])
			{
				const int32 NumSurfaces = Mesh->GetSurfaceCount();
				MeshContext->SurfaceIDs[LODIndex].SetNum(NumSurfaces);

				for (int32 SurfaceIndex = 0; SurfaceIndex < NumSurfaces; ++SurfaceIndex)
				{
					MeshContext->SurfaceIDs[LODIndex][SurfaceIndex] = Mesh->GetSurfaceId(SurfaceIndex);
				}
			}
		}
	}
}


bool UCustomizableObjectSkeletalMesh::StreamIn(int32 NewMipCount, bool bHighPrio)
{
	check(IsInGameThread());

	FSkeletalMeshRenderData* RenderData = GetResourceForRendering();
	if (!RenderData || !RenderData->IsInitialized())
	{
		return false;
	}

	if (!HasPendingInitOrStreaming() && CachedSRRState.StreamIn(NewMipCount))
	{
		FRenderAssetUpdate::EThreadType CreateResourcesThread = GRHISupportsAsyncTextureCreation
			? FRenderAssetUpdate::TT_Async
			: FRenderAssetUpdate::TT_Render;

		PendingUpdate = new FCustomizableObjectMeshStreamIn(
			this,
			CreateResourcesThread,
			MeshContext->bClearWorkingMemoryOnUpdateEnd);

		return !PendingUpdate->IsCancelled();
	}
	return false;
}
