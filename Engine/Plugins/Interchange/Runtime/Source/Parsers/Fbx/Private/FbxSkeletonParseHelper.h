// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Types/InterchangeLODMeshData.h"


class UInterchangeBaseNodeContainer;
class UInterchangeTransformNode;
class UInterchangeBoneNode;
class UInterchangeSceneNode;

struct FInterchangeLODMeshDataExtended : public FInterchangeLODMeshData
{
	UInterchangeTransformNode* OriginalInstantiatingNode;
	bool bOriginalNodeVisible = true;

	FInterchangeLODMeshDataExtended(
		const FString& InMeshUid, const FString& InSceneNodeName,
		const FTransform& InTransform, const FTransform& InGeometricTransform,
		const FTransform& InPivotTransform,
		UInterchangeTransformNode* InOriginalInstantiatingNode,
		bool bInOriginalNodeVisible)
		: FInterchangeLODMeshData(InMeshUid, InSceneNodeName, InTransform, InGeometricTransform, InPivotTransform)
		, OriginalInstantiatingNode(InOriginalInstantiatingNode)
		, bOriginalNodeVisible(bInOriginalNodeVisible)
	{
	}

};

namespace UE
{
	namespace Interchange
	{
		struct FFbxSkeletonParseHelper
		{
			struct FSkeletonHelper
			{
				//Given that the Skeleton(Bones) is(are) removed from the Scene Hierarchy and the Meshes are expected to be instantiated on the Skeleton directly (aka the RootJointNode), these mean:
				// - if the mesh is instantiated outside of the skeleton, then we have to offset the mesh's transform by the Scene transform of the Skeleton.
				// - If the mesh is instantiated on the Bones, then we have to calculate the 'Relative Tranfrom' for the mesh within the skeleton.
				// In both instances we apply the InverseGlobalTransform to acquire the correct Transform.

				bool bIsSetup = false;

				FString SkeletonUid = TEXT("");
				UInterchangeBoneNode* RootJointNode = nullptr; //Shall be the identifer for the Skeleton.
				FTransform InverseGlobalTransform; //Of the RootJointNode's Parent Node.
													//So that we can calculate the Relative Transform
													//	Mesh Local → [GlobalTransform] → World → [InverseGlobalTransform] → Skeleton-Relative
													//	[GlobalTransform] = FInterchangeLODMeshData.Transform (pure global, no Geo/Pivot baked in)

				UInterchangeSceneNode* SkeletonInstantiatingNode = nullptr; // if it stays null it means that the Skeleton does not have a direct Scene Node parent.
																			//	in this case we have to create a SceneNode that shall instantiate the SKM.

				//MeshTransforms are transferred to RootJointNode's local space in ProcessSkeletons.
				TArray<FInterchangeLODMeshDataExtended> LODMeshData;
				//LODGroups := {InstantiatingNode, LODMeshesPerLODIndices}
				TMap<UInterchangeTransformNode*, TMap<int32, TArray<FInterchangeLODMeshData>>> LODGroups;

				FSkeletonHelper()
				{
					InverseGlobalTransform.SetIdentity();
				}
			};

			void AddSkeleton(UInterchangeBoneNode* RootJointNode, const FTransform& SkeletonInverseGlobalTransform, UInterchangeSceneNode* SkeletonInstantiatingNode);

			FSkeletonHelper& GetSkeletonForUID(const FString& SkeletonUID);

			//Updates LODMeshData transforms, creates Interchange objects where needed and setsup instantiations.
			void ProcessSkeletons(UInterchangeBaseNodeContainer& NodeContainer);

			/**
			* If data parsing is driven by Node hierarchy, then we can track the SkeletonUid that is being processed.
			* No need to reverse track it from the JointNode up the chain.
			*	(FBX SDK is using such mechanism, while UFbx doesn't and thus ignores this variable.)
			*/
			FString CurrentlyTraversedSkeletonUid;
		private:
			//FString is the Skeleotn ID, aka the RootJointNode's UID.
			TMap<FString, FSkeletonHelper> Skeletons;
		};
	}//ns Interchange
}//ns UE
