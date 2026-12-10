// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Blueprint/ScriptExceptionCapture.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Templates/Function.h"
#include "TmvMediaResidency.h"
#include "TmvMediaResidencyEditorSubsystem.h"

namespace UE::TmvMediaEditor::Tests
{
	static FString CaptureResidencyRaisedErrors(TFunction<void()>&& InCall)
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(InCall));
		return Capture.GetCapturedMessage();
	}

	static FTmvSharedTilePool::FDebugSlot MakeDebugSlot(int32 InOwnerId, FIntPoint InTile, FTmvSharedTilePool::EDebugSlotList InList, int32 InNextInList)
	{
		FTmvSharedTilePool::FDebugSlot Slot;
		Slot.OwnerId = InOwnerId;
		Slot.Tile = InTile;
		Slot.List = InList;
		Slot.NextInList = InNextInList;
		return Slot;
	}

	/**
	 * Five slots: owner 1 holds a visible and an evictable slot, owner 2 a visible one, owner 3 an evictable one, and
	 * one slot is free. The visible list is 2 -> 0, the evictable list 3 -> 4.
	 */
	static FTmvSharedTilePool::FDebugSnapshot MakeDebugSnapshot()
	{
		using EDebugSlotList = FTmvSharedTilePool::EDebugSlotList;

		FTmvSharedTilePool::FDebugSnapshot Snapshot;
		Snapshot.PoolId = 42;
		Snapshot.SlotBytes = 1024;
		Snapshot.NumOwners = 3;
		Snapshot.VisibleListHead = 2;
		Snapshot.EvictableListHead = 3;
		Snapshot.Slots =
		{
			MakeDebugSlot(1, FIntPoint(0, 0), EDebugSlotList::Visible, INDEX_NONE),
			MakeDebugSlot(INDEX_NONE, FIntPoint(INT32_MIN, INT32_MIN), EDebugSlotList::Free, INDEX_NONE),
			MakeDebugSlot(2, FIntPoint(3, 1), EDebugSlotList::Visible, 0),
			MakeDebugSlot(1, FIntPoint(1, 0), EDebugSlotList::Evictable, 4),
			MakeDebugSlot(3, FIntPoint(2, 2), EDebugSlotList::Evictable, INDEX_NONE),
		};
		return Snapshot;
	}

	static FTmvMediaMipBufferInfo MakeBuffer(int64 InBufferId, int64 InPoolId, int32 InOwnerId, int32 InFrameId, int32 InMipLevel, int32 InMipWidth)
	{
		FTmvMediaMipBufferInfo Buffer;
		Buffer.BufferId = InBufferId;
		Buffer.PoolId = InPoolId;
		Buffer.OwnerId = InOwnerId;
		Buffer.FrameId = InFrameId;
		Buffer.MipLevel = InMipLevel;
		Buffer.MipSize = FIntPoint(InMipWidth, InMipWidth / 2);
		return Buffer;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTmvMediaResidencyPoolInfoTest, "System.Plugins.TmvMedia.Residency.PoolInfo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTmvMediaResidencyPoolInfoTest::RunTest(const FString& Parameters)
{
	using namespace UE::TmvMediaEditor;

	const FTmvMediaTilePoolInfo Summary = Residency::MakeTilePoolInfo(Tests::MakeDebugSnapshot(), /*bInWithSlots*/ false);
	TestEqual(TEXT("Pool id"), Summary.PoolId, int64(42));
	TestEqual(TEXT("Slot count"), Summary.NumSlots, 5);
	TestEqual(TEXT("Visible slots"), Summary.NumVisibleSlots, 2);
	TestEqual(TEXT("Evictable slots"), Summary.NumEvictableSlots, 2);
	TestEqual(TEXT("Free slots"), Summary.NumFreeSlots, 1);
	TestTrue(TEXT("Slots are left out unless asked for"), Summary.Slots.IsEmpty());

	const FTmvMediaTilePoolInfo Pool = Residency::MakeTilePoolInfo(Tests::MakeDebugSnapshot(), /*bInWithSlots*/ true);
	if (!TestEqual(TEXT("Slots with the pool"), Pool.Slots.Num(), 5))
	{
		return false;
	}

	TestTrue(TEXT("Slot 0 visible"), Pool.Slots[0].State == ETmvMediaTileSlotState::Visible);
	TestTrue(TEXT("Slot 1 free"), Pool.Slots[1].State == ETmvMediaTileSlotState::Free);
	TestTrue(TEXT("Slot 3 evictable"), Pool.Slots[3].State == ETmvMediaTileSlotState::Evictable);
	TestEqual(TEXT("Free slot has no owner"), Pool.Slots[1].OwnerId, int32(INDEX_NONE));
	TestEqual(TEXT("Free slot has no tile"), Pool.Slots[1].Tile, FIntPoint(INDEX_NONE, INDEX_NONE));
	TestEqual(TEXT("Slot 2 tile"), Pool.Slots[2].Tile, FIntPoint(3, 1));
	TestEqual(TEXT("Slot 2 owner"), Pool.Slots[2].OwnerId, 2);

	// Ranks count from the head of each list.
	TestEqual(TEXT("Visible head rank"), Pool.Slots[2].LruRank, 0);
	TestEqual(TEXT("Visible second rank"), Pool.Slots[0].LruRank, 1);
	TestEqual(TEXT("Evictable head rank"), Pool.Slots[3].LruRank, 0);
	TestEqual(TEXT("Evictable second rank"), Pool.Slots[4].LruRank, 1);
	TestEqual(TEXT("Free slot rank"), Pool.Slots[1].LruRank, int32(INDEX_NONE));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTmvMediaResidencyOccupancyTest, "System.Plugins.TmvMedia.Residency.Occupancy", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTmvMediaResidencyOccupancyTest::RunTest(const FString& Parameters)
{
	using namespace UE::TmvMediaEditor;

	const FTmvMediaTilePoolInfo Pool = Residency::MakeTilePoolInfo(Tests::MakeDebugSnapshot(), /*bInWithSlots*/ true);

	// Owners 1 and 2 are mips 0 and 1 of frame 10, owner 3 is frame 11.
	const TArray<FTmvMediaMipBufferInfo> Buffers =
	{
		Tests::MakeBuffer(100, 42, 1, 10, 0, 1920),
		Tests::MakeBuffer(101, 42, 2, 10, 1, 960),
		Tests::MakeBuffer(102, 42, 3, 11, 0, 1920),
	};

	const FTmvMediaMipBufferOccupancy Occupancy = Residency::ComputeOccupancy(Buffers[0], Pool, Buffers);
	TestEqual(TEXT("Own slots"), Occupancy.NumOwnSlots, 2);
	TestEqual(TEXT("Same frame slots"), Occupancy.NumSameFrameSlots, 1);
	TestEqual(TEXT("Other frame slots"), Occupancy.NumOtherFrameSlots, 1);
	TestEqual(TEXT("Frames"), Occupancy.NumFrames, 2);

	// A buffer with no frame yet shares a frame with nobody.
	FTmvMediaMipBufferInfo NoFrame = Buffers[1];
	NoFrame.FrameId = INDEX_NONE;
	const FTmvMediaMipBufferOccupancy NoFrameOccupancy = Residency::ComputeOccupancy(NoFrame, Pool, Buffers);
	TestEqual(TEXT("No frame: own slots"), NoFrameOccupancy.NumOwnSlots, 1);
	TestEqual(TEXT("No frame: same frame slots"), NoFrameOccupancy.NumSameFrameSlots, 0);
	TestEqual(TEXT("No frame: other frame slots"), NoFrameOccupancy.NumOtherFrameSlots, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTmvMediaResidencyNewestBufferTest, "System.Plugins.TmvMedia.Residency.NewestBuffer", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTmvMediaResidencyNewestBufferTest::RunTest(const FString& Parameters)
{
	using namespace UE::TmvMediaEditor;

	// Frames 10 and 11 of a 1920 wide texture, frame 12 of a 1280 wide one.
	const TArray<FTmvMediaMipBufferInfo> Buffers =
	{
		Tests::MakeBuffer(100, 42, 1, 10, 0, 1920),
		Tests::MakeBuffer(101, 42, 2, 11, 0, 1920),
		Tests::MakeBuffer(102, 42, 3, 11, 1, 960),
		Tests::MakeBuffer(103, 42, 4, 12, 0, 1280),
	};

	auto FindId = [&Buffers](int32 InMipLevel, int32 InTextureWidth)
	{
		const FTmvMediaMipBufferInfo* Buffer = Residency::FindNewestBuffer(Buffers, InMipLevel, InTextureWidth);
		return Buffer ? Buffer->BufferId : int64(0);
	};

	TestEqual(TEXT("Finest mip of the texture's newest frame"), FindId(INDEX_NONE, 1920), int64(101));
	TestEqual(TEXT("Picked mip level on the newest frame"), FindId(1, 1920), int64(102));
	TestEqual(TEXT("Any width: the newest finest mip"), FindId(INDEX_NONE, 0), int64(103));
	TestEqual(TEXT("A width no buffer matches"), FindId(INDEX_NONE, 777), int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTmvMediaResidencySubsystemTest, "System.Plugins.TmvMedia.Residency.Subsystem", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTmvMediaResidencySubsystemTest::RunTest(const FString& Parameters)
{
	using namespace UE::TmvMediaEditor::Tests;

	UTmvMediaResidencyEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UTmvMediaResidencyEditorSubsystem>() : nullptr;
	if (!Subsystem)
	{
		AddError(TEXT("UTmvMediaResidencyEditorSubsystem is not available."));
		return false;
	}

	AddExpectedErrorPlain(TEXT("No shared tile pool has id"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("No virtualized mip buffer has id"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("GetTilePool raises for an unknown pool"), CaptureResidencyRaisedErrors([Subsystem]() { Subsystem->GetTilePool(-1); }).IsEmpty());
	TestFalse(TEXT("GetMipBufferOccupancy raises for an unknown buffer"), CaptureResidencyRaisedErrors([Subsystem]() { Subsystem->GetMipBufferOccupancy(-1); }).IsEmpty());

	if (!FSlateApplication::IsInitialized())
	{
		AddInfo(TEXT("No Slate application: the viewer part is skipped."));
		return true;
	}

	AddExpectedErrorPlain(TEXT("The TMV Media Texture Viewer isn't open"), EAutomationExpectedErrorFlags::Contains, 1);
	const bool bWasOpen = Subsystem->IsTextureViewerOpen();
	UMediaTexture* PreviousTexture = bWasOpen ? Subsystem->GetTextureViewerTexture() : nullptr;
	Subsystem->CloseTextureViewer();
	TestFalse(TEXT("Closed"), Subsystem->IsTextureViewerOpen());
	TestFalse(TEXT("GetTextureViewerTexture raises while closed"), CaptureResidencyRaisedErrors([Subsystem]() { Subsystem->GetTextureViewerTexture(); }).IsEmpty());

	Subsystem->OpenTextureViewer(nullptr);
	TestTrue(TEXT("Open"), Subsystem->IsTextureViewerOpen());
	TestTrue(TEXT("Opened without a texture"), CaptureResidencyRaisedErrors([this, Subsystem]() { TestNull(TEXT("No texture"), Subsystem->GetTextureViewerTexture()); }).IsEmpty());

	if (bWasOpen)
	{
		Subsystem->OpenTextureViewer(PreviousTexture);
	}
	else
	{
		Subsystem->CloseTextureViewer();
		TestFalse(TEXT("Closed again"), Subsystem->IsTextureViewerOpen());
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
