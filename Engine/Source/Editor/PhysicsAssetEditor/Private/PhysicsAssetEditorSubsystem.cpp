// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PhysicsAssetEditorSubsystem.h"

#include "EditorScriptingHelpers.h"
#include "MeshUtilitiesCommon.h"
#include "PhysicsAssetUtils.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/SphereElem.h"
#include "PhysicsEngine/BoxElem.h"
#include "PhysicsEngine/SphylElem.h"
#include "Engine/SkeletalMesh.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/ConvexElem.h"
#include "PhysicsEngine/TaperedCapsuleElem.h"
#include "PhysicsEngine/BodyInstance.h"
#include "ScopedTransaction.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "IPhysicsAssetEditor.h"
#include "PhysicsAssetEditor.h"
#include "PhysicsAssetEditorModule.h"
#include "ReferenceSkeleton.h"
#include "MeshUtilitiesEngine.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Package.h"
#include "AnimPose.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/Skeleton.h"
#include "AnimationRuntime.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkinWeightVertexBuffer.h"
#include "Rendering/PositionVertexBuffer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PhysicsAssetEditorSubsystem)

#define LOCTEXT_NAMESPACE "PhysicsAssetEditorSubsystem"

UPhysicsAssetEditorSubsystem::UPhysicsAssetEditorSubsystem()
{
}

// ---------------------------------------------------------------------------
// Active Editor Context
// ---------------------------------------------------------------------------

UPhysicsAsset* UPhysicsAssetEditorSubsystem::GetActiveEditorPhysicsAsset() const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!AssetEditorSubsystem)
	{
		return nullptr;
	}

	// Find all open Physics Assets and their editors, tracking the most recently activated one
	UPhysicsAsset* MostRecentPhysicsAsset = nullptr;
	double MostRecentActivationTime = 0.0;

	TArray<UObject*> EditedAssets = AssetEditorSubsystem->GetAllEditedAssets();
	for (UObject* Asset : EditedAssets)
	{
		if (UPhysicsAsset* PhysAsset = Cast<UPhysicsAsset>(Asset))
		{
			// Find the editor for this physics asset
			IAssetEditorInstance* Editor = AssetEditorSubsystem->FindEditorForAsset(PhysAsset, false);
			if (Editor)
			{
				double ActivationTime = Editor->GetLastActivationTime();
				if (ActivationTime > MostRecentActivationTime)
				{
					MostRecentActivationTime = ActivationTime;
					MostRecentPhysicsAsset = PhysAsset;
				}
			}
		}
	}

	return MostRecentPhysicsAsset;
}

USkeletalMesh* UPhysicsAssetEditorSubsystem::GetPhysicsAssetSkeletalMesh(const UPhysicsAsset* PhysicsAsset) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	if (!PhysicsAsset)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetPhysicsAssetSkeletalMesh: PhysicsAsset is null.");
		return nullptr;
	}

	return PhysicsAsset->GetPreviewMesh();
}

// ---------------------------------------------------------------------------
// Validation helpers
// ---------------------------------------------------------------------------

bool UPhysicsAssetEditorSubsystem::ValidatePhysicsAsset(const UPhysicsAsset* PhysicsAsset, const TCHAR* FunctionName) const
{
	if (!EditorScriptingHelpers::CheckIfInEditorAndPIE())
	{
		return false;
	}

	if (!PhysicsAsset)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: PhysicsAsset is null.", FunctionName);
		return false;
	}

	return true;
}

bool UPhysicsAssetEditorSubsystem::ValidateBodyIndex(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, const TCHAR* FunctionName) const
{
	if (!ValidatePhysicsAsset(PhysicsAsset, FunctionName))
	{
		return false;
	}

	if (BodyIndex < 0 || BodyIndex >= PhysicsAsset->SkeletalBodySetups.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: BodyIndex %d is out of range [0, %d).", FunctionName, BodyIndex, PhysicsAsset->SkeletalBodySetups.Num());
		return false;
	}

	if(!IsValid(PhysicsAsset->SkeletalBodySetups[BodyIndex]))
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: SkeletalBodySetup at BodyIndex %d is null.", FunctionName, BodyIndex);
		return false;
	}

	return true;
}

bool UPhysicsAssetEditorSubsystem::ValidateConstraintIndex(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, const TCHAR* FunctionName) const
{
	if (!ValidatePhysicsAsset(PhysicsAsset, FunctionName))
	{
		return false;
	}

	if (ConstraintIndex < 0 || ConstraintIndex >= PhysicsAsset->ConstraintSetup.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: ConstraintIndex %d is out of range [0, %d).", FunctionName, ConstraintIndex, PhysicsAsset->ConstraintSetup.Num());
		return false;
	}

	if (!IsValid(PhysicsAsset->ConstraintSetup[ConstraintIndex]))
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: ConstraintSetup at ConstraintIndex %d is null.", FunctionName, ConstraintIndex);
		return false;
	}

	return true;
}

// ---------------------------------------------------------------------------
// A. Query & Inspection
// ---------------------------------------------------------------------------

int32 UPhysicsAssetEditorSubsystem::GetBodyCount(const UPhysicsAsset* PhysicsAsset) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("GetBodyCount")))
	{
		return -1;
	}

	return PhysicsAsset->SkeletalBodySetups.Num();
}

TArray<FName> UPhysicsAssetEditorSubsystem::GetAllBodyNames(const UPhysicsAsset* PhysicsAsset) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	TArray<FName> Result;

	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("GetAllBodyNames")))
	{
		return Result;
	}

	Result.Reserve(PhysicsAsset->SkeletalBodySetups.Num());
	for (const USkeletalBodySetup* BodySetup : PhysicsAsset->SkeletalBodySetups)
	{
		if (BodySetup)
		{
			Result.Add(BodySetup->BoneName);
		}
	}

	return Result;
}

int32 UPhysicsAssetEditorSubsystem::FindBodyIndex(const UPhysicsAsset* PhysicsAsset, FName BoneName) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("FindBodyIndex")))
	{
		return INDEX_NONE;
	}

	return PhysicsAsset->FindBodyIndex(BoneName);
}

FName UPhysicsAssetEditorSubsystem::GetBodyBoneName(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyBoneName")))
	{
		return NAME_None;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->BoneName;
}

TEnumAsByte<EPhysicsType> UPhysicsAssetEditorSubsystem::GetBodyPhysicsType(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyPhysicsType")))
	{
		return PhysType_Default;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->PhysicsType;
}

int32 UPhysicsAssetEditorSubsystem::GetConstraintCount(const UPhysicsAsset* PhysicsAsset) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("GetConstraintCount")))
	{
		return -1;
	}

	return PhysicsAsset->ConstraintSetup.Num();
}

int32 UPhysicsAssetEditorSubsystem::FindConstraintIndex(const UPhysicsAsset* PhysicsAsset, FName ConstraintName) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("FindConstraintIndex")))
	{
		return INDEX_NONE;
	}

	return PhysicsAsset->FindConstraintIndex(ConstraintName);
}

int32 UPhysicsAssetEditorSubsystem::FindConstraintByBoneNames(const UPhysicsAsset* PhysicsAsset, FName Bone1Name, FName Bone2Name) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("FindConstraintByBoneNames")))
	{
		return INDEX_NONE;
	}

	return PhysicsAsset->FindConstraintIndex(Bone1Name, Bone2Name);
}

void UPhysicsAssetEditorSubsystem::GetConstraintBoneNames(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FName& OutBone1Name, FName& OutBone2Name) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutBone1Name = NAME_None;
	OutBone2Name = NAME_None;

	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintBoneNames")))
	{
		return;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	OutBone1Name = CI.ConstraintBone1;
	OutBone2Name = CI.ConstraintBone2;
}

bool UPhysicsAssetEditorSubsystem::IsCollisionEnabledBetween(const UPhysicsAsset* PhysicsAsset, int32 BodyIndexA, int32 BodyIndexB) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndexA, TEXT("IsCollisionEnabledBetween")) ||
		!ValidateBodyIndex(PhysicsAsset, BodyIndexB, TEXT("IsCollisionEnabledBetween")))
	{
		return false;
	}

	return PhysicsAsset->IsCollisionEnabled(BodyIndexA, BodyIndexB);
}

int32 UPhysicsAssetEditorSubsystem::GetPrimitiveCount(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetPrimitiveCount")))
	{
		return -1;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.GetElementCount(ShapeType);
}

TArray<int32> UPhysicsAssetEditorSubsystem::GetBodyIndicesBelow(const UPhysicsAsset* PhysicsAsset, const USkeletalMesh* SkelMesh, FName BoneName, bool bIncludeParent) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	TArray<int32> Result;

	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("GetBodyIndicesBelow")))
	{
		return Result;
	}

	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetBodyIndicesBelow: SkeletalMesh is null.");
		return Result;
	}

	PhysicsAsset->GetBodyIndicesBelow(Result, BoneName, SkelMesh, bIncludeParent);
	return Result;
}

int32 UPhysicsAssetEditorSubsystem::FindParentBodyIndex(const UPhysicsAsset* PhysicsAsset, const USkeletalMesh* SkelMesh, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("FindParentBodyIndex")))
	{
		return INDEX_NONE;
	}

	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "FindParentBodyIndex: SkeletalMesh is null.");
		return INDEX_NONE;
	}

	const FReferenceSkeleton& RefSkeleton = SkelMesh->GetRefSkeleton();
	const FName BoneName = PhysicsAsset->SkeletalBodySetups[BodyIndex]->BoneName;
	int32 BoneIndex = RefSkeleton.FindBoneIndex(BoneName);

	if (BoneIndex == INDEX_NONE)
	{
		return INDEX_NONE;
	}

	// Walk up the skeleton hierarchy until we find a bone that has a physics body
	BoneIndex = RefSkeleton.GetParentIndex(BoneIndex);
	while (BoneIndex != INDEX_NONE)
	{
		const FName ParentBoneName = RefSkeleton.GetBoneName(BoneIndex);
		const int32 ParentBodyIndex = PhysicsAsset->FindBodyIndex(ParentBoneName);
		if (ParentBodyIndex != INDEX_NONE)
		{
			return ParentBodyIndex;
		}
		BoneIndex = RefSkeleton.GetParentIndex(BoneIndex);
	}

	return INDEX_NONE;
}

// ---------------------------------------------------------------------------
// A2. Skeleton Query
// ---------------------------------------------------------------------------

int32 UPhysicsAssetEditorSubsystem::GetSkeletonBoneCount(const USkeletalMesh* SkelMesh) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSkeletonBoneCount: SkeletalMesh is null.");
		return -1;
	}

	return SkelMesh->GetRefSkeleton().GetRawBoneNum();
}

FName UPhysicsAssetEditorSubsystem::GetSkeletonBoneName(const USkeletalMesh* SkelMesh, int32 BoneIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSkeletonBoneName: SkeletalMesh is null.");
		return NAME_None;
	}

	const FReferenceSkeleton& RefSkeleton = SkelMesh->GetRefSkeleton();
	if (BoneIndex < 0 || BoneIndex >= RefSkeleton.GetRawBoneNum())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSkeletonBoneName: BoneIndex %d is out of range [0, %d).", BoneIndex, RefSkeleton.GetRawBoneNum());
		return NAME_None;
	}

	return RefSkeleton.GetBoneName(BoneIndex);
}

int32 UPhysicsAssetEditorSubsystem::FindSkeletonBoneIndex(const USkeletalMesh* SkelMesh, FName BoneName) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "FindSkeletonBoneIndex: SkeletalMesh is null.");
		return INDEX_NONE;
	}

	return SkelMesh->GetRefSkeleton().FindBoneIndex(BoneName);
}

int32 UPhysicsAssetEditorSubsystem::GetSkeletonBoneParentIndex(const USkeletalMesh* SkelMesh, int32 BoneIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSkeletonBoneParentIndex: SkeletalMesh is null.");
		return INDEX_NONE;
	}

	const FReferenceSkeleton& RefSkeleton = SkelMesh->GetRefSkeleton();
	if (BoneIndex < 0 || BoneIndex >= RefSkeleton.GetRawBoneNum())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSkeletonBoneParentIndex: BoneIndex %d is out of range [0, %d).", BoneIndex, RefSkeleton.GetRawBoneNum());
		return INDEX_NONE;
	}

	return RefSkeleton.GetParentIndex(BoneIndex);
}

FVector UPhysicsAssetEditorSubsystem::GetSkeletonBoneLocalTranslation(const USkeletalMesh* SkelMesh, int32 BoneIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSkeletonBoneLocalTranslation: SkeletalMesh is null.");
		return FVector::ZeroVector;
	}

	const FReferenceSkeleton& RefSkeleton = SkelMesh->GetRefSkeleton();
	if (BoneIndex < 0 || BoneIndex >= RefSkeleton.GetRawBoneNum())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSkeletonBoneLocalTranslation: BoneIndex %d is out of range [0, %d).", BoneIndex, RefSkeleton.GetRawBoneNum());
		return FVector::ZeroVector;
	}

	return FVector(RefSkeleton.GetRefBonePose()[BoneIndex].GetTranslation());
}

FRotator UPhysicsAssetEditorSubsystem::GetSkeletonBoneLocalRotation(const USkeletalMesh* SkelMesh, int32 BoneIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSkeletonBoneLocalRotation: SkeletalMesh is null.");
		return FRotator::ZeroRotator;
	}

	const FReferenceSkeleton& RefSkeleton = SkelMesh->GetRefSkeleton();
	if (BoneIndex < 0 || BoneIndex >= RefSkeleton.GetRawBoneNum())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSkeletonBoneLocalRotation: BoneIndex %d is out of range [0, %d).", BoneIndex, RefSkeleton.GetRawBoneNum());
		return FRotator::ZeroRotator;
	}

	return RefSkeleton.GetRefBonePose()[BoneIndex].Rotator();
}

FTransform UPhysicsAssetEditorSubsystem::GetSkeletonBoneComponentSpaceTransform(const USkeletalMesh* SkelMesh, int32 BoneIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSkeletonBoneComponentSpaceTransform: SkeletalMesh is null.");
		return FTransform::Identity;
	}

	const FReferenceSkeleton& RefSkeleton = SkelMesh->GetRefSkeleton();
	if (BoneIndex < 0 || BoneIndex >= RefSkeleton.GetRawBoneNum())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSkeletonBoneComponentSpaceTransform: BoneIndex %d is out of range [0, %d).", BoneIndex, RefSkeleton.GetRawBoneNum());
		return FTransform::Identity;
	}

	// Compose local transforms from this bone up to the root
	FTransform ComponentSpaceTransform = FTransform(RefSkeleton.GetRefBonePose()[BoneIndex]);
	int32 ParentIndex = RefSkeleton.GetParentIndex(BoneIndex);
	while (ParentIndex != INDEX_NONE)
	{
		ComponentSpaceTransform = ComponentSpaceTransform * FTransform(RefSkeleton.GetRefBonePose()[ParentIndex]);
		ParentIndex = RefSkeleton.GetParentIndex(ParentIndex);
	}

	return ComponentSpaceTransform;
}

// ---------------------------------------------------------------------------
// A3. Mesh Vertex Data
// ---------------------------------------------------------------------------

TArray<FVector> UPhysicsAssetEditorSubsystem::GetBoneVertices(const USkeletalMesh* SkelMesh, FName BoneName, bool bDominantOnly, int32 LodIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	TArray<FVector> Result;

	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetBoneVertices: SkeletalMesh is null.");
		return Result;
	}

	const int32 BoneIndex = SkelMesh->GetRefSkeleton().FindBoneIndex(BoneName);
	if (BoneIndex == INDEX_NONE)
	{
		UE_LOGF(LogPhysicsAssetEditor, Warning, "GetBoneVertices: Bone '%ls' not found in SkeletalMesh '%ls'.", *BoneName.ToString(), *SkelMesh->GetName());
		return Result;
	}

	TArray<FBoneVertInfo> Infos;
	FMeshUtilitiesEngine::CalcBoneVertInfos(const_cast<USkeletalMesh*>(SkelMesh), Infos, bDominantOnly, LodIndex);

	if (!Infos.IsValidIndex(BoneIndex))
	{
		return Result;
	}

	const TArray<FVector3f>& Positions = Infos[BoneIndex].Positions;
	Result.Reserve(Positions.Num());
	for (const FVector3f& Pos : Positions)
	{
		Result.Add(FVector(Pos));
	}

	return Result;
}

TArray<FVector> UPhysicsAssetEditorSubsystem::GetBoneVerticesWeighted(const USkeletalMesh* SkelMesh, const TArray<FName>& BoneNames, float MinWeight, int32 LodIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	TArray<FVector> Result;

	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetBoneVerticesWeighted: SkeletalMesh is null.");
		return Result;
	}

	if (BoneNames.Num() == 0)
	{
		UE_LOGF(LogPhysicsAssetEditor, Warning, "GetBoneVerticesWeighted: BoneNames array is empty.");
		return Result;
	}

	// Resolve bone indices
	TArray<int32> BoneIndices;
	BoneIndices.Reserve(BoneNames.Num());
	const FReferenceSkeleton& RefSkeleton = SkelMesh->GetRefSkeleton();

	for (const FName& BoneName : BoneNames)
	{
		const int32 BoneIndex = RefSkeleton.FindBoneIndex(BoneName);
		if (BoneIndex != INDEX_NONE)
		{
			BoneIndices.Add(BoneIndex);
		}
		else
		{
			UE_LOGF(LogPhysicsAssetEditor, Warning, "GetBoneVerticesWeighted: Bone '%ls' not found in skeleton.", *BoneName.ToString());
		}
	}

	if (BoneIndices.Num() == 0)
	{
		UE_LOGF(LogPhysicsAssetEditor, Warning, "GetBoneVerticesWeighted: No valid bones found.");
		return Result;
	}

	// Get LOD render data
	const FSkeletalMeshRenderData* RenderData = SkelMesh->GetResourceForRendering();
	if (!RenderData || !RenderData->LODRenderData.IsValidIndex(LodIndex))
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetBoneVerticesWeighted: LOD %d is not valid.", LodIndex);
		return Result;
	}

	const FSkeletalMeshLODRenderData& LODData = RenderData->LODRenderData[LodIndex];
	const FSkinWeightVertexBuffer* SkinWeightBuffer = LODData.GetSkinWeightVertexBuffer();
	const FPositionVertexBuffer& PositionBuffer = LODData.StaticVertexBuffers.PositionVertexBuffer;

	if (!SkinWeightBuffer)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetBoneVerticesWeighted: Skin weight buffer is null.");
		return Result;
	}

	// Get component space transforms for the bones
	TArray<FTransform> ComponentSpaceTransforms;
	FAnimationRuntime::FillUpComponentSpaceTransforms(RefSkeleton, RefSkeleton.GetRefBonePose(), ComponentSpaceTransforms);

	// Iterate through all vertices
	const uint32 NumVertices = PositionBuffer.GetNumVertices();
	Result.Reserve(NumVertices / 4); // Rough estimate

	for (uint32 VertexIndex = 0; VertexIndex < NumVertices; ++VertexIndex)
	{
		// Check if this vertex has sufficient weight to any of our target bones
		bool bIncludeVertex = false;
		const int32 NumInfluences = SkinWeightBuffer->GetMaxBoneInfluences();

		for (int32 InfluenceIndex = 0; InfluenceIndex < NumInfluences; ++InfluenceIndex)
		{
			const int32 BoneIndex = SkinWeightBuffer->GetBoneIndex(VertexIndex, InfluenceIndex);
			const uint16 WeightU16 = SkinWeightBuffer->GetBoneWeight(VertexIndex, InfluenceIndex);
			const float Weight = static_cast<float>(WeightU16) / 255.0f;

			// Check if this bone is one of our target bones and has sufficient weight
			if (BoneIndices.Contains(BoneIndex) && Weight >= MinWeight)
			{
				bIncludeVertex = true;
				break;
			}
		}

		if (bIncludeVertex)
		{
			// Get vertex position in component space
			const FVector3f LocalPos = PositionBuffer.VertexPosition(VertexIndex);
			Result.Add(FVector(LocalPos));
		}
	}

	UE_LOGF(LogPhysicsAssetEditor, Verbose, "GetBoneVerticesWeighted: Found %d vertices with weights >= %.3f for %d bones.",
		Result.Num(), MinWeight, BoneNames.Num());

	return Result;
}

// ---------------------------------------------------------------------------
// A4. Capsule Fitting
// ---------------------------------------------------------------------------

namespace UE::PhysicsAssetEditor::Private
{
	/**
	 * Shared helper: given an array of perpendicular distances, compute radius at a given percentile
	 * plus median and max diagnostics. Returns false if the array is empty.
	 */
	static bool ComputeRadiusFromDistances(
		TArray<float>& PerpDistances,
		float InlierPercentile,
		float& OutRadius,
		float& OutMedianRadius,
		float& OutMaxRadius,
		int32& OutNumInlierVertices)
	{
		const int32 Count = PerpDistances.Num();
		if (Count == 0)
		{
			return false;
		}

		PerpDistances.Sort();

		OutMaxRadius = PerpDistances.Last();

		// Median
		if (Count % 2 == 1)
		{
			OutMedianRadius = PerpDistances[Count / 2];
		}
		else
		{
			OutMedianRadius = (PerpDistances[Count / 2 - 1] + PerpDistances[Count / 2]) * 0.5f;
		}

		// Percentile radius
		const float ClampedPercentile = FMath::Clamp(InlierPercentile, 0.0f, 1.0f);
		const int32 PercentileIndex = FMath::Clamp(
			FMath::FloorToInt32(static_cast<float>(Count) * ClampedPercentile) - 1,
			0, Count - 1);

		OutRadius = PerpDistances[PercentileIndex];
		OutNumInlierVertices = PercentileIndex + 1;

		return true;
	}
} // namespace UE::PhysicsAssetEditor::Private

FPhysicsAssetCapsuleFitResult UPhysicsAssetEditorSubsystem::ComputeFittedCapsule(
	const USkeletalMesh* SkelMesh,
	int32 BoneIndex,
	int32 ChildBoneIndex,
	float InlierPercentile,
	bool bDominantOnly,
	int32 LodIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	FPhysicsAssetCapsuleFitResult Result;

	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "ComputeFittedCapsule: SkeletalMesh is null.");
		return Result;
	}

	const FReferenceSkeleton& RefSkeleton = SkelMesh->GetRefSkeleton();
	const int32 BoneCount = RefSkeleton.GetRawBoneNum();

	if (BoneIndex < 0 || BoneIndex >= BoneCount)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "ComputeFittedCapsule: BoneIndex %d is out of range [0, %d).", BoneIndex, BoneCount);
		return Result;
	}

	if (ChildBoneIndex < 0 || ChildBoneIndex >= BoneCount)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "ComputeFittedCapsule: ChildBoneIndex %d is out of range [0, %d).", ChildBoneIndex, BoneCount);
		return Result;
	}

	// Get the child bone's local translation relative to its parent -- this defines the axis
	const FVector ChildLocalTranslation = FVector(RefSkeleton.GetRefBonePose()[ChildBoneIndex].GetTranslation());
	const float AxisLength = ChildLocalTranslation.Size();

	if (AxisLength < UE_KINDA_SMALL_NUMBER)
	{
		UE_LOGF(LogPhysicsAssetEditor, Warning, "ComputeFittedCapsule: Child bone is at the same position as parent bone (zero-length axis).");
		return Result;
	}

	const FVector AxisDir = ChildLocalTranslation / AxisLength;

	// Gather bone-local vertices
	TArray<FBoneVertInfo> Infos;
	FMeshUtilitiesEngine::CalcBoneVertInfos(const_cast<USkeletalMesh*>(SkelMesh), Infos, bDominantOnly, LodIndex);

	if (!Infos.IsValidIndex(BoneIndex))
	{
		return Result;
	}

	const TArray<FVector3f>& Positions = Infos[BoneIndex].Positions;
	Result.NumVertices = Positions.Num();

	if (Positions.Num() == 0)
	{
		UE_LOGF(LogPhysicsAssetEditor, Warning, "ComputeFittedCapsule: Bone %d has no vertices.", BoneIndex);
		return Result;
	}

	// Compute perpendicular distances to the axis line
	TArray<float> PerpDistances;
	PerpDistances.Reserve(Positions.Num());

	for (const FVector3f& Pos : Positions)
	{
		const FVector V(Pos);
		const float ProjectionAlongAxis = FVector::DotProduct(V, AxisDir);
		const FVector ProjectedPoint = AxisDir * ProjectionAlongAxis;
		const float PerpDist = (V - ProjectedPoint).Size();
		PerpDistances.Add(PerpDist);
	}

	// Compute radius statistics
	float Radius, MedianRadius, MaxRadius;
	int32 NumInlierVertices;
	if (!UE::PhysicsAssetEditor::Private::ComputeRadiusFromDistances(
		PerpDistances, InlierPercentile, Radius, MedianRadius, MaxRadius, NumInlierVertices))
	{
		return Result;
	}

	// Center is midpoint along the axis
	Result.Center = ChildLocalTranslation * 0.5;
	Result.Rotation = FRotationMatrix::MakeFromZ(AxisDir).Rotator();
	Result.Radius = Radius;
	Result.Length = AxisLength;
	Result.NumInlierVertices = NumInlierVertices;
	Result.MaxRadius = MaxRadius;
	Result.MedianRadius = MedianRadius;
	Result.bIsValid = true;

	return Result;
}

FPhysicsAssetCapsuleFitResult UPhysicsAssetEditorSubsystem::ComputeFittedCapsulePCA(
	const USkeletalMesh* SkelMesh,
	int32 BoneIndex,
	float InlierPercentile,
	bool bDominantOnly,
	int32 LodIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	FPhysicsAssetCapsuleFitResult Result;

	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "ComputeFittedCapsulePCA: SkeletalMesh is null.");
		return Result;
	}

	const FReferenceSkeleton& RefSkeleton = SkelMesh->GetRefSkeleton();
	const int32 BoneCount = RefSkeleton.GetRawBoneNum();

	if (BoneIndex < 0 || BoneIndex >= BoneCount)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "ComputeFittedCapsulePCA: BoneIndex %d is out of range [0, %d).", BoneIndex, BoneCount);
		return Result;
	}

	// Gather bone-local vertices
	TArray<FBoneVertInfo> Infos;
	FMeshUtilitiesEngine::CalcBoneVertInfos(const_cast<USkeletalMesh*>(SkelMesh), Infos, bDominantOnly, LodIndex);

	if (!Infos.IsValidIndex(BoneIndex))
	{
		return Result;
	}

	const FBoneVertInfo& VertInfo = Infos[BoneIndex];
	const TArray<FVector3f>& Positions = VertInfo.Positions;
	Result.NumVertices = Positions.Num();

	if (Positions.Num() == 0)
	{
		UE_LOGF(LogPhysicsAssetEditor, Warning, "ComputeFittedCapsulePCA: Bone %d has no vertices.", BoneIndex);
		return Result;
	}

	// Compute centroid
	FVector Centroid = FVector::ZeroVector;
	for (const FVector3f& Pos : Positions)
	{
		Centroid += FVector(Pos);
	}
	Centroid /= static_cast<double>(Positions.Num());

	// Compute dominant eigenvector via engine PCA utilities
	const FMatrix CovarianceMatrix = FPhysicsAssetUtils::ComputeCovarianceMatrix(Positions);
	const FVector EigenVector = FPhysicsAssetUtils::ComputeEigenVector(CovarianceMatrix);

	if (EigenVector.IsNearlyZero())
	{
		UE_LOGF(LogPhysicsAssetEditor, Warning, "ComputeFittedCapsulePCA: Degenerate vertex distribution (zero eigenvector).");
		return Result;
	}

	// Project vertices onto the eigenvector to find axis extent and perpendicular distances
	float MinProjection = MAX_FLT;
	float MaxProjection = -MAX_FLT;

	TArray<float> PerpDistances;
	PerpDistances.Reserve(Positions.Num());

	for (const FVector3f& Pos : Positions)
	{
		const FVector V(Pos);
		const FVector FromCentroid = V - Centroid;
		const float Projection = FVector::DotProduct(FromCentroid, EigenVector);
		MinProjection = FMath::Min(MinProjection, Projection);
		MaxProjection = FMath::Max(MaxProjection, Projection);

		const FVector ProjectedPoint = Centroid + EigenVector * Projection;
		const float PerpDist = (V - ProjectedPoint).Size();
		PerpDistances.Add(PerpDist);
	}

	const float AxisLength = MaxProjection - MinProjection;

	if (AxisLength < UE_KINDA_SMALL_NUMBER)
	{
		UE_LOGF(LogPhysicsAssetEditor, Warning, "ComputeFittedCapsulePCA: Zero-length axis from PCA.");
		return Result;
	}

	// Compute radius statistics
	float Radius, MedianRadius, MaxRadius;
	int32 NumInlierVertices;
	if (!UE::PhysicsAssetEditor::Private::ComputeRadiusFromDistances(
		PerpDistances, InlierPercentile, Radius, MedianRadius, MaxRadius, NumInlierVertices))
	{
		return Result;
	}

	// Center is the centroid offset to the midpoint of the axis extent
	const float MidProjection = (MinProjection + MaxProjection) * 0.5f;
	Result.Center = Centroid + EigenVector * MidProjection;
	Result.Rotation = FRotationMatrix::MakeFromZ(EigenVector).Rotator();
	Result.Radius = Radius;
	Result.Length = AxisLength;
	Result.NumInlierVertices = NumInlierVertices;
	Result.MaxRadius = MaxRadius;
	Result.MedianRadius = MedianRadius;
	Result.bIsValid = true;

	return Result;
}

// ---------------------------------------------------------------------------
// B. Body Management
// ---------------------------------------------------------------------------

UPhysicsAsset* UPhysicsAssetEditorSubsystem::CreatePhysicsAsset(const FString& AssetPath, USkeletalMesh* SkelMesh)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	if (!EditorScriptingHelpers::CheckIfInEditorAndPIE())
	{
		return nullptr;
	}

	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "CreatePhysicsAsset: SkeletalMesh is null.");
		return nullptr;
	}

	if (AssetPath.IsEmpty())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "CreatePhysicsAsset: AssetPath is empty.");
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("CreatePhysicsAsset", "Create Physics Asset"));

	UPackage* Package = CreatePackage(*AssetPath);
	if (!Package)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "CreatePhysicsAsset: Failed to create package '%ls'.", *AssetPath);
		return nullptr;
	}

	const FName AssetName = FPackageName::GetShortFName(AssetPath);
	UPhysicsAsset* NewAsset = NewObject<UPhysicsAsset>(Package, AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!NewAsset)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "CreatePhysicsAsset: Failed to create UPhysicsAsset in package '%ls'.", *AssetPath);
		return nullptr;
	}

	NewAsset->SetPreviewMesh(SkelMesh);
	NewAsset->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(NewAsset);

	return NewAsset;
}

int32 UPhysicsAssetEditorSubsystem::CreateEmptyBody(UPhysicsAsset* PhysicsAsset, FName BoneName)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("CreateEmptyBody")))
	{
		return INDEX_NONE;
	}

	if (BoneName.IsNone())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "CreateEmptyBody: BoneName is None.");
		return INDEX_NONE;
	}

	FScopedTransaction Transaction(LOCTEXT("CreateEmptyBody", "Create Empty Physics Body"));
	PhysicsAsset->Modify();

	USkeletalBodySetup* NewBodySetup = NewObject<USkeletalBodySetup>(PhysicsAsset, NAME_None, RF_Transactional);
	NewBodySetup->BoneName = BoneName;
	NewBodySetup->CollisionTraceFlag = CTF_UseSimpleAsComplex;
	NewBodySetup->PhysicsType = PhysType_Default;

	const int32 NewBodyIndex = PhysicsAsset->SkeletalBodySetups.Add(NewBodySetup);

	PhysicsAsset->UpdateBodySetupIndexMap();
	PhysicsAsset->UpdateBoundsBodiesArray();
	PhysicsAsset->PostEditChange();

	return NewBodyIndex;
}

int32 UPhysicsAssetEditorSubsystem::CreateBody(UPhysicsAsset* PhysicsAsset, USkeletalMesh* SkelMesh, FName BoneName, const FPhysicsAssetCreateBodyOptions& Options)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("CreateBody")))
	{
		return INDEX_NONE;
	}

	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "CreateBody: SkeletalMesh is null.");
		return INDEX_NONE;
	}

	const FReferenceSkeleton& RefSkeleton = SkelMesh->GetRefSkeleton();
	const int32 BoneIndex = RefSkeleton.FindBoneIndex(BoneName);
	if (BoneIndex == INDEX_NONE)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "CreateBody: Bone '%ls' not found in SkeletalMesh '%ls'.", *BoneName.ToString(), *SkelMesh->GetName());
		return INDEX_NONE;
	}

	FScopedTransaction Transaction(LOCTEXT("CreateBody", "Create Physics Body"));
	PhysicsAsset->Modify();

	FPhysAssetCreateParams Params = Options.ToInternal();
	const int32 NewBodyIndex = FPhysicsAssetUtils::CreateNewBody(PhysicsAsset, BoneName, Params);
	if (NewBodyIndex != INDEX_NONE)
	{
		UBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[NewBodyIndex];

		FBoneVertInfo VertInfo;
		FPhysicsAssetUtils::CreateCollisionFromBone(BodySetup, SkelMesh, BoneIndex, Params, VertInfo, PhysicsAsset);
	}

	PhysicsAsset->UpdateBodySetupIndexMap();
	PhysicsAsset->UpdateBoundsBodiesArray();
	PhysicsAsset->PostEditChange();

	return NewBodyIndex;
}

bool UPhysicsAssetEditorSubsystem::CreateAllBodies(UPhysicsAsset* PhysicsAsset, USkeletalMesh* SkelMesh, const FPhysicsAssetCreateBodyOptions& Options)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("CreateAllBodies")))
	{
		return false;
	}

	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "CreateAllBodies: SkeletalMesh is null.");
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("CreateAllBodies", "Create All Physics Bodies"));
	PhysicsAsset->Modify();

	FPhysAssetCreateParams Params = Options.ToInternal();
	FText ErrorMessage;
	const bool bSuccess = FPhysicsAssetUtils::CreateFromSkeletalMesh(PhysicsAsset, SkelMesh, Params, ErrorMessage, /*bSetToMesh=*/false, /*bShowProgress=*/false);

	if (!bSuccess)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "CreateAllBodies: %ls", *ErrorMessage.ToString());
	}

	PhysicsAsset->PostEditChange();
	return bSuccess;
}

bool UPhysicsAssetEditorSubsystem::DeleteBody(UPhysicsAsset* PhysicsAsset, int32 BodyIndex)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("DeleteBody")))
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("DeleteBody", "Delete Physics Body"));
	PhysicsAsset->Modify();

	FPhysicsAssetUtils::DestroyBody(PhysicsAsset, BodyIndex);

	PhysicsAsset->UpdateBodySetupIndexMap();
	PhysicsAsset->UpdateBoundsBodiesArray();
	PhysicsAsset->PostEditChange();

	return true;
}

void UPhysicsAssetEditorSubsystem::SetBodyPhysicsType(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EPhysicsType> PhysicsType)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyPhysicsType")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyPhysicsType", "Set Body Physics Type"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->PhysicsType = PhysicsType;

	PhysicsAsset->PostEditChange();
}

int32 UPhysicsAssetEditorSubsystem::SetAllBodiesBelowPhysicsType(UPhysicsAsset* PhysicsAsset, const USkeletalMesh* SkelMesh, FName BoneName, TEnumAsByte<EPhysicsType> PhysicsType)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("SetAllBodiesBelowPhysicsType")))
	{
		return 0;
	}

	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetAllBodiesBelowPhysicsType: SkeletalMesh is null.");
		return 0;
	}

	TArray<int32> BodyIndices;
	PhysicsAsset->GetBodyIndicesBelow(BodyIndices, BoneName, SkelMesh, /*bIncludeParent=*/true);

	if (BodyIndices.Num() == 0)
	{
		return 0;
	}

	FScopedTransaction Transaction(LOCTEXT("SetAllBodiesBelowPhysicsType", "Set All Bodies Below Physics Type"));
	PhysicsAsset->Modify();

	int32 ModifiedCount = 0;
	for (const int32 Idx : BodyIndices)
	{
		if (PhysicsAsset->SkeletalBodySetups.IsValidIndex(Idx))
		{
			PhysicsAsset->SkeletalBodySetups[Idx]->PhysicsType = PhysicsType;
			++ModifiedCount;
		}
	}

	PhysicsAsset->PostEditChange();
	return ModifiedCount;
}

float UPhysicsAssetEditorSubsystem::GetBodyMassOverride(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyMassOverride")))
	{
		return 0.f;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.GetMassOverride();
}

bool UPhysicsAssetEditorSubsystem::SetBodyMassOverride(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float MassInKg)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyMassOverride")))
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyMassOverride", "Set Body Mass Override"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.SetMassOverride(MassInKg, /*bNewOverrideMass=*/true);

	PhysicsAsset->PostEditChange();
	return true;
}

void UPhysicsAssetEditorSubsystem::RotateBodyPrimitives(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FRotator DeltaRotation)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("RotateBodyPrimitives")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RotateBodyPrimitives", "Rotate Body Primitives"));
	PhysicsAsset->Modify();

	const FQuat DeltaQuat(DeltaRotation);
	FKAggregateGeom& AggGeom = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom;

	for (FKSphereElem& Elem : AggGeom.SphereElems)
	{
		Elem.Center = DeltaQuat.RotateVector(Elem.Center);
	}

	for (FKBoxElem& Elem : AggGeom.BoxElems)
	{
		Elem.Center = DeltaQuat.RotateVector(Elem.Center);
		Elem.Rotation = (DeltaQuat * FQuat(Elem.Rotation)).Rotator();
	}

	for (FKSphylElem& Elem : AggGeom.SphylElems)
	{
		Elem.Center = DeltaQuat.RotateVector(Elem.Center);
		Elem.Rotation = (DeltaQuat * FQuat(Elem.Rotation)).Rotator();
	}

	for (FKConvexElem& Elem : AggGeom.ConvexElems)
	{
		for (FVector& Vertex : Elem.VertexData)
		{
			Vertex = DeltaQuat.RotateVector(Vertex);
		}
		Elem.UpdateElemBox();
	}

	for (FKTaperedCapsuleElem& Elem : AggGeom.TaperedCapsuleElems)
	{
		Elem.Center = DeltaQuat.RotateVector(Elem.Center);
		Elem.Rotation = (DeltaQuat * FQuat(Elem.Rotation)).Rotator();
	}

	PhysicsAsset->PostEditChange();
}

// ---------------------------------------------------------------------------
// B2. Body Physics Properties
// ---------------------------------------------------------------------------

// --- Damping ---

float UPhysicsAssetEditorSubsystem::GetBodyLinearDamping(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyLinearDamping")))
	{
		return 0.f;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.LinearDamping;
}

void UPhysicsAssetEditorSubsystem::SetBodyLinearDamping(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float LinearDamping)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyLinearDamping")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyLinearDamping", "Set Body Linear Damping"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.LinearDamping = LinearDamping;

	PhysicsAsset->PostEditChange();
}

float UPhysicsAssetEditorSubsystem::GetBodyAngularDamping(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyAngularDamping")))
	{
		return 0.f;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.AngularDamping;
}

void UPhysicsAssetEditorSubsystem::SetBodyAngularDamping(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float AngularDamping)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyAngularDamping")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyAngularDamping", "Set Body Angular Damping"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.AngularDamping = AngularDamping;

	PhysicsAsset->PostEditChange();
}

// --- Center of Mass ---

FVector UPhysicsAssetEditorSubsystem::GetBodyCenterOfMassOffset(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyCenterOfMassOffset")))
	{
		return FVector::ZeroVector;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.COMNudge;
}

void UPhysicsAssetEditorSubsystem::SetBodyCenterOfMassOffset(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FVector COMOffset)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyCenterOfMassOffset")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyCenterOfMassOffset", "Set Body Center of Mass Offset"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.COMNudge = COMOffset;

	PhysicsAsset->PostEditChange();
}

// --- Mass ---

float UPhysicsAssetEditorSubsystem::GetBodyMassScale(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyMassScale")))
	{
		return 0.f;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.MassScale;
}

void UPhysicsAssetEditorSubsystem::SetBodyMassScale(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float MassScale)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyMassScale")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyMassScale", "Set Body Mass Scale"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.MassScale = MassScale;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyMassOverrideEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyMassOverrideEnabled")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bOverrideMass;
}

// --- Inertia ---

FVector UPhysicsAssetEditorSubsystem::GetBodyInertiaTensorScale(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyInertiaTensorScale")))
	{
		return FVector::OneVector;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.InertiaTensorScale;
}

void UPhysicsAssetEditorSubsystem::SetBodyInertiaTensorScale(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FVector InertiaTensorScale)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyInertiaTensorScale")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyInertiaTensorScale", "Set Body Inertia Tensor Scale"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.InertiaTensorScale = InertiaTensorScale;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyInertiaConditioningEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyInertiaConditioningEnabled")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.IsInertiaConditioningEnabled();
}

void UPhysicsAssetEditorSubsystem::SetBodyInertiaConditioningEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bEnabled)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyInertiaConditioningEnabled")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyInertiaConditioningEnabled", "Set Body Inertia Conditioning"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.SetInertiaConditioningEnabled(bEnabled);

	PhysicsAsset->PostEditChange();
}

// --- Velocity ---

float UPhysicsAssetEditorSubsystem::GetBodyMaxAngularVelocity(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyMaxAngularVelocity")))
	{
		return 0.f;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.MaxAngularVelocity;
}

void UPhysicsAssetEditorSubsystem::SetBodyMaxAngularVelocity(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float MaxAngularVelocity)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyMaxAngularVelocity")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyMaxAngularVelocity", "Set Body Max Angular Velocity"));
	PhysicsAsset->Modify();

	FBodyInstance& Instance = PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance;
	Instance.bOverrideMaxAngularVelocity = true;
	Instance.MaxAngularVelocity = MaxAngularVelocity;

	PhysicsAsset->PostEditChange();
}

float UPhysicsAssetEditorSubsystem::GetBodyMaxDepenetrationVelocity(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyMaxDepenetrationVelocity")))
	{
		return 0.f;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.GetMaxDepenetrationVelocity();
}

void UPhysicsAssetEditorSubsystem::SetBodyMaxDepenetrationVelocity(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float MaxDepenetrationVelocity)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyMaxDepenetrationVelocity")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyMaxDepenetrationVelocity", "Set Body Max Depenetration Velocity"));
	PhysicsAsset->Modify();

	FBodyInstance& Instance = PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance;
	Instance.SetOverrideMaxDepenetrationVelocity(true);
	Instance.SetMaxDepenetrationVelocity(MaxDepenetrationVelocity);

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyMaxAngularVelocityOverridden(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyMaxAngularVelocityOverridden")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bOverrideMaxAngularVelocity;
}

void UPhysicsAssetEditorSubsystem::SetBodyMaxAngularVelocityOverridden(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bOverride)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyMaxAngularVelocityOverridden")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyMaxAngularVelocityOverridden", "Set Body Max Angular Velocity Override"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bOverrideMaxAngularVelocity = bOverride;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyMaxDepenetrationVelocityOverridden(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyMaxDepenetrationVelocityOverridden")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.GetOverrideMaxDepenetrationVelocity();
}

void UPhysicsAssetEditorSubsystem::SetBodyMaxDepenetrationVelocityOverridden(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bOverride)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyMaxDepenetrationVelocityOverridden")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyMaxDepenetrationVelocityOverridden", "Set Body Max Depenetration Velocity Override"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.SetOverrideMaxDepenetrationVelocity(bOverride);

	PhysicsAsset->PostEditChange();
}

// --- Simulation Flags ---

bool UPhysicsAssetEditorSubsystem::IsBodySimulatePhysics(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodySimulatePhysics")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bSimulatePhysics;
}

void UPhysicsAssetEditorSubsystem::SetBodySimulatePhysics(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bSimulatePhysics)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodySimulatePhysics")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodySimulatePhysics", "Set Body Simulate Physics"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bSimulatePhysics = bSimulatePhysics;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyGravityEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyGravityEnabled")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bEnableGravity;
}

void UPhysicsAssetEditorSubsystem::SetBodyGravityEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bEnableGravity)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyGravityEnabled")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyGravityEnabled", "Set Body Gravity Enabled"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bEnableGravity = bEnableGravity;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyCCDEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyCCDEnabled")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bUseCCD;
}

void UPhysicsAssetEditorSubsystem::SetBodyCCDEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bUseCCD)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyCCDEnabled")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyCCDEnabled", "Set Body CCD Enabled"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bUseCCD = bUseCCD;

	PhysicsAsset->PostEditChange();
}

// --- Collision Notification ---

bool UPhysicsAssetEditorSubsystem::IsBodyNotifyRigidBodyCollisionEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyNotifyRigidBodyCollisionEnabled")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bNotifyRigidBodyCollision;
}

void UPhysicsAssetEditorSubsystem::SetBodyNotifyRigidBodyCollisionEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bNotifyCollision)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyNotifyRigidBodyCollisionEnabled")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyNotifyRigidBodyCollisionEnabled", "Set Body Notify Rigid Body Collision"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bNotifyRigidBodyCollision = bNotifyCollision;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyIgnoreAnalyticCollisionsEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyIgnoreAnalyticCollisionsEnabled")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bIgnoreAnalyticCollisions;
}

void UPhysicsAssetEditorSubsystem::SetBodyIgnoreAnalyticCollisionsEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bIgnoreAnalyticCollisions)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyIgnoreAnalyticCollisionsEnabled")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyIgnoreAnalyticCollisionsEnabled", "Set Body Ignore Analytic Collisions"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bIgnoreAnalyticCollisions = bIgnoreAnalyticCollisions;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodySmoothEdgeCollisionsEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodySmoothEdgeCollisionsEnabled")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bSmoothEdgeCollisions;
}

void UPhysicsAssetEditorSubsystem::SetBodySmoothEdgeCollisionsEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bSmoothEdgeCollisions)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodySmoothEdgeCollisionsEnabled")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodySmoothEdgeCollisionsEnabled", "Set Body Smooth Edge Collisions"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bSmoothEdgeCollisions = bSmoothEdgeCollisions;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyContactModificationEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyContactModificationEnabled")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bContactModification;
}

void UPhysicsAssetEditorSubsystem::SetBodyContactModificationEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bContactModification)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyContactModificationEnabled")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyContactModificationEnabled", "Set Body Contact Modification"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bContactModification = bContactModification;

	PhysicsAsset->PostEditChange();
}

// --- Axis Locking ---

bool UPhysicsAssetEditorSubsystem::IsBodyTranslationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyTranslationLocked")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockTranslation;
}

void UPhysicsAssetEditorSubsystem::SetBodyTranslationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockTranslation)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyTranslationLocked")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyTranslationLocked", "Set Body Translation Locked"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockTranslation = bLockTranslation;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyRotationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyRotationLocked")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockRotation;
}

void UPhysicsAssetEditorSubsystem::SetBodyRotationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockRotation)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyRotationLocked")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyRotationLocked", "Set Body Rotation Locked"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockRotation = bLockRotation;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyXTranslationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyXTranslationLocked")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockXTranslation;
}

void UPhysicsAssetEditorSubsystem::SetBodyXTranslationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockXTranslation)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyXTranslationLocked")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyXTranslationLocked", "Set Body X Translation Locked"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockXTranslation = bLockXTranslation;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyYTranslationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyYTranslationLocked")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockYTranslation;
}

void UPhysicsAssetEditorSubsystem::SetBodyYTranslationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockYTranslation)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyYTranslationLocked")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyYTranslationLocked", "Set Body Y Translation Locked"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockYTranslation = bLockYTranslation;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyZTranslationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyZTranslationLocked")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockZTranslation;
}

void UPhysicsAssetEditorSubsystem::SetBodyZTranslationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockZTranslation)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyZTranslationLocked")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyZTranslationLocked", "Set Body Z Translation Locked"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockZTranslation = bLockZTranslation;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyXRotationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyXRotationLocked")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockXRotation;
}

void UPhysicsAssetEditorSubsystem::SetBodyXRotationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockXRotation)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyXRotationLocked")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyXRotationLocked", "Set Body X Rotation Locked"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockXRotation = bLockXRotation;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyYRotationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyYRotationLocked")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockYRotation;
}

void UPhysicsAssetEditorSubsystem::SetBodyYRotationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockYRotation)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyYRotationLocked")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyYRotationLocked", "Set Body Y Rotation Locked"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockYRotation = bLockYRotation;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyZRotationLocked(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyZRotationLocked")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockZRotation;
}

void UPhysicsAssetEditorSubsystem::SetBodyZRotationLocked(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bLockZRotation)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyZRotationLocked")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyZRotationLocked", "Set Body Z Rotation Locked"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bLockZRotation = bLockZRotation;

	PhysicsAsset->PostEditChange();
}

// --- Advanced ---

bool UPhysicsAssetEditorSubsystem::IsBodyOneWayInteractionEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyOneWayInteractionEnabled")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.GetOneWayInteraction();
}

void UPhysicsAssetEditorSubsystem::SetBodyOneWayInteractionEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bOneWayInteraction)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyOneWayInteractionEnabled")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyOneWayInteractionEnabled", "Set Body One-Way Interaction"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.SetOneWayInteraction(bOneWayInteraction);

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyWalkableSlopeOverridden(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyWalkableSlopeOverridden")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.GetOverrideWalkableSlopeOnInstance();
}

void UPhysicsAssetEditorSubsystem::SetBodyWalkableSlopeOverridden(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bOverrideWalkableSlope)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyWalkableSlopeOverridden")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyWalkableSlopeOverridden", "Set Body Walkable Slope Override"));
	PhysicsAsset->Modify();

	FBodyInstance& Instance = PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance;
	// SetWalkableSlopeOverride sets both the override data and the flag.
	// To toggle just the flag, we read the current override and re-apply it with the desired flag value.
	Instance.SetWalkableSlopeOverride(Instance.GetWalkableSlopeOverride(), bOverrideWalkableSlope);

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsBodyPartialIslandSleepAllowed(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyPartialIslandSleepAllowed")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.GetAllowPartialIslandSleep();
}

void UPhysicsAssetEditorSubsystem::SetBodyPartialIslandSleepAllowed(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bAllowPartialIslandSleep)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyPartialIslandSleepAllowed")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyPartialIslandSleepAllowed", "Set Body Partial Island Sleep Allowed"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.SetAllowPartialIslandSleep(bAllowPartialIslandSleep);

	PhysicsAsset->PostEditChange();
}

// --- Sleep ---

bool UPhysicsAssetEditorSubsystem::IsBodyStartAwake(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("IsBodyStartAwake")))
	{
		return false;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bStartAwake;
}

void UPhysicsAssetEditorSubsystem::SetBodyStartAwake(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bStartAwake)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyStartAwake")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyStartAwake", "Set Body Start Awake"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.bStartAwake = bStartAwake;

	PhysicsAsset->PostEditChange();
}

float UPhysicsAssetEditorSubsystem::GetBodyCustomSleepThresholdMultiplier(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyCustomSleepThresholdMultiplier")))
	{
		return 0.f;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.CustomSleepThresholdMultiplier;
}

void UPhysicsAssetEditorSubsystem::SetBodyCustomSleepThresholdMultiplier(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float Multiplier)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyCustomSleepThresholdMultiplier")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyCustomSleepThresholdMultiplier", "Set Body Custom Sleep Threshold Multiplier"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.CustomSleepThresholdMultiplier = Multiplier;

	PhysicsAsset->PostEditChange();
}

float UPhysicsAssetEditorSubsystem::GetBodyStabilizationThresholdMultiplier(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyStabilizationThresholdMultiplier")))
	{
		return 0.f;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.StabilizationThresholdMultiplier;
}

void UPhysicsAssetEditorSubsystem::SetBodyStabilizationThresholdMultiplier(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, float Multiplier)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyStabilizationThresholdMultiplier")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyStabilizationThresholdMultiplier", "Set Body Stabilization Threshold Multiplier"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.StabilizationThresholdMultiplier = Multiplier;

	PhysicsAsset->PostEditChange();
}

// --- Solver ---

int32 UPhysicsAssetEditorSubsystem::GetBodyPositionSolverIterationCount(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyPositionSolverIterationCount")))
	{
		return 0;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.PositionSolverIterationCount;
}

int32 UPhysicsAssetEditorSubsystem::GetBodyVelocitySolverIterationCount(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyVelocitySolverIterationCount")))
	{
		return 0;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.VelocitySolverIterationCount;
}

void UPhysicsAssetEditorSubsystem::SetBodySolverIterationCounts(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 PositionIterations, int32 VelocityIterations)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodySolverIterationCounts")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodySolverIterationCounts", "Set Body Solver Iteration Counts"));
	PhysicsAsset->Modify();

	FBodyInstance& Instance = PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance;
	Instance.SetOverrideIterationCounts(true);
	Instance.PositionSolverIterationCount = static_cast<uint8>(FMath::Clamp(PositionIterations, 0, 255));
	Instance.VelocitySolverIterationCount = static_cast<uint8>(FMath::Clamp(VelocityIterations, 0, 255));

	PhysicsAsset->PostEditChange();
}

// ---------------------------------------------------------------------------
// C. Primitive / Shape Management
// ---------------------------------------------------------------------------

int32 UPhysicsAssetEditorSubsystem::AddSphereToBody(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FVector BoneSpacePosition, float Radius)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("AddSphereToBody")))
	{
		return INDEX_NONE;
	}

	FScopedTransaction Transaction(LOCTEXT("AddSphereToBody", "Add Sphere to Body"));
	PhysicsAsset->Modify();

	USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[BodyIndex];
	FKSphereElem NewElem;
	NewElem.Center = BoneSpacePosition;
	NewElem.Radius = Radius;
	const int32 NewIndex = BodySetup->AggGeom.SphereElems.Add(NewElem);

	PhysicsAsset->PostEditChange();
	return NewIndex;
}

int32 UPhysicsAssetEditorSubsystem::AddBoxToBody(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FVector BoneSpacePosition, FRotator BoneSpaceOrientation, FVector Extents)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("AddBoxToBody")))
	{
		return INDEX_NONE;
	}

	FScopedTransaction Transaction(LOCTEXT("AddBoxToBody", "Add Box to Body"));
	PhysicsAsset->Modify();

	USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[BodyIndex];
	FKBoxElem NewElem;
	NewElem.Center = BoneSpacePosition;
	NewElem.Rotation = BoneSpaceOrientation;
	NewElem.X = Extents.X;
	NewElem.Y = Extents.Y;
	NewElem.Z = Extents.Z;
	const int32 NewIndex = BodySetup->AggGeom.BoxElems.Add(NewElem);

	PhysicsAsset->PostEditChange();
	return NewIndex;
}

int32 UPhysicsAssetEditorSubsystem::AddCapsuleToBody(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FVector BoneSpacePosition, FRotator BoneSpaceOrientation, float Radius, float Length)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("AddCapsuleToBody")))
	{
		return INDEX_NONE;
	}

	FScopedTransaction Transaction(LOCTEXT("AddCapsuleToBody", "Add Capsule to Body"));
	PhysicsAsset->Modify();

	USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[BodyIndex];
	FKSphylElem NewElem;
	NewElem.Center = BoneSpacePosition;
	NewElem.Rotation = BoneSpaceOrientation;
	NewElem.Radius = Radius;
	NewElem.Length = Length;
	const int32 NewIndex = BodySetup->AggGeom.SphylElems.Add(NewElem);

	PhysicsAsset->PostEditChange();
	return NewIndex;
}

bool UPhysicsAssetEditorSubsystem::GetSphereProperties(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 SphereIndex,
	FVector& OutCenter, float& OutRadius) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutCenter = FVector::ZeroVector;
	OutRadius = 0.f;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetSphereProperties")))
	{
		return false;
	}

	const TArray<FKSphereElem>& SphereElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.SphereElems;
	if (SphereIndex < 0 || SphereIndex >= SphereElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSphereProperties: SphereIndex %d out of range [0, %d).", SphereIndex, SphereElems.Num());
		return false;
	}

	const FKSphereElem& Elem = SphereElems[SphereIndex];
	OutCenter = Elem.Center;
	OutRadius = Elem.Radius;
	return true;
}

bool UPhysicsAssetEditorSubsystem::SetSphereRadius(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 SphereIndex, float NewRadius)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetSphereRadius")))
	{
		return false;
	}

	TArray<FKSphereElem>& SphereElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.SphereElems;
	if (SphereIndex < 0 || SphereIndex >= SphereElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetSphereRadius: SphereIndex %d out of range [0, %d).", SphereIndex, SphereElems.Num());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetSphereRadius", "Set Sphere Radius"));
	PhysicsAsset->Modify();

	SphereElems[SphereIndex].Radius = NewRadius;

	PhysicsAsset->PostEditChange();
	return true;
}

bool UPhysicsAssetEditorSubsystem::SetSphereCenter(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 SphereIndex, FVector BoneSpacePosition)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetSphereCenter")))
	{
		return false;
	}

	TArray<FKSphereElem>& SphereElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.SphereElems;
	if (SphereIndex < 0 || SphereIndex >= SphereElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetSphereCenter: SphereIndex %d out of range [0, %d).", SphereIndex, SphereElems.Num());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetSphereCenter", "Set Sphere Center"));
	PhysicsAsset->Modify();

	SphereElems[SphereIndex].Center = BoneSpacePosition;

	PhysicsAsset->PostEditChange();
	return true;
}

bool UPhysicsAssetEditorSubsystem::GetSphereCenter(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 SphereIndex, FVector& OutCenter) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutCenter = FVector::ZeroVector;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetSphereCenter")))
	{
		return false;
	}

	const TArray<FKSphereElem>& SphereElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.SphereElems;
	if (SphereIndex < 0 || SphereIndex >= SphereElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetSphereCenter: SphereIndex %d out of range [0, %d).", SphereIndex, SphereElems.Num());
		return false;
	}

	OutCenter = SphereElems[SphereIndex].Center;
	return true;
}

bool UPhysicsAssetEditorSubsystem::GetBoxProperties(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 BoxIndex,
	FVector& OutCenter, FRotator& OutRotation, float& OutX, float& OutY, float& OutZ) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutCenter = FVector::ZeroVector;
	OutRotation = FRotator::ZeroRotator;
	OutX = 0.f;
	OutY = 0.f;
	OutZ = 0.f;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBoxProperties")))
	{
		return false;
	}

	const TArray<FKBoxElem>& BoxElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.BoxElems;
	if (BoxIndex < 0 || BoxIndex >= BoxElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetBoxProperties: BoxIndex %d out of range [0, %d).", BoxIndex, BoxElems.Num());
		return false;
	}

	const FKBoxElem& Elem = BoxElems[BoxIndex];
	OutCenter = Elem.Center;
	OutRotation = Elem.Rotation;
	OutX = Elem.X;
	OutY = Elem.Y;
	OutZ = Elem.Z;
	return true;
}

bool UPhysicsAssetEditorSubsystem::SetBoxExtents(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 BoxIndex, float X, float Y, float Z)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBoxExtents")))
	{
		return false;
	}

	TArray<FKBoxElem>& BoxElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.BoxElems;
	if (BoxIndex < 0 || BoxIndex >= BoxElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetBoxExtents: BoxIndex %d out of range [0, %d).", BoxIndex, BoxElems.Num());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBoxExtents", "Set Box Extents"));
	PhysicsAsset->Modify();

	BoxElems[BoxIndex].X = X;
	BoxElems[BoxIndex].Y = Y;
	BoxElems[BoxIndex].Z = Z;

	PhysicsAsset->PostEditChange();
	return true;
}

bool UPhysicsAssetEditorSubsystem::SetBoxCenter(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 BoxIndex, FVector BoneSpacePosition)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBoxCenter")))
	{
		return false;
	}

	TArray<FKBoxElem>& BoxElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.BoxElems;
	if (BoxIndex < 0 || BoxIndex >= BoxElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetBoxCenter: BoxIndex %d out of range [0, %d).", BoxIndex, BoxElems.Num());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBoxCenter", "Set Box Center"));
	PhysicsAsset->Modify();

	BoxElems[BoxIndex].Center = BoneSpacePosition;

	PhysicsAsset->PostEditChange();
	return true;
}

bool UPhysicsAssetEditorSubsystem::SetBoxRotation(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 BoxIndex, FRotator BoneSpaceOrientation)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBoxRotation")))
	{
		return false;
	}

	TArray<FKBoxElem>& BoxElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.BoxElems;
	if (BoxIndex < 0 || BoxIndex >= BoxElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetBoxRotation: BoxIndex %d out of range [0, %d).", BoxIndex, BoxElems.Num());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBoxRotation", "Set Box Rotation"));
	PhysicsAsset->Modify();

	BoxElems[BoxIndex].Rotation = BoneSpaceOrientation;

	PhysicsAsset->PostEditChange();
	return true;
}

bool UPhysicsAssetEditorSubsystem::GetBoxCenter(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 BoxIndex, FVector& OutCenter) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutCenter = FVector::ZeroVector;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBoxCenter")))
	{
		return false;
	}

	const TArray<FKBoxElem>& BoxElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.BoxElems;
	if (BoxIndex < 0 || BoxIndex >= BoxElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetBoxCenter: BoxIndex %d out of range [0, %d).", BoxIndex, BoxElems.Num());
		return false;
	}

	OutCenter = BoxElems[BoxIndex].Center;
	return true;
}

bool UPhysicsAssetEditorSubsystem::GetBoxRotation(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 BoxIndex, FRotator& OutRotation) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutRotation = FRotator::ZeroRotator;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBoxRotation")))
	{
		return false;
	}

	const TArray<FKBoxElem>& BoxElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.BoxElems;
	if (BoxIndex < 0 || BoxIndex >= BoxElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetBoxRotation: BoxIndex %d out of range [0, %d).", BoxIndex, BoxElems.Num());
		return false;
	}

	OutRotation = BoxElems[BoxIndex].Rotation;
	return true;
}

bool UPhysicsAssetEditorSubsystem::GetCapsuleProperties(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex,
	FVector& OutCenter, FRotator& OutRotation, float& OutRadius, float& OutLength) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutCenter = FVector::ZeroVector;
	OutRotation = FRotator::ZeroRotator;
	OutRadius = 0.f;
	OutLength = 0.f;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetCapsuleProperties")))
	{
		return false;
	}

	const TArray<FKSphylElem>& SphylElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.SphylElems;
	if (CapsuleIndex < 0 || CapsuleIndex >= SphylElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetCapsuleProperties: CapsuleIndex %d out of range [0, %d).", CapsuleIndex, SphylElems.Num());
		return false;
	}

	const FKSphylElem& Elem = SphylElems[CapsuleIndex];
	OutCenter = Elem.Center;
	OutRotation = Elem.Rotation;
	OutRadius = Elem.Radius;
	OutLength = Elem.Length;
	return true;
}

bool UPhysicsAssetEditorSubsystem::SetCapsuleRadius(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex, float NewRadius)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetCapsuleRadius")))
	{
		return false;
	}

	TArray<FKSphylElem>& SphylElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.SphylElems;
	if (CapsuleIndex < 0 || CapsuleIndex >= SphylElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetCapsuleRadius: CapsuleIndex %d out of range [0, %d).", CapsuleIndex, SphylElems.Num());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetCapsuleRadius", "Set Capsule Radius"));
	PhysicsAsset->Modify();

	SphylElems[CapsuleIndex].Radius = NewRadius;

	PhysicsAsset->PostEditChange();
	return true;
}

bool UPhysicsAssetEditorSubsystem::SetCapsuleCenter(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex, FVector BoneSpacePosition)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetCapsuleCenter")))
	{
		return false;
	}

	TArray<FKSphylElem>& SphylElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.SphylElems;
	if (CapsuleIndex < 0 || CapsuleIndex >= SphylElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetCapsuleCenter: CapsuleIndex %d out of range [0, %d).", CapsuleIndex, SphylElems.Num());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetCapsuleCenter", "Set Capsule Center"));
	PhysicsAsset->Modify();

	SphylElems[CapsuleIndex].Center = BoneSpacePosition;

	PhysicsAsset->PostEditChange();
	return true;
}

bool UPhysicsAssetEditorSubsystem::SetCapsuleRotation(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex, FRotator BoneSpaceOrientation)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetCapsuleRotation")))
	{
		return false;
	}

	TArray<FKSphylElem>& SphylElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.SphylElems;
	if (CapsuleIndex < 0 || CapsuleIndex >= SphylElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetCapsuleRotation: CapsuleIndex %d out of range [0, %d).", CapsuleIndex, SphylElems.Num());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetCapsuleRotation", "Set Capsule Rotation"));
	PhysicsAsset->Modify();

	SphylElems[CapsuleIndex].Rotation = BoneSpaceOrientation;

	PhysicsAsset->PostEditChange();
	return true;
}

bool UPhysicsAssetEditorSubsystem::GetCapsuleCenter(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex, FVector& OutCenter) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutCenter = FVector::ZeroVector;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetCapsuleCenter")))
	{
		return false;
	}

	const TArray<FKSphylElem>& SphylElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.SphylElems;
	if (CapsuleIndex < 0 || CapsuleIndex >= SphylElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetCapsuleCenter: CapsuleIndex %d out of range [0, %d).", CapsuleIndex, SphylElems.Num());
		return false;
	}

	OutCenter = SphylElems[CapsuleIndex].Center;
	return true;
}

bool UPhysicsAssetEditorSubsystem::GetCapsuleRotation(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex, FRotator& OutRotation) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutRotation = FRotator::ZeroRotator;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetCapsuleRotation")))
	{
		return false;
	}

	const TArray<FKSphylElem>& SphylElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.SphylElems;
	if (CapsuleIndex < 0 || CapsuleIndex >= SphylElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetCapsuleRotation: CapsuleIndex %d out of range [0, %d).", CapsuleIndex, SphylElems.Num());
		return false;
	}

	OutRotation = SphylElems[CapsuleIndex].Rotation;
	return true;
}

bool UPhysicsAssetEditorSubsystem::SetCapsuleLength(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 CapsuleIndex, float NewLength)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetCapsuleLength")))
	{
		return false;
	}

	TArray<FKSphylElem>& SphylElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.SphylElems;
	if (CapsuleIndex < 0 || CapsuleIndex >= SphylElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetCapsuleLength: CapsuleIndex %d out of range [0, %d).", CapsuleIndex, SphylElems.Num());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetCapsuleLength", "Set Capsule Length"));
	PhysicsAsset->Modify();

	SphylElems[CapsuleIndex].Length = NewLength;

	PhysicsAsset->PostEditChange();
	return true;
}

bool UPhysicsAssetEditorSubsystem::DeletePrimitive(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("DeletePrimitive")))
	{
		return false;
	}

	USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[BodyIndex];
	FKAggregateGeom& AggGeom = BodySetup->AggGeom;

	// Validate the primitive index for the given shape type
	const int32 ElemCount = AggGeom.GetElementCount(ShapeType);
	if (PrimitiveIndex < 0 || PrimitiveIndex >= ElemCount)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "DeletePrimitive: PrimitiveIndex %d out of range [0, %d) for shape type %d.", PrimitiveIndex, ElemCount, (int32)ShapeType);
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("DeletePrimitive", "Delete Physics Primitive"));
	PhysicsAsset->Modify();

	switch (ShapeType)
	{
	case EAggCollisionShape::Sphere:
		AggGeom.SphereElems.RemoveAt(PrimitiveIndex);
		break;
	case EAggCollisionShape::Box:
		AggGeom.BoxElems.RemoveAt(PrimitiveIndex);
		break;
	case EAggCollisionShape::Sphyl:
		AggGeom.SphylElems.RemoveAt(PrimitiveIndex);
		break;
	case EAggCollisionShape::Convex:
		AggGeom.ConvexElems.RemoveAt(PrimitiveIndex);
		break;
	case EAggCollisionShape::TaperedCapsule:
		AggGeom.TaperedCapsuleElems.RemoveAt(PrimitiveIndex);
		break;
	case EAggCollisionShape::LevelSet:
		AggGeom.LevelSetElems.RemoveAt(PrimitiveIndex);
		break;
	case EAggCollisionShape::SkinnedLevelSet:
		AggGeom.SkinnedLevelSetElems.RemoveAt(PrimitiveIndex);
		break;
	case EAggCollisionShape::MLLevelSet:
		AggGeom.MLLevelSetElems.RemoveAt(PrimitiveIndex);
		break;
	case EAggCollisionShape::SkinnedTriangleMesh:
		AggGeom.SkinnedTriangleMeshElems.RemoveAt(PrimitiveIndex);
		break;
	default:
		UE_LOGF(LogPhysicsAssetEditor, Error, "DeletePrimitive: Unsupported shape type %d.", (int32)ShapeType);
		return false;
	}

	PhysicsAsset->PostEditChange();
	return true;
}

int32 UPhysicsAssetEditorSubsystem::AddTaperedCapsuleToBody(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FVector BoneSpacePosition, FRotator BoneSpaceOrientation, float Radius0, float Radius1, float Length)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("AddTaperedCapsuleToBody")))
	{
		return INDEX_NONE;
	}

	FScopedTransaction Transaction(LOCTEXT("AddTaperedCapsuleToBody", "Add Tapered Capsule to Body"));
	PhysicsAsset->Modify();

	USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[BodyIndex];
	FKTaperedCapsuleElem NewElem;
	NewElem.Center = BoneSpacePosition;
	NewElem.Rotation = BoneSpaceOrientation;
	NewElem.Radius0 = Radius0;
	NewElem.Radius1 = Radius1;
	NewElem.Length = Length;
	const int32 NewIndex = BodySetup->AggGeom.TaperedCapsuleElems.Add(NewElem);

	PhysicsAsset->PostEditChange();
	return NewIndex;
}

bool UPhysicsAssetEditorSubsystem::GetTaperedCapsuleProperties(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 TaperedCapsuleIndex,
	FVector& OutCenter, FRotator& OutRotation, float& OutRadius0, float& OutRadius1, float& OutLength) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutCenter = FVector::ZeroVector;
	OutRotation = FRotator::ZeroRotator;
	OutRadius0 = 0.f;
	OutRadius1 = 0.f;
	OutLength = 0.f;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetTaperedCapsuleProperties")))
	{
		return false;
	}

	const TArray<FKTaperedCapsuleElem>& TaperedCapsuleElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.TaperedCapsuleElems;
	if (TaperedCapsuleIndex < 0 || TaperedCapsuleIndex >= TaperedCapsuleElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetTaperedCapsuleProperties: TaperedCapsuleIndex %d out of range [0, %d).", TaperedCapsuleIndex, TaperedCapsuleElems.Num());
		return false;
	}

	const FKTaperedCapsuleElem& Elem = TaperedCapsuleElems[TaperedCapsuleIndex];
	OutCenter = Elem.Center;
	OutRotation = Elem.Rotation;
	OutRadius0 = Elem.Radius0;
	OutRadius1 = Elem.Radius1;
	OutLength = Elem.Length;
	return true;
}

bool UPhysicsAssetEditorSubsystem::GetTaperedCapsuleCenter(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 TaperedCapsuleIndex, FVector& OutCenter) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutCenter = FVector::ZeroVector;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetTaperedCapsuleCenter")))
	{
		return false;
	}

	const TArray<FKTaperedCapsuleElem>& TaperedCapsuleElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.TaperedCapsuleElems;
	if (TaperedCapsuleIndex < 0 || TaperedCapsuleIndex >= TaperedCapsuleElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetTaperedCapsuleCenter: TaperedCapsuleIndex %d out of range [0, %d).", TaperedCapsuleIndex, TaperedCapsuleElems.Num());
		return false;
	}

	OutCenter = TaperedCapsuleElems[TaperedCapsuleIndex].Center;
	return true;
}

bool UPhysicsAssetEditorSubsystem::SetTaperedCapsuleCenter(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 TaperedCapsuleIndex, FVector BoneSpacePosition)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetTaperedCapsuleCenter")))
	{
		return false;
	}

	TArray<FKTaperedCapsuleElem>& TaperedCapsuleElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.TaperedCapsuleElems;
	if (TaperedCapsuleIndex < 0 || TaperedCapsuleIndex >= TaperedCapsuleElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetTaperedCapsuleCenter: TaperedCapsuleIndex %d out of range [0, %d).", TaperedCapsuleIndex, TaperedCapsuleElems.Num());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetTaperedCapsuleCenter", "Set Tapered Capsule Center"));
	PhysicsAsset->Modify();

	TaperedCapsuleElems[TaperedCapsuleIndex].Center = BoneSpacePosition;

	PhysicsAsset->PostEditChange();
	return true;
}

bool UPhysicsAssetEditorSubsystem::GetTaperedCapsuleRotation(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 TaperedCapsuleIndex, FRotator& OutRotation) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutRotation = FRotator::ZeroRotator;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetTaperedCapsuleRotation")))
	{
		return false;
	}

	const TArray<FKTaperedCapsuleElem>& TaperedCapsuleElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.TaperedCapsuleElems;
	if (TaperedCapsuleIndex < 0 || TaperedCapsuleIndex >= TaperedCapsuleElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetTaperedCapsuleRotation: TaperedCapsuleIndex %d out of range [0, %d).", TaperedCapsuleIndex, TaperedCapsuleElems.Num());
		return false;
	}

	OutRotation = TaperedCapsuleElems[TaperedCapsuleIndex].Rotation;
	return true;
}

bool UPhysicsAssetEditorSubsystem::SetTaperedCapsuleRotation(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 TaperedCapsuleIndex, FRotator BoneSpaceOrientation)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetTaperedCapsuleRotation")))
	{
		return false;
	}

	TArray<FKTaperedCapsuleElem>& TaperedCapsuleElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.TaperedCapsuleElems;
	if (TaperedCapsuleIndex < 0 || TaperedCapsuleIndex >= TaperedCapsuleElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetTaperedCapsuleRotation: TaperedCapsuleIndex %d out of range [0, %d).", TaperedCapsuleIndex, TaperedCapsuleElems.Num());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetTaperedCapsuleRotation", "Set Tapered Capsule Rotation"));
	PhysicsAsset->Modify();

	TaperedCapsuleElems[TaperedCapsuleIndex].Rotation = BoneSpaceOrientation;

	PhysicsAsset->PostEditChange();
	return true;
}

int32 UPhysicsAssetEditorSubsystem::AddConvexToBody(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, const TArray<FVector>& Vertices, FTransform Transform)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("AddConvexToBody")))
	{
		return INDEX_NONE;
	}

	FScopedTransaction Transaction(LOCTEXT("AddConvexToBody", "Add Convex to Body"));
	PhysicsAsset->Modify();

	USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[BodyIndex];
	FKConvexElem NewElem;
	NewElem.VertexData = Vertices;
	NewElem.SetTransform(Transform);
	NewElem.UpdateElemBox();
	const int32 NewIndex = BodySetup->AggGeom.ConvexElems.Add(NewElem);

	PhysicsAsset->PostEditChange();
	return NewIndex;
}

bool UPhysicsAssetEditorSubsystem::GetConvexProperties(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 ConvexIndex,
	TArray<FVector>& OutVertices, FTransform& OutTransform) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutVertices.Reset();
	OutTransform = FTransform::Identity;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetConvexProperties")))
	{
		return false;
	}

	const TArray<FKConvexElem>& ConvexElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.ConvexElems;
	if (ConvexIndex < 0 || ConvexIndex >= ConvexElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetConvexProperties: ConvexIndex %d out of range [0, %d).", ConvexIndex, ConvexElems.Num());
		return false;
	}

	const FKConvexElem& Elem = ConvexElems[ConvexIndex];
	OutVertices = Elem.VertexData;
	OutTransform = Elem.GetTransform();
	return true;
}

bool UPhysicsAssetEditorSubsystem::GetConvexTransform(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 ConvexIndex, FTransform& OutTransform) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutTransform = FTransform::Identity;

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetConvexTransform")))
	{
		return false;
	}

	const TArray<FKConvexElem>& ConvexElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.ConvexElems;
	if (ConvexIndex < 0 || ConvexIndex >= ConvexElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetConvexTransform: ConvexIndex %d out of range [0, %d).", ConvexIndex, ConvexElems.Num());
		return false;
	}

	OutTransform = ConvexElems[ConvexIndex].GetTransform();
	return true;
}

bool UPhysicsAssetEditorSubsystem::SetConvexTransform(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, int32 ConvexIndex, const FTransform& Transform)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetConvexTransform")))
	{
		return false;
	}

	TArray<FKConvexElem>& ConvexElems = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom.ConvexElems;
	if (ConvexIndex < 0 || ConvexIndex >= ConvexElems.Num())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetConvexTransform: ConvexIndex %d out of range [0, %d).", ConvexIndex, ConvexElems.Num());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConvexTransform", "Set Convex Transform"));
	PhysicsAsset->Modify();

	ConvexElems[ConvexIndex].SetTransform(Transform);

	PhysicsAsset->PostEditChange();
	return true;
}

int32 UPhysicsAssetEditorSubsystem::CopyPrimitivesToBody(UPhysicsAsset* SourcePhysicsAsset, int32 SourceBodyIndex,
	UPhysicsAsset* TargetPhysicsAsset, int32 TargetBodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(SourcePhysicsAsset, SourceBodyIndex, TEXT("CopyPrimitivesToBody(Source)")))
	{
		return -1;
	}
	if (!ValidateBodyIndex(TargetPhysicsAsset, TargetBodyIndex, TEXT("CopyPrimitivesToBody(Target)")))
	{
		return -1;
	}

	const FKAggregateGeom& SourceGeom = SourcePhysicsAsset->SkeletalBodySetups[SourceBodyIndex]->AggGeom;

	FScopedTransaction Transaction(LOCTEXT("CopyPrimitivesToBody", "Copy Primitives to Body"));
	TargetPhysicsAsset->Modify();

	FKAggregateGeom& TargetGeom = TargetPhysicsAsset->SkeletalBodySetups[TargetBodyIndex]->AggGeom;

	int32 CopiedCount = 0;

	switch (ShapeType)
	{
	case EAggCollisionShape::Sphere:
		for (const FKSphereElem& Elem : SourceGeom.SphereElems)
		{
			TargetGeom.SphereElems.Add(Elem);
			++CopiedCount;
		}
		break;
	case EAggCollisionShape::Box:
		for (const FKBoxElem& Elem : SourceGeom.BoxElems)
		{
			TargetGeom.BoxElems.Add(Elem);
			++CopiedCount;
		}
		break;
	case EAggCollisionShape::Sphyl:
		for (const FKSphylElem& Elem : SourceGeom.SphylElems)
		{
			TargetGeom.SphylElems.Add(Elem);
			++CopiedCount;
		}
		break;
	case EAggCollisionShape::Convex:
		for (const FKConvexElem& Elem : SourceGeom.ConvexElems)
		{
			TargetGeom.ConvexElems.Add(Elem);
			++CopiedCount;
		}
		break;
	case EAggCollisionShape::TaperedCapsule:
		for (const FKTaperedCapsuleElem& Elem : SourceGeom.TaperedCapsuleElems)
		{
			TargetGeom.TaperedCapsuleElems.Add(Elem);
			++CopiedCount;
		}
		break;
	case EAggCollisionShape::LevelSet:
		for (const FKLevelSetElem& Elem : SourceGeom.LevelSetElems)
		{
			TargetGeom.LevelSetElems.Add(Elem);
			++CopiedCount;
		}
		break;
	case EAggCollisionShape::SkinnedLevelSet:
		for (const FKSkinnedLevelSetElem& Elem : SourceGeom.SkinnedLevelSetElems)
		{
			TargetGeom.SkinnedLevelSetElems.Add(Elem);
			++CopiedCount;
		}
		break;
	case EAggCollisionShape::MLLevelSet:
		for (const FKMLLevelSetElem& Elem : SourceGeom.MLLevelSetElems)
		{
			TargetGeom.MLLevelSetElems.Add(Elem);
			++CopiedCount;
		}
		break;
	case EAggCollisionShape::SkinnedTriangleMesh:
		for (const FKSkinnedTriangleMeshElem& Elem : SourceGeom.SkinnedTriangleMeshElems)
		{
			TargetGeom.SkinnedTriangleMeshElems.Add(Elem);
			++CopiedCount;
		}
		break;
	default:
		UE_LOGF(LogPhysicsAssetEditor, Error, "CopyPrimitivesToBody: Unsupported shape type %d.", (int32)ShapeType);
		return -1;
	}

	TargetPhysicsAsset->PostEditChange();
	return CopiedCount;
}

TEnumAsByte<ECollisionEnabled::Type> UPhysicsAssetEditorSubsystem::GetPrimitiveCollisionEnabled(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetPrimitiveCollisionEnabled")))
	{
		return ECollisionEnabled::NoCollision;
	}

	return PhysicsAsset->GetPrimitiveCollision(BodyIndex, ShapeType, PrimitiveIndex);
}

void UPhysicsAssetEditorSubsystem::SetPrimitiveCollisionEnabled(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex, TEnumAsByte<ECollisionEnabled::Type> CollisionEnabled)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetPrimitiveCollisionEnabled")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetPrimitiveCollisionEnabled", "Set Primitive Collision Enabled"));
	PhysicsAsset->Modify();

	PhysicsAsset->SetPrimitiveCollision(BodyIndex, ShapeType, PrimitiveIndex, CollisionEnabled);

	PhysicsAsset->PostEditChange();
}

void UPhysicsAssetEditorSubsystem::SetPrimitiveContributeToMass(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex, bool bContributeToMass)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetPrimitiveContributeToMass")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetPrimitiveContributeToMass", "Set Primitive Contribute to Mass"));
	PhysicsAsset->Modify();

	PhysicsAsset->SetPrimitiveContributeToMass(BodyIndex, ShapeType, PrimitiveIndex, bContributeToMass);

	PhysicsAsset->PostEditChange();
}

FKShapeElem* UPhysicsAssetEditorSubsystem::GetShapeElement(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex,
	EAggCollisionShape::Type ShapeType, int32 PrimitiveIndex, const TCHAR* FunctionName) const
{
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, FunctionName))
	{
		return nullptr;
	}

	FKAggregateGeom& AggGeom = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom;

	switch (ShapeType)
	{
	case EAggCollisionShape::Sphere:
		if (PrimitiveIndex < 0 || PrimitiveIndex >= AggGeom.SphereElems.Num())
		{
			UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: SphereIndex %d out of range [0, %d).", FunctionName, PrimitiveIndex, AggGeom.SphereElems.Num());
			return nullptr;
		}
		return &AggGeom.SphereElems[PrimitiveIndex];
	case EAggCollisionShape::Box:
		if (PrimitiveIndex < 0 || PrimitiveIndex >= AggGeom.BoxElems.Num())
		{
			UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: BoxIndex %d out of range [0, %d).", FunctionName, PrimitiveIndex, AggGeom.BoxElems.Num());
			return nullptr;
		}
		return &AggGeom.BoxElems[PrimitiveIndex];
	case EAggCollisionShape::Sphyl:
		if (PrimitiveIndex < 0 || PrimitiveIndex >= AggGeom.SphylElems.Num())
		{
			UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: CapsuleIndex %d out of range [0, %d).", FunctionName, PrimitiveIndex, AggGeom.SphylElems.Num());
			return nullptr;
		}
		return &AggGeom.SphylElems[PrimitiveIndex];
	case EAggCollisionShape::Convex:
		if (PrimitiveIndex < 0 || PrimitiveIndex >= AggGeom.ConvexElems.Num())
		{
			UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: ConvexIndex %d out of range [0, %d).", FunctionName, PrimitiveIndex, AggGeom.ConvexElems.Num());
			return nullptr;
		}
		return &AggGeom.ConvexElems[PrimitiveIndex];
	case EAggCollisionShape::TaperedCapsule:
		if (PrimitiveIndex < 0 || PrimitiveIndex >= AggGeom.TaperedCapsuleElems.Num())
		{
			UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: TaperedCapsuleIndex %d out of range [0, %d).", FunctionName, PrimitiveIndex, AggGeom.TaperedCapsuleElems.Num());
			return nullptr;
		}
		return &AggGeom.TaperedCapsuleElems[PrimitiveIndex];
	default:
		UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: Unsupported shape type %d.", FunctionName, (int32)ShapeType);
		return nullptr;
	}
}

bool UPhysicsAssetEditorSubsystem::GetPrimitiveContributeToMass(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	const FKShapeElem* Elem = GetShapeElement(PhysicsAsset, BodyIndex, ShapeType, PrimitiveIndex, TEXT("GetPrimitiveContributeToMass"));
	if (!Elem)
	{
		return false;
	}

	return Elem->GetContributeToMass();
}

FTransform UPhysicsAssetEditorSubsystem::GetPrimitiveTransform(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	const FKShapeElem* Elem = GetShapeElement(PhysicsAsset, BodyIndex, ShapeType, PrimitiveIndex, TEXT("GetPrimitiveTransform"));
	if (!Elem)
	{
		return FTransform::Identity;
	}

	return Elem->GetTransform();
}

bool UPhysicsAssetEditorSubsystem::SetPrimitiveTransform(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex, const FTransform& Transform)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetPrimitiveTransform")))
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("SetPrimitiveTransform", "Set Primitive Transform"));
	PhysicsAsset->Modify();

	FKAggregateGeom& AggGeom = PhysicsAsset->SkeletalBodySetups[BodyIndex]->AggGeom;

	// SetTransform is non-virtual, so we must cast to the correct derived type.
	switch (ShapeType)
	{
	case EAggCollisionShape::Sphere:
		if (PrimitiveIndex < 0 || PrimitiveIndex >= AggGeom.SphereElems.Num())
		{
			UE_LOGF(LogPhysicsAssetEditor, Error, "SetPrimitiveTransform: SphereIndex %d out of range [0, %d).", PrimitiveIndex, AggGeom.SphereElems.Num());
			return false;
		}
		AggGeom.SphereElems[PrimitiveIndex].SetTransform(Transform);
		break;
	case EAggCollisionShape::Box:
		if (PrimitiveIndex < 0 || PrimitiveIndex >= AggGeom.BoxElems.Num())
		{
			UE_LOGF(LogPhysicsAssetEditor, Error, "SetPrimitiveTransform: BoxIndex %d out of range [0, %d).", PrimitiveIndex, AggGeom.BoxElems.Num());
			return false;
		}
		AggGeom.BoxElems[PrimitiveIndex].SetTransform(Transform);
		break;
	case EAggCollisionShape::Sphyl:
		if (PrimitiveIndex < 0 || PrimitiveIndex >= AggGeom.SphylElems.Num())
		{
			UE_LOGF(LogPhysicsAssetEditor, Error, "SetPrimitiveTransform: CapsuleIndex %d out of range [0, %d).", PrimitiveIndex, AggGeom.SphylElems.Num());
			return false;
		}
		AggGeom.SphylElems[PrimitiveIndex].SetTransform(Transform);
		break;
	case EAggCollisionShape::Convex:
		if (PrimitiveIndex < 0 || PrimitiveIndex >= AggGeom.ConvexElems.Num())
		{
			UE_LOGF(LogPhysicsAssetEditor, Error, "SetPrimitiveTransform: ConvexIndex %d out of range [0, %d).", PrimitiveIndex, AggGeom.ConvexElems.Num());
			return false;
		}
		AggGeom.ConvexElems[PrimitiveIndex].SetTransform(Transform);
		break;
	case EAggCollisionShape::TaperedCapsule:
		if (PrimitiveIndex < 0 || PrimitiveIndex >= AggGeom.TaperedCapsuleElems.Num())
		{
			UE_LOGF(LogPhysicsAssetEditor, Error, "SetPrimitiveTransform: TaperedCapsuleIndex %d out of range [0, %d).", PrimitiveIndex, AggGeom.TaperedCapsuleElems.Num());
			return false;
		}
		AggGeom.TaperedCapsuleElems[PrimitiveIndex].SetTransform(Transform);
		break;
	default:
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetPrimitiveTransform: Unsupported shape type %d.", (int32)ShapeType);
		return false;
	}

	PhysicsAsset->PostEditChange();
	return true;
}

FName UPhysicsAssetEditorSubsystem::GetPrimitiveName(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	const FKShapeElem* Elem = GetShapeElement(PhysicsAsset, BodyIndex, ShapeType, PrimitiveIndex, TEXT("GetPrimitiveName"));
	if (!Elem)
	{
		return NAME_None;
	}

	return Elem->GetName();
}

void UPhysicsAssetEditorSubsystem::SetPrimitiveName(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex, FName Name)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	FKShapeElem* Elem = GetShapeElement(PhysicsAsset, BodyIndex, ShapeType, PrimitiveIndex, TEXT("SetPrimitiveName"));
	if (!Elem)
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetPrimitiveName", "Set Primitive Name"));
	PhysicsAsset->Modify();

	Elem->SetName(Name);

	PhysicsAsset->PostEditChange();
}

float UPhysicsAssetEditorSubsystem::GetPrimitiveRestOffset(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	const FKShapeElem* Elem = GetShapeElement(PhysicsAsset, BodyIndex, ShapeType, PrimitiveIndex, TEXT("GetPrimitiveRestOffset"));
	if (!Elem)
	{
		return 0.f;
	}

	return Elem->RestOffset;
}

void UPhysicsAssetEditorSubsystem::SetPrimitiveRestOffset(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, TEnumAsByte<EAggCollisionShape::Type> ShapeType, int32 PrimitiveIndex, float RestOffset)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	FKShapeElem* Elem = GetShapeElement(PhysicsAsset, BodyIndex, ShapeType, PrimitiveIndex, TEXT("SetPrimitiveRestOffset"));
	if (!Elem)
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetPrimitiveRestOffset", "Set Primitive Rest Offset"));
	PhysicsAsset->Modify();

	Elem->RestOffset = RestOffset;

	PhysicsAsset->PostEditChange();
}

// ---------------------------------------------------------------------------
// D. Constraint Management
// ---------------------------------------------------------------------------

int32 UPhysicsAssetEditorSubsystem::CreateConstraint(UPhysicsAsset* PhysicsAsset, FName Bone1Name, FName Bone2Name)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("CreateConstraint")))
	{
		return INDEX_NONE;
	}

	if (!FPhysicsAssetUtils::CanCreateConstraints())
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "CreateConstraint: creating constraint assets is not permitted here.");
		return INDEX_NONE;
	}

	FScopedTransaction Transaction(LOCTEXT("CreateConstraint", "Create Physics Constraint"));
	PhysicsAsset->Modify();

	// build the template here rather than calling FPhysicsAssetUtils::CreateNewConstraint
	// it looks the joint name up first and returns an existing constraint that shares it, which is
	// what we want when generating a whole asset from a skeleton but not here : a second
	// constraint on the same child bone would silently overwrite the first one instead of being
	// added, and more than one in ten of the physics assets in the branch have a child bone that
	// is constrained twice
	UPhysicsConstraintTemplate* ConstraintTemplate =
		NewObject<UPhysicsConstraintTemplate>(PhysicsAsset, NAME_None, RF_Transactional);

	// the joint name matches the child bone, same as every constraint authored in PhAT
	ConstraintTemplate->DefaultInstance.JointName = Bone1Name;
	ConstraintTemplate->DefaultInstance.ConstraintBone1 = Bone1Name;
	ConstraintTemplate->DefaultInstance.ConstraintBone2 = Bone2Name;

	const int32 NewConstraintIndex = PhysicsAsset->ConstraintSetup.Add(ConstraintTemplate);

	PhysicsAsset->PostEditChange();
	return NewConstraintIndex;
}

bool UPhysicsAssetEditorSubsystem::DeleteConstraint(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("DeleteConstraint")))
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("DeleteConstraint", "Delete Physics Constraint"));
	PhysicsAsset->Modify();

	FPhysicsAssetUtils::DestroyConstraint(PhysicsAsset, ConstraintIndex);

	PhysicsAsset->PostEditChange();
	return true;
}

void UPhysicsAssetEditorSubsystem::SetConstraintAngularLimits(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, float Swing1LimitDeg, float Swing2LimitDeg, float TwistLimitDeg)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintAngularLimits")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintAngularLimits", "Set Constraint Angular Limits"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.SetAngularSwing1Limit(ACM_Limited, Swing1LimitDeg);
	CI.SetAngularSwing2Limit(ACM_Limited, Swing2LimitDeg);
	CI.SetAngularTwistLimit(ACM_Limited, TwistLimitDeg);

	PhysicsAsset->PostEditChange();
}

void UPhysicsAssetEditorSubsystem::GetConstraintAngularLimits(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, float& OutSwing1LimitDeg, float& OutSwing2LimitDeg, float& OutTwistLimitDeg) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutSwing1LimitDeg = 0.f;
	OutSwing2LimitDeg = 0.f;
	OutTwistLimitDeg = 0.f;

	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintAngularLimits")))
	{
		return;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	OutSwing1LimitDeg = CI.GetAngularSwing1Limit();
	OutSwing2LimitDeg = CI.GetAngularSwing2Limit();
	OutTwistLimitDeg = CI.GetAngularTwistLimit();
}

void UPhysicsAssetEditorSubsystem::SetConstraintAngularMotion(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, TEnumAsByte<EAngularConstraintMotion> Swing1Motion, TEnumAsByte<EAngularConstraintMotion> Swing2Motion, TEnumAsByte<EAngularConstraintMotion> TwistMotion)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintAngularMotion")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintAngularMotion", "Set Constraint Angular Motion"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.SetAngularSwing1Motion(Swing1Motion);
	CI.SetAngularSwing2Motion(Swing2Motion);
	CI.SetAngularTwistMotion(TwistMotion);

	PhysicsAsset->PostEditChange();
}

void UPhysicsAssetEditorSubsystem::GetConstraintAngularMotion(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, TEnumAsByte<EAngularConstraintMotion>& OutSwing1Motion, TEnumAsByte<EAngularConstraintMotion>& OutSwing2Motion, TEnumAsByte<EAngularConstraintMotion>& OutTwistMotion) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutSwing1Motion = ACM_Free;
	OutSwing2Motion = ACM_Free;
	OutTwistMotion = ACM_Free;

	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintAngularMotion")))
	{
		return;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	OutSwing1Motion = CI.GetAngularSwing1Motion();
	OutSwing2Motion = CI.GetAngularSwing2Motion();
	OutTwistMotion = CI.GetAngularTwistMotion();
}

void UPhysicsAssetEditorSubsystem::SetConstraintLinearLimits(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, TEnumAsByte<ELinearConstraintMotion> XMotion, TEnumAsByte<ELinearConstraintMotion> YMotion, TEnumAsByte<ELinearConstraintMotion> ZMotion, float Limit)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintLinearLimits")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintLinearLimits", "Set Constraint Linear Limits"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.SetLinearLimits(XMotion, YMotion, ZMotion, Limit);

	PhysicsAsset->PostEditChange();
}

void UPhysicsAssetEditorSubsystem::GetConstraintLinearLimits(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, TEnumAsByte<ELinearConstraintMotion>& OutXMotion, TEnumAsByte<ELinearConstraintMotion>& OutYMotion, TEnumAsByte<ELinearConstraintMotion>& OutZMotion, float& OutLimit) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutXMotion = LCM_Free;
	OutYMotion = LCM_Free;
	OutZMotion = LCM_Free;
	OutLimit = 0.f;

	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintLinearLimits")))
	{
		return;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	OutXMotion = CI.GetLinearXMotion();
	OutYMotion = CI.GetLinearYMotion();
	OutZMotion = CI.GetLinearZMotion();
	OutLimit = CI.GetLinearLimit();
}

void UPhysicsAssetEditorSubsystem::SetConstraintProfile(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FName ProfileName)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintProfile")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintProfile", "Set Constraint Profile"));
	PhysicsAsset->Modify();

	UPhysicsConstraintTemplate* ConstraintTemplate = PhysicsAsset->ConstraintSetup[ConstraintIndex];
	ConstraintTemplate->ApplyConstraintProfile(ProfileName, ConstraintTemplate->DefaultInstance, /*bDefaultIfNotFound=*/true);

	PhysicsAsset->PostEditChange();
}

// ---------------------------------------------------------------------------
// D2. Constraint Frame & Animation ROM
// ---------------------------------------------------------------------------

FTransform UPhysicsAssetEditorSubsystem::GetConstraintRefFrame(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, EConstraintFrame::Type Frame) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintRefFrame")))
	{
		return FTransform::Identity;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	return CI.GetRefFrame(Frame);
}

void UPhysicsAssetEditorSubsystem::SetConstraintRefFrame(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, EConstraintFrame::Type Frame, const FTransform& RefFrame)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintRefFrame")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintRefFrame", "Set Constraint Reference Frame"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.SetRefFrame(Frame, RefFrame);

	PhysicsAsset->PostEditChange();
}

FRotator UPhysicsAssetEditorSubsystem::GetConstraintAngularRotationOffset(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintAngularRotationOffset")))
	{
		return FRotator::ZeroRotator;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	return CI.AngularRotationOffset;
}

void UPhysicsAssetEditorSubsystem::SetConstraintAngularRotationOffset(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FRotator Offset)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintAngularRotationOffset")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintAngularRotationOffset", "Set Constraint Angular Rotation Offset"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.AngularRotationOffset = Offset;

	PhysicsAsset->PostEditChange();
}

/**
 * Internal helper: Compute swing1/swing2/twist decomposition from a delta rotation
 * expressed in constraint-frame space, accounting for AngularRotationOffset.
 */
namespace UE::PhysicsAssetEditor::Private
{
	static void DecomposeConstraintRotation(
		const FQuat& DeltaInConstraintSpace,
		const FRotator& AngularRotationOffset,
		float& OutSwing1Deg,
		float& OutSwing2Deg,
		float& OutTwistDeg)
	{
		// Apply AngularRotationOffset: the offset shifts the "zero" point of the constraint.
		const FQuat OffsetQuat(AngularRotationOffset);
		const FQuat DeltaFromCenter = OffsetQuat.Inverse() * DeltaInConstraintSpace;

		// Decompose into swing + twist around the X axis (primary/twist axis)
		const FVector TwistAxis(1.0, 0.0, 0.0);
		FQuat SwingQuat, TwistQuat;
		DeltaFromCenter.ToSwingTwist(TwistAxis, SwingQuat, TwistQuat);

		// Twist angle (rotation around X)
		OutTwistDeg = FMath::RadiansToDegrees(DeltaFromCenter.GetTwistAngle(TwistAxis));

		// Swing decomposition: get the direction the twist axis has been deflected to
		const FVector SwungAxis = SwingQuat.RotateVector(TwistAxis);

		// Swing1 = rotation around Z (atan2 of Y component)
		// Swing2 = rotation around Y (atan2 of -Z component, since positive swing2 deflects toward -Z)
		OutSwing1Deg = FMath::RadiansToDegrees(FMath::Atan2(SwungAxis.Y, SwungAxis.X));
		OutSwing2Deg = FMath::RadiansToDegrees(FMath::Atan2(-SwungAxis.Z, SwungAxis.X));
	}

	static FPhysicsAssetConstraintROMBounds ComputeROMInternal(
		const UPhysicsAsset* PhysicsAsset,
		int32 ConstraintIndex,
		const UAnimSequenceBase* AnimSequence,
		int32 NumSamples,
		const FTransform& Frame1,
		const FTransform& Frame2,
		const FRotator& AngularRotationOffset,
		TArray<FPhysicsAssetConstraintROMSample>* OutSamples)
	{
		FPhysicsAssetConstraintROMBounds Bounds;

		const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
		const FName ChildBoneName = CI.ConstraintBone1;

		// Determine the actual number of samples
		const float PlayLength = AnimSequence->GetPlayLength();
		if (PlayLength <= 0.f)
		{
			return Bounds;
		}

		int32 ActualSamples = NumSamples;
		if (ActualSamples <= 0)
		{
			ActualSamples = FMath::Max(1, AnimSequence->GetNumberOfSampledKeys());
		}

		if (OutSamples)
		{
			OutSamples->Reset();
			OutSamples->Reserve(ActualSamples);
		}

		// Get skeleton from animation
		USkeleton* Skeleton = AnimSequence->GetSkeleton();
		if (!Skeleton)
		{
			UE_LOGF(LogPhysicsAssetEditor, Error, "ComputeAnimationROM: Animation has no skeleton.");
			return Bounds;
		}

		// Verify the child bone exists in the skeleton
		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		const int32 ChildBoneIndex = RefSkeleton.FindBoneIndex(ChildBoneName);
		if (ChildBoneIndex == INDEX_NONE)
		{
			UE_LOGF(LogPhysicsAssetEditor, Warning,
				"ComputeAnimationROM: Child bone '%ls' not found in animation skeleton. Skipping.",
				*ChildBoneName.ToString());
			return Bounds;
		}

		// Pre-compute constraint frame rotations
		const FQuat CF1Rot = Frame1.GetRotation();
		const FQuat CF2Rot = Frame2.GetRotation();

		// Evaluate the reference pose to get the ref-pose local rotation of the child bone
		FAnimPose RefPose;
		UAnimPoseExtensions::GetReferencePose(Skeleton, RefPose);
		const FTransform& RefBoneLocal = UAnimPoseExtensions::GetRefBonePose(RefPose, ChildBoneName, EAnimPoseSpaces::Local);
		const FQuat RefRot = RefBoneLocal.GetRotation();

		// Evaluation options
		FAnimPoseEvaluationOptions EvalOptions;
		EvalOptions.EvaluationType = EAnimDataEvalType::Raw;
		EvalOptions.bShouldRetarget = false;
		EvalOptions.bExtractRootMotion = false;
		EvalOptions.bEvaluateCurves = false;

		// Sample the animation
		FAnimPose AnimPose;
		float MinS1 = MAX_FLT, MaxS1 = -MAX_FLT;
		float MinS2 = MAX_FLT, MaxS2 = -MAX_FLT;
		float MinTw = MAX_FLT, MaxTw = -MAX_FLT;

		for (int32 i = 0; i < ActualSamples; ++i)
		{
			const double Time = (ActualSamples == 1)
				? 0.0
				: (static_cast<double>(i) / static_cast<double>(ActualSamples - 1)) * PlayLength;

			UAnimPoseExtensions::GetAnimPoseAtTime(AnimSequence, Time, EvalOptions, AnimPose);

			// Get the child bone's local-space transform from the animated pose
			const FTransform& CurBoneLocal = UAnimPoseExtensions::GetBonePose(AnimPose, ChildBoneName, EAnimPoseSpaces::Local);
			const FQuat CurRot = CurBoneLocal.GetRotation();

			// Delta rotation from reference pose in bone-local space
			const FQuat DeltaInBoneSpace = RefRot.Inverse() * CurRot;

			// Transform into constraint-frame space
			// Frame2 is on the parent bone, Frame1 is on the child bone.
			// The delta in constraint space: CF2^-1 * DeltaInBoneSpace * CF1
			const FQuat DeltaInConstraintSpace = CF2Rot.Inverse() * DeltaInBoneSpace * CF1Rot;

			// Decompose into swing1/swing2/twist with AngularRotationOffset
			float Swing1Deg, Swing2Deg, TwistDeg;
			DecomposeConstraintRotation(DeltaInConstraintSpace, AngularRotationOffset, Swing1Deg, Swing2Deg, TwistDeg);

			// Track bounds
			MinS1 = FMath::Min(MinS1, Swing1Deg);
			MaxS1 = FMath::Max(MaxS1, Swing1Deg);
			MinS2 = FMath::Min(MinS2, Swing2Deg);
			MaxS2 = FMath::Max(MaxS2, Swing2Deg);
			MinTw = FMath::Min(MinTw, TwistDeg);
			MaxTw = FMath::Max(MaxTw, TwistDeg);

			if (OutSamples)
			{
				FPhysicsAssetConstraintROMSample Sample;
				Sample.Swing1Degrees = Swing1Deg;
				Sample.Swing2Degrees = Swing2Deg;
				Sample.TwistDegrees = TwistDeg;
				OutSamples->Add(Sample);
			}
		}

		Bounds.MinSwing1Degrees = MinS1;
		Bounds.MaxSwing1Degrees = MaxS1;
		Bounds.MinSwing2Degrees = MinS2;
		Bounds.MaxSwing2Degrees = MaxS2;
		Bounds.MinTwistDegrees = MinTw;
		Bounds.MaxTwistDegrees = MaxTw;
		Bounds.bIsValid = true;

		return Bounds;
	}
} // namespace UE::PhysicsAssetEditor::Private

FPhysicsAssetConstraintROMBounds UPhysicsAssetEditorSubsystem::ComputeAnimationROM(
	const UPhysicsAsset* PhysicsAsset,
	int32 ConstraintIndex,
	const UAnimSequenceBase* AnimSequence,
	int32 NumSamples,
	TArray<FPhysicsAssetConstraintROMSample>& OutSamples) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutSamples.Reset();

	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("ComputeAnimationROM")))
	{
		return FPhysicsAssetConstraintROMBounds();
	}

	if (!AnimSequence)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "ComputeAnimationROM: AnimSequence is null.");
		return FPhysicsAssetConstraintROMBounds();
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	const FTransform Frame1 = CI.GetRefFrame(EConstraintFrame::Frame1);
	const FTransform Frame2 = CI.GetRefFrame(EConstraintFrame::Frame2);
	const FRotator AngularRotationOffset = CI.AngularRotationOffset;

	return UE::PhysicsAssetEditor::Private::ComputeROMInternal(
		PhysicsAsset, ConstraintIndex, AnimSequence, NumSamples,
		Frame1, Frame2, AngularRotationOffset, &OutSamples);
}

FPhysicsAssetConstraintROMBounds UPhysicsAssetEditorSubsystem::ComputeAnimationROMForOrientation(
	const UPhysicsAsset* PhysicsAsset,
	int32 ConstraintIndex,
	const UAnimSequenceBase* AnimSequence,
	int32 NumSamples,
	const FTransform& CandidateFrame1,
	const FTransform& CandidateFrame2) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);

	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("ComputeAnimationROMForOrientation")))
	{
		return FPhysicsAssetConstraintROMBounds();
	}

	if (!AnimSequence)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "ComputeAnimationROMForOrientation: AnimSequence is null.");
		return FPhysicsAssetConstraintROMBounds();
	}

	// Use zero AngularRotationOffset for candidate evaluation -- the optimiser
	// will compute the offset separately after finding the best orientation.
	return UE::PhysicsAssetEditor::Private::ComputeROMInternal(
		PhysicsAsset, ConstraintIndex, AnimSequence, NumSamples,
		CandidateFrame1, CandidateFrame2, FRotator::ZeroRotator, nullptr);
}

// ---------------------------------------------------------------------------
// D3. Constraint Drive & Misc Properties
// ---------------------------------------------------------------------------

TEnumAsByte<EAngularDriveMode::Type> UPhysicsAssetEditorSubsystem::GetConstraintAngularDriveMode(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintAngularDriveMode")))
	{
		return EAngularDriveMode::SLERP;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	return CI.ProfileInstance.AngularDrive.AngularDriveMode;
}

void UPhysicsAssetEditorSubsystem::SetConstraintAngularDriveMode(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, TEnumAsByte<EAngularDriveMode::Type> DriveMode)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintAngularDriveMode")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintAngularDriveMode", "Set Constraint Angular Drive Mode"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.SetAngularDriveMode(DriveMode);

	PhysicsAsset->PostEditChange();
}

void UPhysicsAssetEditorSubsystem::GetConstraintAngularDriveParams(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 AxisType,
	float& OutSpring, float& OutDamping, float& OutMaxForce) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutSpring = 0.f;
	OutDamping = 0.f;
	OutMaxForce = 0.f;

	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintAngularDriveParams")))
	{
		return;
	}

	if (AxisType < 0 || AxisType > 2)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetConstraintAngularDriveParams: AxisType %d is invalid. Must be 0 (Swing), 1 (Twist), or 2 (SLERP).", AxisType);
		return;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	const FConstraintDrive* Drive = nullptr;
	switch (AxisType)
	{
	case 0: Drive = &CI.ProfileInstance.AngularDrive.SwingDrive; break;
	case 1: Drive = &CI.ProfileInstance.AngularDrive.TwistDrive; break;
	case 2: Drive = &CI.ProfileInstance.AngularDrive.SlerpDrive; break;
	}

	if (Drive)
	{
		OutSpring = Drive->Stiffness;
		OutDamping = Drive->Damping;
		OutMaxForce = Drive->MaxForce;
	}
}

void UPhysicsAssetEditorSubsystem::SetConstraintAngularDriveParams(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 AxisType,
	float Spring, float Damping, float MaxForce)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintAngularDriveParams")))
	{
		return;
	}

	if (AxisType < 0 || AxisType > 2)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetConstraintAngularDriveParams: AxisType %d is invalid. Must be 0 (Swing), 1 (Twist), or 2 (SLERP).", AxisType);
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintAngularDriveParams", "Set Constraint Angular Drive Params"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	FConstraintDrive* Drive = nullptr;
	switch (AxisType)
	{
	case 0: Drive = &CI.ProfileInstance.AngularDrive.SwingDrive; break;
	case 1: Drive = &CI.ProfileInstance.AngularDrive.TwistDrive; break;
	case 2: Drive = &CI.ProfileInstance.AngularDrive.SlerpDrive; break;
	}

	if (Drive)
	{
		Drive->Stiffness = Spring;
		Drive->Damping = Damping;
		Drive->MaxForce = MaxForce;
	}

	PhysicsAsset->PostEditChange();
}

void UPhysicsAssetEditorSubsystem::GetConstraintLinearDriveParams(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 Axis,
	float& OutSpring, float& OutDamping, float& OutMaxForce) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutSpring = 0.f;
	OutDamping = 0.f;
	OutMaxForce = 0.f;

	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintLinearDriveParams")))
	{
		return;
	}

	if (Axis < 0 || Axis > 2)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "GetConstraintLinearDriveParams: Axis %d is invalid. Must be 0 (X), 1 (Y), or 2 (Z).", Axis);
		return;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	const FConstraintDrive* Drive = nullptr;
	switch (Axis)
	{
	case 0: Drive = &CI.ProfileInstance.LinearDrive.XDrive; break;
	case 1: Drive = &CI.ProfileInstance.LinearDrive.YDrive; break;
	case 2: Drive = &CI.ProfileInstance.LinearDrive.ZDrive; break;
	}

	if (Drive)
	{
		OutSpring = Drive->Stiffness;
		OutDamping = Drive->Damping;
		OutMaxForce = Drive->MaxForce;
	}
}

void UPhysicsAssetEditorSubsystem::SetConstraintLinearDriveParams(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 Axis,
	float Spring, float Damping, float MaxForce)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintLinearDriveParams")))
	{
		return;
	}

	if (Axis < 0 || Axis > 2)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetConstraintLinearDriveParams: Axis %d is invalid. Must be 0 (X), 1 (Y), or 2 (Z).", Axis);
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintLinearDriveParams", "Set Constraint Linear Drive Params"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	FConstraintDrive* Drive = nullptr;
	switch (Axis)
	{
	case 0: Drive = &CI.ProfileInstance.LinearDrive.XDrive; break;
	case 1: Drive = &CI.ProfileInstance.LinearDrive.YDrive; break;
	case 2: Drive = &CI.ProfileInstance.LinearDrive.ZDrive; break;
	}

	if (Drive)
	{
		Drive->Stiffness = Spring;
		Drive->Damping = Damping;
		Drive->MaxForce = MaxForce;
	}

	PhysicsAsset->PostEditChange();
}

// ---------------------------------------------------------------------------
// Linear Motor Enable / Target
// ---------------------------------------------------------------------------

bool UPhysicsAssetEditorSubsystem::IsConstraintLinearPositionDriveEnabled(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 Axis) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("IsConstraintLinearPositionDriveEnabled")))
	{
		return false;
	}

	if (Axis < 0 || Axis > 2)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "IsConstraintLinearPositionDriveEnabled: Axis %d is invalid. Must be 0 (X), 1 (Y), or 2 (Z).", Axis);
		return false;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	const FConstraintDrive* Drive = nullptr;
	switch (Axis)
	{
	case 0: Drive = &CI.ProfileInstance.LinearDrive.XDrive; break;
	case 1: Drive = &CI.ProfileInstance.LinearDrive.YDrive; break;
	case 2: Drive = &CI.ProfileInstance.LinearDrive.ZDrive; break;
	}

	return Drive ? Drive->bEnablePositionDrive : false;
}

void UPhysicsAssetEditorSubsystem::SetConstraintLinearPositionDriveEnabled(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 Axis, bool bEnabled)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintLinearPositionDriveEnabled")))
	{
		return;
	}

	if (Axis < 0 || Axis > 2)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetConstraintLinearPositionDriveEnabled: Axis %d is invalid. Must be 0 (X), 1 (Y), or 2 (Z).", Axis);
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintLinearPositionDriveEnabled", "Set Constraint Linear Position Drive Enabled"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	FConstraintDrive* Drive = nullptr;
	switch (Axis)
	{
	case 0: Drive = &CI.ProfileInstance.LinearDrive.XDrive; break;
	case 1: Drive = &CI.ProfileInstance.LinearDrive.YDrive; break;
	case 2: Drive = &CI.ProfileInstance.LinearDrive.ZDrive; break;
	}

	if (Drive)
	{
		Drive->bEnablePositionDrive = bEnabled;
	}

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsConstraintLinearVelocityDriveEnabled(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 Axis) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("IsConstraintLinearVelocityDriveEnabled")))
	{
		return false;
	}

	if (Axis < 0 || Axis > 2)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "IsConstraintLinearVelocityDriveEnabled: Axis %d is invalid. Must be 0 (X), 1 (Y), or 2 (Z).", Axis);
		return false;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	const FConstraintDrive* Drive = nullptr;
	switch (Axis)
	{
	case 0: Drive = &CI.ProfileInstance.LinearDrive.XDrive; break;
	case 1: Drive = &CI.ProfileInstance.LinearDrive.YDrive; break;
	case 2: Drive = &CI.ProfileInstance.LinearDrive.ZDrive; break;
	}

	return Drive ? Drive->bEnableVelocityDrive : false;
}

void UPhysicsAssetEditorSubsystem::SetConstraintLinearVelocityDriveEnabled(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 Axis, bool bEnabled)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintLinearVelocityDriveEnabled")))
	{
		return;
	}

	if (Axis < 0 || Axis > 2)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetConstraintLinearVelocityDriveEnabled: Axis %d is invalid. Must be 0 (X), 1 (Y), or 2 (Z).", Axis);
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintLinearVelocityDriveEnabled", "Set Constraint Linear Velocity Drive Enabled"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	FConstraintDrive* Drive = nullptr;
	switch (Axis)
	{
	case 0: Drive = &CI.ProfileInstance.LinearDrive.XDrive; break;
	case 1: Drive = &CI.ProfileInstance.LinearDrive.YDrive; break;
	case 2: Drive = &CI.ProfileInstance.LinearDrive.ZDrive; break;
	}

	if (Drive)
	{
		Drive->bEnableVelocityDrive = bEnabled;
	}

	PhysicsAsset->PostEditChange();
}

FVector UPhysicsAssetEditorSubsystem::GetConstraintLinearPositionTarget(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintLinearPositionTarget")))
	{
		return FVector::ZeroVector;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	return CI.ProfileInstance.LinearDrive.PositionTarget;
}

void UPhysicsAssetEditorSubsystem::SetConstraintLinearPositionTarget(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FVector PositionTarget)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintLinearPositionTarget")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintLinearPositionTarget", "Set Constraint Linear Position Target"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.ProfileInstance.LinearDrive.PositionTarget = PositionTarget;

	PhysicsAsset->PostEditChange();
}

FVector UPhysicsAssetEditorSubsystem::GetConstraintLinearVelocityTarget(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintLinearVelocityTarget")))
	{
		return FVector::ZeroVector;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	return CI.ProfileInstance.LinearDrive.VelocityTarget;
}

void UPhysicsAssetEditorSubsystem::SetConstraintLinearVelocityTarget(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FVector VelocityTarget)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintLinearVelocityTarget")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintLinearVelocityTarget", "Set Constraint Linear Velocity Target"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.ProfileInstance.LinearDrive.VelocityTarget = VelocityTarget;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsConstraintLinearDriveAccelerationMode(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("IsConstraintLinearDriveAccelerationMode")))
	{
		return true;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	return CI.ProfileInstance.LinearDrive.bAccelerationMode;
}

void UPhysicsAssetEditorSubsystem::SetConstraintLinearDriveAccelerationMode(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, bool bAccelerationMode)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintLinearDriveAccelerationMode")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintLinearDriveAccelerationMode", "Set Constraint Linear Drive Acceleration Mode"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.ProfileInstance.LinearDrive.bAccelerationMode = bAccelerationMode;

	PhysicsAsset->PostEditChange();
}

// ---------------------------------------------------------------------------
// Angular Motor Enable / Target
// ---------------------------------------------------------------------------

bool UPhysicsAssetEditorSubsystem::IsConstraintAngularOrientationDriveEnabled(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 AxisType) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("IsConstraintAngularOrientationDriveEnabled")))
	{
		return false;
	}

	if (AxisType < 0 || AxisType > 2)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "IsConstraintAngularOrientationDriveEnabled: AxisType %d is invalid. Must be 0 (Swing), 1 (Twist), or 2 (SLERP).", AxisType);
		return false;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	const FConstraintDrive* Drive = nullptr;
	switch (AxisType)
	{
	case 0: Drive = &CI.ProfileInstance.AngularDrive.SwingDrive; break;
	case 1: Drive = &CI.ProfileInstance.AngularDrive.TwistDrive; break;
	case 2: Drive = &CI.ProfileInstance.AngularDrive.SlerpDrive; break;
	}

	return Drive ? Drive->bEnablePositionDrive : false;
}

void UPhysicsAssetEditorSubsystem::SetConstraintAngularOrientationDriveEnabled(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 AxisType, bool bEnabled)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintAngularOrientationDriveEnabled")))
	{
		return;
	}

	if (AxisType < 0 || AxisType > 2)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetConstraintAngularOrientationDriveEnabled: AxisType %d is invalid. Must be 0 (Swing), 1 (Twist), or 2 (SLERP).", AxisType);
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintAngularOrientationDriveEnabled", "Set Constraint Angular Orientation Drive Enabled"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	FConstraintDrive* Drive = nullptr;
	switch (AxisType)
	{
	case 0: Drive = &CI.ProfileInstance.AngularDrive.SwingDrive; break;
	case 1: Drive = &CI.ProfileInstance.AngularDrive.TwistDrive; break;
	case 2: Drive = &CI.ProfileInstance.AngularDrive.SlerpDrive; break;
	}

	if (Drive)
	{
		Drive->bEnablePositionDrive = bEnabled;
	}

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsConstraintAngularVelocityDriveEnabled(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 AxisType) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("IsConstraintAngularVelocityDriveEnabled")))
	{
		return false;
	}

	if (AxisType < 0 || AxisType > 2)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "IsConstraintAngularVelocityDriveEnabled: AxisType %d is invalid. Must be 0 (Swing), 1 (Twist), or 2 (SLERP).", AxisType);
		return false;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	const FConstraintDrive* Drive = nullptr;
	switch (AxisType)
	{
	case 0: Drive = &CI.ProfileInstance.AngularDrive.SwingDrive; break;
	case 1: Drive = &CI.ProfileInstance.AngularDrive.TwistDrive; break;
	case 2: Drive = &CI.ProfileInstance.AngularDrive.SlerpDrive; break;
	}

	return Drive ? Drive->bEnableVelocityDrive : false;
}

void UPhysicsAssetEditorSubsystem::SetConstraintAngularVelocityDriveEnabled(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, int32 AxisType, bool bEnabled)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintAngularVelocityDriveEnabled")))
	{
		return;
	}

	if (AxisType < 0 || AxisType > 2)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SetConstraintAngularVelocityDriveEnabled: AxisType %d is invalid. Must be 0 (Swing), 1 (Twist), or 2 (SLERP).", AxisType);
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintAngularVelocityDriveEnabled", "Set Constraint Angular Velocity Drive Enabled"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	FConstraintDrive* Drive = nullptr;
	switch (AxisType)
	{
	case 0: Drive = &CI.ProfileInstance.AngularDrive.SwingDrive; break;
	case 1: Drive = &CI.ProfileInstance.AngularDrive.TwistDrive; break;
	case 2: Drive = &CI.ProfileInstance.AngularDrive.SlerpDrive; break;
	}

	if (Drive)
	{
		Drive->bEnableVelocityDrive = bEnabled;
	}

	PhysicsAsset->PostEditChange();
}

FRotator UPhysicsAssetEditorSubsystem::GetConstraintAngularOrientationTarget(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintAngularOrientationTarget")))
	{
		return FRotator::ZeroRotator;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	return CI.ProfileInstance.AngularDrive.OrientationTarget;
}

void UPhysicsAssetEditorSubsystem::SetConstraintAngularOrientationTarget(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FRotator OrientationTarget)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintAngularOrientationTarget")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintAngularOrientationTarget", "Set Constraint Angular Orientation Target"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.ProfileInstance.AngularDrive.OrientationTarget = OrientationTarget;

	PhysicsAsset->PostEditChange();
}

FVector UPhysicsAssetEditorSubsystem::GetConstraintAngularVelocityTarget(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintAngularVelocityTarget")))
	{
		return FVector::ZeroVector;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	return CI.ProfileInstance.AngularDrive.AngularVelocityTarget;
}

void UPhysicsAssetEditorSubsystem::SetConstraintAngularVelocityTarget(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, FVector VelocityTarget)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintAngularVelocityTarget")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintAngularVelocityTarget", "Set Constraint Angular Velocity Target"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.ProfileInstance.AngularDrive.AngularVelocityTarget = VelocityTarget;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsConstraintAngularDriveAccelerationMode(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("IsConstraintAngularDriveAccelerationMode")))
	{
		return true;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	return CI.ProfileInstance.AngularDrive.bAccelerationMode;
}

void UPhysicsAssetEditorSubsystem::SetConstraintAngularDriveAccelerationMode(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, bool bAccelerationMode)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintAngularDriveAccelerationMode")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintAngularDriveAccelerationMode", "Set Constraint Angular Drive Acceleration Mode"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.ProfileInstance.AngularDrive.bAccelerationMode = bAccelerationMode;

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsConstraintCollisionDisabled(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("IsConstraintCollisionDisabled")))
	{
		return false;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	return CI.IsCollisionDisabled();
}

void UPhysicsAssetEditorSubsystem::SetConstraintCollisionDisabled(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, bool bDisableCollision)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintCollisionDisabled")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintCollisionDisabled", "Set Constraint Collision Disabled"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.SetDisableCollision(bDisableCollision);

	PhysicsAsset->PostEditChange();
}

bool UPhysicsAssetEditorSubsystem::IsConstraintParentDominates(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("IsConstraintParentDominates")))
	{
		return false;
	}

	const FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	return CI.IsParentDominatesEnabled();
}

void UPhysicsAssetEditorSubsystem::SetConstraintParentDominates(UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex, bool bParentDominates)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("SetConstraintParentDominates")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetConstraintParentDominates", "Set Constraint Parent Dominates"));
	PhysicsAsset->Modify();

	FConstraintInstance& CI = PhysicsAsset->ConstraintSetup[ConstraintIndex]->DefaultInstance;
	CI.ProfileInstance.bParentDominates = bParentDominates;

	PhysicsAsset->PostEditChange();
}

TArray<FName> UPhysicsAssetEditorSubsystem::GetConstraintProfileNames(const UPhysicsAsset* PhysicsAsset, int32 ConstraintIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateConstraintIndex(PhysicsAsset, ConstraintIndex, TEXT("GetConstraintProfileNames")))
	{
		return TArray<FName>();
	}

	const UPhysicsConstraintTemplate* ConstraintTemplate = PhysicsAsset->ConstraintSetup[ConstraintIndex];
	TArray<FName> Names;
	Names.Reserve(ConstraintTemplate->ProfileHandles.Num());
	for (const FPhysicsConstraintProfileHandle& Handle : ConstraintTemplate->ProfileHandles)
	{
		Names.Add(Handle.ProfileName);
	}
	return Names;
}

// ---------------------------------------------------------------------------
// E. Collision Pair Management
// ---------------------------------------------------------------------------

void UPhysicsAssetEditorSubsystem::SetCollisionBetween(UPhysicsAsset* PhysicsAsset, int32 BodyIndexA, int32 BodyIndexB, bool bEnableCollision)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndexA, TEXT("SetCollisionBetween")) ||
		!ValidateBodyIndex(PhysicsAsset, BodyIndexB, TEXT("SetCollisionBetween")))
	{
		return;
	}

	// Note: CollisionDisableTable is not a UPROPERTY — it uses custom serialization.
	// FScopedTransaction + Modify() cannot track it, and the transaction teardown
	// can revert the change. We skip the transaction and just mark the package dirty.
	if (bEnableCollision)
	{
		PhysicsAsset->EnableCollision(BodyIndexA, BodyIndexB);
	}
	else
	{
		PhysicsAsset->DisableCollision(BodyIndexA, BodyIndexB);
	}

	PhysicsAsset->MarkPackageDirty();
	PhysicsAsset->PostEditChange();
}

int32 UPhysicsAssetEditorSubsystem::EnableCollisionAll(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, bool bEnableCollision)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("EnableCollisionAll")))
	{
		return 0;
	}

	const int32 BodyCount = PhysicsAsset->SkeletalBodySetups.Num();
	if (BodyCount <= 1)
	{
		return 0;
	}

	FScopedTransaction Transaction(LOCTEXT("EnableCollisionAll", "Enable/Disable Collision With All Bodies"));
	PhysicsAsset->Modify();

	int32 ModifiedCount = 0;
	for (int32 OtherIndex = 0; OtherIndex < BodyCount; ++OtherIndex)
	{
		if (OtherIndex == BodyIndex)
		{
			continue;
		}

		if (bEnableCollision)
		{
			PhysicsAsset->EnableCollision(BodyIndex, OtherIndex);
		}
		else
		{
			PhysicsAsset->DisableCollision(BodyIndex, OtherIndex);
		}
		++ModifiedCount;
	}

	PhysicsAsset->PostEditChange();
	return ModifiedCount;
}

int32 UPhysicsAssetEditorSubsystem::GetAllDisabledCollisionPairs(const UPhysicsAsset* PhysicsAsset, TArray<int32>& OutBodyIndexA, TArray<int32>& OutBodyIndexB) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	OutBodyIndexA.Reset();
	OutBodyIndexB.Reset();

	if (!ValidatePhysicsAsset(PhysicsAsset, TEXT("GetAllDisabledCollisionPairs")))
	{
		return 0;
	}

	for (const auto& Pair : PhysicsAsset->CollisionDisableTable)
	{
		OutBodyIndexA.Add(Pair.Key.Indices[0]);
		OutBodyIndexB.Add(Pair.Key.Indices[1]);
	}

	return OutBodyIndexA.Num();
}

// ---------------------------------------------------------------------------
// F. Weld & Physical Material
// ---------------------------------------------------------------------------

void UPhysicsAssetEditorSubsystem::WeldBodies(UPhysicsAsset* PhysicsAsset, int32 BaseBodyIndex, int32 AddBodyIndex, USkeletalMeshComponent* SkelMeshComp)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BaseBodyIndex, TEXT("WeldBodies")) ||
		!ValidateBodyIndex(PhysicsAsset, AddBodyIndex, TEXT("WeldBodies")))
	{
		return;
	}

	if (BaseBodyIndex == AddBodyIndex)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "WeldBodies: BaseBodyIndex and AddBodyIndex must be different.");
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("WeldBodies", "Weld Physics Bodies"));
	PhysicsAsset->Modify();

	FPhysicsAssetUtils::WeldBodies(PhysicsAsset, BaseBodyIndex, AddBodyIndex, SkelMeshComp);

	PhysicsAsset->UpdateBodySetupIndexMap();
	PhysicsAsset->UpdateBoundsBodiesArray();
	PhysicsAsset->PostEditChange();
}

void UPhysicsAssetEditorSubsystem::SetBodyPhysicalMaterial(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, UPhysicalMaterial* PhysicalMaterial)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyPhysicalMaterial")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyPhysicalMaterial", "Set Body Physical Material"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->PhysMaterial = PhysicalMaterial;

	PhysicsAsset->PostEditChange();
}

UPhysicalMaterial* UPhysicsAssetEditorSubsystem::GetBodyPhysicalMaterial(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyPhysicalMaterial")))
	{
		return nullptr;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->PhysMaterial;
}

FName UPhysicsAssetEditorSubsystem::GetBodyCollisionProfileName(const UPhysicsAsset* PhysicsAsset, int32 BodyIndex) const
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("GetBodyCollisionProfileName")))
	{
		return NAME_None;
	}

	return PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.GetCollisionProfileName();
}

void UPhysicsAssetEditorSubsystem::SetBodyCollisionProfileName(UPhysicsAsset* PhysicsAsset, int32 BodyIndex, FName ProfileName)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	if (!ValidateBodyIndex(PhysicsAsset, BodyIndex, TEXT("SetBodyCollisionProfileName")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetBodyCollisionProfileName", "Set Body Collision Profile Name"));
	PhysicsAsset->Modify();

	PhysicsAsset->SkeletalBodySetups[BodyIndex]->DefaultInstance.SetCollisionProfileName(ProfileName);

	PhysicsAsset->PostEditChange();
}

// ---------------------------------------------------------------------------
// G. Editor Selection
// ---------------------------------------------------------------------------

IPhysicsAssetEditor* UPhysicsAssetEditorSubsystem::FindPhysicsAssetEditorForAsset(UPhysicsAsset* PhysicsAsset, const TCHAR* FunctionName) const
{
	if (!ValidatePhysicsAsset(PhysicsAsset, FunctionName))
	{
		return nullptr;
	}

	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	if (!AssetEditorSubsystem)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: AssetEditorSubsystem not available.", FunctionName);
		return nullptr;
	}

	TArray<IAssetEditorInstance*> Editors = AssetEditorSubsystem->FindEditorsForAsset(PhysicsAsset);
	for (IAssetEditorInstance* Editor : Editors)
	{
		// Check if this is a Physics Asset Editor by name
		// FPhysicsAssetEditor is the only toolkit registered under that name, so the downcast is
		// safe, and going through the concrete type lets the compiler check the hierarchy
		if (Editor && Editor->GetEditorName() == FName(TEXT("PhysicsAssetEditor")))
		{
			return static_cast<FPhysicsAssetEditor*>(Editor);
		}
	}

	UE_LOGF(LogPhysicsAssetEditor, Error, "%ls: No active PhAT editor found for this asset. Open the asset in the Physics Asset Editor first.", FunctionName);
	return nullptr;
}

bool UPhysicsAssetEditorSubsystem::MatchesAnyPattern(const FString& Name, const TArray<FString>& Patterns)
{
	for (const FString& Pattern : Patterns)
	{
		if (Name.MatchesWildcard(Pattern, ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return false;
}

namespace PhysicsAssetEditorSelectionPrivate
{
	/** Map EAggCollisionShape to the public EPhysicsAssetEditorSelection enum for primitive types. */
	static EPhysicsAssetEditorSelection ShapeTypeToSelectionType(EAggCollisionShape::Type InShapeType)
	{
		switch (InShapeType)
		{
		case EAggCollisionShape::Sphere:          return EPhysicsAssetEditorSelection::PrimitiveSphere;
		case EAggCollisionShape::Box:             return EPhysicsAssetEditorSelection::PrimitiveBox;
		case EAggCollisionShape::Sphyl:           return EPhysicsAssetEditorSelection::PrimitiveCapsule;
		case EAggCollisionShape::Convex:          return EPhysicsAssetEditorSelection::PrimitiveConvex;
		case EAggCollisionShape::TaperedCapsule:  return EPhysicsAssetEditorSelection::PrimitiveTaperedCapsule;
		case EAggCollisionShape::LevelSet:        return EPhysicsAssetEditorSelection::PrimitiveLevelSet;
		case EAggCollisionShape::SkinnedLevelSet: return EPhysicsAssetEditorSelection::PrimitiveSkinnedLevelSet;
		default: return EPhysicsAssetEditorSelection::None;
		}
	}

	/** Check whether a body contains at least one primitive of the given shape type. */
	static bool BodyHasPrimitiveOfType(const UBodySetup* BodySetup, EAggCollisionShape::Type ShapeType)
	{
		return BodySetup && BodySetup->AggGeom.GetElementCount(ShapeType) > 0;
	}
}

// --- Body Selection ---

int32 UPhysicsAssetEditorSubsystem::SelectBodiesByBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const TArray<FString>& Patterns)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("SelectBodiesByBoneNamePatterns"));
	if (!PhysicsAssetEditor)
	{
		return -1;
	}

	TArray<int32> MatchingBodies;
	for (int32 i = 0; i < PhysicsAsset->SkeletalBodySetups.Num(); ++i)
	{
		const USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[i];
		if (BodySetup && MatchesAnyPattern(BodySetup->BoneName.ToString(), Patterns))
		{
			MatchingBodies.Add(i);
		}
	}

	if (MatchingBodies.Num() > 0)
	{
		PhysicsAssetEditor->ModifySelection(EPhysicsAssetEditorSelection::Body, MatchingBodies, true);
	}
	return MatchingBodies.Num();
}

int32 UPhysicsAssetEditorSubsystem::DeselectBodiesByBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const TArray<FString>& Patterns)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("DeselectBodiesByBoneNamePatterns"));
	if (!PhysicsAssetEditor)
	{
		return -1;
	}

	TArray<int32> MatchingBodies;
	for (int32 i = 0; i < PhysicsAsset->SkeletalBodySetups.Num(); ++i)
	{
		const USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[i];
		if (BodySetup && MatchesAnyPattern(BodySetup->BoneName.ToString(), Patterns))
		{
			MatchingBodies.Add(i);
		}
	}

	if (MatchingBodies.Num() > 0)
	{
		PhysicsAssetEditor->ModifySelection(EPhysicsAssetEditorSelection::Body, MatchingBodies, false);
	}
	return MatchingBodies.Num();
}

int32 UPhysicsAssetEditorSubsystem::SelectBodiesByPrimitiveType(UPhysicsAsset* PhysicsAsset, TEnumAsByte<EAggCollisionShape::Type> ShapeType)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("SelectBodiesByPrimitiveType"));
	if (!PhysicsAssetEditor)
	{
		return -1;
	}

	TArray<int32> MatchingBodies;
	for (int32 i = 0; i < PhysicsAsset->SkeletalBodySetups.Num(); ++i)
	{
		if (PhysicsAssetEditorSelectionPrivate::BodyHasPrimitiveOfType(PhysicsAsset->SkeletalBodySetups[i], ShapeType))
		{
			MatchingBodies.Add(i);
		}
	}

	if (MatchingBodies.Num() > 0)
	{
		PhysicsAssetEditor->ModifySelection(EPhysicsAssetEditorSelection::Body, MatchingBodies, true);
	}
	return MatchingBodies.Num();
}

int32 UPhysicsAssetEditorSubsystem::SelectBodiesByPhysicsType(UPhysicsAsset* PhysicsAsset, TEnumAsByte<EPhysicsType> PhysicsType)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("SelectBodiesByPhysicsType"));
	if (!PhysicsAssetEditor)
	{
		return -1;
	}

	TArray<int32> MatchingBodies;
	for (int32 i = 0; i < PhysicsAsset->SkeletalBodySetups.Num(); ++i)
	{
		const USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[i];
		if (BodySetup && BodySetup->PhysicsType == PhysicsType)
		{
			MatchingBodies.Add(i);
		}
	}

	if (MatchingBodies.Num() > 0)
	{
		PhysicsAssetEditor->ModifySelection(EPhysicsAssetEditorSelection::Body, MatchingBodies, true);
	}
	return MatchingBodies.Num();
}

int32 UPhysicsAssetEditorSubsystem::SelectBodiesByIndex(UPhysicsAsset* PhysicsAsset, const TArray<int32>& BodyIndices)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("SelectBodiesByIndex"));
	if (!PhysicsAssetEditor)
	{
		return -1;
	}

	TArray<int32> ValidIndices;
	const int32 BodyCount = PhysicsAsset->SkeletalBodySetups.Num();
	for (const int32 Idx : BodyIndices)
	{
		if (Idx >= 0 && Idx < BodyCount)
		{
			ValidIndices.AddUnique(Idx);
		}
	}

	if (ValidIndices.Num() > 0)
	{
		PhysicsAssetEditor->ModifySelection(EPhysicsAssetEditorSelection::Body, ValidIndices, true);
	}
	return ValidIndices.Num();
}

TArray<int32> UPhysicsAssetEditorSubsystem::GetSelectedBodyIndices(UPhysicsAsset* PhysicsAsset)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("GetSelectedBodyIndices"));
	if (!PhysicsAssetEditor)
	{
		return TArray<int32>();
	}

	return PhysicsAssetEditor->GetSelectedBodyIndices();
}

// --- Bone Selection ---

int32 UPhysicsAssetEditorSubsystem::SelectBonesByBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const USkeletalMesh* SkelMesh, const TArray<FString>& Patterns)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("SelectBonesByBoneNamePatterns"));
	if (!PhysicsAssetEditor)
	{
		return -1;
	}

	if (!SkelMesh)
	{
		UE_LOGF(LogPhysicsAssetEditor, Error, "SelectBonesByBoneNamePatterns: SkeletalMesh is null.");
		return -1;
	}

	const FReferenceSkeleton& RefSkeleton = SkelMesh->GetRefSkeleton();
	TArray<int32> MatchingBones;
	for (int32 i = 0; i < RefSkeleton.GetNum(); ++i)
	{
		if (MatchesAnyPattern(RefSkeleton.GetBoneName(i).ToString(), Patterns))
		{
			MatchingBones.Add(i);
		}
	}

	if (MatchingBones.Num() > 0)
	{
		PhysicsAssetEditor->ModifySelection(EPhysicsAssetEditorSelection::Bone, MatchingBones, true);
	}
	return MatchingBones.Num();
}

// --- Primitive Selection ---

int32 UPhysicsAssetEditorSubsystem::SelectPrimitivesByType(UPhysicsAsset* PhysicsAsset, TEnumAsByte<EAggCollisionShape::Type> ShapeType)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("SelectPrimitivesByType"));
	if (!PhysicsAssetEditor)
	{
		return -1;
	}

	const EPhysicsAssetEditorSelection SelectionType = PhysicsAssetEditorSelectionPrivate::ShapeTypeToSelectionType(ShapeType);
	if (SelectionType == EPhysicsAssetEditorSelection::None)
	{
		UE_LOGF(LogPhysicsAssetEditor, Warning, "SelectPrimitivesByType: Unsupported shape type %d.", static_cast<int32>(ShapeType));
		return 0;
	}

	TArray<int32> AllBodies;
	int32 MatchCount = 0;
	for (int32 i = 0; i < PhysicsAsset->SkeletalBodySetups.Num(); ++i)
	{
		if (PhysicsAssetEditorSelectionPrivate::BodyHasPrimitiveOfType(PhysicsAsset->SkeletalBodySetups[i], ShapeType))
		{
			AllBodies.Add(i);
			++MatchCount;
		}
	}

	if (AllBodies.Num() > 0)
	{
		PhysicsAssetEditor->ModifySelection(SelectionType, AllBodies, true);
	}
	return MatchCount;
}

int32 UPhysicsAssetEditorSubsystem::SelectPrimitivesByBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const TArray<FString>& Patterns)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("SelectPrimitivesByBoneNamePatterns"));
	if (!PhysicsAssetEditor)
	{
		return -1;
	}

	TArray<int32> MatchingBodies;
	for (int32 i = 0; i < PhysicsAsset->SkeletalBodySetups.Num(); ++i)
	{
		const USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[i];
		if (BodySetup && MatchesAnyPattern(BodySetup->BoneName.ToString(), Patterns))
		{
			MatchingBodies.Add(i);
		}
	}

	if (MatchingBodies.Num() > 0)
	{
		PhysicsAssetEditor->ModifySelection(EPhysicsAssetEditorSelection::Primitive, MatchingBodies, true);
	}
	return MatchingBodies.Num();
}

// --- Center of Mass Selection ---

int32 UPhysicsAssetEditorSubsystem::SelectCenterOfMassByBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const TArray<FString>& Patterns)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("SelectCenterOfMassByBoneNamePatterns"));
	if (!PhysicsAssetEditor)
	{
		return -1;
	}

	TArray<int32> MatchingBodies;
	for (int32 i = 0; i < PhysicsAsset->SkeletalBodySetups.Num(); ++i)
	{
		const USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[i];
		if (BodySetup && MatchesAnyPattern(BodySetup->BoneName.ToString(), Patterns))
		{
			MatchingBodies.Add(i);
		}
	}

	if (MatchingBodies.Num() > 0)
	{
		PhysicsAssetEditor->ModifySelection(EPhysicsAssetEditorSelection::CenterOfMass, MatchingBodies, true);
	}
	return MatchingBodies.Num();
}

// --- Constraint Selection ---

int32 UPhysicsAssetEditorSubsystem::SelectConstraintsByParentBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const TArray<FString>& Patterns)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("SelectConstraintsByParentBoneNamePatterns"));
	if (!PhysicsAssetEditor)
	{
		return -1;
	}

	TArray<int32> MatchingConstraints;
	for (int32 i = 0; i < PhysicsAsset->ConstraintSetup.Num(); ++i)
	{
		const UPhysicsConstraintTemplate* ConstraintTemplate = PhysicsAsset->ConstraintSetup[i];
		if (ConstraintTemplate)
		{
			// Bone2 = parent bone
			const FName ParentBoneName = ConstraintTemplate->DefaultInstance.ConstraintBone2;
			if (MatchesAnyPattern(ParentBoneName.ToString(), Patterns))
			{
				MatchingConstraints.Add(i);
			}
		}
	}

	if (MatchingConstraints.Num() > 0)
	{
		PhysicsAssetEditor->ModifySelection(EPhysicsAssetEditorSelection::Constraint, MatchingConstraints, true);
	}
	return MatchingConstraints.Num();
}

int32 UPhysicsAssetEditorSubsystem::SelectConstraintsByChildBoneNamePatterns(UPhysicsAsset* PhysicsAsset, const TArray<FString>& Patterns)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("SelectConstraintsByChildBoneNamePatterns"));
	if (!PhysicsAssetEditor)
	{
		return -1;
	}

	TArray<int32> MatchingConstraints;
	for (int32 i = 0; i < PhysicsAsset->ConstraintSetup.Num(); ++i)
	{
		const UPhysicsConstraintTemplate* ConstraintTemplate = PhysicsAsset->ConstraintSetup[i];
		if (ConstraintTemplate)
		{
			// Bone1 = child bone
			const FName ChildBoneName = ConstraintTemplate->DefaultInstance.ConstraintBone1;
			if (MatchesAnyPattern(ChildBoneName.ToString(), Patterns))
			{
				MatchingConstraints.Add(i);
			}
		}
	}

	if (MatchingConstraints.Num() > 0)
	{
		PhysicsAssetEditor->ModifySelection(EPhysicsAssetEditorSelection::Constraint, MatchingConstraints, true);
	}
	return MatchingConstraints.Num();
}

TArray<int32> UPhysicsAssetEditorSubsystem::GetSelectedConstraintIndices(UPhysicsAsset* PhysicsAsset)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("GetSelectedConstraintIndices"));
	if (!PhysicsAssetEditor)
	{
		return TArray<int32>();
	}

	return PhysicsAssetEditor->GetSelectedConstraintIndices();
}

// --- Clear ---

bool UPhysicsAssetEditorSubsystem::ClearSelection(UPhysicsAsset* PhysicsAsset)
{
	TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
	IPhysicsAssetEditor* PhysicsAssetEditor = FindPhysicsAssetEditorForAsset(PhysicsAsset, TEXT("ClearSelection"));
	if (!PhysicsAssetEditor)
	{
		return false;
	}

	PhysicsAssetEditor->ClearSelection();
	return true;
}

#undef LOCTEXT_NAMESPACE
