// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Guid.h"
#include "RigMapperDefinition.h"
#include "RigMapperDefinitionScriptTypes.h"

#include "RigMapperGraphScriptTypes.generated.h"

/** How to create a new graph node. Empty Name generates a unique one. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptNodeSpec
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	ERigMapperFeatureType NodeType = ERigMapperFeatureType::Input;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	FString Name;

	/** When false, the graph places the node in the next free slot. */
	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	bool bHasPosition = false;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	double PositionX = 0.0;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	double PositionY = 0.0;
};

/** One directed connection: FromName's output into ToName's input. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptLinkSpec
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	FString FromName;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	FString ToName;

	/** INDEX_NONE (-1) appends a pin on WeightedSum/MathOp/Multiply; otherwise the existing pin index. */
	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	int32 InputIndex = INDEX_NONE;

	/** Required when the destination pin already has a different driver. */
	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	bool bReplaceExisting = false;
};

USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptWeightedInput
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	FString Name;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	double Weight = 0.0;
};

USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptMathOperand
{
	GENERATED_BODY()

	/** Empty means a constant operand, not a vacant slot. */
	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	FString NodeName;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	double ConstantValue = 0.0;
};

/** Result of a graph mutation. On failure nothing was committed. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptGraphEditResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FRigMapperScriptDocumentInfo Document;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FGuid AffectedNodeGuid;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString AffectedNodeName;
};

/** State of an open definition editor's live preview. Preview controls never dirty the definition or enter undo. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptPreviewInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString SourceMeshPath;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString TargetMeshPath;

	/** Animation the source rig plays, or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString AnimationPath;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	bool bPlaying = false;

	/** Playback position in seconds. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	double Position = 0.0;

	/** Animation length in seconds; 0 without an animation. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	double Length = 0.0;

	/** Isolate: drives the selected graph nodes at a fixed value instead of playing the animation. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	bool bIsolateEnabled = false;

	/** Value, in [0,1], isolate drives the selected inputs to. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	double IsolateValue = 1.0;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	TArray<FString> IsolatedInputNames;

	/** What isolate is driving; empty while it is off. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString IsolateSummary;

	/** Why the preview cannot show a meaningful mapping (missing mesh or animation, no matching curves), or empty. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString SetupWarning;

	/** Most recent evaluation: definition inputs found among the source curves. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	int32 MatchedInputCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	int32 DefinitionInputCount = 0;

	/** Most recent evaluation: output curves written to the target. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	int32 WrittenOutputCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	bool bEvaluationFailed = false;

	/** The Preview tab's status line for the most recent evaluation. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString StatsSummary;
};

/** Graph selection/focus result. On failure the live selection is unchanged. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptSelectionResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	TArray<FString> SelectedNames;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FRigMapperScriptDocumentInfo Document;
};

/** One comment box of a definition graph. Comments are graph-only: the definition does not store them. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptCommentInfo
{
	GENERATED_BODY()

	/** Stable identity; pass it to UpdateComment and RemoveComment. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FGuid Guid;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString Text;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	double X = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	double Y = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	double Width = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	double Height = 0.0;

	/** Nodes wholly inside the box, which the graph editor moves with it, sorted by name. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	TArray<FString> EnclosedNodeNames;
};

USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptCommentList
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	TArray<FRigMapperScriptCommentInfo> Comments;
};

/** Which parts of a comment UpdateComment changes. Bounds and enclosed nodes both size the box, so set at most one. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptCommentUpdate
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	bool bSetText = false;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	FString Text;

	/** Place the box at (X, Y) with the given size. */
	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	bool bSetBounds = false;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	double X = 0.0;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	double Y = 0.0;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	double Width = 400.0;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	double Height = 100.0;

	/** Resize the box around EncloseNames. */
	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	bool bSetEnclosedNodes = false;

	/** Exact node names, as for AddComment: a name an input or feature shares with an output surrounds both. */
	UPROPERTY(BlueprintReadWrite, Category = "RigMapperGraph")
	TArray<FString> EncloseNames;
};

/** Focus Connected Nodes state of an open definition editor. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptFocusState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	FString Status;

	/** True while the graph dims everything outside one node's connected chain. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	bool bFocusMode = false;

	/** Nodes of the focused chain, sorted by name; empty when bFocusMode is false. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperGraph")
	TArray<FString> FocusedNames;
};
