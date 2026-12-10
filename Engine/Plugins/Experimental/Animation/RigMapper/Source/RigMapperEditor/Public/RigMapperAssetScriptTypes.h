// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RigMapperDefinitionScriptTypes.h"

#include "RigMapperAssetScriptTypes.generated.h"

class URigMapperDefinition;

/** Which side wins when unapplied graph edits conflict with a definition changed outside the graph. */
UENUM(BlueprintType)
enum class ERigMapperScriptConflictResolution : uint8
{
	/** Write the graph over the external definition change. */
	KeepGraph,
	/** Rebuild the graph from the definition, discarding its unapplied edits. */
	KeepDefinition,
};

/** Result of a definition asset operation (create/open/save/close/duplicate/delete). */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptAssetInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAsset")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAsset")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAsset")
	TObjectPtr<URigMapperDefinition> Definition;

	/** Object path (`/Game/Folder/Name.Name`). For DeleteDefinition this is the path the asset had. */
	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAsset")
	FString AssetPath;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAsset")
	bool bEditorOpen = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAsset")
	bool bPackageDirty = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAsset")
	FRigMapperScriptDocumentInfo Document;
};

/** Definitions found by ListDefinitions. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptAssetList
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAsset")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAsset")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperAsset")
	TArray<FRigMapperScriptAssetInfo> Assets;
};

/** One named sample value for EvaluateDefinition. */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptSample
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperDefinition")
	FString Name;

	UPROPERTY(BlueprintReadWrite, Category = "RigMapperDefinition")
	double Value = 0.0;
};

/** Named sample evaluation of the current unsaved graph (or saved definition). */
USTRUCT(MinimalAPI, BlueprintType)
struct FRigMapperScriptEvaluateResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	FString Status;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bFromEditorGraph = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	bool bValid = false;

	UPROPERTY(BlueprintReadOnly, Category = "RigMapperDefinition")
	TArray<FRigMapperScriptSample> Outputs;
};


