// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Async/Async.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyController.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

namespace UE::ControlRig::Tests::GCDeadlock
{
	constexpr int32 NumCollections = 50;

	// Runs InWork in a loop on a worker thread while the game thread collects garbage.
	// GC holds the GC lock and takes ElementsLock in URigHierarchy::AddReferencedObjects, so if InWork
	// takes the GC lock (FGCScopeGuard / TWeakObjectPtr::Pin) while holding ElementsLock, this hangs.
	static int32 RunAgainstGarbageCollection(TFunction<void(int32)> InWork)
	{
		std::atomic<bool> bStop = false;
		std::atomic<int32> NumIterations = 0;

		TFuture<void> Worker = Async(EAsyncExecution::Thread, [&bStop, &NumIterations, Work = MoveTemp(InWork)]()
			{
				while (!bStop)
				{
					Work(NumIterations++);
				}
			});

		for (int32 Index = 0; Index < NumCollections; Index++)
		{
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		}

		bStop = true;
		Worker.Wait();
		return NumIterations;
	}
}

// UE-402200: an animation worker resetting a rig to its default hierarchy (CopyHierarchy) took the GC
// lock inside Reset_Impl while holding ElementsLock.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigHierarchyCopyGCDeadlock, "Animation.ControlRig.Hierarchy.GCDeadlock.CopyHierarchy", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigHierarchyCopyGCDeadlock::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::Tests::GCDeadlock;

	URigHierarchy* Source = NewObject<URigHierarchy>(GetTransientPackage());
	URigHierarchy* Target = NewObject<URigHierarchy>(GetTransientPackage());
	Source->AddToRoot();
	Target->AddToRoot();

	URigHierarchyController* SourceController = Source->GetController();
	FRigElementKey Parent;
	for (int32 Index = 0; Index < 32; Index++)
	{
		Parent = SourceController->AddBone(*FString::Printf(TEXT("Bone_%d"), Index), Parent, FTransform::Identity);
	}

	// Create the controller on the game thread: it binds to OnModified with AddUObject, so every
	// notification on the worker pins a weak pointer, as the rig instances do
	Target->GetController();
	Target->CopyHierarchy(Source);

	const int32 NumIterations = RunAgainstGarbageCollection([Source, Target](int32)
		{
			Target->CopyHierarchy(Source);
		});

	TestTrue(TEXT("Worker copied the hierarchy while GC ran"), NumIterations > 0);
	TestEqual(TEXT("Copied bone count"), Target->Num(ERigElementType::Bone), 32);

	Target->RemoveFromRoot();
	Source->RemoveFromRoot();
	return true;
}

// UE-374431: FKControlRig adds elements from an animation compression task, and AddElement notified
// (pinning the controller's weak pointer) while holding ElementsLock.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigHierarchyAddElementGCDeadlock, "Animation.ControlRig.Hierarchy.GCDeadlock.AddElement", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigHierarchyAddElementGCDeadlock::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::Tests::GCDeadlock;

	URigHierarchy* Hierarchy = NewObject<URigHierarchy>(GetTransientPackage());
	Hierarchy->AddToRoot();
	URigHierarchyController* Controller = Hierarchy->GetController();

	const int32 NumIterations = RunAgainstGarbageCollection([Controller](int32 Iteration)
		{
			Controller->AddNull(*FString::Printf(TEXT("Null_%d"), Iteration), FRigElementKey(), FTransform::Identity);
		});

	TestTrue(TEXT("Worker added elements while GC ran"), NumIterations > 0);
	TestEqual(TEXT("Added null count"), Hierarchy->Num(ERigElementType::Null), NumIterations);

	Hierarchy->RemoveFromRoot();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
