// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CrossRig/RigMapperCrossRigTypes.h"
#include "Misc/Guid.h"
#include "RigMapperDefinition.h"

#include "RigMapperDefinitionScriptTypes.generated.h"

class URigMapperDefinition;

/** One node of a RigMapper definition graph or, without an editor graph, one definition entry. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptNodeInfo
{
	GENERATED_BODY()

	/** Feature name. Not a stable identity across renames; use Guid for graph nodes. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	ERigMapperFeatureType NodeType = ERigMapperFeatureType::Invalid;

	/** Stable for the lifetime of an editor graph node; invalid when only the definition exists. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	FGuid NodeGuid;

	/** Case-sensitive output-side names this node is driven by, in operand order. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	TArray<FString> InputNames;

	/** MathOp operands with an empty name are constants; their ConstantValue is returned here. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	TArray<double> InputConstants;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	double PositionX = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	double PositionY = 0.0;

	/** For Output nodes, the feature that drives this output; empty when unconnected. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	FString DrivenBy;
};

/** Current state of a RigMapper definition document, including unsaved editor-graph content. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptDocumentInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	TObjectPtr<URigMapperDefinition> Definition;

	/** An editor graph exists and is initialized for this definition. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bHasEditorGraph = false;

	/** The editor graph holds changes not yet applied to the definition. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bHasUnappliedGraphChanges = false;

	/** The asset editor is open for this definition. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bEditorOpen = false;

	/** The definition package has unsaved changes. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bPackageDirty = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bInSyncConflict = false;

	/** While in sync conflict, identifies both conflicting sides; pass it as ResolveSyncConflict's ExpectedConflictStamp. -1 otherwise. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	int64 ConflictStamp = -1;

	/** Guid of the editor graph, for generation checks across reopen. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	FGuid GraphGuid;
};

/** Result of listing definition nodes; a partial result is a success with status context. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptNodeList
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	TArray<FRigMapperScriptNodeInfo> Nodes;

	/** True when Nodes describe the unsaved editor graph; false when they describe the saved definition. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bFromEditorGraph = false;
};

/** Validation of the current unsaved state (scratch-compiled editor graph) or the saved definition. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptValidationReport
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bValid = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	FRigMapperValidationContext Context;

	/** True when Context describes the unsaved editor graph rather than the saved definition. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bFromEditorGraph = false;
};

/** Drivable channel names a skeletal mesh exposes, as offered by the Populate Inputs/Outputs picker. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptRigChannelList
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	FString Status;

	/** Sorted by name, case-sensitively. Name and Source together identify a channel. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	TArray<FRigMapperRigElement> Channels;
};
