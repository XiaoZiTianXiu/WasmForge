// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CodeGenerator.h"

#include "MuT/ASTOpConditional.h"
#include "ASTOpBoolEqualIntConst.h"
#include "ASTOpConstantBool.h"
#include "MuT/ASTOpSkeletalMeshClampLODs.h"
#include "MuT/ASTOpSkeletalMeshCollapseMeshSections.h"
#include "MuT/ASTOpSkeletalMeshRemapUVs.h"
#include "MuT/ASTOpSkeletalMeshNew.h"
#include "MuT/ASTOpSkeletalMeshMaterialModify.h"
#include "MuT/ASTOpSkeletalMeshOverlayMaterialModify.h"
#include "MuT/ASTOpSkeletalMeshMorph.h"
#include "MuT/ASTOpSkeletalMeshReshape.h"
#include "MuT/ASTOpSkeletalMeshMerge.h"
#include "MuT/ASTOpSkeletalMeshSetPostProcessAnimClass.h"
#include "MuT/ASTOpSkeletalMeshClipWithPrimitive.h"
#include "MuT/ASTOpSkeletalMeshClipWithMesh.h"
#include "MuT/ASTOpSkeletalMeshToMutable.h"
#include "MuT/ASTOpSkeletalMeshTransform.h"
#include "MuT/ASTOpSkeletalMeshTransformWithBone.h"
#include "MuT/ASTOpSkeletalMeshBakeSkinWeightProfile.h"
#include "MuT/NodeSkeletalMesh.h"
#include "MuT/NodeSkeletalMeshBakeSkinWeightProfile.h"
#include "MuT/NodeSkeletalMeshClampLODs.h"
#include "MuT/NodeSkeletalMeshClipWithPrimitive.h"
#include "MuT/NodeSkeletalMeshClipWithSkeletalMesh.h"
#include "MuT/NodeSkeletalMeshCollapseMeshSections.h"
#include "MuT/NodeSkeletalMeshRemapUVs.h"
#include "MuT/NodeSkeletalMeshConvert.h"
#include "MuT/NodeSkeletalMeshMorph.h"
#include "MuT/NodeSkeletalMeshReshape.h"
#include "MuT/NodeSkeletalMeshModify.h"
#include "MuT/NodeSkeletalMeshSwitch.h"
#include "MuT/NodeSkeletalMeshConditional.h"
#include "MuT/NodeSkeletalMeshVariation.h"
#include "MuT/NodeSkeletalMeshMerge.h"
#include "MuT/NodeSkeletalMeshTransform.h"
#include "MuT/NodeSkeletalMeshTransformWithBone.h"


namespace UE::Mutable::Private
{
    void CodeGenerator::GenerateSkeletalMesh(FSkeletalMeshGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const Ptr<const NodeSkeletalMesh>& Node)
	{
    	if (!Node)
    	{
    		Result = FSkeletalMeshGenerationResult();
    		return;
    	}

    	// See if it was already generated. The key covers the LOD range and the component on top of the
    	// generic options, since the same node generated for a different range gives a different result.
    	const FGeneratedSkeletalMeshCacheKey Key(Node, Options);
	    if (TOptional<FSkeletalMeshGenerationResult> Found = GeneratedSkeletalMeshes.Find(Key))
	    {
	    	Result = *Found;
	    	return;
	    }

	    // Generate for each different type of node
		switch (Node->GetType()->Type)
		{
	    case Node::EType::SkeletalMeshNew:
			GenerateSkeletalMesh_New(Result, Options, static_cast<const NodeSkeletalMeshNew*>(Node.get()));
			break;

		case Node::EType::SkeletalMeshConvert:
			GenerateSkeletalMesh_Convert(Result, Options, static_cast<const NodeSkeletalMeshConvert*>(Node.get()));
			break;
			
		case Node::EType::SkeletalMeshMorph:
			GenerateSkeletalMesh_Morph(Result, Options, static_cast<const NodeSkeletalMeshMorph*>(Node.get()));
			break;

		case Node::EType::SkeletalMeshModify:
			GenerateSkeletalMesh_Modify(Result, Options, static_cast<const NodeSkeletalMeshModify*>(Node.get()));
			break;

	    case Node::EType::SkeletalMeshSwitch:
			GenerateSkeletalMesh_Switch(Result, Options, static_cast<const NodeSkeletalMeshSwitch*>(Node.get()));
			break;

	    case Node::EType::SkeletalMeshVariation:
			GenerateSkeletalMesh_Variation(Result, Options, static_cast<const NodeSkeletalMeshVariation*>(Node.get()));
			break;

		case Node::EType::SkeletalMeshMerge:
			GenerateSkeletalMesh_Merge(Result, Options, static_cast<const NodeSkeletalMeshMerge*>(Node.get()));
			break;

	    case Node::EType::SkeletalMeshTransform:
			GenerateSkeletalMesh_Transform(Result, Options, static_cast<const NodeSkeletalMeshTransform*>(Node.get()));
			break;
			
	    case Node::EType::SkeletalMeshTransformWithBone:
			GenerateSkeletalMesh_TransformWithBone(Result, Options, static_cast<const NodeSkeletalMeshTransformWithBone*>(Node.get()));
			break;

		case Node::EType::SkeletalMeshClipWithSkeletalMesh:
			GenerateSkeletalMesh_ClipWithSkeletalMesh(Result, Options, static_cast<const NodeSkeletalMeshClipWithSkeletalMesh*>(Node.get()));
			break;

		case Node::EType::SkeletalMeshClipWithPrimitive:
			GenerateSkeletalMesh_ClipWithPrimitive(Result, Options, static_cast<const NodeSkeletalMeshClipWithPrimitive*>(Node.get()));
			break;

		case Node::EType::SkeletalMeshClampLODs:
			GenerateSkeletalMesh_ClampLODs(Result, Options, static_cast<const NodeSkeletalMeshClampLODs*>(Node.get()));
			break;

		case Node::EType::SkeletalMeshCollapseMeshSections:
			GenerateSkeletalMesh_CollapseMeshSections(Result, Options, static_cast<const NodeSkeletalMeshCollapseMeshSections*>(Node.get()));
			break;

		case Node::EType::SkeletalMeshRemapUVs:
			GenerateSkeletalMesh_RemapUVs(Result, Options, static_cast<const NodeSkeletalMeshRemapUVs*>(Node.get()));
			break;

		case Node::EType::SkeletalMeshBakeSkinWeightProfile:
			GenerateSkeletalMesh_BakeSkinWeightProfile(Result, Options, static_cast<const NodeSkeletalMeshBakeSkinWeightProfile*>(Node.get()));
			break;

		case Node::EType::SkeletalMeshReshape:
			GenerateSkeletalMesh_Reshape(Result, Options, static_cast<const NodeSkeletalMeshReshape*>(Node.get()));
			break;

	    case Node::EType::SkeletalMeshConditional:
			GenerateSkeletalMesh_Conditional(Result, Options, static_cast<const NodeSkeletalMeshConditional*>(Node.get()));
			break;

		default:
			unimplemented();
		}
    	
    	// Cache the result
	    Result = GeneratedSkeletalMeshes.FindOrAdd(Key, Result);
	}


    void CodeGenerator::GenerateSkeletalMesh_New(FSkeletalMeshGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshNew* Node)
    {
    	const uint8 NumLODs = FMath::Min(Options.NumLODs, static_cast<uint8>(Node->LODs.Num()));
    	
    	// Merge the surfaces that do share LOD and Node.
    	TArray<TArray<int32>> MergedSurfacesPerLOD;
    	MergedSurfacesPerLOD.SetNum(NumLODs);
    	
    	bool bHasSurfaces = false;
    	for (FirstPassGenerator::FSkeletalMeshData& SkeletalMeshData : FirstPass.SkeletalMeshes)
    	{
    		if (SkeletalMeshData.SkeletalMeshNode == Node)
    		{
				check(SkeletalMeshData.SurfacesPerLOD.Num() <= MAX_uint8);
				const uint8 MinNumLODs = FMath::Min(NumLODs, static_cast<uint8>(SkeletalMeshData.SurfacesPerLOD.Num()));
    			for (uint8 LODIndex = Options.FirstLODAvailable; LODIndex < MinNumLODs; ++LODIndex)
    			{
    				TArray<int32>& MeshDataSurfacesPerLOD = SkeletalMeshData.SurfacesPerLOD[LODIndex];
    				bHasSurfaces |= !MeshDataSurfacesPerLOD.IsEmpty();
    				
    				MergedSurfacesPerLOD[LODIndex].Append(MeshDataSurfacesPerLOD);
    			}
    		}
    	}
    	
    	// Requesting no LODs is valid when only the mesh-level data (overlay material, max draw distance) is required,
    	// for example by the Skeletal Mesh Break operations. Such requests do not depend on any surface being found.
    	if (!bHasSurfaces && Options.NumLODs > 0)
    	{
    		return;
    	}
    	
    	TArray<FLODTask> LODTasks;
    	LODTasks.SetNum(NumLODs);
    	
    	// Launch tasks for each lod, making sure each LOD depends on the previous one.
    	FLODTask LastLODTask;
    	for (int32 LODIndex = Options.FirstLODAvailable; LODIndex < NumLODs; ++LODIndex)
    	{
			const NodeLOD* LODNode = Node->LODs[LODIndex].get();
			if (LODNode && MergedSurfacesPerLOD.IsValidIndex(LODIndex))
    		{
				FLODGenerationOptions LODOptions(Options.GenericOptions, LODIndex, Options.Component, MergedSurfacesPerLOD[LODIndex]);
				
    			LastLODTask = GenerateLOD(LODOptions, LODNode, LastLODTask);
    			LODTasks[LODIndex] = LastLODTask;
    		}
    		else
    		{
    			LODTasks[LODIndex] = Tasks::MakeCompletedTask<FLODGenerationResult>();
    		}
    	}

		Ptr<ASTOpSkeletalMeshNew> SkeletalMeshNewOp = new ASTOpSkeletalMeshNew();
    	
	    // Overlay material
    	{
    		FMaterialGenerationOptions MaterialGenerationOptions;
    		MaterialGenerationOptions.GenericOptions = Options.GenericOptions;
    		
    		FMaterialGenerationResult MaterialGenerationResult;
    		GenerateMaterial(MaterialGenerationOptions, MaterialGenerationResult, Node->OverlayMaterial);
    		
    		SkeletalMeshNewOp->OverlayMaterial = ASTChild(SkeletalMeshNewOp, MaterialGenerationResult.op);
    	}
    	
    	// Overlay Material Max Draw Distance
    	{
    		FScalarGenerationResult ScalarGenerationResult;
    		GenerateScalar(ScalarGenerationResult, Options.GenericOptions, Node->OverlayMaterialMaxDrawDistance);
    		
    		SkeletalMeshNewOp->OverlayMaterialMaxDrawDistance = ASTChild(SkeletalMeshNewOp, ScalarGenerationResult.op);
    	}
    	
    	// Post Process Anim Blueprint
    	{
    		FAnimClassGenerationResult AnimClassResult;
    		GenerateAnimClass(AnimClassResult, Options.GenericOptions, Node->PostProcessAnimClass);

    		SkeletalMeshNewOp->PostProcessAnimClass = ASTChild(SkeletalMeshNewOp, AnimClassResult.AnimClassOp);
    	}

    	for (int32 LODIndex = 0; LODIndex < Options.FirstLODAvailable; ++LODIndex)
    	{
    		SkeletalMeshNewOp->LODs.Emplace(SkeletalMeshNewOp, nullptr);
    	}
    	
    	for (int32 LODIndex = Options.FirstLODAvailable; LODIndex < NumLODs; ++LODIndex)
    	{
    		FLODTask& LODTask = LODTasks[LODIndex];

    		WaitTask(LODTask);
			
    		FLODGenerationResult LODResult = LODTask.GetResult();
			SkeletalMeshNewOp->LODs.Emplace(SkeletalMeshNewOp, LODResult.LODOp);

    		for (const FLODGenerationResult::FMaterialSlot& MaterialSlot : LODResult.MaterialSlots)
    		{
				const int32 MaterialSlotIndex = SkeletalMeshNewOp->MaterialSlotIds.Find(MaterialSlot.Id);
				if (MaterialSlotIndex == INDEX_NONE)
    			{
					SkeletalMeshNewOp->MaterialSlotIds.Add(MaterialSlot.Id);
					SkeletalMeshNewOp->MaterialSlotMaterials.Add(ASTChild(SkeletalMeshNewOp, MaterialSlot.Material));
					SkeletalMeshNewOp->MaterialSlotNames.Add(MaterialSlot.SlotName);
					SkeletalMeshNewOp->MaterialSlotUVChannelDensities.Add(MaterialSlot.UVChannelDensities);
				}

				// Hack. Due to current surface generation flow, surface switch cases are split in multiple entries with the same
				// MaterialSlot.Id. Reconstruct the op chain to avoid missing materials.
				else if (SkeletalMeshNewOp->MaterialSlotMaterials.IsValidIndex(MaterialSlotIndex) &&
					SkeletalMeshNewOp->MaterialSlotMaterials[MaterialSlotIndex].child() != MaterialSlot.Material)
				{
					if (MaterialSlot.Material)
					{
						if (MaterialSlot.Material->GetOpType() == EOpType::MI_CONDITIONAL)
						{
							ASTOp::MapChildFunc Identity = [](const Ptr<ASTOp>& o) {return o; };

							Ptr<ASTOpConditional> NewConditional = static_cast<ASTOpConditional*>(MaterialSlot.Material->Clone(Identity).get());
							NewConditional->no = SkeletalMeshNewOp->MaterialSlotMaterials[MaterialSlotIndex].child();

							SkeletalMeshNewOp->MaterialSlotMaterials[MaterialSlotIndex] = NewConditional;
						}
						else
						{
							SkeletalMeshNewOp->MaterialSlotMaterials[MaterialSlotIndex] = MaterialSlot.Material;
						}
					}
    			}
    		}
    	}

		Result.SkeletalMeshOp = SkeletalMeshNewOp;
    }


    void CodeGenerator::GenerateSkeletalMesh_Convert(FSkeletalMeshGenerationResult& OutResult, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshConvert* Node)
    {
		Ptr<ASTOpSkeletalMeshToMutable> SkeletalMeshToMutableOp = new ASTOpSkeletalMeshToMutable();
		
		FSkeletalMeshObjectGenerationResult SkeletalMeshObjectResult;
		GenerateSkeletalMeshObject(SkeletalMeshObjectResult, Options, Node->SkeletalMesh);
		SkeletalMeshToMutableOp->SkeletalMeshObject = SkeletalMeshObjectResult.SkeletalMeshOp;
		SkeletalMeshToMutableOp->ConversionFlags = Node->ConversionFlags;
		SkeletalMeshToMutableOp->bAsPassthrough = Node->bAsPassthrough;

		OutResult.SkeletalMeshOp = SkeletalMeshToMutableOp;
    }

	
	void CodeGenerator::GenerateSkeletalMesh_Morph(FSkeletalMeshGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshMorph* Node)
	{
		Ptr<ASTOpSkeletalMeshMorph> SkeletalMeshMorphOp = new ASTOpSkeletalMeshMorph();
		
		FSkeletalMeshGenerationResult SkeletalMeshGenerationResult;
		GenerateSkeletalMesh(SkeletalMeshGenerationResult, Options, Node->Base);
		SkeletalMeshMorphOp->Base = SkeletalMeshGenerationResult.SkeletalMeshOp;
		
		FScalarGenerationResult ScalarGenerationResult;
		GenerateScalar(ScalarGenerationResult, Options.GenericOptions, Node->Factor);
		SkeletalMeshMorphOp->Factor = ScalarGenerationResult.op;
	
		SkeletalMeshMorphOp->MorphName = Node->Name;
	
		Result.SkeletalMeshOp = SkeletalMeshMorphOp;
	}

	void CodeGenerator::GenerateSkeletalMesh_Reshape(FSkeletalMeshGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshReshape* Node)
	{
		Ptr<ASTOpSkeletalMeshReshape> SkeletalMeshReshapeOp = new ASTOpSkeletalMeshReshape();

		FSkeletalMeshGenerationResult SkeletalMeshGenerationResultBase;
		GenerateSkeletalMesh(SkeletalMeshGenerationResultBase, Options, Node->Base);
		SkeletalMeshReshapeOp->Base = SkeletalMeshGenerationResultBase.SkeletalMeshOp;

		FSkeletalMeshGenerationResult SkeletalMeshGenerationResultBaseShape;
		GenerateSkeletalMesh(SkeletalMeshGenerationResultBaseShape, Options, Node->BaseShape);
		SkeletalMeshReshapeOp->BaseShape = SkeletalMeshGenerationResultBaseShape.SkeletalMeshOp;

		FSkeletalMeshGenerationResult SkeletalMeshGenerationResultTargetShape;
		GenerateSkeletalMesh(SkeletalMeshGenerationResultTargetShape, Options, Node->TargetShape);
		SkeletalMeshReshapeOp->TargetShape = SkeletalMeshGenerationResultTargetShape.SkeletalMeshOp;

		SkeletalMeshReshapeOp->bReshapeVertices = Node->bReshapeVertices;
		SkeletalMeshReshapeOp->bRecomputeNormals = Node->bRecomputeNormals;
		SkeletalMeshReshapeOp->bApplyLaplacian = Node->bApplyLaplacian;
		SkeletalMeshReshapeOp->bReshapeSkeleton = Node->bReshapeSkeleton;
		SkeletalMeshReshapeOp->bReshapePhysicsVolumes = Node->bReshapePhysicsVolumes;
		SkeletalMeshReshapeOp->bReshapeSkeletonInvertSelection = Node->bReshapeSkeletonInvertSelection;
		SkeletalMeshReshapeOp->bReshapePhysicsVolumesInvertSelection = Node->bReshapePhysicsVolumesInvertSelection;

		SkeletalMeshReshapeOp->RChannelUsage = Node->ColorRChannelUsage;
		SkeletalMeshReshapeOp->GChannelUsage = Node->ColorGChannelUsage;
		SkeletalMeshReshapeOp->BChannelUsage = Node->ColorBChannelUsage;
		SkeletalMeshReshapeOp->AChannelUsage = Node->ColorAChannelUsage;

		SkeletalMeshReshapeOp->BonesToDeform = Node->BonesToDeform;
		SkeletalMeshReshapeOp->PhysicsToDeform = Node->PhysicsToDeform;

		Result.SkeletalMeshOp = SkeletalMeshReshapeOp;
	}

	
	void CodeGenerator::GenerateSkeletalMesh_Conditional(FSkeletalMeshGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options,
		const NodeSkeletalMeshConditional* Node)
	{
    	Ptr<ASTOpConditional> ConditionalOp = new ASTOpConditional();
    	ConditionalOp->type = EOpType::SK_CONDITIONAL;
    	
    	// Prepare the condition
    	CodeGenerator::FGenericGenerationOptions BoolOptions;
    	CodeGenerator::FBoolGenerationResult BoolResult;
    	if (Node->Condition)
    	{
    		GenerateBool(BoolResult, BoolOptions, Node->Condition);
    		ConditionalOp->condition = BoolResult.op;
    	}
    	else
    	{
    		// This argument is required
		    Ptr<ASTOp> Condition = GenerateMissingBoolCode(TEXT("Conditional Condition"), true, Node->GetMessageContext());
    		ConditionalOp->condition = Condition;
    	}

    	check(ConditionalOp->condition);
    	
    	if (const NodeSkeletalMesh* True = Node->True.get())
    	{
    		FSkeletalMeshGenerationResult TrueSkeletalMeshResult;
    		GenerateSkeletalMesh(TrueSkeletalMeshResult, Options, True);
    		
    		ConditionalOp->yes = TrueSkeletalMeshResult.SkeletalMeshOp;
    	}
		
    	if (const NodeSkeletalMesh* False = Node->False.get())
    	{
    		FSkeletalMeshGenerationResult FalseSkeletalMeshResult;
    		GenerateSkeletalMesh(FalseSkeletalMeshResult, Options, False);
    		
    		ConditionalOp->no = FalseSkeletalMeshResult.SkeletalMeshOp;
    	}
    	
    	Result.SkeletalMeshOp = ConditionalOp;
	}

	void CodeGenerator::GenerateSkeletalMesh_Modify(FSkeletalMeshGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshModify* Node)
	{
		GenerateSkeletalMesh(Result, Options, Node->SkeletalMesh);
		
		// A null material leaves that material unchanged.
		const auto GenerateNewMaterial = [this, &Options](const Ptr<NodeMaterial>& Material) -> Ptr<ASTOp>
		{
			if (!Material)
			{
				return nullptr;
			}

			FMaterialGenerationResult MaterialResult;
			FMaterialGenerationOptions MaterialGenerationOptions
			{
				.GenericOptions = Options.GenericOptions
			};
			GenerateMaterial(MaterialGenerationOptions, MaterialResult, Material);
			return MaterialResult.op;
		};

		const auto AddOverlayMaterialModifyOp = [&Result, &GenerateNewMaterial](const FName SlotName, const int32 SlotIndex, const bool bMeshOverlayMaterial, const Ptr<NodeMaterial>& Material)
		{
			if (!Material)
			{
				return;
			}

			// If the material could not be generated the target keeps its overlay material.
			const Ptr<ASTOp> NewMaterial = GenerateNewMaterial(Material);
			if (!NewMaterial)
			{
				return;
			}

			Ptr<ASTOpSkeletalMeshOverlayMaterialModify> OverlayMaterialModifyOp = new ASTOpSkeletalMeshOverlayMaterialModify;

			OverlayMaterialModifyOp->MaterialSlotNameToModify = SlotName;
			OverlayMaterialModifyOp->MaterialSlotIndexToModify = (int8)SlotIndex; // SlotIndex is clamped to [-1, MAX_int8] upstream when it is authored.
			OverlayMaterialModifyOp->bMeshOverlayMaterial = bMeshOverlayMaterial;
			OverlayMaterialModifyOp->SkeletalMesh = Result.SkeletalMeshOp;
			OverlayMaterialModifyOp->NewMaterial = NewMaterial;

			Result.SkeletalMeshOp = OverlayMaterialModifyOp;
		};

		// Overlay material of the mesh.
		AddOverlayMaterialModifyOp(NAME_None, INDEX_NONE, true, Node->OverlayMaterial);

		for (const NodeSkeletalMeshModify::FSlotMaterial& MaterialModify : Node->SlotMaterials)
		{
			// Material of the slot.
			if (MaterialModify.Material)
			{
				Ptr<ASTOpSkeletalMeshMaterialModify> SkeletalMeshMaterialModifyOp = new ASTOpSkeletalMeshMaterialModify;

				SkeletalMeshMaterialModifyOp->MaterialSlotNameToModify = MaterialModify.SlotName;
				SkeletalMeshMaterialModifyOp->MaterialSlotIndexToModify = (int8)MaterialModify.SlotIndex; // SlotIndex is clamped to [-1, MAX_int8] upstream when it is authored.
				SkeletalMeshMaterialModifyOp->SkeletalMesh = Result.SkeletalMeshOp;
				SkeletalMeshMaterialModifyOp->NewMaterial = GenerateNewMaterial(MaterialModify.Material);

				Result.SkeletalMeshOp = SkeletalMeshMaterialModifyOp;
			}

			// Overlay material of the slot.
			AddOverlayMaterialModifyOp(MaterialModify.SlotName, MaterialModify.SlotIndex, false, MaterialModify.OverlayMaterial);
		}

		if (Node->PostProcessAnimClass)
		{
			FAnimClassGenerationResult AnimClassResult;
			GenerateAnimClass(AnimClassResult, Options.GenericOptions, Node->PostProcessAnimClass);

			// If the anim class could not be generated the mesh keeps its own. A null result at runtime (e.g. an empty conditional branch) clears it, as Material Modify does.
			if (AnimClassResult.AnimClassOp)
			{
				Ptr<ASTOpSkeletalMeshSetPostProcessAnimClass> SetPostProcessAnimClassOp = new ASTOpSkeletalMeshSetPostProcessAnimClass();
				SetPostProcessAnimClassOp->SkeletalMesh = Result.SkeletalMeshOp;
				SetPostProcessAnimClassOp->PostProcessAnimClass = AnimClassResult.AnimClassOp;

				Result.SkeletalMeshOp = SetPostProcessAnimClassOp;
			}
		}
	}


	void CodeGenerator::GenerateSkeletalMesh_Transform(FSkeletalMeshGenerationResult& OutResult, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshTransform* Node)
	{
    	if (!Node->Source)
    	{
    		// This argument is required
    		ErrorLog->Add("Mesh transform base node is not set.", ELMT_ERROR, Node->GetMessageContext());
    		return;
    	}

    	FSkeletalMeshGenerationResult SkeletalMeshGenerationResult;
    	GenerateSkeletalMesh(SkeletalMeshGenerationResult, Options, Node->Source);
    	
    	Ptr<ASTOpSkeletalMeshTransform> TransformOp = new ASTOpSkeletalMeshTransform();
    	TransformOp->Source = SkeletalMeshGenerationResult.SkeletalMeshOp;
    	TransformOp->Matrix = Node->Transform;

    	OutResult.SkeletalMeshOp = TransformOp;
	}


	void CodeGenerator::GenerateSkeletalMesh_ClampLODs(FSkeletalMeshGenerationResult& OutResult, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshClampLODs* Node)
	{
    	if (!Node->Source)
    	{
    		// This argument is required
    		ErrorLog->Add("Skeletal Mesh clamp LODs source node is not set.", ELMT_ERROR, Node->GetMessageContext());
    		return;
    	}

    	FSkeletalMeshGenerationResult SkeletalMeshGenerationResult;
    	GenerateSkeletalMesh(SkeletalMeshGenerationResult, Options, Node->Source);

    	Ptr<ASTOpSkeletalMeshClampLODs> ClampLODsOp = new ASTOpSkeletalMeshClampLODs();
    	ClampLODsOp->Source = SkeletalMeshGenerationResult.SkeletalMeshOp;
    	ClampLODsOp->MinLODIndex = Node->MinLODIndex;
    	ClampLODsOp->MaxLODIndex = Node->MaxLODIndex;

    	OutResult.SkeletalMeshOp = ClampLODsOp;
	}


	void CodeGenerator::GenerateSkeletalMesh_CollapseMeshSections(FSkeletalMeshGenerationResult& OutResult, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshCollapseMeshSections* Node)
	{
    	if (!Node->Source)
    	{
    		// This argument is required
    		ErrorLog->Add("Skeletal Mesh collapse mesh sections source node is not set.", ELMT_ERROR, Node->GetMessageContext());
    		return;
    	}

    	FSkeletalMeshGenerationResult SkeletalMeshGenerationResult;
    	GenerateSkeletalMesh(SkeletalMeshGenerationResult, Options, Node->Source);

    	Ptr<ASTOpSkeletalMeshCollapseMeshSections> CollapseMeshSectionsOp = new ASTOpSkeletalMeshCollapseMeshSections();
    	CollapseMeshSectionsOp->Source = SkeletalMeshGenerationResult.SkeletalMeshOp;

    	OutResult.SkeletalMeshOp = CollapseMeshSectionsOp;
	}


	void CodeGenerator::GenerateSkeletalMesh_RemapUVs(FSkeletalMeshGenerationResult& OutResult, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshRemapUVs* Node)
	{
    	if (!Node->Source)
    	{
    		// This argument is required
    		ErrorLog->Add("Skeletal Mesh remap UVs source node is not set.", ELMT_ERROR, Node->GetMessageContext());
    		return;
    	}

    	FSkeletalMeshGenerationResult SkeletalMeshGenerationResult;
    	GenerateSkeletalMesh(SkeletalMeshGenerationResult, Options, Node->Source);

    	Ptr<ASTOpSkeletalMeshRemapUVs> RemapUVsOp = new ASTOpSkeletalMeshRemapUVs();
    	RemapUVsOp->Source = SkeletalMeshGenerationResult.SkeletalMeshOp;
    	FMemory::Memcpy(RemapUVsOp->UVSources, Node->UVSources, sizeof(Node->UVSources));

    	OutResult.SkeletalMeshOp = RemapUVsOp;
	}


	void CodeGenerator::GenerateSkeletalMesh_BakeSkinWeightProfile(FSkeletalMeshGenerationResult& OutResult, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshBakeSkinWeightProfile* Node)
	{
		Ptr<ASTOpSkeletalMeshBakeSkinWeightProfile> Op = new ASTOpSkeletalMeshBakeSkinWeightProfile();

		FSkeletalMeshGenerationResult SkeletalMeshGenerationResult;
		GenerateSkeletalMesh(SkeletalMeshGenerationResult, Options, Node->Source);
		Op->Source = SkeletalMeshGenerationResult.SkeletalMeshOp;

		Op->ProfileName = Node->ProfileName;

		OutResult.SkeletalMeshOp = Op;
	}


	void CodeGenerator::GenerateSkeletalMesh_TransformWithBone(FSkeletalMeshGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshTransformWithBone* Node)
	{
    	Ptr<ASTOpSkeletalMeshTransformWithBone> Op = new ASTOpSkeletalMeshTransformWithBone;

    	Op->BoneName = Node->BoneName;
    	Op->ThresholdFactor = Node->ThresholdFactor;
    	Op->bTransformBonePose = Node->bTransformBonePose;

    	FSkeletalMeshGenerationResult SkeletalMeshResult;
    	GenerateSkeletalMesh(SkeletalMeshResult, Options, Node->Source);
    	Op->SourceSkeletalMesh = SkeletalMeshResult.SkeletalMeshOp;

    	FMatrixGenerationResult MatrixResult;
    	GenerateMatrix(MatrixResult, Options.GenericOptions, Node->MatrixNode);
    	Op->Matrix = MatrixResult.op;
    	
    	Result.SkeletalMeshOp = Op;
	}


	void CodeGenerator::GenerateSkeletalMesh_ClipWithSkeletalMesh(FSkeletalMeshGenerationResult& OutResult, const FSkeletalMeshGenerationOptions& Options,
		const NodeSkeletalMeshClipWithSkeletalMesh* Node)
	{
		Ptr<ASTOpSkeletalMeshClipWithSkeletalMesh> SkeletalMeshClipOp = new ASTOpSkeletalMeshClipWithSkeletalMesh();

		FSkeletalMeshGenerationResult SourceGenerationResult;
		GenerateSkeletalMesh(SourceGenerationResult, Options, Node->SourceSkeletalMesh);
		SkeletalMeshClipOp->Source = SourceGenerationResult.SkeletalMeshOp;
    	
		FSkeletalMeshGenerationResult ClipGenerationResult;
		GenerateSkeletalMesh(ClipGenerationResult, Options, Node->ClipSkeletalMesh);
		SkeletalMeshClipOp->Clip = ClipGenerationResult.SkeletalMeshOp;

		SkeletalMeshClipOp->FaceCullStrategy = Node->FaceCullStrategy;

		OutResult.SkeletalMeshOp = SkeletalMeshClipOp;
	}


	void CodeGenerator::GenerateSkeletalMesh_ClipWithPrimitive(FSkeletalMeshGenerationResult& OutResult, const FSkeletalMeshGenerationOptions& Options,
		const NodeSkeletalMeshClipWithPrimitive* Node)
	{
		Ptr<ASTOpSkeletalMeshClipWithPrimitive> SkeletalMeshClipOp = new ASTOpSkeletalMeshClipWithPrimitive();

		FSkeletalMeshGenerationResult SourceGenerationResult;
		GenerateSkeletalMesh(SourceGenerationResult, Options, Node->Source);
		SkeletalMeshClipOp->Source = SourceGenerationResult.SkeletalMeshOp;

		FPrimitiveGenerationResult ClipPrimitiveGenerationResult;
		GeneratePrimitive(ClipPrimitiveGenerationResult, Options.GenericOptions, Node->ClipPrimitive);
		SkeletalMeshClipOp->ClipPrimitive = ClipPrimitiveGenerationResult.op;

		SkeletalMeshClipOp->FaceCullStrategy = Node->FaceCullStrategy;

		OutResult.SkeletalMeshOp = SkeletalMeshClipOp;
	}


	void CodeGenerator::GenerateSkeletalMesh_Switch(FSkeletalMeshGenerationResult& OutResult, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshSwitch* Node)
    {
    	MUTABLE_CPUPROFILER_SCOPE(NodeSkeletalmeshSwitch);
    	
    	if (Node->Options.Num() == 0)
    	{
    		OutResult.SkeletalMeshOp = nullptr;
    		return;
    	}

    	Ptr<ASTOpSwitch> SwitchOp = new ASTOpSwitch();
    	SwitchOp->Type = EOpType::SK_SWITCH;

    	// Variable value
    	if (Node->Parameter)
    	{
    		FScalarGenerationResult ParamResult;
    		GenerateScalar(ParamResult, Options.GenericOptions, Node->Parameter.get());
    		SwitchOp->Variable = ParamResult.op;
    	}
    	else
    	{
    		// This argument is required
    		SwitchOp->Variable = GenerateMissingScalarCode(TEXT("Switch variable"), 0.0f, Node->GetMessageContext() );
    	}

    	// Options
    	for ( int32 OptionIndex = 0; OptionIndex < Node->Options.Num(); ++OptionIndex)
    	{
    		Ptr<ASTOp> Branch = nullptr;

    		if (Node->Options[OptionIndex])
    		{
    			FSkeletalMeshGenerationResult BaseResult;
    			GenerateSkeletalMesh(BaseResult, Options, Node->Options[OptionIndex]);
    			Branch = BaseResult.SkeletalMeshOp;
    		}

    		SwitchOp->Cases.Emplace(OptionIndex, SwitchOp, Branch);
    	}

    	OutResult.SkeletalMeshOp = SwitchOp;
    }


 void CodeGenerator::GenerateSkeletalMesh_Variation(FSkeletalMeshGenerationResult& OutResult, const FSkeletalMeshGenerationOptions& Options,
	    const NodeSkeletalMeshVariation* Node)
    {
    	MUTABLE_CPUPROFILER_SCOPE(NodeSkeletalmeshVariation);
    	
    	bool bFirstValidConnectionFound = false;

        // Default case
    	FSkeletalMeshGenerationResult DefaultSkeletalMeshResult;
        if (Node->DefaultSkeletalMesh)
        {
        	GenerateSkeletalMesh(DefaultSkeletalMeshResult, Options, Node->DefaultSkeletalMesh);
			bFirstValidConnectionFound = true;
        }

        // Process variations in reverse order, since conditionals are built bottom-up.
		TArray<FSkeletalMeshGenerationResult> ReverseVariations;
		TArray<int32> ReverseVariationsIndices;
		ReverseVariations.Reserve(Node->Variations.Num());
		ReverseVariationsIndices.Reserve(Node->Variations.Num());

        for ( int32 VariationIndex = Node->Variations.Num()-1; VariationIndex >= 0; --VariationIndex)
        {
            int32 TagIndex = -1;
            const FString& Tag = Node->Variations[VariationIndex].Tag;
            for ( int32 i = 0; i < FirstPass.Tags.Num(); ++i )
            {
                if ( FirstPass.Tags[i].Tag==Tag)
                {
                    TagIndex = i;
                }
            }

            if ( TagIndex < 0 )
            {
                ErrorLog->Add( 
					FString::Printf(TEXT("Unknown tag found in skeletal mesh variation [%s]."), *Tag),
					ELMT_WARNING,
					Node->GetMessageContext(),
					ELMSB_UNKNOWN_TAG
				);
                continue;
            }

            Ptr<ASTOp> VariationMeshOp;
        	FSkeletalMeshGenerationResult VariationSkeletalMeshResult;
            if (const Ptr<NodeSkeletalMesh> VariationSkeletalMesh = Node->Variations[VariationIndex].SkeletalMesh)
            {         
            	GenerateSkeletalMesh(VariationSkeletalMeshResult, Options, VariationSkeletalMesh );
            	
                if (!bFirstValidConnectionFound)
                {
					bFirstValidConnectionFound = true;
				}
            }
		
        	ReverseVariations.Add(VariationSkeletalMeshResult);
			ReverseVariationsIndices.Add(TagIndex);
		}
    	

	    {
    		Ptr<ASTOp> CurrentMeshOp;
    		
    		// Default case
    		if (Node->DefaultSkeletalMesh)
    		{
    			OutResult = DefaultSkeletalMeshResult;
    			CurrentMeshOp = OutResult.SkeletalMeshOp;
    		}

    		// Variations
    		for (int32 ReverseVariationIndex = 0; ReverseVariationIndex<ReverseVariations.Num(); ++ReverseVariationIndex)
    		{
    			const int32 TagIndex = ReverseVariationsIndices[ReverseVariationIndex];

			    const FSkeletalMeshGenerationResult& VariationResult = ReverseVariations[ReverseVariationIndex];

    			Ptr<ASTOpConditional> Conditional = new ASTOpConditional;
    			Conditional->type = EOpType::SK_CONDITIONAL;
    			Conditional->no = CurrentMeshOp;
    			Conditional->yes = VariationResult.SkeletalMeshOp;
    			Conditional->condition = FirstPass.Tags[TagIndex].GenericCondition;

    			CurrentMeshOp = Conditional;
    		}

    		OutResult.SkeletalMeshOp = CurrentMeshOp;
	    }
    	
    }

    

	void CodeGenerator::GenerateSkeletalMesh_Merge(FSkeletalMeshGenerationResult& Result, const FSkeletalMeshGenerationOptions& Options, const NodeSkeletalMeshMerge* Node)
	{
		Ptr<ASTOp> Base;
		Ptr<ASTOp> Added;

		if (Node->BaseSkeletalMesh)
		{
			FSkeletalMeshGenerationResult BaseResult;
			GenerateSkeletalMesh(BaseResult, Options, Node->BaseSkeletalMesh);
			Base = BaseResult.SkeletalMeshOp;
		}

		if (Node->ToAddSkeletalMesh)
		{
			FSkeletalMeshGenerationResult AddedResult;
			GenerateSkeletalMesh(AddedResult, Options, Node->ToAddSkeletalMesh);
			Added = AddedResult.SkeletalMeshOp;
		}

		if (Base && Added)
		{
			Ptr<ASTOpSkeletalMeshMerge> SKMergeOp = new ASTOpSkeletalMeshMerge();
			SKMergeOp->BaseMesh = Base;
			SKMergeOp->AddedMesh = Added;
			SKMergeOp->bBakeAddedOverlayMaterial = Node->bBakeAddedOverlayMaterial;
			Result.SkeletalMeshOp = SKMergeOp;
		}
		else
		{
			Result.SkeletalMeshOp = Base ? Base : Added;
		}
	}

}
