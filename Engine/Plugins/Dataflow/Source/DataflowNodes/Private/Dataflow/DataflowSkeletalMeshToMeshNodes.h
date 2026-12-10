// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "Dataflow/DataflowEngine.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Dataflow/DataflowMesh.h"

#include "DataflowSkeletalMeshToMeshNodes.generated.h"

class USkeletalMesh;
class UDynamicMesh;
class UMaterialInterface;

/**
 *
 * Converts a SkeletalMesh into a DynamicMesh with Imported Vertex information
 * DEPRECATED 5.8 - use FSkeletalMeshToMeshDataflowNode_v2 instead
 */
USTRUCT(meta = (MeshResizing, Experimental, Deprecated = "5.8"))
struct FSkeletalMeshToMeshDataflowNode final : public FDataflowNode
{
	GENERATED_USTRUCT_BODY()
	DATAFLOW_NODE_DEFINE_INTERNAL(FSkeletalMeshToMeshDataflowNode, "SkeletalMeshToMesh", "Mesh|Utilities", "")

public:

	/** SkeletalMesh to convert */
	UPROPERTY(EditAnywhere, Category = "SkeletalMesh", meta = (DataflowInput));
	TObjectPtr<const USkeletalMesh> SkeletalMesh;

	/** Output mesh */
	UPROPERTY(meta = (DataflowOutput))
	TObjectPtr<UDynamicMesh> Mesh;

	/** Output materials */
	UPROPERTY(meta = (DataflowOutput))
	TArray<TObjectPtr<UMaterialInterface>> MaterialArray;

	FSkeletalMeshToMeshDataflowNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid = FGuid::NewGuid())
		: FDataflowNode(InParam, InGuid)
	{
		RegisterInputConnection(&SkeletalMesh);
		RegisterOutputConnection(&Mesh);
		RegisterOutputConnection(&MaterialArray);
	}

private:

	virtual void Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const override;

	/** Specifies the LOD level to use */
	UPROPERTY(EditAnywhere, Category = "SkeletalMesh", meta = (DisplayName = "LOD Level"));
	int32 LODLevel = 0;

#if WITH_EDITORONLY_DATA

	/** Generate from the SkeletalMeshLODModel (vertex order will match SKM vertex order). Record ImportedVertices (if available) as NonManifold mapping data. This requires Editor-Only data.*/
	UPROPERTY(EditAnywhere, Category = "SkeletalMesh")
	bool bRecordImportedVertices = true;

	/** Generate from mesh description (vertex order will match mesh description / ImportedVertices). Requires Editor-Only data.*/
	UPROPERTY(EditAnywhere, Category = "SkeletalMesh", meta = (EditCondition = "!bRecordImportedVertices"))
	bool bUseMeshDescription = false;
#endif
};

/**
 *
 * Converts a SkeletalMesh into a DataflowMesh with Imported Vertex information
 *
 */
USTRUCT(meta = (MeshResizing, Experimental, Icon = "Icons.SkeletalMesh"))
struct FSkeletalMeshToMeshDataflowNode_v2 final : public FDataflowNode
{
	GENERATED_USTRUCT_BODY()
	DATAFLOW_NODE_DEFINE_INTERNAL(FSkeletalMeshToMeshDataflowNode_v2, "SkeletalMeshToMesh", "Mesh|Utilities", "")

private:

	/** SkeletalMesh to convert */
	UPROPERTY(EditAnywhere, Category = "SkeletalMesh", meta = (DataflowInput));
	TObjectPtr<const USkeletalMesh> SkeletalMesh;

	/** Output mesh */
	UPROPERTY(meta = (DataflowOutput))
	TObjectPtr<UDataflowMesh> Mesh;

	virtual void Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const override;

	/** Specifies the LOD level to use */
	UPROPERTY(EditAnywhere, Category = "SkeletalMesh", meta = (DisplayName = "LOD Level"));
	int32 LODLevel = 0;

#if WITH_EDITORONLY_DATA
	/** Generate from the SkeletalMeshLODModel (vertex order will match SKM vertex order). Record ImportedVertices (if available) as NonManifold mapping data. This requires Editor-Only data.*/
	UPROPERTY(EditAnywhere, Category = "SkeletalMesh")
	bool bRecordImportedVertices = true;

	/** Generate from mesh description (vertex order will match mesh description / ImportedVertices). Requires Editor-Only data.*/
	UPROPERTY(EditAnywhere, Category = "SkeletalMesh", meta = (EditCondition = "!bRecordImportedVertices"))
	bool bUseMeshDescription = false;
#endif

public:
	FSkeletalMeshToMeshDataflowNode_v2(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid = FGuid::NewGuid());
};

namespace UE::Dataflow
{
	void RegisterSkeletalMeshToMeshNodes();
}

