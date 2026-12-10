// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConversationGraphNode_EntryPoint.h"
#include "ConversationGraphTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ConversationGraphNode_EntryPoint)

UConversationGraphNode_EntryPoint::UConversationGraphNode_EntryPoint(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
}

void UConversationGraphNode_EntryPoint::AllocateDefaultPins()
{
	CreatePin(EGPD_Output, UConversationGraphTypes::PinCategory_MultipleNodes, TEXT("Out"));
}

FName UConversationGraphNode_EntryPoint::GetNameIcon() const
{
	return FName("BTEditor.Graph.BTNode.Root.Icon");
}

