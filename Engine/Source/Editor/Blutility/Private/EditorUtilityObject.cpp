// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorUtilityObject.h"

#include "EditorToolDelegates.h"
/////////////////////////////////////////////////////

#include UE_INLINE_GENERATED_CPP_BY_NAME(EditorUtilityObject)

UEditorUtilityObject::UEditorUtilityObject(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void UEditorUtilityObject::PostLoad()
{
	Super::PostLoad();

	FEditorToolDelegates::OnEditorToolStarted.Broadcast(GetClass()->GetName());
}
