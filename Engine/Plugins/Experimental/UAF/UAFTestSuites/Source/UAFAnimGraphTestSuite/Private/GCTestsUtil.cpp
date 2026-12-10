// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GCTestsUtil.h"

#include "Graph/AnimNextAnimationGraph.h"
#include "Graph/AnimNextAnimationGraphFactory.h"
#include "Misc/AutomationTest.h"

FRigUnit_AnimSequenceTest_Execute()
{
	if (!bCreated)
	{
		AnimSequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None);
		AnimSequence->AddToRoot(); // Will be removed during the test
		bCreated = true;
	}
}

void UGraphInstanceHolder::AddReferencedObjects(UObject* InThis, FReferenceCollector& Collector) 
{
	UGraphInstanceHolder* This = CastChecked<UGraphInstanceHolder>(InThis);
	if (This->GraphInstance.IsValid())
	{
		Collector.AddPropertyReferencesWithStructARO(FAnimNextGraphInstance::StaticStruct(), This->GraphInstance.Get(), This);
	}

	Super::AddReferencedObjects(InThis, Collector);
}