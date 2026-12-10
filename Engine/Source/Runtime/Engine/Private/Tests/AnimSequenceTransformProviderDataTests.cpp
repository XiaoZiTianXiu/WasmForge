// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimSequenceTransformProviderData.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSequenceTransformProviderBuilder.h"
#include "Animation/BlendSpace.h"
#include "Animation/MirrorDataTable.h"
#include "Animation/Skeleton.h"
#include "Components/InstancedSkinnedMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "ReferenceSkeleton.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimSequenceTransformProvider::Tests
{
	// A mesh whose skeleton can resolve a mirror table. The mesh itself has no bones, so bounds sweeps exit early.
	static USkeletalMesh* MakeMirrorableMesh()
	{
		USkeleton* Skeleton = NewObject<USkeleton>();
		{
			FReferenceSkeletonModifier Modifier(Skeleton);
			Modifier.Add(FMeshBoneInfo(TEXT("root"), TEXT("root"), INDEX_NONE), FTransform::Identity);
		}

		USkeletalMesh* Mesh = NewObject<USkeletalMesh>();
		Mesh->SetSkeleton(Skeleton);
		return Mesh;
	}

	static UMirrorDataTable* MakeMirrorTable(EAxis::Type MirrorAxis)
	{
		UMirrorDataTable* MirrorTable = NewObject<UMirrorDataTable>();
		MirrorTable->RowStruct = FMirrorTableRow::StaticStruct();
		MirrorTable->MirrorAxis = MirrorAxis;
		return MirrorTable;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceTransformProviderSnapshotTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.SnapshotLifecycle",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderSnapshotTest::RunTest(const FString& Parameters)
{
	const auto SetAuthoredDeclarations = [](UAnimSequenceTransformProviderData& Provider, int32 NumSequences, int32 NumLayers)
	{
		Provider.Sequences.SetNum(NumSequences);
		Provider.Layers.SetNum(FMath::Max(NumLayers, 1));
		Provider.Layers[0] = FAnimSequenceTransformProviderLayer();
	};

	UAnimSequenceTransformProviderData* Source = NewObject<UAnimSequenceTransformProviderData>();
	SetAuthoredDeclarations(*Source, 1, 2);

	UInstancedSkinnedMeshComponent* Owner = NewObject<UInstancedSkinnedMeshComponent>();
	UAnimSequenceTransformProviderDataInstance* Snapshot =
		UAnimSequenceTransformProviderDataInstance::CreateAnimSequenceTransformProviderDataInstance(Source, Owner);

	TestNotNull(TEXT("Snapshot is created"), Snapshot);
	if (!Snapshot)
	{
		return false;
	}

	TestEqual(TEXT("Snapshot retains source provenance"), Snapshot->ParentProvider.Get(), Source);
	TestEqual(TEXT("Snapshot is its own runtime root"), Snapshot->GetRootTransformProvider(), static_cast<UTransformProviderData*>(Snapshot));
	TestEqual(TEXT("Snapshot copies sequence declarations"), Snapshot->GetSequences().Num(), 1);
	TestEqual(TEXT("Snapshot copies layers"), Snapshot->GetNumLayers(), 2);
	TestTrue(TEXT("Declaration slot is active"), Snapshot->IsSequenceSlotActive(0));
	TestFalse(TEXT("Fresh snapshot does not request load-time track rebasing"), Snapshot->bNeedsPostLoadInit);

	const int32 TrackIndex = Snapshot->AllocateTrack();
	TestEqual(TEXT("First allocated track has stable index"), TrackIndex, 0);
	Owner->SetTransformProvider(Snapshot);

	UInstancedSkinnedMeshComponent* DuplicateOwner = DuplicateObject<UInstancedSkinnedMeshComponent>(Owner, GetTransientPackage());
	TestNotNull(TEXT("Owner duplicates"), DuplicateOwner);
	UAnimSequenceTransformProviderDataInstance* DuplicateSnapshot = DuplicateOwner
		? Cast<UAnimSequenceTransformProviderDataInstance>(DuplicateOwner->GetTransformProvider())
		: nullptr;
	TestNotNull(TEXT("Owned snapshot duplicates"), DuplicateSnapshot);
	if (DuplicateSnapshot)
	{
		TestNotEqual(TEXT("Duplicate owns an independent snapshot"), DuplicateSnapshot, Snapshot);
		TestEqual(TEXT("Duplicate snapshot has the duplicated owner"), DuplicateSnapshot->GetOuter(), static_cast<UObject*>(DuplicateOwner));
		TestTrue(TEXT("Duplicate preserves its active track index"), DuplicateSnapshot->TrackPools[0].IsActiveIndex(TrackIndex));
	}

	TArray<uint8> SerializedSnapshot;
	FObjectWriter SnapshotWriter(Snapshot, SerializedSnapshot);

	SetAuthoredDeclarations(*Source, 3, 1);

	UInstancedSkinnedMeshComponent* LoadedOwner = NewObject<UInstancedSkinnedMeshComponent>();
	UAnimSequenceTransformProviderDataInstance* LoadedSnapshot = NewObject<UAnimSequenceTransformProviderDataInstance>(LoadedOwner);
	FObjectReader SnapshotReader(LoadedSnapshot, SerializedSnapshot);
	LoadedSnapshot->PostLoad();
	TestEqual(TEXT("Serialized snapshot preserves sequences"), LoadedSnapshot->GetSequences().Num(), 1);
	TestEqual(TEXT("Serialized snapshot preserves layers"), LoadedSnapshot->GetNumLayers(), 2);
	TestTrue(TEXT("Serialized snapshot preserves its active track index"), LoadedSnapshot->TrackPools[0].IsActiveIndex(TrackIndex));
	TestTrue(TEXT("Loaded snapshot requests load-time track rebasing"), LoadedSnapshot->bNeedsPostLoadInit);
	TestTrue(TEXT("Loaded sequence slots are fully dirty for render synchronization"), LoadedSnapshot->SequenceSlots.GetNumDirtyTracks() == LoadedSnapshot->SequenceSlots.GetNumTracks());
	TestTrue(TEXT("Loaded track pools are fully dirty for render synchronization"), LoadedSnapshot->TrackPools[0].GetNumDirtyTracks() == LoadedSnapshot->TrackPools[0].GetNumTracks());

	TestFalse(TEXT("Missing blend space entries do not resolve"), LoadedSnapshot->IsBlendSpaceResolved(0));

#if WITH_EDITOR
	SetAuthoredDeclarations(*Snapshot, 2, 3);
	FPropertyChangedEvent PropertyChangedEvent(nullptr);
	Snapshot->PostEditChangeProperty(PropertyChangedEvent);
	TestEqual(TEXT("Local instance layer edits rebuild track pools"), Snapshot->TrackPools.Num(), 3);
	TestTrue(TEXT("Local instance sequence edits allocate declaration slots"), Snapshot->IsSequenceSlotActive(1));
	TestEqual(TEXT("Local instance BlendSpace edits rebuild caches"), Snapshot->BlendSpaceCaches.Num(), 0);
	Snapshot->SubmitChanges();
#endif

	const uint32 BoundsGenerationBeforeRestore = Snapshot->BoundsCache.GetNextGeneration();
	SetAuthoredDeclarations(*Snapshot, 1, 1);
	FObjectReader RestoreReader(Snapshot, SerializedSnapshot);
#if WITH_EDITOR
	Snapshot->PostEditUndo();
#else
	Snapshot->PostLoad();
#endif
	TestEqual(TEXT("Archive restore recovers serialized layers"), Snapshot->GetNumLayers(), 2);
	TestTrue(TEXT("Nontransaction restore preserves bounds generation monotonicity"), Snapshot->BoundsCache.GetNextGeneration() >= BoundsGenerationBeforeRestore);
	TestTrue(TEXT("Archive restore preserves active tracks"), Snapshot->TrackPools[0].IsActiveIndex(TrackIndex));
	TestTrue(TEXT("Archive restore fully dirties tracks"), Snapshot->TrackPools[0].GetNumDirtyTracks() == Snapshot->TrackPools[0].GetNumTracks());
	Snapshot->SubmitChanges();
	TestEqual(TEXT("Submit clears restored track dirtiness"), Snapshot->TrackPools[0].GetNumDirtyTracks(), 0);

	UAnimSequenceTransformProviderDataInstance* Rebuilt =
		UAnimSequenceTransformProviderDataInstance::CreateAnimSequenceTransformProviderDataInstance(Source, Owner);
	TestNotNull(TEXT("Replacement snapshot is created"), Rebuilt);
	if (Rebuilt)
	{
		TestEqual(TEXT("Replacement sees current source sequences"), Rebuilt->GetSequences().Num(), 3);
		TestEqual(TEXT("Replacement sees current source layers"), Rebuilt->GetNumLayers(), 1);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceTransformProviderMirrorBoundsTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.MirrorBounds",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderMirrorBoundsTest::RunTest(const FString& Parameters)
{
	UAnimSequence* Sequence = NewObject<UAnimSequence>();
	UInstancedSkinnedMeshComponent* Owner = NewObject<UInstancedSkinnedMeshComponent>();
	UAnimSequenceTransformProviderDataInstance* Instance = NewObject<UAnimSequenceTransformProviderDataInstance>(Owner);

	FAnimSequenceTransformProviderSequence Declaration;
	Declaration.Sequence = Sequence;
	Declaration.bMirrored = false;
	Instance->Sequences = { Declaration };
	Instance->bEnablePoseMirroring = true;
	// The opposite variant is only tracked when the table can mirror, so the instance needs a resolvable one.
	Instance->SkinnedAsset = UE::AnimSequenceTransformProvider::Tests::MakeMirrorableMesh();
	Instance->MirrorDataTable = UE::AnimSequenceTransformProvider::Tests::MakeMirrorTable(EAxis::X);
	if (!TestTrue(TEXT("Test instance can mirror"), Instance->CanMirror()))
	{
		return false;
	}

	const FBox SeedBox(FVector(-1.0), FVector(1.0));
	FAnimSequenceSlotData SlotData;
	SlotData.Bounds = FAnimSequenceSlotBounds::MakePending(FBoxSphereBounds(SeedBox), 10u);
	SlotData.OppositeMirrorBounds = FAnimSequenceSlotBounds::MakePending(FBoxSphereBounds(SeedBox), 11u);
	if (!TestEqual(TEXT("Slot allocates at zero"), Instance->SequenceSlots.AllocateTrack(SlotData), 0))
	{
		return false;
	}

	const auto MakeResult = [](bool bMirrored, uint32 Generation, const FBox& Box)
	{
		FAnimSequenceTransformProviderBoundsResult Result;
		Result.Bounds = FBoxSphereBounds(Box);
		Result.SequenceIndex = 0;
		Result.Generation = Generation;
		Result.bMirrored = bMirrored;
		Result.bPoseMirrored = bMirrored;
		Result.bHasAcceptedShapes = true;
		return Result;
	};

	const auto IsBox = [](const FBoxSphereBounds& Bounds, const FBox& Box)
	{
		return Bounds.GetBox().Min.Equals(Box.Min, UE_KINDA_SMALL_NUMBER) && Bounds.GetBox().Max.Equals(Box.Max, UE_KINDA_SMALL_NUMBER);
	};

	const FBox PrimaryBox(FVector(-10.0, -5.0, 0.0), FVector(20.0, 5.0, 30.0));
	const FBox MirroredBox(FVector(-20.0, -5.0, 0.0), FVector(10.0, 5.0, 30.0));
	const FBox StaleBox(FVector(-100.0), FVector(100.0));
	// Stale generations are queued around the valid results: if either were accepted, a variant would hold the stale box.
	Instance->PendingBoundsResults =
	{
		MakeResult(false, 10u, PrimaryBox),
		MakeResult(true, 11u, MirroredBox),
		MakeResult(true, 10u, StaleBox),
		MakeResult(false, 11u, StaleBox),
	};
	Instance->DrainPendingBounds(nullptr, LEVELTICK_All, 0.0f);

	const FAnimSequenceSlotData& Drained = Instance->SequenceSlots.GetData(0);
	TestTrue(TEXT("Primary result routes to the primary variant"), IsBox(Drained.Bounds.GetBounds(), PrimaryBox));
	TestTrue(TEXT("Primary fit completes as exact"), Drained.Bounds.IsExact());
	TestTrue(TEXT("Opposite result routes to the opposite variant"), IsBox(Drained.OppositeMirrorBounds.GetBounds(), MirroredBox));
	TestTrue(TEXT("Opposite fit completes as exact"), Drained.OppositeMirrorBounds.IsExact());
	TestEqual(TEXT("A completed fit releases its generation"), Drained.OppositeMirrorBounds.GetPendingGeneration(), 0u);
	const FBoxSphereBounds* CachedPrimary = Instance->BoundsCache.FindExactBounds(FAnimSequenceBoundsCache::MakeKey(Sequence, Declaration.RootMotionMode, false));
	const FBoxSphereBounds* CachedMirrored = Instance->BoundsCache.FindExactBounds(FAnimSequenceBoundsCache::MakeKey(Sequence, Declaration.RootMotionMode, true));
	TestTrue(TEXT("The unmirrored fit is cached under the unmirrored key"), CachedPrimary && IsBox(*CachedPrimary, PrimaryBox));
	TestTrue(TEXT("The mirrored fit is cached under the mirrored key"), CachedMirrored && IsBox(*CachedMirrored, MirroredBox));
	TestTrue(TEXT("Instance bounds include both variants"),
		Instance->SequenceBoundsUnion.GetBox().IsInsideOrOn(PrimaryBox.Min) && Instance->SequenceBoundsUnion.GetBox().IsInsideOrOn(MirroredBox.Min)
		&& !Instance->SequenceBoundsUnion.GetBox().IsInsideOrOn(StaleBox.Min));

	// A rejected fit ends the wait but keeps the seed; a result arriving after the fit finished is ignored.
	FAnimSequenceSlotData Rejecting = Instance->SequenceSlots.GetData(0);
	Rejecting.OppositeMirrorBounds = FAnimSequenceSlotBounds::MakePending(FBoxSphereBounds(MirroredBox), 12u);
	Instance->SequenceSlots.UpdateTrack(0, Rejecting, false);
	FAnimSequenceTransformProviderBoundsResult Rejected = MakeResult(true, 12u, FBox(ForceInit));
	Rejected.Bounds = FBoxSphereBounds(ForceInitToZero);
	Rejected.bHasAcceptedShapes = false;
	Instance->PendingBoundsResults = { Rejected, MakeResult(true, 12u, StaleBox) };
	Instance->DrainPendingBounds(nullptr, LEVELTICK_All, 0.0f);
	const FAnimSequenceSlotData& AfterRejection = Instance->SequenceSlots.GetData(0);
	TestTrue(TEXT("A rejected fit becomes approximate"), AfterRejection.OppositeMirrorBounds.GetState() == EAnimSequenceSlotBoundsState::Approximate);
	TestEqual(TEXT("A rejected fit releases its generation"), AfterRejection.OppositeMirrorBounds.GetPendingGeneration(), 0u);
	TestTrue(TEXT("A rejected fit keeps its seed"), IsBox(AfterRejection.OppositeMirrorBounds.GetBounds(), MirroredBox));
	TestTrue(TEXT("Rejection leaves the primary variant untouched"), IsBox(AfterRejection.Bounds.GetBounds(), PrimaryBox));

	Instance->bEnablePoseMirroring = false;
	FAnimSequenceSlotData Disabled = Instance->SequenceSlots.GetData(0);
	Disabled.OppositeMirrorBounds = FAnimSequenceSlotBounds::MakePending(FBoxSphereBounds(MirroredBox), 13u);
	Instance->SequenceSlots.UpdateTrack(0, Disabled, false);
	Instance->PendingBoundsResults = { MakeResult(true, 13u, StaleBox) };
	Instance->DrainPendingBounds(nullptr, LEVELTICK_All, 0.0f);
	TestTrue(TEXT("Opposite results are rejected without pose mirroring"),
		IsBox(Instance->SequenceSlots.GetData(0).OppositeMirrorBounds.GetBounds(), MirroredBox));

	// Pose mirroring on but nothing to mirror with: opposite results are rejected the same way.
	Instance->bEnablePoseMirroring = true;
	Instance->MirrorDataTable = nullptr;
	FAnimSequenceSlotData Unmirrorable = Instance->SequenceSlots.GetData(0);
	Unmirrorable.OppositeMirrorBounds = FAnimSequenceSlotBounds::MakePending(FBoxSphereBounds(MirroredBox), 14u);
	Instance->SequenceSlots.UpdateTrack(0, Unmirrorable, false);
	Instance->PendingBoundsResults = { MakeResult(true, 14u, StaleBox) };
	Instance->DrainPendingBounds(nullptr, LEVELTICK_All, 0.0f);
	TestTrue(TEXT("Opposite results are rejected when the table cannot mirror"),
		Instance->SequenceSlots.GetData(0).OppositeMirrorBounds.IsPending());
	Instance->bEnablePoseMirroring = false;

	Instance->RebuildSequenceSlotSummary();
	TestTrue(TEXT("Instance bounds exclude the opposite variant without pose mirroring"), IsBox(Instance->SequenceBoundsUnion, PrimaryBox));

	// With a resolvable table again, only pose mirroring decides whether the opposite variant is tracked.
	Instance->MirrorDataTable = UE::AnimSequenceTransformProvider::Tests::MakeMirrorTable(EAxis::X);
	TestTrue(TEXT("The instance can mirror again"), Instance->CanMirror());
	FAnimSequenceSlotData Resolved;
	Resolved.OppositeMirrorBounds = FAnimSequenceSlotBounds::MakePending(FBoxSphereBounds(StaleBox), 99u);
	Instance->BoundsCache.ResolveSlot(Resolved, Declaration, Instance->MakeBoundsContext());
	TestFalse(TEXT("Opposite variant is not tracked without pose mirroring"), Resolved.OppositeMirrorBounds.IsResolved());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceTransformProviderSlotTombstoneTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.SlotTombstones",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderSlotTombstoneTest::RunTest(const FString& Parameters)
{
	UInstancedSkinnedMeshComponent* Owner = NewObject<UInstancedSkinnedMeshComponent>();
	UAnimSequenceTransformProviderDataInstance* Instance = NewObject<UAnimSequenceTransformProviderDataInstance>(Owner);
	Instance->Layers = { FAnimSequenceTransformProviderLayer() };

	// Slot 0 is an authored declaration and slot 1 a user allocation that is released below.
	Instance->Sequences.SetNum(2);
	FAnimSequenceSlotData DeclarationSlot;
	DeclarationSlot.bUserAllocated = false;
	FAnimSequenceSlotData UserSlot;
	UserSlot.bUserAllocated = true;
	if (!TestEqual(TEXT("Declaration slot allocates at zero"), Instance->SequenceSlots.AllocateTrack(DeclarationSlot), 0)
		|| !TestEqual(TEXT("User slot allocates at one"), Instance->SequenceSlots.AllocateTrack(UserSlot), 1))
	{
		return false;
	}

	// A live entry makes the release observable: reconciliation treats an inactive slot with a sequence as authored.
	Instance->Sequences[1].Sequence = NewObject<UAnimSequence>();
	TestTrue(TEXT("User slot releases"), Instance->DeallocateSequence(1));
	TestFalse(TEXT("Released slot is a tombstone"), Instance->IsSequenceSlotActive(1));
	TestEqual(TEXT("Released slot keeps its index"), Instance->GetSequences().Num(), 2);
	TestNull(TEXT("Released slot clears its entry"), Instance->GetSequences()[1].Sequence.Get());

	// The next submit checks blends against every slot released since the previous one, even after reuse.
	TestEqual(TEXT("Released slot index is reused"), Instance->SequenceSlots.AllocateTrackAt(1, UserSlot), 1);
	TestTrue(TEXT("A reused slot is still checked as released"), Instance->SequenceSlotsReleasedSinceSubmit.Contains(1));
	Instance->SequenceSlots.DeallocateTrack(1);

	Instance->BoundsCache.RestoreNextGeneration(42u);
	TArray<uint8> SerializedInstance;
	FObjectWriter InstanceWriter(Instance, SerializedInstance);

	UInstancedSkinnedMeshComponent* LoadedOwner = NewObject<UInstancedSkinnedMeshComponent>();
	UAnimSequenceTransformProviderDataInstance* Loaded = NewObject<UAnimSequenceTransformProviderDataInstance>(LoadedOwner);
	FObjectReader InstanceReader(Loaded, SerializedInstance);
	Loaded->PostLoad();
	TestTrue(TEXT("Load keeps the declaration slot"), Loaded->IsSequenceSlotActive(0) && !Loaded->SequenceSlots.GetData(0).bUserAllocated);
	TestFalse(TEXT("Load keeps the released slot a tombstone"), Loaded->IsSequenceSlotActive(1));
	TestTrue(TEXT("Load restores the bounds generation counter"), Loaded->BoundsCache.GetNextGeneration() >= 42u);

	// PostDuplicate, editor rebuilds, and undo all reconcile through this path.
	Instance->RebuildSnapshotDerivedState();
	TestFalse(TEXT("Rebuild keeps the released slot a tombstone"), Instance->IsSequenceSlotActive(1));

	Instance->Sequences.AddDefaulted();
	Instance->RebuildSnapshotDerivedState();
	TestTrue(TEXT("Rebuild allocates a newly declared slot"), Instance->IsSequenceSlotActive(2) && !Instance->SequenceSlots.GetData(2).bUserAllocated);
	TestFalse(TEXT("New declarations leave the released slot a tombstone"), Instance->IsSequenceSlotActive(1));

	// Shrinking deactivates the trailing declaration but the pool keeps its size, so re-declaring it lands inside the pool.
	AddExpectedMessage(TEXT("deactivated 1 invalid sequence slots"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
	Instance->Sequences.SetNum(2);
	Instance->RebuildSnapshotDerivedState();
	TestFalse(TEXT("Shrinking deactivates the removed declaration"), Instance->IsSequenceSlotActive(2));

	FAnimSequenceTransformProviderSequence Redeclared;
	Redeclared.Sequence = NewObject<UAnimSequence>();
	Instance->Sequences.Add(Redeclared);
	Instance->RebuildSnapshotDerivedState();
	TestTrue(TEXT("Re-declaring an authored entry reactivates its slot"), Instance->IsSequenceSlotActive(2) && !Instance->SequenceSlots.GetData(2).bUserAllocated);
	TestFalse(TEXT("Re-declaring leaves the released slot a tombstone"), Instance->IsSequenceSlotActive(1));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceTransformProviderEnableStateTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.EnableState",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderEnableStateTest::RunTest(const FString& Parameters)
{
	UInstancedSkinnedMeshComponent* Owner = NewObject<UInstancedSkinnedMeshComponent>();
	UAnimSequenceTransformProviderDataInstance* Instance = NewObject<UAnimSequenceTransformProviderDataInstance>(Owner);
	Instance->SkinnedAsset = UE::AnimSequenceTransformProvider::Tests::MakeMirrorableMesh();
	Instance->Layers = { FAnimSequenceTransformProviderLayer() };

	// Slot 0 declares a sequence, slot 1 is an authored empty declaration.
	Instance->Sequences.SetNum(2);
	Instance->Sequences[0].Sequence = NewObject<UAnimSequence>();
	Instance->RebuildSnapshotDerivedState();
	TestTrue(TEXT("Both declarations are active"), Instance->IsSequenceSlotActive(0) && Instance->IsSequenceSlotActive(1));
	TestFalse(TEXT("Disabled without tracks"), Instance->IsEnabled());

	const int32 Track = Instance->AllocateTrack();
	TestNotEqual(TEXT("Track allocates"), Track, int32(INDEX_NONE));
	TestFalse(TEXT("An empty active declaration disables"), Instance->IsEnabled());

	Instance->Sequences[1].Sequence = NewObject<UAnimSequence>();
	Instance->RebuildSnapshotDerivedState();
	TestTrue(TEXT("Enabled once every active declaration has a sequence"), Instance->IsEnabled());

	Instance->Sequences[1].Sequence = nullptr;
	Instance->RebuildSnapshotDerivedState();
	TestFalse(TEXT("Emptying a declaration disables again"), Instance->IsEnabled());

	Instance->DeallocateTrack(Track);
	Instance->Sequences[1].Sequence = NewObject<UAnimSequence>();
	Instance->RebuildSnapshotDerivedState();
	TestTrue(TEXT("Released tracks keep the pool, so the instance stays enabled"), Instance->IsEnabled());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceTransformProviderParentBoundsTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.ParentBounds",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderParentBoundsTest::RunTest(const FString& Parameters)
{
	// Loaded snapshots do not serialize bounds, so declarations shared with the parent must start from its cooked bounds.
	const auto IsSameBounds = [](const FBoxSphereBounds& A, const FBoxSphereBounds& B)
	{
		return A.Origin.Equals(B.Origin) && A.BoxExtent.Equals(B.BoxExtent) && FMath::IsNearlyEqual(A.SphereRadius, B.SphereRadius);
	};

	const FBoxSphereBounds CookedBounds(FVector(1.0, 2.0, 3.0), FVector(40.0, 50.0, 60.0), 100.0);
	const FBoxSphereBounds CookedConservativeBounds(FVector::ZeroVector, FVector(200.0), 400.0);

	FAnimSequenceTransformProviderSequence SharedEntry;
	SharedEntry.Sequence = NewObject<UAnimSequence>();
	FAnimSequenceTransformProviderSequence LocalEntry;
	LocalEntry.Sequence = NewObject<UAnimSequence>();
	FAnimSequenceTransformProviderSequence MirroredEntry;
	MirroredEntry.Sequence = NewObject<UAnimSequence>();
	MirroredEntry.bMirrored = true;

	// The parent's mirrored sweep used a table the instance does not share, so it must not be reused.
	USkeletalMesh* MirrorableMesh = UE::AnimSequenceTransformProvider::Tests::MakeMirrorableMesh();
	UAnimSequenceTransformProviderData* Parent = NewObject<UAnimSequenceTransformProviderData>();
	Parent->SkinnedAsset = MirrorableMesh;
	Parent->MirrorDataTable = UE::AnimSequenceTransformProvider::Tests::MakeMirrorTable(EAxis::X);
	Parent->Sequences = { SharedEntry, MirroredEntry };
	Parent->CachedData.SequenceBounds = { CookedBounds, CookedBounds };
	Parent->CachedData.ConservativeBounds = CookedConservativeBounds;

	UInstancedSkinnedMeshComponent* Owner = NewObject<UInstancedSkinnedMeshComponent>();
	UAnimSequenceTransformProviderDataInstance* Instance = NewObject<UAnimSequenceTransformProviderDataInstance>(Owner);
	Instance->ParentProvider = Parent;
	Instance->SkinnedAsset = MirrorableMesh;
	Instance->Layers = { FAnimSequenceTransformProviderLayer() };
	Instance->Sequences = { SharedEntry, LocalEntry, MirroredEntry };

	FAnimSequenceSlotData DeclarationSlot;
	DeclarationSlot.bUserAllocated = false;
	for (int32 SequenceIndex = 0; SequenceIndex < Instance->Sequences.Num(); ++SequenceIndex)
	{
		if (!TestEqual(TEXT("Declaration slot allocates at its sequence index"), Instance->SequenceSlots.AllocateTrack(DeclarationSlot), SequenceIndex))
		{
			return false;
		}
	}

	Instance->RebuildSnapshotDerivedState();

	const FAnimSequenceSlotData& SharedSlot = Instance->SequenceSlots.GetData(0);
	TestTrue(TEXT("Shared declaration starts from the parent's cooked bounds"), IsSameBounds(SharedSlot.Bounds.GetBounds(), CookedBounds));
	TestTrue(TEXT("Cooked bounds are exact"), SharedSlot.Bounds.IsExact());

	const FAnimSequenceSlotData& LocalSlot = Instance->SequenceSlots.GetData(1);
	TestTrue(TEXT("Parent conservative bounds seed entries it does not cook"), IsSameBounds(LocalSlot.Bounds.GetBounds(), CookedConservativeBounds));
	TestTrue(TEXT("Seeded entries wait for a GPU fit"), LocalSlot.Bounds.IsPending());

	const FAnimSequenceSlotData& MirroredSlot = Instance->SequenceSlots.GetData(2);
	TestTrue(TEXT("Mirrored bounds swept with another table are not reused"), IsSameBounds(MirroredSlot.Bounds.GetBounds(), CookedConservativeBounds));
	TestFalse(TEXT("Mirrored bounds swept with another table are not exact"), MirroredSlot.Bounds.IsExact());

	// Sharing the parent's table makes its mirrored sweep valid for the snapshot.
	Instance->MirrorDataTable = Parent->MirrorDataTable;
	Instance->RebuildSnapshotDerivedState();
	TestTrue(TEXT("Mirrored bounds swept with the same table are reused"), IsSameBounds(Instance->SequenceSlots.GetData(2).Bounds.GetBounds(), CookedBounds));
	TestTrue(TEXT("Mirrored bounds swept with the same table are exact"), Instance->SequenceSlots.GetData(2).Bounds.IsExact());

	// Cooked bounds describe the parent's mesh, so a snapshot of another mesh must not use them.
	Parent->SkinnedAsset = NewObject<USkeletalMesh>();
	Instance->RebuildSnapshotDerivedState();
	TestFalse(TEXT("Cooked bounds of another mesh are not reused"), Instance->SequenceSlots.GetData(0).Bounds.IsExact());
	TestFalse(TEXT("Conservative bounds of another mesh do not seed the snapshot"), IsSameBounds(Instance->ConservativeBoundsSeed, CookedConservativeBounds));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceTransformProviderEffectiveMirrorTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.EffectiveMirror",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderEffectiveMirrorTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTransformProvider::Tests;

	USkeletalMesh* MirrorableMesh = MakeMirrorableMesh();
	UMirrorDataTable* MirrorTable = MakeMirrorTable(EAxis::X);
	UMirrorDataTable* NoAxisTable = MakeMirrorTable(EAxis::None);
	TestFalse(TEXT("A missing table cannot resolve"), FAnimSequenceMirrorSnapshot::CanResolve(nullptr, MirrorableMesh));
	TestFalse(TEXT("A missing mesh cannot resolve"), FAnimSequenceMirrorSnapshot::CanResolve(MirrorTable, nullptr));
	TestFalse(TEXT("A mesh without a skeleton cannot resolve"), FAnimSequenceMirrorSnapshot::CanResolve(MirrorTable, NewObject<USkeletalMesh>()));
	TestFalse(TEXT("A table without an axis cannot resolve"), FAnimSequenceMirrorSnapshot::CanResolve(NoAxisTable, MirrorableMesh));
	TestTrue(TEXT("A table with an axis resolves against a skeleton with bones"), FAnimSequenceMirrorSnapshot::CanResolve(MirrorTable, MirrorableMesh));
	TestTrue(TEXT("Resolvability matches the built snapshot"), FAnimSequenceMirrorSnapshot::Build(MirrorTable, MirrorableMesh).IsValid());

	const auto IsSameBounds = [](const FBoxSphereBounds& A, const FBoxSphereBounds& B)
	{
		return A.Origin.Equals(B.Origin) && A.BoxExtent.Equals(B.BoxExtent) && FMath::IsNearlyEqual(A.SphereRadius, B.SphereRadius);
	};

	const FBoxSphereBounds CookedBounds(FVector(1.0, 2.0, 3.0), FVector(40.0, 50.0, 60.0), 100.0);
	UAnimSequence* Sequence = NewObject<UAnimSequence>();
	FAnimSequenceTransformProviderSequence UnmirroredEntry;
	UnmirroredEntry.Sequence = Sequence;
	FAnimSequenceTransformProviderSequence MirroredEntry;
	MirroredEntry.Sequence = Sequence;
	MirroredEntry.bMirrored = true;

	// The parent's table cannot resolve, so its mirrored entry was cooked unmirrored.
	UAnimSequenceTransformProviderData* Parent = NewObject<UAnimSequenceTransformProviderData>();
	Parent->SkinnedAsset = MirrorableMesh;
	Parent->MirrorDataTable = NoAxisTable;
	Parent->Sequences = { MirroredEntry };
	Parent->CachedData.SequenceBounds = { CookedBounds };
	Parent->CachedData.ConservativeBounds = CookedBounds;

	UInstancedSkinnedMeshComponent* Owner = NewObject<UInstancedSkinnedMeshComponent>();
	UAnimSequenceTransformProviderDataInstance* Instance = NewObject<UAnimSequenceTransformProviderDataInstance>(Owner);
	Instance->ParentProvider = Parent;
	Instance->SkinnedAsset = MirrorableMesh;
	Instance->MirrorDataTable = MirrorTable;
	Instance->Layers = { FAnimSequenceTransformProviderLayer() };
	Instance->Sequences = { UnmirroredEntry, MirroredEntry };

	FAnimSequenceSlotData DeclarationSlot;
	DeclarationSlot.bUserAllocated = false;
	for (int32 SequenceIndex = 0; SequenceIndex < Instance->Sequences.Num(); ++SequenceIndex)
	{
		if (!TestEqual(TEXT("Declaration slot allocates at its sequence index"), Instance->SequenceSlots.AllocateTrack(DeclarationSlot), SequenceIndex))
		{
			return false;
		}
	}

	Instance->RebuildSnapshotDerivedState();
	TestTrue(TEXT("An unmirrored entry reuses a mirrored sweep that could not mirror"), IsSameBounds(Instance->SequenceSlots.GetData(0).Bounds.GetBounds(), CookedBounds));
	TestTrue(TEXT("The shared unmirrored sweep is exact"), Instance->SequenceSlots.GetData(0).Bounds.IsExact());
	TestFalse(TEXT("An entry that mirrors does not reuse an unmirrored sweep"), Instance->SequenceSlots.GetData(1).Bounds.IsExact());

	// Without a table, a mirrored result was swept unmirrored and answers unmirrored lookups too.
	Instance->MirrorDataTable = nullptr;
	Instance->BoundsCache.ResetCache();
	FAnimSequenceSlotData PendingSlot = Instance->SequenceSlots.GetData(1);
	PendingSlot.Bounds = FAnimSequenceSlotBounds::MakePending(Instance->GetProvisionalBoundsSeed(), 7u);
	Instance->SequenceSlots.UpdateTrack(1, PendingSlot, false);

	const FBox ResultBox(FVector(-5.0), FVector(5.0));
	FAnimSequenceTransformProviderBoundsResult Result;
	Result.Bounds = FBoxSphereBounds(ResultBox);
	Result.SequenceIndex = 1;
	Result.Generation = 7u;
	Result.bMirrored = true;
	Result.bHasAcceptedShapes = true;
	Instance->PendingBoundsResults = { Result };
	Instance->DrainPendingBounds(nullptr, LEVELTICK_All, 0.0f);

	const FBoxSphereBounds* SharedBounds = Instance->BoundsCache.FindExactBounds(FAnimSequenceBoundsCache::MakeKey(Sequence, UnmirroredEntry.RootMotionMode, false));
	if (TestNotNull(TEXT("An unmirrored lookup hits the unresolvable mirrored result"), SharedBounds))
	{
		TestTrue(TEXT("The shared result is the swept bounds"), IsSameBounds(*SharedBounds, FBoxSphereBounds(ResultBox)));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceBoundsCacheTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.BoundsCache",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceBoundsCacheTest::RunTest(const FString& Parameters)
{
	const auto IsSameBounds = [](const FBoxSphereBounds& A, const FBoxSphereBounds& B)
	{
		return A.Origin.Equals(B.Origin) && A.BoxExtent.Equals(B.BoxExtent) && FMath::IsNearlyEqual(A.SphereRadius, B.SphereRadius);
	};

	const FBoxSphereBounds Seed(FVector::ZeroVector, FVector(500.0), 900.0);
	const FBoxSphereBounds PrimaryExact(FVector(1.0), FVector(10.0), 20.0);
	const FBoxSphereBounds OppositeExact(FVector(-1.0), FVector(11.0), 21.0);
	UAnimSequence* Sequence = NewObject<UAnimSequence>();

	// Resolution: every combination of mirror resolvability, pose mirroring, declared mirror state and cache contents.
	int32 NumCases = 0;
	for (uint32 Bits = 0; Bits < (1u << 5); ++Bits)
	{
		const bool bCanMirror = (Bits & (1u << 0)) != 0;
		const bool bPoseMirroring = (Bits & (1u << 1)) != 0;
		const bool bDeclaredMirrored = (Bits & (1u << 2)) != 0;
		const bool bPrimaryCached = (Bits & (1u << 3)) != 0;
		const bool bOppositeCached = (Bits & (1u << 4)) != 0;

		FAnimSequenceTransformProviderSequence Entry;
		Entry.Sequence = Sequence;
		Entry.bMirrored = bDeclaredMirrored;

		FAnimSequenceBoundsCache::FContext Context;
		Context.bCanMirror = bCanMirror;
		Context.bPoseMirroring = bPoseMirroring;
		Context.Seed = Seed;

		const bool bPrimaryPoseMirrored = bDeclaredMirrored && bCanMirror;
		const bool bTrackOpposite = bPoseMirroring && bCanMirror;
		const bool bOppositePoseMirrored = !bDeclaredMirrored;

		FAnimSequenceBoundsCache Cache;
		if (bPrimaryCached)
		{
			Cache.AddExactBounds(FAnimSequenceBoundsCache::MakeKey(Sequence, Entry.RootMotionMode, bPrimaryPoseMirrored), PrimaryExact);
		}
		if (bOppositeCached && bTrackOpposite)
		{
			Cache.AddExactBounds(FAnimSequenceBoundsCache::MakeKey(Sequence, Entry.RootMotionMode, bOppositePoseMirrored), OppositeExact);
		}

		FAnimSequenceSlotData Slot;
		const uint32 FirstGeneration = Cache.GetNextGeneration();
		const bool bResolved = Cache.ResolveSlot(Slot, Entry, Context);
		const FString Case = FString::Printf(TEXT("case 0x%02x"), Bits);
		++NumCases;

		TestTrue(*(Case + TEXT(": the declared variant resolves")), bResolved && Slot.Bounds.IsResolved());
		if (bPrimaryCached)
		{
			TestTrue(*(Case + TEXT(": a cached declared pose is exact")), Slot.Bounds.IsExact() && IsSameBounds(Slot.Bounds.GetBounds(), PrimaryExact));
		}
		else
		{
			TestTrue(*(Case + TEXT(": an uncached declared pose waits on a fit with the seed")), Slot.Bounds.IsPending() && IsSameBounds(Slot.Bounds.GetBounds(), Seed));
		}

		if (!bTrackOpposite)
		{
			TestFalse(*(Case + TEXT(": the opposite pose is not tracked when it cannot differ")), Slot.OppositeMirrorBounds.IsResolved());
		}
		else if (bOppositeCached)
		{
			TestTrue(*(Case + TEXT(": a cached opposite pose is exact")), Slot.OppositeMirrorBounds.IsExact() && IsSameBounds(Slot.OppositeMirrorBounds.GetBounds(), OppositeExact));
		}
		else
		{
			TestTrue(*(Case + TEXT(": an uncached opposite pose waits on a fit")), Slot.OppositeMirrorBounds.IsPending());
		}

		const uint32 NumPending = (Slot.Bounds.IsPending() ? 1u : 0u) + (Slot.OppositeMirrorBounds.IsPending() ? 1u : 0u);
		TestEqual(*(Case + TEXT(": each pending variant takes a new generation")), Cache.GetNextGeneration() - FirstGeneration, NumPending);
		if (Slot.Bounds.IsPending() && Slot.OppositeMirrorBounds.IsPending())
		{
			TestNotEqual(*(Case + TEXT(": variants never share a generation")), Slot.Bounds.GetPendingGeneration(), Slot.OppositeMirrorBounds.GetPendingGeneration());
		}
	}
	TestEqual(TEXT("Every resolution case was checked"), NumCases, 32);

	// Resolution without anything to use.
	{
		FAnimSequenceBoundsCache Cache;
		FAnimSequenceBoundsCache::FContext NoSeed;
		FAnimSequenceTransformProviderSequence Entry;
		Entry.Sequence = Sequence;
		FAnimSequenceSlotData Slot;
		TestFalse(TEXT("Without exact bounds or a seed the slot does not resolve"), Cache.ResolveSlot(Slot, Entry, NoSeed));

		FAnimSequenceTransformProviderSequence EmptyEntry;
		FAnimSequenceBoundsCache::FContext WithSeed;
		WithSeed.Seed = Seed;
		TestFalse(TEXT("An entry without a sequence does not resolve"), Cache.ResolveSlot(Slot, EmptyEntry, WithSeed));
		TestEqual(TEXT("Unresolved slots take no generation"), Cache.GetNextGeneration(), 1u);
	}

	// Fit results: one result per generation, applied only to the pending variant it targets.
	{
		FAnimSequenceTransformProviderSequence Entry;
		Entry.Sequence = Sequence;
		FAnimSequenceBoundsCache::FContext Context;
		Context.bCanMirror = true;
		Context.bPoseMirroring = true;
		Context.Seed = Seed;

		FAnimSequenceBoundsCache Cache;
		FAnimSequenceSlotData Slot;
		Cache.ResolveSlot(Slot, Entry, Context);
		const uint32 PrimaryGeneration = Slot.Bounds.GetPendingGeneration();
		const uint32 OppositeGeneration = Slot.OppositeMirrorBounds.GetPendingGeneration();

		const auto MakeResult = [](bool bMirrored, uint32 Generation, const FBoxSphereBounds& Bounds, bool bAccepted)
		{
			FAnimSequenceTransformProviderBoundsResult Result;
			Result.Bounds = Bounds;
			Result.Generation = Generation;
			Result.bMirrored = bMirrored;
			Result.bPoseMirrored = bMirrored;
			Result.bHasAcceptedShapes = bAccepted;
			return Result;
		};

		TestFalse(TEXT("A stale generation is ignored"), Cache.ApplyFitResult(Slot, Entry, Context, MakeResult(false, PrimaryGeneration + 100u, PrimaryExact, true)));
		TestFalse(TEXT("A result aimed at the other variant's generation is ignored"), Cache.ApplyFitResult(Slot, Entry, Context, MakeResult(false, OppositeGeneration, PrimaryExact, true)));

		TestTrue(TEXT("Ignored results leave the fit pending"), Slot.Bounds.IsPending() && Slot.Bounds.GetPendingGeneration() == PrimaryGeneration);

		TestTrue(TEXT("An accepted result applies"), Cache.ApplyFitResult(Slot, Entry, Context, MakeResult(false, PrimaryGeneration, PrimaryExact, true)));
		TestTrue(TEXT("An accepted fit is exact"), Slot.Bounds.IsExact() && IsSameBounds(Slot.Bounds.GetBounds(), PrimaryExact));
		TestEqual(TEXT("A finished fit holds no generation"), Slot.Bounds.GetPendingGeneration(), 0u);
		const FBoxSphereBounds* Cached = Cache.FindExactBounds(FAnimSequenceBoundsCache::MakeKey(Sequence, Entry.RootMotionMode, false));
		TestTrue(TEXT("An accepted fit is cached under the swept pose"), Cached && IsSameBounds(*Cached, PrimaryExact));
		TestFalse(TEXT("A second result for a finished fit is ignored"), Cache.ApplyFitResult(Slot, Entry, Context, MakeResult(false, PrimaryGeneration, Seed, true)));

		TestTrue(TEXT("A rejected result applies"), Cache.ApplyFitResult(Slot, Entry, Context, MakeResult(true, OppositeGeneration, FBoxSphereBounds(ForceInitToZero), false)));
		TestTrue(TEXT("A rejected fit keeps its seed as approximate"),
			Slot.OppositeMirrorBounds.GetState() == EAnimSequenceSlotBoundsState::Approximate && IsSameBounds(Slot.OppositeMirrorBounds.GetBounds(), Seed));
		TestNull(TEXT("A rejected fit is not cached"), Cache.FindExactBounds(FAnimSequenceBoundsCache::MakeKey(Sequence, Entry.RootMotionMode, true)));

		// A re-resolved slot takes a new generation, so a result for the fit it replaced is stale.
		FAnimSequenceSlotData Reresolved;
		Cache.ResetCache();
		Cache.ResolveSlot(Reresolved, Entry, Context);
		const uint32 ReplacedGeneration = Reresolved.Bounds.GetPendingGeneration();
		Cache.ResolveSlot(Reresolved, Entry, Context);
		TestNotEqual(TEXT("Re-resolving takes a new generation"), Reresolved.Bounds.GetPendingGeneration(), ReplacedGeneration);
		TestFalse(TEXT("A result for the replaced fit is stale"), Cache.ApplyFitResult(Reresolved, Entry, Context, MakeResult(false, ReplacedGeneration, PrimaryExact, true)));

		// The cache keys on what the renderer actually swept: a mirror request it played unmirrored is not a mirrored pose.
		{
			FAnimSequenceBoundsCache UnmirroredCache;
			FAnimSequenceTransformProviderSequence MirroredEntry = Entry;
			MirroredEntry.bMirrored = true;
			FAnimSequenceSlotData MirroredSlot;
			UnmirroredCache.ResolveSlot(MirroredSlot, MirroredEntry, Context);
			FAnimSequenceTransformProviderBoundsResult PlayedUnmirrored = MakeResult(true, MirroredSlot.Bounds.GetPendingGeneration(), PrimaryExact, true);
			PlayedUnmirrored.bPoseMirrored = false;
			TestTrue(TEXT("A fit played unmirrored still completes the mirrored variant"), UnmirroredCache.ApplyFitResult(MirroredSlot, MirroredEntry, Context, PlayedUnmirrored));
			TestNull(TEXT("A fit played unmirrored is not cached as mirrored"), UnmirroredCache.FindExactBounds(FAnimSequenceBoundsCache::MakeKey(Sequence, Entry.RootMotionMode, true)));
			TestNotNull(TEXT("A fit played unmirrored is cached as unmirrored"), UnmirroredCache.FindExactBounds(FAnimSequenceBoundsCache::MakeKey(Sequence, Entry.RootMotionMode, false)));
		}

		// Without pose mirroring, opposite results are never applied.
		FAnimSequenceBoundsCache::FContext NoPoseMirroring = Context;
		NoPoseMirroring.bPoseMirroring = false;
		FAnimSequenceSlotData Unmirrored;
		Unmirrored.OppositeMirrorBounds = FAnimSequenceSlotBounds::MakePending(Seed, 77u);
		TestFalse(TEXT("Opposite results are ignored without pose mirroring"), Cache.ApplyFitResult(Unmirrored, Entry, NoPoseMirroring, MakeResult(true, 77u, OppositeExact, true)));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceTransformProviderBuilderEmptyBlendSpaceTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.BuilderEmptyBlendSpace",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderBuilderEmptyBlendSpaceTest::RunTest(const FString& Parameters)
{
	// Instances never resolve an empty blend space, so the builder must reject it rather than build an instance with no render proxy.
	const auto HasEmptyBlendSpaceError = [](const TArray<FText>& Errors)
	{
		return Errors.ContainsByPredicate([](const FText& Error)
		{
			return Error.ToString().Contains(TEXT("has no samples"));
		});
	};

	UAnimSequenceTransformProviderBuilder* Builder = UAnimSequenceTransformProviderBuilder::MakeBuilder(nullptr);

	TArray<FText> Errors;
	Builder->Validate(Errors);
	TestFalse(TEXT("No blend space error without blend spaces"), HasEmptyBlendSpaceError(Errors));

	FAnimSequenceTransformProviderBlendSpace EmptyBlendSpace;
	EmptyBlendSpace.BlendSpace = NewObject<UBlendSpace>();
	TestTrue(TEXT("Blend space has no samples"), EmptyBlendSpace.BlendSpace->GetBlendSamples().IsEmpty());
	TestEqual(TEXT("Empty blend space is accepted by AddBlendSpace"), Builder->AddBlendSpace(EmptyBlendSpace), 0);

	TestFalse(TEXT("Builder with an empty blend space does not validate"), Builder->Validate(Errors));
	TestTrue(TEXT("Builder reports the empty blend space"), HasEmptyBlendSpaceError(Errors));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAnimSequenceTransformProviderBoundsMatrixTest,
	"System.Engine.Animation.AnimSequenceTransformProviderData.BoundsMatrix",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTransformProviderBoundsMatrixTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTransformProvider::Tests;

	// Every lifecycle event under every combination of mirror table, pose mirroring and parent cooked data, checked against
	// the bounds invariants rather than hand-written expectations.
	enum class EEvent : uint8
	{
		Create,
		Load,
		Duplicate,
		Edit,
		ToggleMirrorTable,
		AllocateRelease,
		ReadbackAccepted,
		ReadbackRejected,
		ReadbackStale,
		Num
	};
	const TCHAR* EventNames[] = { TEXT("create"), TEXT("load"), TEXT("duplicate"), TEXT("edit"), TEXT("toggle table"), TEXT("allocate/release"),
		TEXT("readback accepted"), TEXT("readback rejected"), TEXT("readback stale") };
	static_assert(UE_ARRAY_COUNT(EventNames) == static_cast<int32>(EEvent::Num));

	const auto IsSameBounds = [](const FBoxSphereBounds& A, const FBoxSphereBounds& B)
	{
		return A.Origin.Equals(B.Origin) && A.BoxExtent.Equals(B.BoxExtent) && FMath::IsNearlyEqual(A.SphereRadius, B.SphereRadius);
	};

	const FBoxSphereBounds MeshBounds(FVector::ZeroVector, FVector(100.0), 180.0);
	const FBoxSphereBounds CookedA(FVector(1.0), FVector(20.0), 40.0);
	const FBoxSphereBounds CookedB(FVector(-1.0), FVector(25.0), 45.0);
	const FBoxSphereBounds FitBounds(FVector(2.0), FVector(15.0), 30.0);

	USkeletalMesh* Mesh = MakeMirrorableMesh();
	Mesh->SetImportedBounds(MeshBounds);
	const FBox MeshBox = Mesh->GetBounds().GetBox();
	UMirrorDataTable* SharedTable = MakeMirrorTable(EAxis::X);

	FAnimSequenceTransformProviderSequence EntryA;
	EntryA.Sequence = NewObject<UAnimSequence>();
	FAnimSequenceTransformProviderSequence EntryB;
	EntryB.Sequence = NewObject<UAnimSequence>();
	EntryB.bMirrored = true;
	// Runtime allocation checks skeleton compatibility, unlike declarations.
	UAnimSequence* UserSequence = NewObject<UAnimSequence>();
	UserSequence->SetSkeleton(Mesh->GetSkeleton());
	FAnimSequenceTransformProviderSequence UserEntry;
	UserEntry.Sequence = UserSequence;
	UserEntry.bMirrored = true;

	struct FVariantState
	{
		EAnimSequenceSlotBoundsState State = EAnimSequenceSlotBoundsState::Unresolved;
		uint32 Generation = 0;
	};

	const auto ForEachVariant = [](UAnimSequenceTransformProviderDataInstance& Instance, TFunctionRef<void(int32, bool, FAnimSequenceSlotBounds&)> Visit)
	{
		Instance.SequenceSlots.EnumerateActiveTracks([&Instance, &Visit](int32 SlotIndex)
		{
			FAnimSequenceSlotData Slot = Instance.SequenceSlots.GetData(SlotIndex);
			Visit(SlotIndex, false, Slot.Bounds);
			Visit(SlotIndex, true, Slot.OppositeMirrorBounds);
		});
	};

	const auto CheckInvariants = [&](UAnimSequenceTransformProviderDataInstance& Instance, const FString& Case)
	{
		const FAnimSequenceBoundsCache::FContext Context = Instance.MakeBoundsContext();
		const FBoxSphereBounds Seed = Instance.GetProvisionalBoundsSeed();
		TestTrue(*(Case + TEXT(": the seed contains the mesh bounds")), Seed.GetBox().IsInsideOrOn(MeshBox.Min) && Seed.GetBox().IsInsideOrOn(MeshBox.Max));

		TSet<uint32> Generations;
		ForEachVariant(Instance, [&](int32 SlotIndex, bool bOpposite, FAnimSequenceSlotBounds& Variant)
		{
			const FAnimSequenceTransformProviderSequence& Entry = Instance.Sequences[SlotIndex];
			const FString VariantCase = FString::Printf(TEXT("%s, slot %d %s"), *Case, SlotIndex, bOpposite ? TEXT("opposite") : TEXT("declared"));
			const bool bTracked = Entry.Sequence && (!bOpposite || (Context.bPoseMirroring && Context.bCanMirror));
			TestEqual(*(VariantCase + TEXT(": resolved exactly when tracked")), Variant.IsResolved(), bTracked);
			if (!Variant.IsResolved())
			{
				return;
			}

			const uint32 Generation = Variant.GetPendingGeneration();
			TestEqual(*(VariantCase + TEXT(": pending exactly when holding a generation")), Variant.IsPending(), Generation != 0u);
			if (Generation != 0u)
			{
				TestFalse(*(VariantCase + TEXT(": generations are unique")), Generations.Contains(Generation));
				Generations.Add(Generation);
				TestTrue(*(VariantCase + TEXT(": generations were issued by the cache")), Generation < Instance.BoundsCache.GetNextGeneration());
			}

			if (Variant.IsExact())
			{
				const bool bPoseMirrored = (Entry.bMirrored != bOpposite) && Context.bCanMirror;
				const FBoxSphereBounds* Cached = Instance.BoundsCache.FindExactBounds(FAnimSequenceBoundsCache::MakeKey(Entry.Sequence, Entry.RootMotionMode, bPoseMirrored));
				TestTrue(*(VariantCase + TEXT(": exact bounds are the cache entry for the pose that plays")), Cached && IsSameBounds(*Cached, Variant.GetBounds()));
			}
			else
			{
				TestTrue(*(VariantCase + TEXT(": provisional bounds are the seed")), IsSameBounds(Variant.GetBounds(), Seed));
			}
		});
	};

	const auto CaptureStates = [&ForEachVariant](UAnimSequenceTransformProviderDataInstance& Instance)
	{
		TMap<TPair<int32, bool>, FVariantState> States;
		ForEachVariant(Instance, [&States](int32 SlotIndex, bool bOpposite, FAnimSequenceSlotBounds& Variant)
		{
			States.Add({ SlotIndex, bOpposite }, FVariantState{ Variant.GetState(), Variant.GetPendingGeneration() });
		});
		return States;
	};

	const auto DeliverFits = [](UAnimSequenceTransformProviderDataInstance& Instance, const TMap<TPair<int32, bool>, FVariantState>& States,
		const FBoxSphereBounds& Bounds, bool bAccepted, uint32 GenerationOffset)
	{
		const FAnimSequenceBoundsCache::FContext Context = Instance.MakeBoundsContext();
		for (const TPair<TPair<int32, bool>, FVariantState>& Pair : States)
		{
			if (Pair.Value.Generation == 0u)
			{
				continue;
			}

			const FAnimSequenceTransformProviderSequence& Entry = Instance.Sequences[Pair.Key.Key];
			FAnimSequenceTransformProviderBoundsResult Result;
			Result.Bounds = bAccepted ? Bounds : FBoxSphereBounds(ForceInitToZero);
			Result.SequenceIndex = Pair.Key.Key;
			Result.Generation = Pair.Value.Generation + GenerationOffset;
			Result.bMirrored = Entry.bMirrored != Pair.Key.Value;
			Result.bPoseMirrored = Result.bMirrored && Context.bCanMirror;
			Result.bHasAcceptedShapes = bAccepted;
			Instance.PendingBoundsResults.Add(Result);
		}
		Instance.DrainPendingBounds(nullptr, LEVELTICK_All, 0.0f);
	};

	int32 NumCases = 0;
	for (uint32 Bits = 0; Bits < (1u << 3); ++Bits)
	{
		const bool bHasTable = (Bits & (1u << 0)) != 0;
		const bool bPoseMirroring = (Bits & (1u << 1)) != 0;
		const bool bCooked = (Bits & (1u << 2)) != 0;

		UAnimSequenceTransformProviderData* Parent = NewObject<UAnimSequenceTransformProviderData>();
		Parent->SkinnedAsset = Mesh;
		Parent->MirrorDataTable = bHasTable ? SharedTable : nullptr;
		Parent->bEnablePoseMirroring = bPoseMirroring;
		Parent->Layers = { FAnimSequenceTransformProviderLayer() };
		Parent->Sequences = { EntryA, EntryB };
		if (bCooked)
		{
			Parent->CachedData.SequenceBounds = { CookedA, CookedB };
			Parent->CachedData.ConservativeBounds = CookedA + CookedB;
		}

		for (int32 EventIndex = 0; EventIndex < static_cast<int32>(EEvent::Num); ++EventIndex)
		{
			const EEvent Event = static_cast<EEvent>(EventIndex);
			const FString Case = FString::Printf(TEXT("table %d, pose mirroring %d, cooked %d, %s"), bHasTable ? 1 : 0, bPoseMirroring ? 1 : 0, bCooked ? 1 : 0, EventNames[EventIndex]);

			UAnimSequenceTransformProviderDataInstance* Instance =
				UAnimSequenceTransformProviderDataInstance::CreateAnimSequenceTransformProviderDataInstance(Parent, NewObject<UInstancedSkinnedMeshComponent>());
			if (!TestNotNull(*(Case + TEXT(": instance is created")), Instance))
			{
				continue;
			}
			++NumCases;

			bool bCheckCookedReuse = true;
			switch (Event)
			{
			case EEvent::Create:
				break;

			case EEvent::Load:
			{
				TArray<uint8> Bytes;
				FObjectWriter Writer(Instance, Bytes);
				UAnimSequenceTransformProviderDataInstance* Loaded = NewObject<UAnimSequenceTransformProviderDataInstance>(NewObject<UInstancedSkinnedMeshComponent>());
				FObjectReader Reader(Loaded, Bytes);
				Loaded->PostLoad();
				Instance = Loaded;
				break;
			}

			case EEvent::Duplicate:
				Instance = DuplicateObject<UAnimSequenceTransformProviderDataInstance>(Instance, NewObject<UInstancedSkinnedMeshComponent>());
				break;

			case EEvent::Edit:
			{
#if WITH_EDITOR
				FPropertyChangedEvent PropertyChangedEvent(nullptr);
				Instance->PostEditChangeProperty(PropertyChangedEvent);
#endif
				break;
			}

			case EEvent::ToggleMirrorTable:
				// A fresh table is never the parent's, so mirrored cooked sweeps must stop being reused.
				Instance->SetMirrorDataTable(Instance->MirrorDataTable ? nullptr : MakeMirrorTable(EAxis::X));
				break;

			case EEvent::AllocateRelease:
			{
				bCheckCookedReuse = false;
				const int32 UserSlot = Instance->AllocateSequence(UserEntry);
				if (TestTrue(*(Case + TEXT(": user slot allocates")), Instance->IsSequenceSlotActive(UserSlot)))
				{
					TestTrue(*(Case + TEXT(": a sequence the parent does not cook waits on a fit")), Instance->SequenceSlots.GetData(UserSlot).Bounds.IsPending());
					CheckInvariants(*Instance, Case + TEXT(" (allocated)"));
					TestTrue(*(Case + TEXT(": user slot releases")), Instance->DeallocateSequence(UserSlot));
					TestFalse(*(Case + TEXT(": released slot is inactive")), Instance->IsSequenceSlotActive(UserSlot));
				}
				break;
			}

			case EEvent::ReadbackAccepted:
			case EEvent::ReadbackRejected:
			case EEvent::ReadbackStale:
			{
				bCheckCookedReuse = false;
				const bool bAccepted = Event == EEvent::ReadbackAccepted;
				const uint32 GenerationOffset = Event == EEvent::ReadbackStale ? 1000u : 0u;
				const TMap<TPair<int32, bool>, FVariantState> Before = CaptureStates(*Instance);
				DeliverFits(*Instance, Before, FitBounds, bAccepted, GenerationOffset);
				const TMap<TPair<int32, bool>, FVariantState> After = CaptureStates(*Instance);

				for (const TPair<TPair<int32, bool>, FVariantState>& Pair : Before)
				{
					const FVariantState& Now = After.FindChecked(Pair.Key);
					const FString VariantCase = FString::Printf(TEXT("%s, slot %d %s"), *Case, Pair.Key.Key, Pair.Key.Value ? TEXT("opposite") : TEXT("declared"));
					if (Pair.Value.Generation == 0u || Event == EEvent::ReadbackStale)
					{
						TestTrue(*(VariantCase + TEXT(": a variant without a matching fit is unchanged")), Now.State == Pair.Value.State && Now.Generation == Pair.Value.Generation);
						continue;
					}

					const EAnimSequenceSlotBoundsState Expected = bAccepted ? EAnimSequenceSlotBoundsState::Exact : EAnimSequenceSlotBoundsState::Approximate;
					TestTrue(*(VariantCase + TEXT(": a completed fit ends the wait")), Now.State == Expected && Now.Generation == 0u);
					if (bAccepted)
					{
						const FAnimSequenceSlotData& Slot = Instance->SequenceSlots.GetData(Pair.Key.Key);
						const FAnimSequenceSlotBounds& Variant = Pair.Key.Value ? Slot.OppositeMirrorBounds : Slot.Bounds;
						TestTrue(*(VariantCase + TEXT(": an accepted fit supplies the bounds")), IsSameBounds(Variant.GetBounds(), FitBounds));
					}
				}
				break;
			}

			default:
				checkNoEntry();
			}

			if (!TestNotNull(*(Case + TEXT(": instance survives the event")), Instance))
			{
				continue;
			}

			CheckInvariants(*Instance, Case);

			if (bCheckCookedReuse)
			{
				// A declared pose reuses the parent's cooked sweep when it plays the same pose: unmirrored, or mirrored with the same table.
				for (int32 SlotIndex = 0; SlotIndex < Parent->Sequences.Num(); ++SlotIndex)
				{
					const FAnimSequenceTransformProviderSequence& Entry = Instance->Sequences[SlotIndex];
					const bool bExpectExact = bCooked && (!Entry.bMirrored || Instance->MirrorDataTable == Parent->MirrorDataTable);
					TestEqual(*FString::Printf(TEXT("%s, slot %d: exact from cooked data exactly when the pose matches"), *Case, SlotIndex),
						Instance->SequenceSlots.GetData(SlotIndex).Bounds.IsExact(), bExpectExact);
				}
			}
		}
	}

	TestEqual(TEXT("Every matrix case ran"), NumCases, 8 * static_cast<int32>(EEvent::Num));
	return true;
}

#endif
