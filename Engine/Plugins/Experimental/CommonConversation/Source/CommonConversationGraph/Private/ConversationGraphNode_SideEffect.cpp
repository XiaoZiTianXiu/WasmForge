// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConversationGraphNode_SideEffect.h"
#include "ConversationEditorColors.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ConversationGraphNode_SideEffect)

UConversationGraphNode_SideEffect::UConversationGraphNode_SideEffect(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bIsSubNode = true;
}

void UConversationGraphNode_SideEffect::AllocateDefaultPins()
{
	// No pins for side effects
}

FLinearColor UConversationGraphNode_SideEffect::GetNodeBodyTintColor() const
{
	return ConversationEditorColors::NodeBody::SideEffectColor;
}

