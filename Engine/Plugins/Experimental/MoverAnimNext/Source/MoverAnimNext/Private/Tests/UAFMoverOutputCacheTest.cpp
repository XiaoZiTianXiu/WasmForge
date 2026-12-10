// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "MoverDataModelTypes.h"
#include "UAFMoverOutputCache.h"
#include "UAFMoverTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::UAF::Mover::Tests
{
	// Two frames the source can hand out, told apart by the X of the sync state entry and the LOD of the pose entry
	struct FFrameProvider
	{
		int32 Calls = 0;
		int32 FrameToServe = 1;
		bool bHasFrame = true;

		bool Read(TFunctionRef<void(const FMoverTimeStep&, const FMoverDataCollection&)> Reader)
		{
			++Calls;
			if (!bHasFrame)
			{
				return false;
			}
			FMoverTimeStep TimeStep;
			TimeStep.ServerFrame = FrameToServe;
			FMoverDataCollection Frame;
			FMoverDefaultSyncState& Sync = Frame.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
			Sync.SetTransforms_WorldSpace(FVector(FrameToServe, 0.0, 0.0), FRotator::ZeroRotator, FVector::ZeroVector, FVector::ZeroVector);
			FUAFMoverPose& Pose = Frame.FindOrAddMutableDataByType<FUAFMoverPose>();
			Pose.LODPose.LODLevel = FrameToServe;
			Pose.bIsRefPose = false;
			Reader(TimeStep, Frame);
			return true;
		}

		// Held as a member: FOutputFrameSource is a TFunctionRef, so what it refers to must outlive the call it is used in
		TFunction<bool(TFunctionRef<void(const FMoverTimeStep&, const FMoverDataCollection&)>)> SourceFn =
			[this](TFunctionRef<void(const FMoverTimeStep&, const FMoverDataCollection&)> Reader) { return Read(Reader); };

		FOutputFrameSource Source()
		{
			return SourceFn;
		}
	};

	static int32 SyncFrame(const FMoverDataStructBase* Entry)
	{
		return Entry ? FMath::RoundToInt32(static_cast<const FMoverDefaultSyncState*>(Entry)->GetLocation_WorldSpace().X) : INDEX_NONE;
	}

	static int32 PoseFrame(const FMoverDataStructBase* Entry)
	{
		return Entry ? static_cast<const FUAFMoverPose*>(Entry)->LODPose.LODLevel : INDEX_NONE;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUAFMoverOutputCacheOneReadPerExecutionTest,
	"UAF.Mover.OutputCache.OneReadPerExecutionFromOneFrame",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FUAFMoverOutputCacheOneReadPerExecutionTest::RunTest(const FString& Parameters)
{
	using namespace UE::UAF::Mover;
	using namespace UE::UAF::Mover::Tests;

	FFrameProvider Provider;
	FOutputCache Cache;

	// First execution: only the sync state is asked for, so only it is copied, with one read
	const FMoverDataStructBase* Sync = Cache.Get(FMoverDefaultSyncState::StaticStruct(), Provider.Source());
	TestEqual(TEXT("First Get reads the frame once"), Provider.Calls, 1);
	TestEqual(TEXT("First Get returns the entry of the served frame"), SyncFrame(Sync), 1);
	TestEqual(TEXT("Only the asked-for type is subscribed"), Cache.NumSubscribedTypes(), 1);
	TestTrue(TEXT("The cache has a frame"), Cache.HasFrame());
	TestEqual(TEXT("The frame's time step is recorded"), Cache.GetFrameTimeStep().ServerFrame, 1);

	// Same execution, the source now serves a newer frame: a type first asked for after the fill is read on its own
	Provider.FrameToServe = 2;
	const FMoverDataStructBase* Pose = Cache.Get(FUAFMoverPose::StaticStruct(), Provider.Source());
	TestEqual(TEXT("A newly subscribed type costs one extra read this execution"), Provider.Calls, 2);
	TestEqual(TEXT("The late entry comes from the frame served at that read"), PoseFrame(Pose), 2);
	TestEqual(TEXT("The earlier entry is untouched by the late read"), SyncFrame(Cache.Get(FMoverDefaultSyncState::StaticStruct(), Provider.Source())), 1);
	TestEqual(TEXT("Asking again for a subscribed type does not read"), Provider.Calls, 2);
	TestEqual(TEXT("Both types are now subscribed"), Cache.NumSubscribedTypes(), 2);

	// Next execution: both types are subscribed, one read serves both, and the source changing frame between the two
	// Gets cannot split them because there is no second read
	Cache.Invalidate();
	Provider.FrameToServe = 3;
	Sync = Cache.Get(FMoverDefaultSyncState::StaticStruct(), Provider.Source());
	Provider.FrameToServe = 4;
	Pose = Cache.Get(FUAFMoverPose::StaticStruct(), Provider.Source());
	TestEqual(TEXT("Second execution reads once for both subscribed types"), Provider.Calls, 3);
	TestEqual(TEXT("Sync entry is from the single read's frame"), SyncFrame(Sync), 3);
	TestEqual(TEXT("Pose entry is from the same frame, not the frame served later"), PoseFrame(Pose), 3);
	TestEqual(TEXT("The frame's time step follows the fill"), Cache.GetFrameTimeStep().ServerFrame, 3);

	// Pointers stay good until the next Invalidate
	TestEqual(TEXT("A pointer from earlier in the execution still reads the same entry"), SyncFrame(Sync), 3);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUAFMoverOutputCacheNoFrameTest,
	"UAF.Mover.OutputCache.NoFrameYet",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FUAFMoverOutputCacheNoFrameTest::RunTest(const FString& Parameters)
{
	using namespace UE::UAF::Mover;
	using namespace UE::UAF::Mover::Tests;

	FFrameProvider Provider;
	Provider.bHasFrame = false;
	FOutputCache Cache;

	TestNull(TEXT("No frame gives no entry"), Cache.Get(FMoverDefaultSyncState::StaticStruct(), Provider.Source()));
	TestFalse(TEXT("No frame is recorded"), Cache.HasFrame());
	TestNull(TEXT("A second type in the same execution does not read again when there was no frame"), Cache.Get(FUAFMoverPose::StaticStruct(), Provider.Source()));
	TestEqual(TEXT("One read for the execution even without a frame"), Provider.Calls, 1);

	// The frame arrives: the next execution picks it up, with both types in the single read
	Cache.Invalidate();
	Provider.bHasFrame = true;
	Provider.FrameToServe = 5;
	TestEqual(TEXT("Entry available once a frame exists"), SyncFrame(Cache.Get(FMoverDefaultSyncState::StaticStruct(), Provider.Source())), 5);
	TestEqual(TEXT("The type asked for during the empty execution was subscribed and is in the same read"), PoseFrame(Cache.Get(FUAFMoverPose::StaticStruct(), Provider.Source())), 5);
	TestEqual(TEXT("One read in the execution that found the frame"), Provider.Calls, 2);

	// Fill-only: a null type reads the frame for its time step without subscribing anything
	Cache.Invalidate();
	Provider.FrameToServe = 6;
	TestNull(TEXT("A null type returns no entry"), Cache.Get(nullptr, Provider.Source()));
	TestTrue(TEXT("A null type still fills"), Cache.HasFrame());
	TestEqual(TEXT("The time step is that of the fill"), Cache.GetFrameTimeStep().ServerFrame, 6);
	TestEqual(TEXT("A null type subscribes nothing"), Cache.NumSubscribedTypes(), 2);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
