// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

#include "CrossRig/RigMapperCrossRigPairFinder.h"

class USkeletalMesh;
class URigMapperDefinition;
class ITableRow;
class STableViewBase;
struct FAssetData;

/**
 * SRigMapperCrossRigLauncher
 *
 * The find-or-create entry point for cross-rig authoring: pick a source and target Skeletal Mesh, review
 * which existing RigMapperDefinitions already fit the pair, and either open one or create a draft.
 *
 * Deliberately does not host the definition graph itself - see the architecture decision in
 * CrossRigAuthoringTool_Plan.md (extend the existing editor rather than build a second one). This
 * widget's only job is getting the user from "two rigs" to an open RigMapperDefinition asset editor;
 * everything after that is the existing graph editor.
 */
class SRigMapperCrossRigLauncher : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRigMapperCrossRigLauncher)
	{
	}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FString GetSourceMeshPath() const;
	FString GetTargetMeshPath() const;
	void OnSourceMeshChanged(const FAssetData& InAssetData);
	void OnTargetMeshChanged(const FAssetData& InAssetData);

	bool HasBothMeshes() const;

	FReply OnFindClicked();
	FReply OnCreateDraftClicked();

	TSharedRef<ITableRow> OnGenerateMatchRow(TSharedPtr<FRigMapperDefinitionMatch> InMatch, const TSharedRef<STableViewBase>& InOwnerTable);
	void OnMatchDoubleClicked(TSharedPtr<FRigMapperDefinitionMatch> InMatch);

	FText GetStatusText() const;

	// Shared by both buttons: any asset editor already open for InDefinition is brought to front rather
	// than duplicated.
	void OpenDefinitionEditor(URigMapperDefinition* InDefinition);

	void ResetResults();

	TWeakObjectPtr<USkeletalMesh> SourceMesh;
	TWeakObjectPtr<USkeletalMesh> TargetMesh;

	// Held as SharedPtr rather than by value so SListView's row widgets can hold a stable reference across
	// a RequestListRefresh.
	TArray<TSharedPtr<FRigMapperDefinitionMatch>> Matches;
	TSharedPtr<SListView<TSharedPtr<FRigMapperDefinitionMatch>>> MatchListView;

	FText StatusText;
};
