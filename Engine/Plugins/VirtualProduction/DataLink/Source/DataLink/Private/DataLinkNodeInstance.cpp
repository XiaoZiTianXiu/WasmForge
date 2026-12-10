// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataLinkNodeInstance.h"
#include "DataLinkNode.h"

FDataLinkNodeInstance::FDataLinkNodeInstance(const UDataLinkNode& InNode)
	: InputDataViewer(InNode.GetInputPins())
	, OutputDataViewer(InNode.GetOutputPins())
	, InstanceData(InNode.GetInstanceStruct())
{
}

void FDataLinkNodeInstance::AddReferencedObjects(FReferenceCollector& InCollector)
{
	InstanceData.AddStructReferencedObjects(InCollector);
}
