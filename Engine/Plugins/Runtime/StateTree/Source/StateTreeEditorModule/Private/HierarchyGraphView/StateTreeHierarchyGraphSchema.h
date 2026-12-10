// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphSchema.h"
#include "StateTreeHierarchyGraphSchema.generated.h"

class UEdGraph;
class UEdGraphPin;
class FToolMenu;
class UGraphNodeContextMenuContext;

namespace UE::StateTree::Editor::GraphView
{
static const FName PC_Link = FName("Link");
static const FName PC_Transition = FName("Transition");

UCLASS()
class UHierarchyGraphSchema : public UEdGraphSchema
{
	GENERATED_BODY()

public:
	/** Suppress context menu (no right-click options) */
	virtual void GetContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const override
	{
	}

	/** Define pin type colors */
	virtual FLinearColor GetPinTypeColor(const FEdGraphPinType& PinType) const override;

	/** Disallow manual connections; links are derived from the StateTree data and created programmatically. */
	virtual const FPinConnectionResponse CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const override;

	/** Draws transition connections as orthogonal "grid" lines instead of bezier splines. */
	virtual class FConnectionDrawingPolicy* CreateConnectionDrawingPolicy(int32 InBackLayerID, int32 InFrontLayerID, float InZoomFactor, const class FSlateRect& InClippingRect, class FSlateWindowElementList& InDrawElements, class UEdGraph* InGraphObj) const override;
};

} //namespace UE::StateTree::Editor::GraphView
