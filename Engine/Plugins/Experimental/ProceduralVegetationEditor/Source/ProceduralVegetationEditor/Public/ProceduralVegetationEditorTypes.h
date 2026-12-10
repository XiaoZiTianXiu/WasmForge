// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Params/PVExportParams.h"
#include "UObject/ObjectPtr.h"

#include "ProceduralVegetationEditorTypes.generated.h"

class UPCGNode;

/** Title and tooltip of one PVE node type, returned by UProceduralVegetationEditorSubsystem::DescribeNode. */
USTRUCT(BlueprintType)
struct FPVENodeDescription
{
	GENERATED_BODY()

	/** Node type name, as returned by ListNodeTypes. */
	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString TypeName;

	/** Title shown in the editor's node palette and node header (e.g. "Grower"). */
	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString DefaultTitle;

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString Tooltip;
};

/** One PVE data asset (grower preset, growth data or plant profile) found in the project. */
USTRUCT(BlueprintType)
struct FPVEDataAssetSummary
{
	GENERATED_BODY()

	/** Object path of the asset. */
	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString Path;

	/** Asset class name, e.g. "ProceduralVegetationGrowerPreset". */
	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString ClassName;

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString DisplayName;
};

/** One pin of a PVE node type. Label is the exact, case-sensitive string to use when connecting. */
USTRUCT(BlueprintType)
struct FPVEPinSchema
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString Label;

	/** Data types the pin accepts or produces. */
	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString TypeIdentifier;

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	bool bRequired = false;

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	bool bAllowMultipleConnections = false;

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString Tooltip;
};

/** Input and output pins of one PVE node type, returned by UProceduralVegetationEditorSubsystem::GetNodeSchema. */
USTRUCT(BlueprintType)
struct FPVENodeSchema
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString TypeName;

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	TArray<FPVEPinSchema> InputPins;

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	TArray<FPVEPinSchema> OutputPins;
};

/** One output pin to input pin pairing that PCG's type check accepts, from SuggestPinConnections. */
USTRUCT(BlueprintType)
struct FPVEPinConnectionHint
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString FromPinLabel;

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString ToPinLabel;

	/** False when connecting needs an implicit conversion or filter node; Note says which. */
	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	bool bDirectMatch = true;

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString Note;
};

/** The node created by UProceduralVegetationEditorSubsystem::AddNode, with the name it actually got. */
USTRUCT(BlueprintType)
struct FPVEAddNodeResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	TObjectPtr<UPCGNode> Node = nullptr;

	/** The node's name in the graph. Use this (or Node) in later calls. */
	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString Name;

	/** True when no name was requested and the editor generated one. */
	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	bool bNameGenerated = false;

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString TypeName;

	UPROPERTY(BlueprintReadOnly, Category = "PVE")
	FString Title;
};

/** A warning or error a node reported while a graph executed through UProceduralVegetationEditorSubsystem::ExecuteGraph. */
USTRUCT(meta = (PythonType))
struct FPVEExecutionMessage
{
	GENERATED_BODY()

	/** Name of the node that reported it; empty for messages about the execution as a whole. */
	UPROPERTY(meta = (PythonReadOnly))
	FString NodeName;

	/** "Error" or "Warning". */
	UPROPERTY(meta = (PythonReadOnly))
	FString Severity;

	UPROPERTY(meta = (PythonReadOnly))
	FString Message;
};

/** How a finished execution (run) of a graph went. */
USTRUCT(meta = (PythonType))
struct FPVEExecutionResult
{
	GENERATED_BODY()

	/** True when the execution finished with no node errors and the graph didn't change while it ran. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bSucceeded = false;

	/** True when the graph changed while it was executing, so its outputs don't match the graph. Execute it again. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsOutOfDate = false;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FPVEExecutionMessage> Messages;
};

/** Where a graph's latest execution stands, returned by UProceduralVegetationEditorSubsystem::GetExecutionState. */
USTRUCT(meta = (PythonType))
struct FPVEExecutionState
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	bool bIsRunning = false;

	/**
	 * True when a finished execution is kept. Its node outputs stay in memory until the graph is executed
	 * again, the asset is reloaded, a delete of the asset starts (even if it's then cancelled), or the
	 * editor closes.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	bool bHasResult = false;

	/** True when the graph changed after the kept execution started. Execute it again for an up-to-date result. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsOutOfDate = false;
};

/**
 * Completes when an execution started by UProceduralVegetationEditorSubsystem::ExecuteGraph finishes.
 * Completes with an error when the execution can't start, is cancelled, or stops before finishing.
 */
UCLASS(MinimalAPI)
class UPVEExecutionAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** The finished execution. Meaningful only after successful completion with no Error. */
	UPROPERTY(meta = (PythonReadOnly))
	FPVEExecutionResult Value;

	bool SetValue(FPVEExecutionResult InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/** One Export node and its settings, returned by UProceduralVegetationEditorSubsystem::GetExportSettings. */
USTRUCT(meta = (PythonType))
struct FPVEExportNodeSettings
{
	GENERATED_BODY()

	/** The Export node's name in the graph. */
	UPROPERTY(meta = (PythonReadOnly))
	FString NodeName;

	/** The settings set on the node. Values fed through the node's override pins aren't included. WindSettings is the shared wind asset, not a copy. In Python, read and change its fields with get_editor_property and set_editor_property. */
	UPROPERTY(meta = (PythonReadOnly))
	FPVExportParams Settings;
};

/** Which Nanite features exports can use in this project, returned by UProceduralVegetationEditorSubsystem::GetExportSupport. */
USTRUCT(meta = (PythonType))
struct FPVEExportSupport
{
	GENERATED_BODY()

	/** True when the project's default RHI supports Nanite. Otherwise exports are written without Nanite. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bNaniteSupported = false;

	/**
	 * True when Nanite Foliage or Nanite Assemblies is enabled in Project Settings. Then exports that ask for Nanite
	 * foliage keep it as Nanite Assembly parts, even when Nanite isn't supported. Otherwise the foliage is merged into
	 * the mesh.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	bool bNaniteFoliageSupported = false;

	/**
	 * True when Nanite is supported and voxels are enabled: Nanite Foliage in Project Settings, or r.Nanite.AllowVoxels.
	 * Otherwise exports whose Nanite Shape Preservation is Voxelize are built without shape preservation.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	bool bNaniteVoxelsSupported = false;
};

/** How one Export node's export went, part of FPVEExportResult. */
USTRUCT(meta = (PythonType))
struct FPVEExportedNode
{
	GENERATED_BODY()

	/** The Export node's name in the graph. */
	UPROPERTY(meta = (PythonReadOnly))
	FString NodeName;

	/**
	 * "Exported"; "Skipped" (an asset was already there and the node's Asset Replace Policy is Ignore); "Failed";
	 * "Cancelled"; or "NotExported" (the export stopped before this node).
	 */
	UPROPERTY(meta = (PythonReadOnly))
	FString Status;

	/** Why the node wasn't exported, and what to do about it. Empty when it was exported. */
	UPROPERTY(meta = (PythonReadOnly))
	FString Message;

	/** Object paths of the assets written for this node. Use these rather than building paths from the settings: the Append policy adds numbers to names. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> CreatedAssets;

	/** Where the export differs from the settings, e.g. written without Nanite because the project can't use it. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> Warnings;
};

/** The outcome of an export started by UProceduralVegetationEditorSubsystem::Export or ExportWithSettings. */
USTRUCT(meta = (PythonType))
struct FPVEExportResult
{
	GENERATED_BODY()

	/** True when every requested Export node was exported or skipped and, if saving was asked for, saved. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bSucceeded = false;

	/** One entry per requested Export node, in graph order. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FPVEExportedNode> Nodes;

	/** Warnings about the export as a whole, e.g. that saving was refused. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FString> Warnings;
};

/** Where a graph's export stands, returned by UProceduralVegetationEditorSubsystem::GetExportState. */
USTRUCT(meta = (PythonType))
struct FPVEExportState
{
	GENERATED_BODY()

	/** True while the export waits for the graph's execution to finish. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsWaitingForExecution = false;

	/** True while Export nodes are being exported. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsExporting = false;

	/** How many of the NumNodes requested Export nodes are finished. */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumNodesDone = 0;

	UPROPERTY(meta = (PythonReadOnly))
	int32 NumNodes = 0;

	/** The Export node being exported now. Empty when none is. */
	UPROPERTY(meta = (PythonReadOnly))
	FString CurrentNode;

	/**
	 * True when Result holds the graph's latest finished export, including one that failed or was cancelled. It's kept
	 * until the graph is exported again, the asset is reloaded, a delete of the asset starts, or the editor closes.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	bool bHasResult = false;

	UPROPERTY(meta = (PythonReadOnly))
	FPVEExportResult Result;
};

/**
 * Completes when an export started by UProceduralVegetationEditorSubsystem::Export or ExportWithSettings ends.
 * Completes with an error when the export can't start, is cancelled, or the execution it waited for doesn't finish.
 */
UCLASS(MinimalAPI)
class UPVEExportAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	/** The finished export, also when a node failed (see bSucceeded). Meaningful only after completion with no Error. */
	UPROPERTY(meta = (PythonReadOnly))
	FPVEExportResult Value;

	bool SetValue(FPVEExportResult InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};
