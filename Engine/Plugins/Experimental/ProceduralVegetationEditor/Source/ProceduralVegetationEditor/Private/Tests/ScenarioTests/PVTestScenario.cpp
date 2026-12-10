// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PVTestScenario.h"
#include "PCGPin.h"
#include "PCGNode.h"
#include "PCGGraph.h"

FPVPinResultKey::FPVPinResultKey(const UPCGPin* InPin)
{
	if (!InPin || !InPin->Node || !InPin->Node->GetGraph())
	{
		PinPath = NAME_None;
		return;
	}

	UPCGNode* Node = InPin->Node.Get();
	UPCGGraph* PCGGraph = Node->GetGraph();

	PinPath = *(InPin->GetPathName(PCGGraph));
}

void UPVTestScenario::RegenerateResults()
{
#if WITH_DEV_AUTOMATION_TESTS
	if (bIsRegeneratingRestults)
	{
		return;
	}

	bIsRegeneratingRestults = true;
	TWeakObjectPtr<UPVTestScenario> WeakThis = this;
	PVScenarioTests::RegenerateScenarioResults(
		{ this }, 
		[WeakThis]() 
		{ 
			if (WeakThis.IsValid())
			{
				WeakThis->bIsRegeneratingRestults = false;
			}
		}
	);
#endif
}
