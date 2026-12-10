// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SGraphPinModuleEvent.h"
#include "SModuleEventPicker.h"

namespace UE::UAF::Editor
{

void SGraphPinModuleEvent::Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj)
{
	SGraphPin::Construct(SGraphPin::FArguments(), InGraphPinObj);
}

TSharedRef<SWidget>	SGraphPinModuleEvent::GetDefaultValueWidget()
{
	TArray<UObject*> ContextObjects;
	ContextObjects.Add(GraphPinObj->GetOwningNode());
	return SNew(SModuleEventPicker)
		.ContextObjects(ContextObjects)
		.InitiallySelectedEvent(FName(GraphPinObj->GetDefaultAsString()))
		.OnEventPicked_Lambda([this](FName InEventName)
		{
			GraphPinObj->GetSchema()->TrySetDefaultValue(*GraphPinObj, InEventName.ToString());
		})
		.OnGetSelectedEvent_Lambda([this]()
		{
			return FName(GraphPinObj->GetDefaultAsString());
		});
}

}
