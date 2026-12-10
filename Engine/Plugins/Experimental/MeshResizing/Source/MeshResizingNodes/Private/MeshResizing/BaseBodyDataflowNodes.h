// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "Dataflow/DataflowEngine.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMeshProcessor.h"
#include "Dataflow/DataflowMesh.h"

#include "BaseBodyDataflowNodes.generated.h"

class USkeletalMesh;
class UDynamicMesh;
class UMaterialInterface;

/**
 *
 * Generate a pair of Dynamic Meshes with the same topology that can be interpolated.
 * 
 * Currently, this node relies on the vertex mapping data existing on the input source and target meshes,
 * and that the mapped vertices on both meshes match.
 */
USTRUCT(meta = (MeshResizing, Experimental))
struct FGenerateResizableProxyDataflowNode final : public FDataflowNode
{
	GENERATED_USTRUCT_BODY()
	DATAFLOW_NODE_DEFINE_INTERNAL(FGenerateResizableProxyDataflowNode, "GenerateResizableProxy", "MeshResizing", "")

public:

	/** Source mesh */
	UPROPERTY(meta = (DataflowInput))
	TObjectPtr<UDynamicMesh> SourceMesh;

	/** Source materials.*/
	UPROPERTY(meta = (DataflowInput))
	TArray<TObjectPtr<UMaterialInterface>> SourceMaterialArray;

	/** Target mesh */
	UPROPERTY(meta = (DataflowInput))
	TObjectPtr<UDynamicMesh> TargetMesh;

	/** Output source proxy mesh */
	UPROPERTY(meta = (DataflowOutput, DataflowPassthrough = "SourceMesh"))
	TObjectPtr<UDynamicMesh> SourceProxyMesh;

	/** Output source proxy mesh */
	UPROPERTY(meta = (DataflowOutput, DataflowPassthrough = "SourceMesh"))
	TObjectPtr<UDynamicMesh> TargetProxyMesh;

	/** Target materials.*/
	UPROPERTY(meta = (DataflowOutput, DataflowPassthrough = "SourceMaterialArray"))
	TArray<TObjectPtr<UMaterialInterface>> ProxyMaterialArray;


	FGenerateResizableProxyDataflowNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid = FGuid::NewGuid())
		: FDataflowNode(InParam, InGuid)
	{
		RegisterInputConnection(&SourceMesh);
		RegisterInputConnection(&SourceMaterialArray);
		RegisterInputConnection(&TargetMesh);
		RegisterOutputConnection(&SourceProxyMesh, &SourceMesh);
		RegisterOutputConnection(&TargetProxyMesh, &SourceMesh);
		RegisterOutputConnection(&ProxyMaterialArray, &SourceMaterialArray);
	}

private:

	/** Source vertex mapping data. TODO: only have two choices that work currently. Make this an enum or something */
	UPROPERTY(EditAnywhere, Category = "Resizable Proxy")
	FString SourceMappingData = "ImportedVertexVIDsAttr";

	/** Target vertex mapping data. TODO: only have two choices that work currently. Make this an enum or something */
	UPROPERTY(EditAnywhere, Category = "Resizable Proxy")
	FString TargetMappingData = "ImportedVertexVIDsAttr";

	virtual void Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const override;
};
/**
 *
 * Generate a pair of Dynamic Meshes with the same topology that can be interpolated.
 *
 * Currently, this node relies on the vertex mapping data existing on the input source and target meshes,
 * and that the mapped vertices on both meshes match.
 */
USTRUCT(meta = (MeshResizing, Experimental))
struct FGenerateInterpolatedProxyDataflowNode final : public FDataflowNode
{
	GENERATED_USTRUCT_BODY()
	DATAFLOW_NODE_DEFINE_INTERNAL(FGenerateInterpolatedProxyDataflowNode, "GenerateInterpolatedProxy", "MeshResizing", "")

public:

	/** Source mesh */
	UPROPERTY(meta = (DataflowInput))
	TObjectPtr<UDynamicMesh> SourceMesh;

	/** Source materials.*/
	UPROPERTY(meta = (DataflowInput))
	TArray<TObjectPtr<UMaterialInterface>> SourceMaterialArray;

	/** Target mesh */
	UPROPERTY(meta = (DataflowInput))
	TObjectPtr<UDynamicMesh> TargetMesh;

	/** Output proxy mesh */
	UPROPERTY(meta = (DataflowOutput, DataflowPassthrough = "SourceMesh"))
	TObjectPtr<UDynamicMesh> ProxyMesh;

	/** Proxy materials.*/
	UPROPERTY(meta = (DataflowOutput, DataflowPassthrough = "SourceMaterialArray"))
	TArray<TObjectPtr<UMaterialInterface>> ProxyMaterialArray;


	FGenerateInterpolatedProxyDataflowNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid = FGuid::NewGuid())
		: FDataflowNode(InParam, InGuid)
	{
		RegisterInputConnection(&SourceMesh);
		RegisterInputConnection(&SourceMaterialArray);
		RegisterInputConnection(&TargetMesh);
		RegisterOutputConnection(&ProxyMesh, &SourceMesh);
		RegisterOutputConnection(&ProxyMaterialArray, &SourceMaterialArray);
	}

private:

	/** Alpha between source (0) and target (1) */
	UPROPERTY(EditAnywhere, Category = "Interpolate Proxy", meta = (ClampMin = "0", ClampMax = "1"))
	float BlendAlpha = 1.f;

	virtual void Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const override;
};

namespace UE::MeshResizing
{
	void RegisterBaseBodyDataflowNodes();
}

