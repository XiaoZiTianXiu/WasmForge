// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphEditor.h"
#include "Widgets/SCompoundWidget.h"

#define UE_API RIGMAPPEREDITOR_API

class URigMapperDefinitionEditorGraphNode;
class URigMapperDefinition;
class URigMapperDefinitionEditorGraph;
class SRigMapperValidationBanner;

/**
 * 
 */
class SRigMapperDefinitionGraphEditor : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRigMapperDefinitionGraphEditor)
		{
		}

	SLATE_END_ARGS()

	UE_API virtual ~SRigMapperDefinitionGraphEditor() override;

	/** Constructs this widget with InArgs */
	UE_API void Construct(const FArguments& InArgs, URigMapperDefinition* InDefinition);

	UE_API virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

	UE_API void SelectNodes(const TArray<FString>& Inputs, const TArray<FString>& Features, const TArray<FString>& Outputs, const TArray<FString>& NullOutputs);
	UE_API void RebuildGraph();
	UE_API void RefreshGraphNode(URigMapperDefinitionEditorGraphNode* InNode);
	UE_API void CaptureKeyboard();

	TSharedPtr<SRigMapperValidationBanner> GetValidationBanner() const 
	{ 
		return ValidationBanner; 
	}

	TObjectPtr<URigMapperDefinitionEditorGraph> GetEditorGraphObject() const
	{
		return GraphObj;
	}

	/**
	 * The nodes currently selected in the graph, read live from the underlying SGraphEditor.
	 * Returns an empty set if the graph editor is gone.
	 */
	UE_API TSet<UObject*> GetSelectedNodes() const;

	/** Focus the node and its connected chain (the graph's Focus Connected Nodes command). */
	UE_API void FocusNode(URigMapperDefinitionEditorGraphNode* InNode);

	/** Leave focus mode, restoring every node's opacity. Does nothing when focus mode is off. */
	UE_API void ClearFocus();

	bool IsFocusModeActive() const
	{
		return bFocusMode;
	}

	/** Names of the nodes in the focused chain; empty when focus mode is off. */
	UE_API TArray<FString> GetFocusedNodeNames() const;

private:
	UE_API void ZoomToFitNodes(const TArray<URigMapperDefinitionEditorGraphNode*>& SelectedNodes) const;
	static UE_API void GetAllLinkedNodes(const URigMapperDefinitionEditorGraphNode* BaseNode, TArray<URigMapperDefinitionEditorGraphNode*>& LinkedNodes, bool bDescend);
	UE_API void HandleSelectionChanged(const TSet<UObject*>& Nodes);
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

	void BindCommands();
	void OnDeleteSelectedNodes();
	bool CanDeleteNodes();

	void SetFocusOnNode(URigMapperDefinitionEditorGraphNode* InNode);
	void ClearFocusMode();
	void ApplyFocusOpacity();
	/** Follows the focused node's links again, or leaves focus mode once the graph no longer holds that node. */
	void HandleGraphStructureUpdated();
	/** Hash of the graph's nodes, pin links and node widget count: what the focus chain and its opacity depend on. */
	uint32 ComputeFocusGraphSignature() const;
	/** InRoot and every node linked to it, upstream and downstream. */
	static TArray<URigMapperDefinitionEditorGraphNode*> CollectFocusChain(URigMapperDefinitionEditorGraphNode* InRoot);
	void OnToggleFocusMode();
	void OnCreateComment();

public:
	SGraphEditor::FOnSelectionChanged OnSelectionChanged;	
	
private:
	TSharedPtr<SGraphEditor> GraphEditor;
	TObjectPtr<URigMapperDefinitionEditorGraph> GraphObj;
	/** Commands that are bound to delegates*/
	TSharedPtr<FUICommandList> UICommandList;
	TSharedPtr<SRigMapperValidationBanner> ValidationBanner;

	/** Designates if focus mode is on*/
	bool bFocusMode = false;
	/** Nodes connected in the single chain focused by the user*/
	TSet<URigMapperDefinitionEditorGraphNode*> FocusedNodes;
	/** The node the user focused; its chain is followed again when the graph's links change. */
	URigMapperDefinitionEditorGraphNode* FocusRoot = nullptr;
	/** ComputeFocusGraphSignature when focus mode last refreshed from Tick. */
	uint32 FocusGraphSignature = 0;

	bool bSelectingNodes = false;

	/** Frames a RebuildGraph layout request has waited for all node widgets to be created and measured. */
	int32 LayoutRetryCount = 0;

	bool bFocusLinkedNodes = true;

	bool bDeferZoom = false;
};

#undef UE_API
