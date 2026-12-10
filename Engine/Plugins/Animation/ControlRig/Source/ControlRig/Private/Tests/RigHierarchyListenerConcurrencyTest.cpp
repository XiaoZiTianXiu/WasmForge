// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Async/ParallelFor.h"
#include "Rigs/RigHierarchy.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

// Instances of the same rig class all register themselves as listeners on the hierarchy they were copied
// from (their class CDO or runtime asset), and they do so from whichever worker thread instantiates them.
// This covers that registration being safe when it happens concurrently.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigHierarchyListenerConcurrency, "Animation.ControlRig.Hierarchy.ListenerConcurrency", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigHierarchyListenerConcurrency::RunTest(const FString& Parameters)
{
	constexpr int32 NumListeners = 64;

	URigHierarchy* SharedHierarchy = NewObject<URigHierarchy>(GetTransientPackage());
	SharedHierarchy->AddToRoot();

	// Create the listeners up front: only the registration is exercised concurrently, since creating
	// UObjects off the game thread would be a separate problem
	TArray<URigHierarchy*> Listeners;
	Listeners.Reserve(NumListeners);
	for (int32 Index = 0; Index < NumListeners; Index++)
	{
		URigHierarchy* Listener = NewObject<URigHierarchy>(GetTransientPackage());
		Listener->AddToRoot();
		Listeners.Add(Listener);
	}

	// Each listener is registered twice from two different iterations, so this also covers the
	// duplicate scan racing the insert
	ParallelFor(NumListeners * 2, [SharedHierarchy, &Listeners](int32 Index)
		{
			SharedHierarchy->RegisterListeningHierarchy(Listeners[Index / 2]);
		}, EParallelForFlags::None);

	int32 NumRegistered = 0;
	SharedHierarchy->ForEachListeningHierarchy([&NumRegistered](const URigHierarchy::FRigHierarchyListener& Listener)
		{
			NumRegistered++;
		});

	// Every listener registered exactly once: a lost update means a concurrent Add overwrote another,
	// a duplicate means the scan raced the insert
	TestEqual(TEXT("Registered listener count"), NumRegistered, NumListeners);

	// Unregistering concurrently must leave the list empty rather than skipping entries
	ParallelFor(NumListeners, [SharedHierarchy, &Listeners](int32 Index)
		{
			SharedHierarchy->UnregisterListeningHierarchy(Listeners[Index]);
		}, EParallelForFlags::None);

	int32 NumRemaining = 0;
	SharedHierarchy->ForEachListeningHierarchy([&NumRemaining](const URigHierarchy::FRigHierarchyListener& Listener)
		{
			NumRemaining++;
		});

	TestEqual(TEXT("Remaining listener count after unregister"), NumRemaining, 0);

	for (URigHierarchy* Listener : Listeners)
	{
		Listener->RemoveFromRoot();
	}
	SharedHierarchy->RemoveFromRoot();

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
