// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BehaviorTreeEditorTypes.h"

#include "UObject/NameTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BehaviorTreeEditorTypes)

const FName UBehaviorTreeEditorTypes::PinCategory_MultipleNodes("MultipleNodes");
const FName UBehaviorTreeEditorTypes::PinCategory_SingleComposite("SingleComposite");
const FName UBehaviorTreeEditorTypes::PinCategory_SingleTask("SingleTask");
const FName UBehaviorTreeEditorTypes::PinCategory_SingleNode("SingleNode");

UBehaviorTreeEditorTypes::UBehaviorTreeEditorTypes(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
}
