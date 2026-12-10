// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DirectMeshControlUtilities.h"

#include "Animation/Skeleton.h"
#include "DMCMeshGenerationSubsystem.h"
#include "DynamicMesh/NonManifoldMappingSupport.h"
#include "DynamicMeshToMeshDescription.h"
#include "DynamicSubmesh3.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "Materials/Material.h"
#include "MeshConversionOptions.h"
#include "MeshDescription.h"
#include "Misc/ScopedSlowTask.h"
#include "OptimusDeformer.h"
#include "Polygroups/GroupSetAdapter.h"
#include "Polygroups/PolygroupUtil.h"
#include "SkeletalMeshAttributes.h"
#include "SkinnedAssetCompiler.h"
#include "SkinWeightsAttributesRef.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Spatial/PointHashGrid3.h"
#include "StaticToSkeletalMeshConverter.h"
#include "Styling/AppStyle.h"
#include "UObject/Package.h"
#include "Util/ColorConstants.h"
#include "Widgets/Notifications/SNotificationList.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DirectMeshControlUtilities)

DEFINE_LOG_CATEGORY_STATIC(LogDirectMeshControl, Log, All);

namespace UE::DMC
{

void NotifyWarning(const FText& InNotification)
{
	// output log notification
	UE_LOGF(LogDirectMeshControl, Warning, "%ls", *InNotification.ToString());

	if (FApp::IsUnattended() || !FSlateApplication::IsInitialized())
	{
		return;
	}

	// editor notification
	FNotificationInfo Info(InNotification);
	Info.Image = FAppStyle::GetBrush(TEXT("MessageLog.Warning"));
	Info.ExpireDuration = 5.0f;

	FSlateNotificationManager::Get().AddNotification(Info);
}

const FName& GetSubToSourceAttrName()
{
	static FName VtxMappingAttrName(TEXT("SubToSource"));
	return VtxMappingAttrName;
}

const FName& GetColorVarName()
{
	static FName VtxColorAttrName(TEXT("OverlayColor"));
	return VtxColorAttrName;
}

UMaterial* GetMaterial()
{
	static TWeakObjectPtr<UMaterial> Material = nullptr;
	if (!Material.IsValid())
	{
		static FString MaterialPath(TEXT("/DirectMeshControl/Materials/M_DirectMeshControl"));
		Material = LoadObject<UMaterial>(nullptr, MaterialPath);
		ensure(Material.IsValid());
	}
	return Material.Get();
}

USkeleton* GetSkeleton()
{
	static TWeakObjectPtr<USkeleton> WeakSkeleton = nullptr;
	if (!WeakSkeleton.IsValid())
	{
		UDMCMeshGenerationSubsystem* Subsystem = UDMCMeshGenerationSubsystem::Get();
		if (ensure(Subsystem))
		{
			WeakSkeleton = NewObject<USkeleton>(Subsystem);
			{
				const TCHAR* RootBoneName = TEXT("Root"); 
				FTransform RootTransform(FTransform::Identity);
				FReferenceSkeletonModifier Modifier(WeakSkeleton.Get());
				Modifier.Add(FMeshBoneInfo(RootBoneName, RootBoneName, INDEX_NONE), RootTransform);
			}
		}
	}
	return WeakSkeleton.Get();
}

UOptimusDeformer* GetDeformer()
{
	static TWeakObjectPtr<UOptimusDeformer> Deformer = nullptr;
	if (!Deformer.IsValid())
	{
		static FString DeformerPath(TEXT("/DirectMeshControl/Deformers/DG_DirectMeshControl"));
		Deformer = LoadObject<UOptimusDeformer>(nullptr, DeformerPath);
		ensure(Deformer.IsValid());
	}
	return Deformer.Get();
}
	
const FGroupSubMeshes& GetSubMeshes(USkeletalMesh* InSkeletalMesh, const FName LayerName)
{
	static const FGroupSubMeshes Dummy;
	constexpr int32 LOD = 0;
	if (!InSkeletalMesh || !InSkeletalMesh->HasMeshDescription(LOD))
	{
		return Dummy;
	}

	UDMCMeshGenerationSubsystem* Subsystem = UDMCMeshGenerationSubsystem::Get();
	if (!ensure(Subsystem))
	{
		return Dummy;
	}

	return Subsystem->GenerationManager ? Subsystem->GenerationManager->GetSubMeshes(InSkeletalMesh, LayerName) : Dummy;
}
	
}

using namespace UE::DMC;
using namespace UE::Geometry;

void FGroupSubMeshes::Rebuild(USkeletalMesh* InSkeletalMesh, const FDynamicMesh3* Mesh, const FName LayerName)
{
	Reset();

	UDMCMeshGenerationSubsystem* Subsystem = UDMCMeshGenerationSubsystem::Get();
	if (!ensure(Subsystem))
	{
		return;
	}

	const FDynamicMeshTriangleLabelAttribute* SelectionLayer = FindTriangleLabelLayerByName(*Mesh, LayerName);
	if (!ensure(SelectionLayer))
	{
		return;
	}

	const FTriangleReadOnlyLabelAdapter Adapter(Mesh, SelectionLayer);
	
	TMap<int32, TArray<int32>> PolyGroupToTri;
	TMap<int32, FName> PolyGroupToName;
	for (const int32 TriIndex: Mesh->TriangleIndicesItr())
	{
		const int32 GroupID = Adapter.GetGroup(TriIndex);
		const int32 Index = PolyGroupToTri.FindOrAdd(GroupID).Add(TriIndex);
		if (Index == 0)
		{
			PolyGroupToName.Emplace(GroupID, SelectionLayer->GetValue(TriIndex));
		}
	}

	if (PolyGroupToTri.IsEmpty())
	{
		return;
	}
	
	FSkeletalMeshModel* SkeletalMeshModel = InSkeletalMesh->GetImportedModel();
	if (!SkeletalMeshModel || SkeletalMeshModel->LODModels.IsEmpty())
	{
		return;
	}

	USkeleton* Skeleton = GetSkeleton();
	UMaterial* Material = GetMaterial();
	if (!Skeleton || !Material)
	{
		return;
	}
	
	const FSkeletalMeshLODModel& LODModel = SkeletalMeshModel->LODModels[0];
	const TArray<uint32>& RenderToImportedMap = LODModel.GetRawPointIndices();

	uint32 MaxImportedIndex = 0;
	for (const uint32 ImportedIndex : RenderToImportedMap)
	{
		MaxImportedIndex = FMath::Max(MaxImportedIndex, ImportedIndex);
	}

	const FSkeletalMeshLODInfo* LODInfo = InSkeletalMesh->GetLODInfo(0);
	const bool bIndexMappingTrusted =
		RenderToImportedMap.Num() == static_cast<int32>(LODModel.NumVertices) &&
		(!LODInfo || !LODInfo->bHasBeenSimplified) &&
		static_cast<int32>(MaxImportedIndex) < Mesh->VertexCount();

	if (!bIndexMappingTrusted)
	{
		if (LODInfo && LODInfo->bHasBeenSimplified)
		{
			NotifyWarning(FText::Format(NSLOCTEXT("DirectMeshControl", "DirectMeshControl_ReducedVertexIndexMapping",
				"'{0}': LOD0 has been reduced, which prevents DMC generation. Clear the LOD0 reduction settings to enable DMC."),
				FText::FromString(InSkeletalMesh->GetName())));
		}
		else
		{
			NotifyWarning(FText::Format(NSLOCTEXT("DirectMeshControl", "DirectMeshControl_NoVertexIndexMapping",
				"'{0}': LOD0 has no usable render-to-source vertex index mapping due to non-standard import data, so DMC is not supported."),
				FText::FromString(InSkeletalMesh->GetName())));
		}
		return;
	}
	
	TArray<int32> ImportedToRenderMap;
	ImportedToRenderMap.Init(INDEX_NONE, Mesh->MaxVertexID());
	for (int32 RenderIndex = RenderToImportedMap.Num() - 1; RenderIndex >= 0; --RenderIndex)
	{
		const uint32 ImportedIndex = RenderToImportedMap[RenderIndex];
		if (ImportedIndex < static_cast<uint32>(ImportedToRenderMap.Num()))
		{
			ImportedToRenderMap[ImportedIndex] = RenderIndex;
		}
	}

	const FNonManifoldMappingSupport SourceVertexMapping(*Mesh);

	// vertices split from non-manifold ones are never looked up, their original vertex is
	auto IsUnmappedSourceVertex = [&ImportedToRenderMap, Mesh, &SourceVertexMapping](const int32 ImportedIndex)
	{
		return ImportedToRenderMap[ImportedIndex] == INDEX_NONE &&
			Mesh->IsVertex(ImportedIndex) &&
			!SourceVertexMapping.IsNonManifoldVertexID(ImportedIndex);
	};

	bool bHasUnmappedSourceVertex = false;
	for (int32 ImportedIndex = 0; ImportedIndex < ImportedToRenderMap.Num() && !bHasUnmappedSourceVertex; ++ImportedIndex)
	{
		bHasUnmappedSourceVertex = IsUnmappedSourceVertex(ImportedIndex);
	}

	// the build welds identical coincident vertices, map the dropped ones to the welded render vertex (see SkeletalMeshTools::BuildSkeletalMeshChunks)
	if (bHasUnmappedSourceVertex)
	{
		UE_LOGF(LogDirectMeshControl, Log,
			"'%ls': some source vertices have no render vertex (INDEX_NONE), building a hash grid to resolve them by position.",
			*InSkeletalMesh->GetName());

		TArray<FSoftSkinVertex> RenderVertices;
		LODModel.GetVertices(RenderVertices);

		// welding compares per axis, cover the threshold box diagonal (see PointsEqual in MeshBuild.h)
		const float ThresholdPosition = LODInfo ? LODInfo->BuildSettings.ThresholdPosition : UE_THRESH_POINTS_ARE_SAME;
		const float SearchRadius = 2.f * FMath::Max(ThresholdPosition, UE_SMALL_NUMBER);

		TPointHashGrid3f<int32> RenderVertexGrid(SearchRadius, INDEX_NONE);
		RenderVertexGrid.Reserve(RenderVertices.Num());
		for (int32 RenderIndex = 0; RenderIndex < RenderVertices.Num(); ++RenderIndex)
		{
			RenderVertexGrid.InsertPointUnsafe(RenderIndex, RenderVertices[RenderIndex].Position);
		}

		// coincident render vertices may be skinned differently, welding requires equal influences (see SkeletalMeshTools::AreSkelMeshVerticesEqual)
		const FSkeletalMeshConstAttributes SourceAttributes(*InSkeletalMesh->GetMeshDescription(0));
		const FSkinWeightsVertexAttributesConstRef SourceSkinWeights = SourceAttributes.GetVertexSkinWeights();
		auto HaveSameSkinWeights = [&SourceSkinWeights](const int32 VertexA, const int32 VertexB)
		{
			const FVertexBoneWeightsConst WeightsA = SourceSkinWeights.Get(FVertexID(VertexA));
			const FVertexBoneWeightsConst WeightsB = SourceSkinWeights.Get(FVertexID(VertexB));
			if (WeightsA.Num() != WeightsB.Num())
			{
				return false;
			}
			for (int32 Index = 0; Index < WeightsA.Num(); ++Index)
			{
				if (!(WeightsA[Index] == WeightsB[Index]))
				{
					return false;
				}
			}
			return true;
		};

		for (int32 ImportedIndex = 0; ImportedIndex < ImportedToRenderMap.Num(); ++ImportedIndex)
		{
			if (IsUnmappedSourceVertex(ImportedIndex))
			{
				const FVector3f Position(Mesh->GetVertex(ImportedIndex));
				auto DistanceSquared = [&RenderVertices, &Position](const int32& RenderIndex)
				{
					return FVector3f::DistSquared(RenderVertices[RenderIndex].Position, Position);
				};

				int32 RenderIndex =
					RenderVertexGrid.FindNearestInRadius(Position, SearchRadius, DistanceSquared, [&HaveSameSkinWeights, &RenderToImportedMap, ImportedIndex](const int32& Candidate)
					{
						return !HaveSameSkinWeights(ImportedIndex, static_cast<int32>(RenderToImportedMap[Candidate]));
					}).Key;

				if (RenderIndex == INDEX_NONE)
				{
					RenderIndex = RenderVertexGrid.FindNearestInRadius(Position, SearchRadius, DistanceSquared).Key;
				}
				ImportedToRenderMap[ImportedIndex] = RenderIndex;
			}
		}
	}

	const TArray<FSkeletalMaterial> Materials({Material});
	const TArray<FName> AttributesToEnableForRender({GetSubToSourceAttrName()});
	
	FStaticToSkeletalMeshConverter::FInitializationParams Parameters;
	Parameters.Materials = Materials;
	Parameters.bRecomputeNormals = false;
	Parameters.bRecomputeTangents = false;
	Parameters.bCacheOptimize = true;
	Parameters.VertexAttributesForRender = AttributesToEnableForRender;
	
	// no need for useless logs
	LOG_SCOPE_VERBOSITY_OVERRIDE(LogSkeletalMesh, ELogVerbosity::Warning);
	
	for (const auto& [GroudID, Triangles]: PolyGroupToTri)
	{
		FMeshDescription MeshDescription;
		{
			FDynamicSubmesh3 SubMesh(Mesh, Triangles);
			if (FDynamicMeshAttributeSet* SubAttributes = SubMesh.GetSubmesh().Attributes())
			{
				SubAttributes->DisableMaterialID();
				SubAttributes->DisableBones();
				SubAttributes->RemoveAllSkinWeightsAttributes();
				SubAttributes->RemoveAllMorphTargetAttributes();
			}
					
			// Full binding to the root bone.
			FSkeletalMeshAttributes Attributes(MeshDescription);
			Attributes.Register();
			FConversionToMeshDescriptionOptions ConverterOptions;
			ConverterOptions.bSetPolyGroups = false;
			ConverterOptions.MaxValidMaterialID = 0;
			FDynamicMeshToMeshDescription Converter(ConverterOptions);
			Converter.Convert(&SubMesh.GetSubmesh(), MeshDescription);

			// Full binding to the root bone.
			Attributes.Bones().Reset();
			const FBoneID BoneID = Attributes.CreateBone();
			Attributes.GetBoneNames().Set(BoneID, TEXT("Root"));
			Attributes.GetBoneParentIndices().Set(BoneID, INDEX_NONE);
			Attributes.GetBonePoses().Set(BoneID, FTransform::Identity);
			
			constexpr int32 RootBoneIndex = 0;
			FSkinWeightsVertexAttributesRef SkinWeights = Attributes.GetVertexSkinWeights();
			UE::AnimationCore::FBoneWeight RootInfluence(RootBoneIndex, 1.0f);
			UE::AnimationCore::FBoneWeights RootBinding = UE::AnimationCore::FBoneWeights::Create({ RootInfluence });
			for (const FVertexID VertexID : MeshDescription.Vertices().GetElementIDs())
			{
				SkinWeights.Set(VertexID, RootBinding);
			}

			// vertex mapping attributes
			MeshDescription.VertexAttributes().RegisterAttribute<float>(GetSubToSourceAttrName(), 1, 0.5f, EMeshAttributeFlags::None);
			TVertexAttributesRef<float> VtxMappingAttr = MeshDescription.VertexAttributes().GetAttributesRef<float>(GetSubToSourceAttrName());

			for (const FVertexID VertexID : MeshDescription.Vertices().GetElementIDs())
			{
				const int32 BaseVertexIndex = SubMesh.MapVertexToBaseMesh(VertexID);
				if (Mesh->IsVertex(BaseVertexIndex))
				{
					const int32 SourceVertexIndex = SourceVertexMapping.GetOriginalNonManifoldVertexID(BaseVertexIndex);
					const int32 RenderIndex = ImportedToRenderMap.IsValidIndex(SourceVertexIndex) ? ImportedToRenderMap[SourceVertexIndex] : INDEX_NONE;
					if (ensure(RenderIndex != INDEX_NONE))
					{
						VtxMappingAttr.Set(VertexID, static_cast<float>(RenderIndex) + 0.5f);
					}
				}
			}

			// vertex colors
			const FVector4f Color(LinearColors::SelectFColor(GroudID));
			TVertexInstanceAttributesRef<FVector4f> VertexColor = Attributes.GetVertexInstanceColors();
			for (int32 ColorIndex = 0; ColorIndex < VertexColor.GetNumElements(); ColorIndex++)
			{
				VertexColor.Set(ColorIndex, Color);
			}
		}

		const FString Name = FString::Printf(TEXT("%s_%s_%d"), *InSkeletalMesh->GetName(), *LayerName.ToString(), GroudID);
		const bool bFound = StaticFindObjectFastInternal(USkeletalMesh::StaticClass(), Subsystem->GenerationManager, *Name) != nullptr;
		const FName UniqueName = bFound ? MakeUniqueObjectName(Subsystem->GenerationManager, USkeletalMesh::StaticClass(), *Name) : *Name;
		
		USkeletalMesh* SubSkeletalMesh = NewObject<USkeletalMesh>(Subsystem->GenerationManager, UniqueName, RF_NoFlags);
		{			
			// increment the PostEditChangeStackCounter to batch-build the render data ourselves
			constexpr bool bNoPostEditChange = false, bNoReregister = false;
			FScopedSkeletalMeshPostEditChange Dummy(SubSkeletalMesh, bNoPostEditChange, bNoReregister);
			
			TArray<const FMeshDescription*> MeshDescriptions({&MeshDescription});
			FStaticToSkeletalMeshConverter::InitializeSkeletalMeshFromMeshDescriptions(
				SubSkeletalMesh,
				MeshDescriptions,
				Skeleton->GetReferenceSkeleton(),
				Parameters);
		}
		SubSkeletalMesh->SetSkeleton(Skeleton);
		
		GroupsLabels.Add(PolyGroupToName[GroudID]);
		const int32 Index = SubSkeletalMeshes.Add(SubSkeletalMesh);
		GroupIdToSubMesh.Emplace(GroudID, Index);
	}
	
	// batch-build the render data
	if (!SubSkeletalMeshes.IsEmpty())
	{
		TArray<USkinnedAsset*> MeshesToFinalize;
		MeshesToFinalize.Reserve(SubSkeletalMeshes.Num());
		for (const TObjectPtr<USkeletalMesh>& SkeletalMeshPtr: SubSkeletalMeshes)
		{
			USkeletalMesh* SkeletalMesh = SkeletalMeshPtr.Get();
			if (ensure(SkeletalMesh))
			{
				SkeletalMesh->Build();
				MeshesToFinalize.Add(SkeletalMesh);
			}
		}
		
		if (!MeshesToFinalize.IsEmpty())
		{
			FScopedSlowTask SlowTask(0.f, NSLOCTEXT("DirectMeshControl", "DirectMeshControl_Rebuild", "Finalizing Direct Mesh Controls..."));
			SlowTask.MakeDialog();
			FSkinnedAssetCompilingManager::Get().FinishCompilation(MeshesToFinalize);
		}
	}
}

void FGroupSubMeshes::Reset()
{
	for (TObjectPtr<USkeletalMesh>& WeakSubMesh: SubSkeletalMeshes)
	{
		if (WeakSubMesh.Get())
		{
			WeakSubMesh->Rename(nullptr, GetTransientPackage(), REN_DoNotDirty | REN_DontCreateRedirectors | REN_NonTransactional);
			WeakSubMesh->MarkAsGarbage();
			WeakSubMesh = nullptr;
		}
	}
	SubSkeletalMeshes.Reset();
	GroupIdToSubMesh.Reset();
	GroupsLabels.Reset();
}

const TArray<TObjectPtr<USkeletalMesh>>& FGroupSubMeshes::GetSubSkeletalMeshes() const
{
	return SubSkeletalMeshes;
}
	
const TMap<int32, int32>& FGroupSubMeshes::GetGroupIdToSubMesh() const
{
	return GroupIdToSubMesh;
}

const TArray<FName>& FGroupSubMeshes::GetGroupLabels() const
{
	return GroupsLabels;
}