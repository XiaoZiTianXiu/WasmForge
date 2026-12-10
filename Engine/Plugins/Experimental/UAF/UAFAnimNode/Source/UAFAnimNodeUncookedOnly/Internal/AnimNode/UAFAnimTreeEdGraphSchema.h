// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraph/EdGraphSchema.h"

#include "UAFAnimTreeEdGraphSchema.generated.h"

#define UE_API UAFANIMNODEUNCOOKEDONLY_API

/** Creates a node holding a fresh descriptor of a chosen type, wiring it to the dragged-from pin if there was one. */
USTRUCT()
struct FUAFAnimTreeSchemaAction_NewNode : public FEdGraphSchemaAction
{
	GENERATED_USTRUCT_BODY()

	// Simple type info
	static FName StaticGetTypeId() { static FName Type("FUAFAnimTreeSchemaAction_NewNode"); return Type; }
	virtual FName GetTypeId() const override { return StaticGetTypeId(); }

	FUAFAnimTreeSchemaAction_NewNode() = default;

	FUAFAnimTreeSchemaAction_NewNode(FText InNodeCategory, FText InMenuDesc, FText InToolTip, int32 InGrouping, const UScriptStruct* InDescStruct)
		: FEdGraphSchemaAction(MoveTemp(InNodeCategory), MoveTemp(InMenuDesc), MoveTemp(InToolTip), InGrouping)
		, DescStruct(InDescStruct)
	{
	}

	// FEdGraphSchemaAction interface
	using FEdGraphSchemaAction::PerformAction; // Keeps the deprecated FVector2D overload visible
	UE_API virtual UEdGraphNode* PerformAction(UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2f& Location, bool bSelectNewNode = true) override;

	/**
	 * The descriptor type to place. Not a UPROPERTY: every anim node descriptor is a native struct, and those are
	 * permanently rooted, so there is nothing here for the collector to keep alive.
	 */
	const UScriptStruct* DescStruct = nullptr;
};

/** Creates a comment box, wrapped around the selected nodes when there are any. */
USTRUCT()
struct FUAFAnimTreeSchemaAction_NewComment : public FEdGraphSchemaAction
{
	GENERATED_USTRUCT_BODY()

	// Simple type info
	static FName StaticGetTypeId() { static FName Type("FUAFAnimTreeSchemaAction_NewComment"); return Type; }
	virtual FName GetTypeId() const override { return StaticGetTypeId(); }

	UE_API FUAFAnimTreeSchemaAction_NewComment();

	// FEdGraphSchemaAction interface
	using FEdGraphSchemaAction::PerformAction; // Keeps the deprecated FVector2D overload visible
	UE_API virtual UEdGraphNode* PerformAction(UEdGraph* ParentGraph, UEdGraphPin* FromPin, const FVector2f& Location, bool bSelectNewNode = true) override;
};

/**
 * Schema for anim tree graphs.
 *
 * Anim trees have a single pin type - a pose - so connection rules are mostly structural. Both directions are
 * limited to one link, which keeps the graph a forest: the compiled representation is a by-value descriptor tree
 * with no way to share a subtree, so a pose that fanned out would have to be duplicated. Sharing is expressed
 * with Cache Pose / Push Cached Pose instead.
 *
 * The one type rule comes from a child entry declared narrower than any descriptor, for example
 * TInstancedStruct<FUAFModifierAnimNodeDesc>. Its input takes only nodes of that type.
 */
UCLASS(MinimalAPI)
class UUAFAnimTreeEdGraphSchema : public UEdGraphSchema
{
	GENERATED_BODY()

public:
	/** The one and only pin category in an anim tree graph. */
	static UE_API const FName PC_Pose;

	/** The pin type shared by every pin in the graph. An input pin narrows the sub-category to the type its child entry declares. */
	static UE_API FEdGraphPinType MakePosePinType();

	/**
	 * Whether linking OutputPin into InputPin would make the output's node its own descendant. Purely topological,
	 * because the descriptors on the nodes hold no child references to walk.
	 */
	static UE_API bool WouldConnectionCauseLoop(const UEdGraphPin& OutputPin, const UEdGraphPin& InputPin);

	// UEdGraphSchema interface
	UE_API virtual void CreateDefaultNodesForGraph(UEdGraph& Graph) const override;
	UE_API virtual void GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const override;
	UE_API virtual void GetContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const override;
	UE_API virtual const FPinConnectionResponse CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const override;
	UE_API virtual FLinearColor GetPinTypeColor(const FEdGraphPinType& PinType) const override;
	UE_API virtual bool ShouldHidePinDefaultValue(UEdGraphPin* Pin) const override;
	UE_API virtual void GetAssetsGraphHoverMessage(const TArray<FAssetData>& Assets, const UEdGraph* HoverGraph, FString& OutTooltipText, bool& OutOkIcon) const override;
	UE_API virtual void DroppedAssetsOnGraph(const TArray<FAssetData>& Assets, const FVector2f& GraphPosition, UEdGraph* Graph) const override;
	UE_API virtual void GetAssetsPinHoverMessage(const TArray<FAssetData>& Assets, const UEdGraphPin* HoverPin, FString& OutTooltipText, bool& OutOkIcon) const override;
	UE_API virtual void DroppedAssetsOnPin(const TArray<FAssetData>& Assets, const FVector2f& GraphPosition, UEdGraphPin* Pin) const override;

	/**
	 * Opens an undo transaction around the base version.
	 * The graph editor calls these functions directly, for example from the pin context menu, and the base versions open no transaction.
	 */
	UE_API virtual void BreakPinLinks(UEdGraphPin& TargetPin, bool bSendsNodeNotification) const override;
	UE_API virtual void BreakSinglePinLink(UEdGraphPin* SourcePin, UEdGraphPin* TargetPin) const override;
};

#undef UE_API
