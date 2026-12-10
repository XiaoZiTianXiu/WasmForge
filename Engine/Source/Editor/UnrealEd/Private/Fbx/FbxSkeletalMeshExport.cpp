// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	Implementation of Skeletal Mesh export related functionality from FbxExporter
=============================================================================*/

#include "CoreMinimal.h"
#include "Animation/Skeleton.h"
#include "BoneWeights.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Animation/AnimSequence.h"
#include "Rendering/SkeletalMeshModel.h"

#include "FbxExporter.h"
#include "Exporters/FbxExportOption.h"
#include "UObject/MetaData.h"

#include "FbxMaterialExportUtilities.h"
#include "SkeletalMeshAttributes.h"

DEFINE_LOG_CATEGORY_STATIC(LogFbxSkeletalMeshExport, Log, All);

namespace UnFbx
{

bool FFbxExporter::GetMeshDescriptionForLOD(const USkeletalMesh* InSkeletalmesh, const int32 InLODIndex, FMeshDescription& OutMeshDescription)
	{
		if (InLODIndex < 0 || InLODIndex >= InSkeletalmesh->GetNumSourceModels())
		{
			return false;
		}
	
		if (InSkeletalmesh->HasMeshDescription(InLODIndex))
		{
			InSkeletalmesh->CloneMeshDescription(InLODIndex, OutMeshDescription);
		}
		else if (InSkeletalmesh->GetImportedModel()->LODModels.IsValidIndex(InLODIndex) )
		{
			InSkeletalmesh->GetImportedModel()->LODModels[InLODIndex].GetMeshDescription(InSkeletalmesh, InLODIndex, OutMeshDescription);
		}
				
		return OutMeshDescription.Vertices().Num() != 0;
	};


/**
 * Adds FBX skeleton nodes to the FbxScene based on the skeleton in the given USkeletalMesh, and fills
 * the given array with the nodes created
 */
FbxNode* FFbxExporter::CreateSkeleton(const USkeletalMesh* SkelMesh, TArray<FbxNode*>& BoneNodes)
{
	const FReferenceSkeleton& RefSkeleton= SkelMesh->GetRefSkeleton();

	if(RefSkeleton.GetRawBoneNum() == 0)
	{
		return nullptr;
	}

	// Create a list of the nodes we create for each bone, so that children can 
	// later look up their parent
	BoneNodes.Reserve(RefSkeleton.GetRawBoneNum());

	for(int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetRawBoneNum(); ++BoneIndex)
	{
		const FMeshBoneInfo& CurrentBone = RefSkeleton.GetRefBoneInfo()[BoneIndex];
		const FTransform& BoneTransform = RefSkeleton.GetRefBonePose()[BoneIndex];

		FbxString BoneName = Converter.ConvertToFbxString(CurrentBone.ExportName);


		// Create the node's attributes
		FbxSkeleton* SkeletonAttribute = FbxSkeleton::Create(Scene, BoneName.Buffer());
		if(BoneIndex)
		{
			SkeletonAttribute->SetSkeletonType(FbxSkeleton::eLimbNode);
			//SkeletonAttribute->Size.Set(1.0);
		}
		else
		{
			SkeletonAttribute->SetSkeletonType(FbxSkeleton::eRoot);
			//SkeletonAttribute->Size.Set(1.0);
		}
		

		// Create the node
		FbxNode* BoneNode = FbxNode::Create(Scene, BoneName.Buffer());
		BoneNode->SetNodeAttribute(SkeletonAttribute);

		// Set the bone node's local orientation
		FVector UnrealRotation = BoneTransform.GetRotation().Euler();
		FbxVector4 LocalPos = Converter.ConvertToFbxPos(BoneTransform.GetTranslation());
		FbxVector4 LocalRot = Converter.ConvertToFbxRot(UnrealRotation);
		FbxVector4 LocalScale = Converter.ConvertToFbxScale(BoneTransform.GetScale3D());

		BoneNode->LclTranslation.Set(LocalPos);
		BoneNode->LclRotation.Set(LocalRot);
		BoneNode->LclScaling.Set(LocalScale);


		// If this is not the root bone, attach it to its parent
		if(BoneIndex)
		{
			BoneNodes[CurrentBone.ParentIndex]->AddChild(BoneNode);
		}


		// Add the node to the list of nodes, in bone order
		BoneNodes.Push(BoneNode);
	}

	return BoneNodes[0];
}

void FFbxExporter::GetSkeleton(FbxNode* RootNode, TArray<FbxNode*>& BoneNodes)
{
	if (RootNode->GetSkeleton())
	{
		BoneNodes.Add(RootNode);
	}

	for (int32 ChildIndex=0; ChildIndex<RootNode->GetChildCount(); ++ChildIndex)
	{
		GetSkeleton(RootNode->GetChild(ChildIndex), BoneNodes);
	}
}

namespace
{

template<typename FBX_T>
struct FCompactingPerVertexInstanceConverter : TDefaultMapKeyFuncs<FBX_T, int32, false>
{
	FCompactingPerVertexInstanceConverter(const FMeshDescription& InMesh)
	{
		CompactingValueMap.Reserve(FMath::Max(1, InMesh.VertexInstances().Num() / 8));
	}
	void AddValueToLayer(FbxLayerElementTemplate<FBX_T>& InLayer, const FBX_T& InValue)
	{
		if (const int32* IndexPtr = CompactingValueMap.Find(InValue))
		{
			InLayer.GetIndexArray().Add(*IndexPtr);
		}
		else
		{
			const int32 ValueIndex = InLayer.GetDirectArray().GetCount();
			CompactingValueMap.Add(InValue, ValueIndex);
				
			InLayer.GetDirectArray().Add(InValue);
			InLayer.GetIndexArray().Add(ValueIndex);
		}
	}
	
	static uint32 GetKeyHash(const FBX_T& InV)
	{
		return FCrc::TypeCrc32(InV);
	}

	
private:
	TMap<FBX_T, int32, FDefaultSetAllocator, FCompactingPerVertexInstanceConverter> CompactingValueMap;
};

}


/**
 * Adds an Fbx Mesh to the FBX scene based on the data in the given FSkeletalMeshLODModel
 */
FbxNode* FFbxExporter::CreateMesh(
	const USkeletalMesh* SkelMesh, 
	const TCHAR* MeshName, 
	int32 LODIndex,
	const FMeshDescription& SourceMesh,
	TArray<FVertexID>& OutVertexList,
	const UAnimSequence* AnimSeq /*= nullptr*/, 
	const TArray<UMaterialInterface*>* OverrideMaterials /*= nullptr*/
	)
{
	FbxNode* MeshNode = FbxNode::Create(Scene, TCHAR_TO_UTF8(MeshName));
	
	FSkeletalMeshConstAttributes SourceMeshAttributes(SourceMesh);
	
	TVertexAttributesConstRef<FVector3f> VertexPositions = SourceMeshAttributes.GetVertexPositions();
	TVertexInstanceAttributesConstRef<FVector3f> VertexInstanceNormals = SourceMeshAttributes.GetVertexInstanceNormals();
	TVertexInstanceAttributesConstRef<FVector2f> VertexInstanceUVs = SourceMeshAttributes.GetVertexInstanceUVs();
	TVertexInstanceAttributesConstRef<FVector4f> VertexInstanceColors = SourceMeshAttributes.GetVertexInstanceColors();
	
	TPolygonGroupAttributesConstRef<FName> PolygonGroupMaterialSlotNames = SourceMeshAttributes.GetPolygonGroupMaterialSlotNames();
	
	// Map the vertex indexes into the compact control point list in FBX. If cloth geometries are excluded from the export, then
	// we will also exclude any vertices that are exclusive to the cloth sections.
	//
	TMap<FVertexID, int32> VertexToIndexMap;
	VertexToIndexMap.Reserve(SourceMesh.Vertices().Num());
	OutVertexList.Reset(SourceMesh.Vertices().Num());

	// Gather which material sections represent cloth.
	TSet<FName> ClothMaterialSlots;
	
	const TArray<FSkeletalMaterial>& SourceMaterials = SkelMesh->GetMaterials();
	
	if (!GetExportOptions()->bExportClothGeometry && SkelMesh->GetImportedModel()->LODModels.IsValidIndex(LODIndex)) 
	{
		const FSkeletalMeshModel* SkelMeshResource = SkelMesh->GetImportedModel();
		const FSkeletalMeshLODModel& SourceModel = SkelMeshResource->LODModels[LODIndex];
		
		for (const FSkelMeshSection& Section: SourceModel.Sections)
		{
			if (Section.HasClothingData() && SourceMaterials.IsValidIndex(Section.MaterialIndex))
			{
				// Any polygon with these sections will be omitted from the export.
				ClothMaterialSlots.Add(SourceMaterials[Section.MaterialIndex].ImportedMaterialSlotName);
			}
		}
		
		// Loop over the polygons and collect the ones that belong to non-cloth sections. We first do
		// just membership collection, and then we fill in the control vertex list in the order in 
		// which they are stored in the source mesh.
		TArray<FVertexID> PolygonVertexIDs;
		for (FPolygonID PolygonID: SourceMesh.Polygons().GetElementIDs())
		{
			const FPolygonGroupID PolygonGroupID = SourceMesh.GetPolygonPolygonGroup(PolygonID);
			const FName MaterialSlotName = PolygonGroupMaterialSlotNames.Get(PolygonGroupID);
		
			if (ClothMaterialSlots.Contains(MaterialSlotName))
			{
				continue;
			}
			
			SourceMesh.GetPolygonPerimeterVertices(PolygonID, PolygonVertexIDs);
			for (FVertexID VertexID: PolygonVertexIDs)
			{
				VertexToIndexMap.Add(VertexID, INDEX_NONE);
			}
		}
		
		for (FVertexID VertexID: SourceMesh.Vertices().GetElementIDs())
		{
			if (int32* Index = VertexToIndexMap.Find(VertexID))
			{
				*Index = OutVertexList.Num();
				OutVertexList.Add(VertexID);
			}
		}
	}
	else
	{
		for (FVertexID VertexID: SourceMesh.Vertices().GetElementIDs())
		{
			VertexToIndexMap.Add(VertexID, OutVertexList.Num());
			OutVertexList.Add(VertexID);
		}
	}
	
	// Create a reference map for all the defined materials. Any missing materials referenced by the mesh will be created as default
	// materials as needed.
	TMap<FName, int32> MaterialIndexMap;
	int32 MaterialCount = 0;
	for (int32 Index = 0; Index < SourceMaterials.Num(); Index++)
	{
		const FSkeletalMaterial& Material = SourceMaterials[Index];
		const FName MaterialSlotName = Material.ImportedMaterialSlotName;
		if (MaterialIndexMap.Contains(Material.ImportedMaterialSlotName))
		{
			UE_LOGF(LogFbx, Warning, "Material at index %d has a duplicate import slot name '%s' that was already used by material at index %d. Ignoring and using the first definition.", 
				Index, *MaterialSlotName.ToUtf8String(), MaterialIndexMap[MaterialSlotName]);
			continue;
		}
		
		// Skip cloth materials
		if (ClothMaterialSlots.Contains(MaterialSlotName))
		{
			continue;
		}
		
		MaterialIndexMap.Add(MaterialSlotName, MaterialCount++);
	}
	
	FbxMesh* Mesh = FbxMesh::Create(Scene, TCHAR_TO_UTF8(MeshName));
	
	// 
	Mesh->InitControlPoints(OutVertexList.Num());
	FbxVector4* ControlPoints = Mesh->GetControlPoints();
	int32 PointIndex = 0;
	for (FVertexID VertexID: OutVertexList)
	{
		ControlPoints[PointIndex++] = Converter.ConvertToFbxPos(VertexPositions[VertexID]);
	}
	
	// Create a base layer to hold the normals, materials and vertex colors. 
	// For UVs, the base layer is used, in addition to extra layers added for each
	// subsequent UV space.
	FbxLayer* BaseLayer = Mesh->GetLayer(0);
	if (BaseLayer == nullptr)
	{
		Mesh->CreateLayer();
		BaseLayer = Mesh->GetLayer(0);
	}

	FbxLayerElementMaterial* LayerElementMaterial = FbxLayerElementMaterial::Create(Mesh, "Materials");
	LayerElementMaterial->SetMappingMode(FbxLayerElement::eByPolygon);
	LayerElementMaterial->SetReferenceMode(FbxLayerElement::eIndexToDirect);
	BaseLayer->SetMaterials(LayerElementMaterial);
	
	FbxLayerElementNormal* LayerElementNormal = nullptr;
	FCompactingPerVertexInstanceConverter<FbxVector4> NormalCompactor(SourceMesh);
	if (VertexInstanceNormals.IsValid())
	{
		LayerElementNormal = FbxLayerElementNormal::Create(Mesh, "Normals");

		LayerElementNormal->SetMappingMode(FbxLayerElement::eByPolygonVertex);
		LayerElementNormal->SetReferenceMode(FbxLayerElement::eIndexToDirect);
		BaseLayer->SetNormals(LayerElementNormal);
	}

	FbxLayerElementVertexColor* LayerElementVertexColor = nullptr;
	FCompactingPerVertexInstanceConverter<FbxColor> VertexColorCompactor(SourceMesh);
	if (GetExportOptions()->VertexColor && SkelMesh->GetHasVertexColors() && VertexInstanceColors.IsValid())
	{
		LayerElementVertexColor = FbxLayerElementVertexColor::Create(Mesh, "VertexColors");
		LayerElementVertexColor->SetMappingMode(FbxLayerElement::eByPolygonVertex);
		LayerElementVertexColor->SetReferenceMode(FbxLayerElement::eIndexToDirect);
		
		BaseLayer->SetVertexColors(LayerElementVertexColor);
	}
	
	TArray<FbxLayerElementUV*> UVLayerElements;
	TArray<FCompactingPerVertexInstanceConverter<FbxVector2>> UVLayerCompactor;
	
	const int32 UVLayerCount = VertexInstanceUVs.GetNumChannels();
	
	for (int32 UVLayerIndex = 0; UVLayerIndex < UVLayerCount; UVLayerIndex++)
	{
		FbxLayer* Layer = Mesh->GetLayer(UVLayerIndex);
		if (Layer == nullptr)
		{
			Mesh->CreateLayer();
			Layer = Mesh->GetLayer(UVLayerIndex);
		}
		
		FAnsiString LayerName;
		if (UVLayerIndex == 0)
		{
			LayerName = "DiffuseUV";
		}
		else
		{
			LayerName = FAnsiString::Printf("UVLayer%d", UVLayerIndex);
		}
		
		FbxLayerElementUV* LayerElementUV = FbxLayerElementUV::Create(Mesh, *LayerName);
		LayerElementUV->SetMappingMode(FbxLayerElement::eByPolygonVertex);
		LayerElementUV->SetReferenceMode(FbxLayerElement::eIndexToDirect);
		
		Layer->SetUVs(LayerElementUV);
		
		UVLayerElements.Add(LayerElementUV);
		UVLayerCompactor.Emplace(SourceMesh);
	}

	TArray<FName> MorphTargetNames = SourceMeshAttributes.GetMorphTargetNames();
	if (GetExportOptions()->bExportMorphTargets && SkelMesh->GetSkeleton() && !MorphTargetNames.IsEmpty()) //The skeleton can be null if this is a destructible mesh.
	{
		TMap<FName, FbxAnimCurve*> BlendShapeCurvesMap;
		
		// The original BlendShape Name was not saved during import, so we need to come up with a new one.
		const FString BlendShapeName(SkelMesh->GetName() + TEXT("_blendShapes"));
		FbxBlendShape* BlendShape = FbxBlendShape::Create(Mesh, TCHAR_TO_UTF8(*BlendShapeName));

		for (const FName MorphTargetName: MorphTargetNames)
		{
			int32 DeformerIndex = Mesh->AddDeformer(BlendShape);
			FbxBlendShapeChannel* BlendShapeChannel = FbxBlendShapeChannel::Create(BlendShape, TCHAR_TO_UTF8(*MorphTargetName.ToString()));

			if (BlendShape->AddBlendShapeChannel(BlendShapeChannel))
			{
				FbxShape* Shape = FbxShape::Create(BlendShapeChannel, TCHAR_TO_UTF8(*MorphTargetName.ToString()));
				Shape->InitControlPoints(OutVertexList.Num());
				FbxVector4* ShapeControlPoints = Shape->GetControlPoints();
				
				// Note: Morph target normals are currently not supported. 
				TVertexAttributesConstRef<FVector3f> MorphVertexPositions = SourceMeshAttributes.GetVertexMorphPositionDelta(MorphTargetName);

				int32 MorphPointIndex = 0;
				for (FVertexID VertexID: OutVertexList)
				{
					FVector3f MorphPosition = VertexPositions.Get(VertexID) + MorphVertexPositions.Get(VertexID);
					ShapeControlPoints[MorphPointIndex++] = Converter.ConvertToFbxPos(MorphPosition);
				}

				BlendShapeChannel->AddTargetShape(Shape);
				const FCurveMetaData* CurveMetaData = SkelMesh->GetSkeleton()->GetCurveMetaData(MorphTargetName);
				if (AnimSeq && CurveMetaData && CurveMetaData->Type.bMorphtarget)
				{
					FbxAnimCurve* AnimCurve = Mesh->GetShapeChannel(DeformerIndex, BlendShape->GetBlendShapeChannelCount() - 1, AnimLayer, true);
					BlendShapeCurvesMap.Add(MorphTargetName, AnimCurve);
				}
			}
		}

		if(AnimSeq && !BlendShapeCurvesMap.IsEmpty())
		{
			ExportCustomAnimCurvesToFbx(BlendShapeCurvesMap, AnimSeq,
				FFrameTime(0),													// Start frame to export
				FFrameTime(AnimSeq->GetDataModel()->GetNumberOfFrames()),		// Final frame to export
				1.f,												// Frame rate scale
				0.f,												// FBX StartTime
				100.f);		// ValueScale, for some reason we need to scale BlendShape curves by a factor of 100.
		}
	}
	
	// Convert each polygon in turn. Only use the polygon perimeter, Steiner points will be thrown away and a single warning emitted.
	Mesh->ReservePolygonCount(SourceMesh.Polygons().Num());
	
	bool bWarnOnInteriorVertices = true;
	TArray<FVertexInstanceID> PolygonVertexInstanceIDs;
	for (FPolygonID PolygonID: SourceMesh.Polygons().GetElementIDs())
	{
		const FPolygonGroupID PolygonGroupID = SourceMesh.GetPolygonPolygonGroup(PolygonID);
		const FName MaterialSlotName = PolygonGroupMaterialSlotNames.Get(PolygonGroupID);
		
		if (ClothMaterialSlots.Contains(MaterialSlotName))
		{
			continue;
		}
		
		if (!MaterialIndexMap.Contains(MaterialSlotName))
		{
			UE_LOGF(LogFbx, Warning, "Mesh references material '%s', which doesn't exist. Adding a default material for it.", 
				*MaterialSlotName.ToUtf8String());
			
			MaterialIndexMap.Add(MaterialSlotName, MaterialCount++);
		}
		
		if (bWarnOnInteriorVertices && SourceMesh.GetNumPolygonInternalVertices(PolygonID) > 0)
		{
			UE_LOGF(LogFbx, Warning, "The skeletal mesh contains one or more polygons that have interior points defined. Only the perimeter edges will be used to define the polygon."); 
			bWarnOnInteriorVertices = false;			
		}
		Mesh->BeginPolygon(MaterialIndexMap[MaterialSlotName], -1, -1, /*pLegacy*/false);
		
		SourceMesh.GetPolygonPerimeterVertexInstances(PolygonID, PolygonVertexInstanceIDs);
		
		for (FVertexInstanceID VertexInstanceID: PolygonVertexInstanceIDs)
		{
			const FVertexID VertexID = SourceMesh.GetVertexInstanceVertex(VertexInstanceID);
			
			if (LayerElementNormal)
			{
				const FVector3f Normal = VertexInstanceNormals.Get(VertexInstanceID);
				FbxVector4 FbxNormal = Converter.ConvertToFbxPos(Normal);
				FbxNormal[3] = 1.0;
				
				NormalCompactor.AddValueToLayer(*LayerElementNormal, FbxNormal);
			}
			
			if (LayerElementVertexColor)
			{
				// Unlike static meshes, skeletal meshes store vertex colors as linear colors.
				const FVector4f Color = VertexInstanceColors.Get(VertexInstanceID);
				const FbxColor FbxColor{Color.X, Color.Y, Color.Z, Color.W};
				VertexColorCompactor.AddValueToLayer(*LayerElementVertexColor, FbxColor);
			}
			
			for (int32 UVLayerIndex = 0; UVLayerIndex < UVLayerElements.Num(); UVLayerIndex++)
			{
				const FVector2f UV = VertexInstanceUVs.Get(VertexInstanceID, UVLayerIndex);
				const FbxVector2 FbxUV{UV.X, 1.0 - UV.Y};
				
				UVLayerCompactor[UVLayerIndex].AddValueToLayer(*UVLayerElements[UVLayerIndex], FbxUV);
			}
			
			// We don't need to re-check here, since cloth vertices are excluded through material exclusion.
			Mesh->AddPolygon(VertexToIndexMap[VertexID]);
		}
		
		Mesh->EndPolygon();
	}

	MeshNode->SetNodeAttribute(Mesh);
	
	// Add the materials for the mesh
	TArray<FbxSurfaceMaterial*> TargetMaterials;
	
	TargetMaterials.SetNumZeroed(MaterialCount);
	
	// Materials are only exported for LOD 0 (see the LODIndex check below), and the mesh description is only
	// consumed when baking material inputs from vertex data. Building it CPU-skins the mesh through a
	// temporary registered component, which is expensive and can fail outright (UE-387023).
	const bool bNeedsMeshDescription = (LODIndex == 0) && GetExportOptions()->BakeMaterialInputs == EFbxMaterialBakeMode::UseMeshData;

	FFbxMaterialBakingMeshData MaterialBakingMeshData(SkelMesh, nullptr, 0, bNeedsMeshDescription);

	for (const TPair<FName, int32>& MaterialInfo: MaterialIndexMap)
	{
		const FName MaterialSlotName = MaterialInfo.Key;
		const int32 CompactMaterialIndex = MaterialInfo.Value;
		
		const int32 MaterialIndex = SourceMaterials.IndexOfByPredicate([MaterialSlotName](const FSkeletalMaterial& InMaterial) { return InMaterial.ImportedMaterialSlotName == MaterialSlotName; });
		
		UMaterialInterface* MatInterface = nullptr;
		
		if (MaterialIndex != INDEX_NONE)
		{
			if (OverrideMaterials && OverrideMaterials->IsValidIndex(MaterialIndex))
			{
				MatInterface = (*OverrideMaterials)[MaterialIndex];
			}
			else
			{
				MatInterface = SourceMaterials[MaterialIndex].MaterialInterface;
			}
		}
		
		FbxSurfaceMaterial* FbxMaterial = nullptr;
		if (LODIndex == 0)
		{
			if (MatInterface)
			{
				FbxMaterial = ExportNamedMaterial(MaterialSlotName, MatInterface, MaterialIndex, MaterialBakingMeshData);
			}
		}
		else if(MatInterface)
		{
			TMap<int32, FbxSurfaceMaterial*>* MaterialIndexToFbxMaterials = FbxMaterials.Find(MatInterface);
			if (MaterialIndexToFbxMaterials && MaterialIndexToFbxMaterials->Find(MaterialIndex))
			{
				if (FbxSurfaceMaterial** FbxMaterialPtr = MaterialIndexToFbxMaterials->Find(MaterialIndex))
				{
					FbxMaterial = *FbxMaterialPtr;
				}
			}
			
		}

		if(!FbxMaterial)
		{
			// Note: The vertex data relies on there being a set number of Materials.  
			// If you try to add the same material again it will not be added, so create a 
			// default material with a unique name to ensure the proper number of materials

			TCHAR NewMaterialName[MAX_SPRINTF] = TEXT("");
			FCString::Sprintf(NewMaterialName, TEXT("Fbx Default Material %i"), MaterialIndex);

			FbxMaterial = FbxSurfaceLambert::Create(Scene, TCHAR_TO_UTF8(NewMaterialName));
			((FbxSurfaceLambert*)FbxMaterial)->Diffuse.Set(FbxDouble3(0.72, 0.72, 0.72));
		}
		
		TargetMaterials[CompactMaterialIndex] = FbxMaterial;
	}
	
	for (FbxSurfaceMaterial* FbxMaterial: TargetMaterials)
	{
		MeshNode->AddMaterial(FbxMaterial);
	}

	return MeshNode;
}


/**
 * Adds Fbx Clusters necessary to skin a skeletal mesh to the bones in the BoneNodes list
 */
void FFbxExporter::BindMeshToSkeleton(
	const FMeshDescription& InSourceMesh,
	const TArray<FVertexID>& InVertexMapping,
	FbxNode* InMeshRootNode, 
	TArray<FbxNode*>& InBoneNodes 
	)
{
	FbxAMatrix MeshMatrix;

	FbxScene* lScene = InMeshRootNode->GetScene();
	if( lScene ) 
	{
		MeshMatrix = InMeshRootNode->EvaluateGlobalTransform();
	}
	
	FbxGeometry* MeshAttribute = (FbxGeometry*) InMeshRootNode->GetNodeAttribute();
	if (!MeshAttribute)
	{
		return;
	}
	
	// Currently only export of the default skin weight profile is supported. 
	const char* DefaultSkinName = "DefaultSkin";
	
	FbxSkin* Skin = FbxSkin::Create(Scene, DefaultSkinName);
	
	FSkeletalMeshConstAttributes MeshAttributes(InSourceMesh);
	FSkinWeightsVertexAttributesConstRef VertexSkinWeights = MeshAttributes.GetVertexSkinWeights();
	
	TArray<FbxCluster*> BoneClusters;
	for(FbxNode* BoneNode: InBoneNodes)
	{
		// Create the deforming cluster
		FAnsiString BoneName = FAnsiString::Printf("%s_%s", DefaultSkinName, BoneNode->GetName());
		FbxCluster *BoneCluster = FbxCluster::Create(Scene, *BoneName);
		BoneCluster->SetLink(BoneNode);
		BoneCluster->SetLinkMode(FbxCluster::eTotalOne);
		
		BoneClusters.Add(BoneCluster);
	}
	
	int32 PointIndex = 0;
	for (FVertexID VertexID: InVertexMapping)
	{
		using namespace UE::AnimationCore;
		FVertexBoneWeightsConst BoneWeights = VertexSkinWeights.Get(VertexID);
			
		for (FBoneWeight BW: BoneWeights)
		{
			// FBoneWeight entries in a BoneWeights list are guaranteed to be non-zero weight
			// and have unique indices.
			if (BoneClusters.IsValidIndex(BW.GetBoneIndex()))
			{
				BoneClusters[BW.GetBoneIndex()]->AddControlPointIndex(PointIndex, BW.GetWeight());
			}
		}
			
		PointIndex++;
	}

	for(int32 BoneIndex = 0; BoneIndex < BoneClusters.Num(); ++BoneIndex)
	{
		FbxCluster* BoneCluster = BoneClusters[BoneIndex];
		
		if (BoneCluster->GetControlPointIndicesCount() != 0)
		{
			// Now we have the Patch and the skeleton correctly positioned,
			// set the Transform and TransformLink matrix accordingly.
			BoneCluster->SetTransformMatrix(MeshMatrix);

			FbxAMatrix LinkMatrix;
			if( lScene )
			{
				LinkMatrix = InBoneNodes[BoneIndex]->EvaluateGlobalTransform();
			}

			BoneCluster->SetTransformLinkMatrix(LinkMatrix);

			// Add the clusters to the mesh by creating a skin and adding those clusters to that skin.
			Skin->AddCluster(BoneCluster);
		}
		else
		{
			BoneCluster->Reset();
			BoneCluster->Destroy();
		}
	}

	// Add the skin to the mesh after the clusters have been added
	MeshAttribute->AddDeformer(Skin);
}


// Add the specified node to the node array. Also, add recursively
// all the parent node of the specified node to the array.
void AddNodeRecursively(FbxArray<FbxNode*>& pNodeArray, FbxNode* pNode)
{
	if (pNode)
	{
		AddNodeRecursively(pNodeArray, pNode->GetParent());

		if (pNodeArray.Find(pNode) == -1)
		{
			// Node not in the list, add it
			pNodeArray.Add(pNode);
		}
	}
}


/**
 * Add a bind pose to the scene based on the FbxMesh and skinning settings of the given node
 */
void FFbxExporter::CreateBindPose(FbxNode* MeshRootNode)
{
	if (!MeshRootNode)
	{
		return;
	}

	// In the bind pose, we must store all the link's global matrix at the time of the bind.
	// Plus, we must store all the parent(s) global matrix of a link, even if they are not
	// themselves deforming any model.

	// Create a bind pose with the link list

	FbxArray<FbxNode*> lClusteredFbxNodes;
	int                       i, j;

	if (MeshRootNode->GetNodeAttribute())
	{
		int lSkinCount=0;
		int lClusterCount=0;
		switch (MeshRootNode->GetNodeAttribute()->GetAttributeType())
		{
		case FbxNodeAttribute::eMesh:
		case FbxNodeAttribute::eNurbs:
		case FbxNodeAttribute::ePatch:

			lSkinCount = ((FbxGeometry*)MeshRootNode->GetNodeAttribute())->GetDeformerCount(FbxDeformer::eSkin);
			//Go through all the skins and count them
			//then go through each skin and get their cluster count
			for(i=0; i<lSkinCount; ++i)
			{
				FbxSkin *lSkin=(FbxSkin*)((FbxGeometry*)MeshRootNode->GetNodeAttribute())->GetDeformer(i, FbxDeformer::eSkin);
				lClusterCount+=lSkin->GetClusterCount();
			}
			break;
		}
		//if we found some clusters we must add the node
		if (lClusterCount)
		{
			//Again, go through all the skins get each cluster link and add them
			for (i=0; i<lSkinCount; ++i)
			{
				FbxSkin *lSkin=(FbxSkin*)((FbxGeometry*)MeshRootNode->GetNodeAttribute())->GetDeformer(i, FbxDeformer::eSkin);
				lClusterCount=lSkin->GetClusterCount();
				for (j=0; j<lClusterCount; ++j)
				{
					FbxNode* lClusterNode = lSkin->GetCluster(j)->GetLink();
					AddNodeRecursively(lClusteredFbxNodes, lClusterNode);
				}

			}

			// Add the patch to the pose
			lClusteredFbxNodes.Add(MeshRootNode);
		}
	}

	// Now create a bind pose with the link list
	if (lClusteredFbxNodes.GetCount())
	{
		// A pose must be named. Arbitrarily use the name of the patch node.
		FbxPose* lPose = FbxPose::Create(Scene, MeshRootNode->GetName());

		// default pose type is rest pose, so we need to set the type as bind pose
		lPose->SetIsBindPose(true);

		for (i=0; i<lClusteredFbxNodes.GetCount(); i++)
		{
			FbxNode*  lKFbxNode   = lClusteredFbxNodes.GetAt(i);
			FbxMatrix lBindMatrix = lKFbxNode->EvaluateGlobalTransform();

			lPose->Add(lKFbxNode, lBindMatrix);
		}

		// Add the pose to the scene
		Scene->AddPose(lPose);
	}
}

void FFbxExporter::ExportSkeletalMeshComponent(USkeletalMeshComponent* SkelMeshComp, const TCHAR* MeshName, FbxNode* ActorRootNode, INodeNameAdapter& NodeNameAdapter, bool bSaveAnimSeq)
{
	if (SkelMeshComp && SkelMeshComp->GetSkeletalMeshAsset())
	{
		UAnimSequence* AnimSeq = (bSaveAnimSeq && SkelMeshComp->GetAnimationMode() == EAnimationMode::AnimationSingleNode) ? 
			Cast<UAnimSequence>(SkelMeshComp->AnimationData.AnimToPlay) : nullptr;
		FbxNode* SkeletonRootNode = ExportSkeletalMeshToFbx(SkelMeshComp->GetSkeletalMeshAsset(), AnimSeq, MeshName, ActorRootNode, &ToRawPtrTArrayUnsafe(SkelMeshComp->OverrideMaterials));
		if(SkeletonRootNode)
		{
			FbxSkeletonRoots.Add(SkelMeshComp, SkeletonRootNode);
			NodeNameAdapter.AddFbxNode(SkelMeshComp, SkeletonRootNode);
		}
	}
}

void ExportObjectMetadataToBones(const UObject* ObjectToExport, const TArray<FbxNode*>& Nodes)
{
	if (!ObjectToExport || Nodes.Num() == 0)
	{
		return;
	}

	// Retrieve the metadata map without creating it
	const TMap<FName, FString>* MetadataMap = FMetaData::GetMapForObject(ObjectToExport);
	if (MetadataMap)
	{
		// Map the nodes to their names for fast access
		TMap<FString, FbxNode*> NameToNode;
		for (FbxNode* Node : Nodes)
		{
			NameToNode.Add(FString(Node->GetName()), Node);
		}

		static const FString MetadataPrefix(FBX_METADATA_PREFIX);
		for (const auto& MetadataIt : *MetadataMap)
		{
			// Export object metadata tags that are prefixed as FBX custom user-defined properties
			// Remove the prefix since it's for Unreal use only (and '.' is considered an invalid character for user property names in DCC like Maya)
			FString TagAsString = MetadataIt.Key.ToString();
			if (TagAsString.RemoveFromStart(MetadataPrefix))
			{
				// Extract the node name from the metadata tag
				FString NodeName;
				int32 CharPos = INDEX_NONE;
				if (TagAsString.FindChar(TEXT('.'), CharPos))
				{
					NodeName = TagAsString.Left(CharPos);

					// The remaining part is the actual metadata tag
					TagAsString.RightChopInline(CharPos + 1, EAllowShrinking::No); // exclude the period
				}

				// Try to attach the metadata to its associated node by name
				FbxNode** Node = NameToNode.Find(NodeName);
				if (Node)
				{
					if (MetadataIt.Value == TEXT("true") || MetadataIt.Value == TEXT("false"))
					{
						FbxProperty Property = FbxProperty::Create(*Node, FbxBoolDT, TCHAR_TO_UTF8(*TagAsString));
						FbxBool ValueBool = MetadataIt.Value == TEXT("true") ? true : false;

						Property.Set(ValueBool);
						Property.ModifyFlag(FbxPropertyFlags::eUserDefined, true);
					}
					else
					{
						FbxProperty Property = FbxProperty::Create(*Node, FbxStringDT, TCHAR_TO_UTF8(*TagAsString));
						FbxString ValueString(TCHAR_TO_UTF8(*MetadataIt.Value));

						Property.Set(ValueString);
						Property.ModifyFlag(FbxPropertyFlags::eUserDefined, true);
					}
				}
			}
		}
	}
}

/**
 * Add the given skeletal mesh to the Fbx scene in preparation for exporting.  Makes all new nodes a child of the given node
 */
FbxNode* FFbxExporter::ExportSkeletalMeshToFbx(const USkeletalMesh* SkeletalMesh, const UAnimSequence* AnimSeq, const TCHAR* MeshName, FbxNode* ActorRootNode, const TArray<UMaterialInterface*>* OverrideMaterials /*= nullptr*/)
{
	if(AnimSeq)
	{
		return ExportAnimSequence(AnimSeq, SkeletalMesh, GetExportOptions()->bExportPreviewMesh, MeshName, ActorRootNode, OverrideMaterials);

	}
	else
	{
		//Create a temporary node attach to the scene root.
		//This will allow us to do the binding without the scene transform (non uniform scale is not supported when binding the skeleton)
		//We then detach from the temp node and attach to the parent and remove the temp node
		FString FbxNodeName = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		FbxNode* TmpNodeNoTransform = FbxNode::Create(Scene, TCHAR_TO_UTF8(*FbxNodeName));
		Scene->GetRootNode()->AddChild(TmpNodeNoTransform);

		TArray<FbxNode*> BoneNodes;

		// Add the skeleton to the scene
		FbxNode* SkeletonRootNode = CreateSkeleton(SkeletalMesh, BoneNodes);
		if(SkeletonRootNode)
		{
			TmpNodeNoTransform->AddChild(SkeletonRootNode);
		}

		FbxNode* MeshRootNode = nullptr;
		
		if (GetExportOptions()->LevelOfDetail && SkeletalMesh->GetLODNum() > 1)
		{
			FString LodGroup_MeshName = FString(MeshName) + TEXT("_LodGroup");
			MeshRootNode = FbxNode::Create(Scene, TCHAR_TO_UTF8(*LodGroup_MeshName));
			TmpNodeNoTransform->AddChild(MeshRootNode);
			LodGroup_MeshName = FString(MeshName) + TEXT("_LodGroupAttribute");
			FbxLODGroup *FbxLodGroupAttribute = FbxLODGroup::Create(Scene, TCHAR_TO_UTF8(*LodGroup_MeshName));
			MeshRootNode->AddNodeAttribute(FbxLodGroupAttribute);

			FbxLodGroupAttribute->ThresholdsUsedAsPercentage = true;
			//Export an Fbx Mesh Node for every LOD and child them to the fbx node (LOD Group)
			for (int CurrentLodIndex = 0; CurrentLodIndex < SkeletalMesh->GetLODNum(); ++CurrentLodIndex)
			{
				FString FbxLODNodeName = FString(MeshName) + TEXT("_LOD") + FString::FromInt(CurrentLodIndex);
				if (CurrentLodIndex + 1 < SkeletalMesh->GetLODNum())
				{
					//Convert the screen size to a threshold, it is just to be sure that we set some threshold, there is no way to convert this precisely
					double LodScreenSize = (double)(10.0f / SkeletalMesh->GetLODInfo(CurrentLodIndex)->ScreenSize.Default);
					FbxLodGroupAttribute->AddThreshold(LodScreenSize);
				}
				const UAnimSequence* NullAnimSeq = nullptr;
				FMeshDescription SourceMesh;
				if (GetMeshDescriptionForLOD(SkeletalMesh, CurrentLodIndex, SourceMesh))
				{
					TArray<FVertexID> VertexList;
					if (FbxNode* FbxActorLOD = CreateMesh(SkeletalMesh, *FbxLODNodeName, CurrentLodIndex, SourceMesh, VertexList, NullAnimSeq, OverrideMaterials))
					{
						MeshRootNode->AddChild(FbxActorLOD);
						if (SkeletonRootNode)
						{
							// Bind the mesh to the skeleton
							BindMeshToSkeleton(SourceMesh, VertexList, FbxActorLOD, BoneNodes);
							// Add the bind pose
							CreateBindPose(FbxActorLOD);
						}
					}
				}
			}
		}
		else
		{
			constexpr int32 LODIndex = 0;
			FMeshDescription SourceMesh;
			if (GetMeshDescriptionForLOD(SkeletalMesh, LODIndex, SourceMesh))
			{
				TArray<FVertexID> VertexList;
				constexpr UAnimSequence* NullAnimSeq = nullptr;
				MeshRootNode = CreateMesh(SkeletalMesh, MeshName, LODIndex, SourceMesh, VertexList, NullAnimSeq, OverrideMaterials);
				if (MeshRootNode)
				{
					TmpNodeNoTransform->AddChild(MeshRootNode);
					if (SkeletonRootNode)
					{
						// Bind the mesh to the skeleton
						BindMeshToSkeleton(SourceMesh, VertexList, MeshRootNode, BoneNodes);

						// Add the bind pose
						CreateBindPose(MeshRootNode);
					}
				}
			}
		}

		if (SkeletonRootNode)
		{
			TmpNodeNoTransform->RemoveChild(SkeletonRootNode);
			ActorRootNode->AddChild(SkeletonRootNode);
		}

		ExportObjectMetadataToBones(SkeletalMesh->GetSkeleton(), BoneNodes);

		if (MeshRootNode)
		{
			TmpNodeNoTransform->RemoveChild(MeshRootNode);
			ActorRootNode->AddChild(MeshRootNode);
			ExportObjectMetadata(SkeletalMesh, MeshRootNode);
		}

		Scene->GetRootNode()->RemoveChild(TmpNodeNoTransform);
		Scene->RemoveNode(TmpNodeNoTransform);
		return SkeletonRootNode;
	}
}

} // namespace UnFbx
