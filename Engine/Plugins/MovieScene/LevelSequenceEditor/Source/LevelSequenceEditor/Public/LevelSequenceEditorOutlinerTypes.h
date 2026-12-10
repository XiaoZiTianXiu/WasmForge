// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "UObject/ObjectMacros.h"

#include "LevelSequenceEditorOutlinerTypes.generated.h"

/** A transportable reference to a node in the currently open Sequencer outliner. */
USTRUCT(BlueprintType, MinimalAPI)
struct FLevelSequenceOutlinerNodeHandle
{
	GENERATED_BODY()

	/** Changes when the active Sequencer editor instance changes. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	FString SessionId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	FString RootSequencePath;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	FString FocusedSequencePath;

	/** Distinguishes instances of the same subsequence within the root sequence. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	int64 FocusedTemplateId = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	FString NodePath;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	FString NodeType;

	/** Informational only; GetNodeLabel reads the current label. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	FString Label;
};

/** A tree snapshot entry; ParentIndex addresses an earlier entry, or INDEX_NONE for a root row. */
USTRUCT(BlueprintType, MinimalAPI)
struct FLevelSequenceOutlinerTreeNode
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	FLevelSequenceOutlinerNodeHandle Node;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	int32 ParentIndex = INDEX_NONE;

	/** Another node shares this node's path, so its handle cannot be resolved and handle listings omit it. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level Sequence Editor")
	bool bIsPathAmbiguous = false;
};
