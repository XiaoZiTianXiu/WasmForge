// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "CoreMinimal.h"

class UEdGraphPin;
class UEdGraphNode;
class UOptimusNode;
class UOptimusNodePin;
struct FEdGraphPinType;
class UOptimusEditorGraph;
enum EEdGraphPinDirection : int;

namespace OptimusEditor
{
	UOptimusNode* GetModelNodeFromGraphPin(const UEdGraphPin* InGraphPin);

	UOptimusNodePin* GetModelPinFromGraphPin(const UEdGraphPin* InGraphPin);

	UOptimusNode* FindModelNodeFromGraphNode(const UEdGraphNode* InGraphNode);

	FName GetAdderPinName(EEdGraphPinDirection InDirection);
		
	FText GetAdderPinFriendlyName(EEdGraphPinDirection InDirection);

	FName GetAdderPinCategoryName();

	bool IsAdderPin(const UEdGraphPin* InGraphPin);

	bool IsAdderPinType(const FEdGraphPinType& InPinType);

	UOptimusNode* CreateCommentNode(UOptimusEditorGraph* InGraph, const FVector2D& InPosition);
}
