// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/OpSkeletalMeshMerge.h"

#include "MuR/CodeRunner.h"
#include "MuR/SkeletalMesh.h"
#include "MuR/LOD.h"
#include "MuR/Mesh.h"
#include "MuR/Material.h"
#include "MuR/OpMeshMerge.h"

// Temp 
#include "MuR/Operations.h"
#include "MuR/TVariant.h"
#include "MuR/ManagedPointer.h"
#include "MuR/Platform.h"

#include "UObject/StrongObjectPtr.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/MorphTargetVertexCodec.h"

#include "Algo/Count.h"
#include "Templates/TypeHash.h"

#include "MuR/MutableTrace.h"
#include "MuR/MutableRuntimeModule.h"

namespace UE::Mutable::Private
{
	/**
	 * Points the surfaces of a mesh coming from the added SkeletalMesh at the material slots the merge
	 * moved them to. Surface ids are material slot ids, so a surface left with its original id would
	 * resolve to the base mesh material slot that owns that id.
	 * Returns the source mesh untouched when none of its surfaces was remapped, to avoid cloning it.
	 */
	static TManagedPtr<const FMesh> RemapAddedMeshSurfaceIds(TManagedPtr<const FMesh>& Mesh, const TMap<uint32, uint32>& AddedMeshIdMap)
	{
		bool bChangeSurfaceId = false;
		for (const FMeshSurface& Surface : Mesh->Surfaces)
		{
			if (AddedMeshIdMap.Contains(Surface.Id))
			{
				bChangeSurfaceId = true;
				break;
			}
		}

		if (!bChangeSurfaceId)
		{
			return Mesh;
		}

		TManagedPtr<FMesh> ClonedMesh = CloneOrTakeOver<FMesh>(MoveTemp(Mesh));

		// Every surface has to be remapped, not just the first one: a mesh may hold several of them.
		for (FMeshSurface& Surface : ClonedMesh->Surfaces)
		{
			if (const uint32* NewId = AddedMeshIdMap.Find(Surface.Id))
			{
				Surface.Id = *NewId;
			}
		}

		return ClonedMesh;
	}


	/** True when the variant produces an overlay material: a lazy operation or a resolved material, rather than none. */
	static bool HasOverlayMaterial(const TVariant<FCacheAddress, TManagedPtr<const FMaterial>>& OverlayMaterial)
	{
		return OverlayMaterial.IsType<FCacheAddress>()
			? OverlayMaterial.Get<FCacheAddress>().At != 0
			: OverlayMaterial.Get<TManagedPtr<const FMaterial>>().IsValid();
	}


	void SkeletalMeshMerge(FSkeletalMesh& Result, FSkeletalMesh& AddedMesh, bool bBakeAddedOverlayMaterial)
	{
		MUTABLE_CPUPROFILER_SCOPE(SkeletalMeshMerge);

		// TODO SKMPIN
		// TODO: Append FMeshes instead of merging them and implement a new op 
		// to format the data when copying to the USkeletalMesh render data (async). 
		// 
		// TODO: Append Skeletons and Pose
		// TODO: Append PhysicsBodies

		// The overlay material of a mesh is only the default of its slots without one. The result keeps the one of the base
		// mesh, so the added sections would fall back to it. Baking writes the one of the added mesh into those slots, so
		// they keep rendering what they did. Nothing to do when the added mesh has none or both meshes share it.
		const bool bBakeOverlayMaterial = bBakeAddedOverlayMaterial
			&& HasOverlayMaterial(AddedMesh.OverlayMaterial)
			&& !(AddedMesh.OverlayMaterial == Result.OverlayMaterial);

		TMap<uint32, uint32> AddedMeshIdMap; // Key is old Id. Value is new Id.
		
		// Merge Materials
		for (int32 Index = 0; Index < AddedMesh.MaterialSlotIds.Num(); ++Index)
		{
			const uint32 OldId = AddedMesh.MaterialSlotIds[Index];

			uint32 NewId;
			if (Result.MaterialSlotIds.Contains(OldId))
			{
				NewId = HashCombine(OldId, static_cast<uint32>(Index)); // Must be deterministic. Initial generation and streaming must match.
				while (NewId == 0 || Result.MaterialSlotIds.Contains(NewId) || AddedMesh.MaterialSlotIds.Contains(NewId))
				{
					++NewId;
				}

				AddedMeshIdMap.Add(OldId, NewId);
			}
			else
			{
				NewId = OldId;
			}
			
			Result.MaterialSlotIds.Add(NewId);
			Result.MaterialSlotMaterials.Add(AddedMesh.MaterialSlotMaterials[Index]);

			const TVariant<FCacheAddress, TManagedPtr<const FMaterial>>& SlotOverlayMaterial = AddedMesh.MaterialSlotOverlayMaterials[Index];
			Result.MaterialSlotOverlayMaterials.Add(bBakeOverlayMaterial && !HasOverlayMaterial(SlotOverlayMaterial) ? AddedMesh.OverlayMaterial : SlotOverlayMaterial);
			Result.MaterialSlotNames.Add(AddedMesh.MaterialSlotNames[Index]);
			Result.MaterialSlotUVChannelDensities.Add(AddedMesh.MaterialSlotUVChannelDensities[Index]);
		}

		// Merge LODs
		const int32 NumLODs = FMath::Max(Result.LODs.Num(), AddedMesh.LODs.Num());
		Result.LODs.SetNum(NumLODs);

		for (int32 LODIndex = 0; LODIndex < NumLODs; ++LODIndex)
		{
			if (AddedMesh.LODs.IsValidIndex(LODIndex) && AddedMesh.LODs[LODIndex])
			{
				if (Result.LODs[LODIndex])
				{
					TManagedPtr<FLOD> MutableLOD = CloneOrTakeOver<FLOD>(MoveTemp(Result.LODs[LODIndex]));
					TManagedPtr<FLOD> AddedLOD = CloneOrTakeOver<FLOD>(MoveTemp(AddedMesh.LODs[LODIndex]));
					
					for (TManagedPtr<const FMesh>& Mesh : AddedLOD->Meshes)
					{
						if (Mesh && Mesh->GetVertexCount())
						{
							MutableLOD->Meshes.Add(RemapAddedMeshSurfaceIds(Mesh, AddedMeshIdMap));
						}
					}

					Result.LODs[LODIndex] = MutableLOD;
				}
				else if (AddedMeshIdMap.IsEmpty())
				{
					// The base mesh has no LOD here and no material slot was moved, so the added LOD can be
					// taken as it is.
					Result.LODs[LODIndex] = AddedMesh.LODs[LODIndex];
				}
				else
				{
					// The base mesh has no LOD here, but the surfaces of the added one still have to be
					// remapped or they would resolve to the base mesh material slots.
					TManagedPtr<FLOD> AddedLOD = CloneOrTakeOver<FLOD>(MoveTemp(AddedMesh.LODs[LODIndex]));

					for (TManagedPtr<const FMesh>& Mesh : AddedLOD->Meshes)
					{
						if (Mesh)
						{
							Mesh = RemapAddedMeshSurfaceIds(Mesh, AddedMeshIdMap);
						}
					}

					Result.LODs[LODIndex] = AddedLOD;
				}
			}
		}
	}	
}
