// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "FbxInclude.h"

/** Forward declarations */
namespace UE::Interchange::Private
{
	class FPayloadContextBase;
	struct FFbxJointMeshBindPoseGenerator;
}
class UInterchangeBaseNodeContainer;
class UInterchangeMeshLODContainerNode;
class UInterchangeMeshNode;
class UInterchangeBoneNode;
class UInterchangeSceneNode;
class UInterchangeSkeletalAnimationTrackNode;
class UInterchangeTransformNode;
struct FInterchangeLODMeshData;

namespace UE
{
	namespace Interchange
	{
		struct FFbxLODGroupParseHelper;
		struct FFbxSkeletonParseHelper;

		namespace Private
		{
			class FFbxParser;
			struct FMorphTargetAnimationBuildingData;

			class FFbxScene
			{
			public:
				explicit FFbxScene(FFbxParser& InParser)
					: Parser(InParser)
				{}

				void AddHierarchy(FbxScene* SDKScene, UInterchangeBaseNodeContainer& NodeContainer, TMap<FString, TSharedPtr<FPayloadContextBase, ESPMode::ThreadSafe>>& PayloadContexts);
				void AddAnimation(FbxScene* SDKScene, UInterchangeBaseNodeContainer& NodeContainer, TMap<FString, TSharedPtr<FPayloadContextBase, ESPMode::ThreadSafe>>& PayloadContexts);
				void AddMorphTargetAnimations(FbxScene* SDKScene, UInterchangeBaseNodeContainer& NodeContainer, TMap<FString, TSharedPtr<FPayloadContextBase, ESPMode::ThreadSafe>>& PayloadContexts, const TArray<FMorphTargetAnimationBuildingData>& MorphTargetAnimationsBuildingData);
				
				struct FRootJointInfo
				{
					FRootJointInfo(bool InValue) : bValidBindPose(InValue) {}
					const bool bValidBindPose;
				};

			protected:

				void CreateMeshNodeReference(UInterchangeSceneNode* UnrealSceneNode, const UInterchangeMeshNode* MeshNode, const FTransform& GeometricTransform, const FTransform& PivotNodeTransform);
				void CreateCameraNodeReference(UInterchangeSceneNode* UnrealSceneNode, FbxNodeAttribute* NodeAttribute, UInterchangeBaseNodeContainer& NodeContainer);
				void CreateLightNodeReference(UInterchangeSceneNode* UnrealSceneNode, FbxNodeAttribute* NodeAttribute, UInterchangeBaseNodeContainer& NodeContainer);

				void AddHierarchyRecursively(UInterchangeTransformNode* UnrealParentNode
					, FbxNode* Node
					, FbxScene* SDKScene
					, UInterchangeBaseNodeContainer& NodeContainer
					, TMap<FString, TSharedPtr<FPayloadContextBase, ESPMode::ThreadSafe>>& PayloadContexts
					, const TArray<FbxNode*>& ForceJointNodes
					, bool& bBadBindPoseMessageDisplay
					, FFbxJointMeshBindPoseGenerator& FbxJointMeshBindPoseGenerator
					, FFbxSkeletonParseHelper& SkeletonParseHelper);

				void AddAnimationRecursively(FbxNode* Node
					, FbxScene* SDKScene
					, UInterchangeBaseNodeContainer& NodeContainer
					, TMap<FString, TSharedPtr<FPayloadContextBase, ESPMode::ThreadSafe>>& PayloadContexts
					, UInterchangeSkeletalAnimationTrackNode* SkeletalAnimationTrackNode, bool SkeletalAnimationAddedToContainer
					, const FString& RootSceneNodeUid, const TSet<FString>& SkeletonRootNodeUids
					, const int32& AnimationIndex
					, const TArray<FbxNode*>& ForceJointNodes);


				UInterchangeTransformNode* CreateUnrealNode(UInterchangeTransformNode* UnrealParentNode
					, FbxNode* Node
					, FbxScene* SDKScene
					, UInterchangeBaseNodeContainer& NodeContainer
					, const TArray<FbxNode*>& ForceJointNodes
					, bool& bBadBindPoseMessageDisplay
					, FFbxJointMeshBindPoseGenerator& FbxJointMeshBindPoseGenerator
					, FFbxSkeletonParseHelper& SkeletonParseHelper);

				void AddSkeleton(FFbxSkeletonParseHelper& SkeletonParseHelper
					, UInterchangeTransformNode* UnrealParentNode
					, UInterchangeBoneNode* RootJointNode
					, FbxNode* Node
					, FbxScene* SDKScene);

			private:

				template<typename T>
				T* CreateUnrealSceneNodeInternal(UInterchangeBaseNodeContainer& NodeContainer, const FString& NodeName, const FString& NodeUID, const FString& ParentNodeUID);

				void AddRigidAnimation(FbxNode* Node
					, const FbxScene* SDKScene
					, const int32& AnimationIndex
					, const UInterchangeTransformNode* UnrealNode
					, UInterchangeBaseNodeContainer& NodeContainer
					, TMap<FString, TSharedPtr<FPayloadContextBase, ESPMode::ThreadSafe>>& PayloadContexts) const;
				
				void FillCommonJointRootNode(FbxScene* SDKScene, const TArray<FbxNode*>& ForceJointNodes);

				void ParseMesh(UInterchangeBaseNodeContainer& NodeContainer
					, UInterchangeTransformNode* UnrealNode
					, FbxNode* Node
					, FbxNodeAttribute* NodeAttribute
					, FbxScene* SDKScene
					, FFbxSkeletonParseHelper& SkeletonParseHelper);

				void ParseMeshLODs(FFbxLODGroupParseHelper& LodGroupParseHelper
					, int32 LODIndex
					, FbxNode* Node
					, FbxScene* SDKScene);

				static TArray<FbxNode*> FindForceJointNode(FbxScene* SDKScene);
				static bool IsValidBindPose(FbxScene* SDKScene, FbxNode* RootJoint);

				TMap<FbxNode*, FRootJointInfo> CommonJointRootNodes;
				FFbxParser& Parser;
			};
		}//ns Private
	}//ns Interchange
}//ns UE
