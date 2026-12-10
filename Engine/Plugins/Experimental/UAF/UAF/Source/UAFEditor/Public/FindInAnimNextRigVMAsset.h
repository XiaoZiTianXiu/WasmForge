// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "FindInGraph.h"
#include "UAFEditorSearchScope.h"

class FAssetEditorToolkit;
class UEdGraph;
class UEdGraphNode;
class UUAFRigVMAsset;
class SHorizontalBox;
class SSearchBox;

namespace UE::Workspace
{
	class IWorkspaceEditor;
}

namespace UE::UAF::Editor
{

/** Item that matched the search results */
class FFindInAnimNextRigVMAssetResult : public FFindInGraphResult
{
public:

	FFindInAnimNextRigVMAssetResult(const FFindInGraphResult::FCreateParams& InCreateParams);

	//~ Begin FFindInGraphResult Interface
	virtual void JumpToNode(TWeakPtr<FAssetEditorToolkit> AssetEditorToolkit, const UEdGraphNode* InNode) const override;
	//~ End FFindInGraphResult Interface
};


/** Group row (asset / graph) emitted in the search tree to indicate which asset and graph a hit belongs to. */
class FFindInAnimNextRigVMAssetGroupResult : public FFindInGraphGroupResult
{
public:

	FFindInAnimNextRigVMAssetGroupResult(const FFindInGraphResult::FCreateParams& InBaseParams, const FFindInGraphGroupResult::FGroupCreateParams& InGroupParams);

	//~ Begin FFindInGraphGroupResult Interface
	virtual void SelectGroup(TWeakPtr<FAssetEditorToolkit> AssetEditorToolkit) override;
	//~ End FFindInGraphGroupResult Interface
};


/** Widget for searching for items that are part of a AnimNextRigVMAsset Graph */
class SFindInAnimNextRigVMAsset : public SFindInGraph
{
public:
	void Construct(const FArguments& InArgs, TSharedPtr<FAssetEditorToolkit> InAssetEditorToolkit);

protected:

	//~ Begin SFindInGraph Interface
	virtual void OnExtendSearchBarRow(TSharedRef<SHorizontalBox> InExtensionBox) override;
	virtual TSharedPtr<FFindInGraphResult> MakeSearchResult(const FFindInGraphResult::FCreateParams& InParams) override;
	virtual TSharedPtr<FFindInGraphGroupResult> MakeGroupSearchResult(const FFindInGraphResult::FCreateParams& InBaseParams, const FFindInGraphGroupResult::FGroupCreateParams& InGroupParams) override;
	virtual void GetGroupHierarchyForGraph(const UEdGraph* Graph, TArray<FFindInGraphGroupResult::FGroupCreateParams>& OutGroups) const override;
	virtual void MatchTokens(const TArray<FString>& Tokens) override;
	virtual bool MatchTokensInNode(const UEdGraphNode* Node, const TArray<FString>& Tokens) override;
	//~ End SFindInGraph Interface

	/** Build the scope-selector combo button content menu. */
	TSharedRef<SWidget> BuildScopeMenu();

	void SetSearchScope(ESearchScope InSearchScope);
	bool IsSearchScopeEnabled(ESearchScope InSearchScope) const;
	ECheckBoxState IsCurrentSearchScope(ESearchScope InSearchScope) const;

protected:

	/** Current search scope. Default: Workspace, matching variables find/replace behavior. */
	ESearchScope CurrentSearchScope = ESearchScope::Workspace;
};

} // namespace UE::UAF::Editor
