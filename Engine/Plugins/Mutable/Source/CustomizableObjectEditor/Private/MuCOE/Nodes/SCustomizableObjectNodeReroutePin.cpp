// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SCustomizableObjectNodeReroutePin.h"

#include "MuCOE/EdGraphSchema_CustomizableObject.h"
#include "MuCOE/UnrealEditorPortabilityHelpers.h"


void SCustomizableObjectNodeReroutePin::Construct(const FArguments& InArgs, UEdGraphPin* InPin)
{
	SGraphPinKnot::Construct({}, InPin);

	// Cache pin icons.
	PassThroughImageConnected = UE_MUTABLE_GET_BRUSH(TEXT("Graph.ExecPin.Connected"));
	PassThroughImageDisconnected = UE_MUTABLE_GET_BRUSH(TEXT("Graph.ExecPin.Disconnected"));	
}


const FSlateBrush* SCustomizableObjectNodeReroutePin::GetPinIcon() const
{
	if (UEdGraphSchema_CustomizableObject::IsPassthrough(GraphPinObj->PinType.PinCategory))
	{
		return GraphPinObj->LinkedTo.Num() ?
			PassThroughImageConnected :
			PassThroughImageDisconnected;
	}
	else
	{
		return SGraphPin::GetPinIcon();
	}
}
