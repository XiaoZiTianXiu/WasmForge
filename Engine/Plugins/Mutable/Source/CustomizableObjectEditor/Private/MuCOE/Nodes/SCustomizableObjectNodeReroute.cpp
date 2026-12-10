// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SCustomizableObjectNodeReroute.h"

#include "SCustomizableObjectNodeReroutePin.h"


void SCustomizableObjectNodeReroute::Construct(const FArguments& InArgs, UEdGraphNode* InGraphNode)
{
	SGraphNodeKnot::Construct({}, InGraphNode);
}


TSharedPtr<SGraphPin> SCustomizableObjectNodeReroute::CreatePinWidget(UEdGraphPin* Pin) const
{
	return SNew(SCustomizableObjectNodeReroutePin, Pin);
}

