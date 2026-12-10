// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/AnimNextGraphPanelPinFactory.h"
#include "AnimGraphUncookedOnlyUtils.h"
#include "AnimNextEdGraphNode.h"
#include "Graph/SAnimNextGraphNode.h"
#include "TraitCore/TraitHandle.h"
#include "STraitHandlePin.h"

TSharedPtr<SGraphPin> FAnimNextGraphPanelPinFactory::CreatePin(UEdGraphPin* Pin) const
{
	UAnimNextEdGraphNode* AnimNextGraphNode = Cast<UAnimNextEdGraphNode>(Pin->GetOwningNode());
	if (AnimNextGraphNode == nullptr)
	{
		return nullptr;
	}

	URigVMPin* ModelPin = AnimNextGraphNode->GetModelPinFromPinPath(Pin->GetName());
	if (ModelPin == nullptr)
	{
		return nullptr;
	}

	UScriptStruct* Struct = ModelPin->GetScriptStruct();
	if (Struct == nullptr)
	{
		return nullptr;
	}

	if (!Struct->IsChildOf<FAnimNextTraitHandle>())
	{
		return nullptr;
	}

	return SNew(UE::UAF::STraitHandlePin, Pin);
}
