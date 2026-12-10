// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextExecuteContext.h"
#include "Graph/RigUnit_AnimNextBase.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeConfig.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/ValueRuntime/ValueBundle.h"

#include "RigUnit_RunAnimNode_v2.generated.h"

#define UE_API UAFANIMNODE_API

USTRUCT()
struct FRunAnimNodeWorkData_v2
{
	GENERATED_BODY()

	UE_API ~FRunAnimNodeWorkData_v2();

	UE::UAF::FUAFAnimNodePtr AnimNodeInstance;

	TSharedPtr<UE::UAF::FUAFAnimNodeReferenceCollector> GCReferences;

	uint64 DebugInstanceId = 0;

#if UE_UAF_ENABLE_ANIM_NODE_CLUSTERS
	bool bUsingClusters = false;
#endif
};

/** Runs an AnimNode */
USTRUCT(meta=(DisplayName="Run Anim Node", Category="Anim Node", NodeColor="0, 1, 1", Keywords="Animation, Node, Graph, AnimNode"))
struct FRigUnit_RunAnimNode_v2 : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API void Execute();

	/**
	 * Names the base node of AnimNode.
	 * Returns the asset name when the base node has an asset and ShowAssetWidget() is true, and the base node type's display name otherwise.
	 * Returns an empty string when AnimNode has no base node, and always without editor-only data.
	 * The AnimNode pin has no value widget on the graph node, so the subtitle shows the base node instead.
	 */
	UE_API virtual FString GetUnitSubTitle() const override;

	// The anim node to run
	// Edited only in the details panel, so the graph node shows no sub-pins for it.
	UPROPERTY(EditAnywhere, Category = "Run", meta = (Input, ExportAsReference="true", HideSubPins))
	UE::UAF::FUAFAnimNodeDescEx AnimNode;

	// The name of the attribute set to execute with, if 'None' will include everything
	UPROPERTY(EditAnywhere, Category = "Run", meta = (Input))
	FName AttributeSet;

	// Result value
	UPROPERTY(EditAnywhere, Category = "Run", meta = (Output))
	FUAFValueBundle Result;

	// Internal work data
	UPROPERTY(transient)
	FRunAnimNodeWorkData_v2 WorkData;

	// The execution result
	UPROPERTY(EditAnywhere, DisplayName = "Execute", Category = "BeginExecution", meta = (Input, Output))
	FAnimNextExecuteContext ExecuteContext;
};

#undef UE_API
