// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EdGraph/TG_PinSelectionManager.h"
#include "EdGraph/TG_EdGraphNode.h"

void FTG_PinSelectionManager::AddReferencedObjects(FReferenceCollector& Collector)
{
	//Collector.AddReferencedObjects(SelectedItems);
}

void FTG_PinSelectionManager::UpdateSelection(UEdGraphPin* Pin)
{
	OnPinSelectionUpdated.Broadcast(Pin);
}
