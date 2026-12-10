// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RefCounted.h"

#include "PassthroughObject.h"
#include "Operations.h"
#include "MuR/SystemTypes.h"
#include "MuR/TVariant.h"

#include "MuR/MutableMeshUVChannelInfo.h"
#include "MuR/Mesh.h"

#include "Math/Matrix.h"
#include "UObject/NameTypes.h"

#include "Math/BoxSphereBounds.h"

class UPhysicsAsset;
class USkeletalMesh;
class USkeletalMeshLODSettings;
class USkeleton;


namespace UE::Mutable::Private
{
	class FAnimClass;
	class FLOD;
	class FMaterial;

	/** Data of a single LOD in FSkeletalMeshInitialGenerationData. */
	struct FSkeletalMeshLODInitialGenerationData
	{
		/** Range in the FSkeletalMeshInitialGenerationData::ActiveBones array */
		uint32 FirstActiveBone = 0;
		uint32 ActiveBoneCount = 0;

		/** Range in the FSkeletalMeshInitialGenerationData::BoneMaps array */
		uint32 FirstBoneMap = 0;
		uint32 BoneMapCount = 0;
	};

	/** Data of an FSkeletalMesh gathered from the meshes of its LODs during the initial generation.
	  *
	  * Built at conversion time so that the USkeletalMesh generation does not have to inspect the meshes. */
	struct FSkeletalMeshInitialGenerationData
	{
		/** Data of each LOD. Indexed by LOD index. Only LODs from FirstLODAvailable onwards are filled. */
		TArray<FSkeletalMeshLODInitialGenerationData> LODs;

		/** Unique names of all bones required by the meshes of the available LODs. */
		TArray<FName> GlobalBoneNames;

		/** Inverse of the transform of each one of the GlobalBoneNames. 1:1 with GlobalBoneNames. */
		TArray<FMatrix44f> BonePoses;

		/** Bones required by each LOD, as indices to GlobalBoneNames. Ranges are defined by the LODs array. */
		TArray<uint16> ActiveBones;

		/** Bones referenced by the LODs' surfaces, as indices to GlobalBoneNames. Ranges are defined by the LODs array. */
		TArray<uint16> BoneMaps;

		/** Skeletons used by the meshes of the available LODs. To be merged into the final skeleton. */
		TArray<UE::Tasks::TTask<TStrongObjectPtr<USkeleton>>> SkeletonObjects;

		/** Sockets of the meshes of the available LODs. Unique by name. */
		TArray<FMeshSocket> Sockets;

		/** Physics assets used by the meshes of the available LODs. */
		TArray<UE::Tasks::TTask<TStrongObjectPtr<UPhysicsAsset>>> PhysicsAssets;

		/** Physics bodies of the meshes of the available LODs, merged into a single body. */
		TManagedPtr<const FPhysicsBody> PhysicsBody;

		/** Asset user data of the meshes of the available LODs. */
		TArray<UE::Tasks::TTask<TStrongObjectPtr<UAssetUserData>>> AssetUserData;
	};

	class FSkeletalMesh : public FResource
	{
	public:
		// FResource interface
		virtual int32 GetDataSize() const override { return 0; };
		
		TManagedPtr<FSkeletalMesh> Clone() const
		{
			TManagedPtr<FSkeletalMesh> New = MakeManaged<FSkeletalMesh>();

			New->PassthroughObject = PassthroughObject;
			New->PostProcessAnimClass = PostProcessAnimClass;
			New->PostProcessAnimLODThreshold = PostProcessAnimLODThreshold;
			New->PhysicsAsset = PhysicsAsset;
			New->ShadowPhysicsAsset = ShadowPhysicsAsset;
			New->bEnablePerPolyCollision = bEnablePerPolyCollision;

			// Shallow copy, LODs and Materials are not necessarily owned by the FSkeletalMesh.
			New->LODs = LODs;	
			New->MaterialSlotMaterials = MaterialSlotMaterials;
			New->MaterialSlotOverlayMaterials = MaterialSlotOverlayMaterials;

			New->MaterialSlotNames = MaterialSlotNames;
			New->MaterialSlotIds = MaterialSlotIds;
			New->MaterialSlotUVChannelDensities = MaterialSlotUVChannelDensities;

			New->FirstLODAvailable = FirstLODAvailable;
			New->FirstLODResident = FirstLODResident;

			New->Bounds = Bounds;

			New->MinLODs = MinLODs;
			New->MinQualityLevelLODs = MinQualityLevelLODs;
		
			New->bAllowCPUAccess = bAllowCPUAccess;
			New->bSupportUniformlyDistributedSampling = bSupportUniformlyDistributedSampling;

			New->LODSettings = LODSettings;
			New->Skeleton = Skeleton;

			New->InitialGenerationData = InitialGenerationData;

			New->Name = Name;
			
			New->SkeletalMeshAddress = SkeletalMeshAddress;

			New->OverlayMaterial = OverlayMaterial;
			New->OverlayMaterialMaxDrawDistance = OverlayMaterialMaxDrawDistance;

			return New;
		}

		/** Lazy, as the Overlay Material: resolved by SKO_CONVERT and AC_SKELETALMESH_BREAK. Address 0 means none. */
		TVariant<FCacheAddress, TManagedPtr<const FAnimClass>> PostProcessAnimClass;

		/** Post Process Anim Blueprint LOD threshold of the source mesh asset. INDEX_NONE for Skeletal Mesh Make nodes (no pin yet). */
		int32 PostProcessAnimLODThreshold = INDEX_NONE;

    	UE::Tasks::TTask<TStrongObjectPtr<USkeletalMesh>> PassthroughObject;

		UE::Tasks::TTask<TStrongObjectPtr<UPhysicsAsset>> PhysicsAsset;

		UE::Tasks::TTask<TStrongObjectPtr<UPhysicsAsset>> ShadowPhysicsAsset;

		UE::Tasks::TTask<TStrongObjectPtr<USkeletalMeshLODSettings>> LODSettings;

		UE::Tasks::TTask<TStrongObjectPtr<USkeleton>> Skeleton;
		
		TVariant<FCacheAddress, TManagedPtr<const FMaterial>> OverlayMaterial;
		float OverlayMaterialMaxDrawDistance = 0.0f;

		bool bEnablePerPolyCollision = false;

		TArray<TManagedPtr<const FLOD>> LODs;
		
		TArray<TVariant<FCacheAddress, TManagedPtr<const FMaterial>>> MaterialSlotMaterials;

		/** Overlay material of each material slot. 1:1 with MaterialSlotMaterials. A slot without an overlay material
		  * holds the address 0, which produces no material. */
		TArray<TVariant<FCacheAddress, TManagedPtr<const FMaterial>>> MaterialSlotOverlayMaterials;

		TArray<FName> MaterialSlotNames;
		TArray<uint32> MaterialSlotIds;

		TArray<FMutableMeshUVChannelInfo> MaterialSlotUVChannelDensities;

		uint8 FirstLODAvailable = MAX_uint8; // TODO SKMPIN SKO Only
		uint8 FirstLODResident = MAX_uint8; // TODO SKMPIN SKO Only

		/** Bounds measured on the lowest detail resident LOD at conversion time. Left zeroed when no resident LOD
		  * carried vertex data. */
		FBoxSphereBounds Bounds = FBoxSphereBounds(ForceInitToZero);

		FPerPlatformInt MinLODs;
		FPerQualityLevelInt MinQualityLevelLODs;
		
		/** Per LOD settings authored on the Skeletal Mesh Object Make node. Both are NumLODs entries long. */
		TArray<bool> bAllowCPUAccess;
		TArray<bool> bSupportUniformlyDistributedSampling;

		FName Name; // TODO SKMPIN SKO Only

		FOperation::ADDRESS SkeletalMeshAddress = 0; // TODO: Temp SKMPIN SKO Only.

		/** Data required to build the final USkeletalMesh. Only filled during the initial generation. */
		FSkeletalMeshInitialGenerationData InitialGenerationData; // TODO SKMPIN SKO Only
	};
}

