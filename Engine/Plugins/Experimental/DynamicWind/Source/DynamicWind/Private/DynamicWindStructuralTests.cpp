// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindMeshBoneDataCompiler.h"
#include "DynamicWindForceHistory.h"
#include "DynamicWindProvider.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include <limits>
#include "HAL/IConsoleManager.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Shared/DynamicWindCommon.h"

namespace UE::DynamicWind::StructuralTests
{
namespace
{
	FDynamicWindMeshBoneData MakeSection()
	{
		FDynamicWindMeshBoneData Bone;
		Bone.bUsedAuthoredRadius = 1;
		Bone.CrossSectionRadius = 0.02f;
		Bone.LengthInMeters = 1.0f;
		Bone.LongestPathArcLength = 2.0f;
		Bone.SubtreeMass = 2.0f;
		Bone.SubtreeCenterOfMassOffset = FVector3f(0.0f, 0.0f, 100.0f);
		return Bone;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDynamicWindHistoryHalfRoundTripTest,
	"DynamicWind.History.HalfRoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDynamicWindHistoryHalfRoundTripTest::RunTest(const FString& Parameters)
{
	using namespace UE::HLSL;
	TestEqual(TEXT("Encoded half one is decoded, not converted numerically"), DecodeDynamicWindHalf(0x3c00), 1.0f);
	TestEqual(TEXT("Encoded swirl core radius"), DecodeDynamicWindHalf(0x5640), 100.0f);
	for (const float Input : {0.0f, 0.01f, 1.0f, 10.0f, 100.0f})
	{
		FDynamicWindForceHistorySample Event = {};
		SetForceHistoryCompression(Event, Input);
		const float Expected = FFloat16(Input).GetFloat();
		for (int32 Frame = 0; Frame < 64; ++Frame)
		{
			const float Decoded = DecodeDynamicWindHalf(uint16(Event.PackedCompression));
			TestEqual(TEXT("Compression survives repeated unpack/repack"), Decoded, Expected);
			SetForceHistoryCompression(Event, FMath::Lerp(Decoded, Decoded, 0.37f));
		}
	}
	FDynamicWindForceHistorySample Shape = {};
	SetForceHistoryFalloffAndLobe(Shape, 1.0f, 100.0f);
	for (int32 Frame = 0; Frame < 64; ++Frame)
	{
		const float Falloff = DecodeDynamicWindHalf(uint16(Shape.PackedFalloffAndLobe));
		const float CoreRadius = DecodeDynamicWindHalf(uint16(Shape.PackedFalloffAndLobe >> 16));
		TestEqual(TEXT("Historical falloff stays one"), Falloff, 1.0f);
		TestEqual(TEXT("Historical swirl radius stays 100 cm"), CoreRadius, 100.0f);
		SetForceHistoryFalloffAndLobe(Shape, Falloff, CoreRadius);
	}
	TestEqual(TEXT("History structured-buffer stride"), sizeof(FDynamicWindForceHistorySample), SIZE_T(64));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDynamicWindForceTemporalEventEnvelopeTest,
	"DynamicWind.TemporalEvent.Envelopes", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDynamicWindForceTemporalEventEnvelopeTest::RunTest(const FString& Parameters)
{
	using namespace UE::DynamicWind;

	FDynamicWindForceTemporalEvent Event;
	Event.StartTime = 10.0;
	Event.Strength = 100.0f;
	Event.Parameters.Duration = 1.0f;
	Event.Parameters.Type = EDynamicWindTemporalEventType::Friedlander;
	TestEqual(TEXT("Friedlander begins at peak"), EvaluateTemporalEvent(Event, 10.0), 100.0f);
	TestEqual(TEXT("Friedlander crosses zero at one quarter"), EvaluateTemporalEvent(Event, 10.25), 0.0f);
	TestTrue(TEXT("Friedlander contains signed suction"), EvaluateTemporalEvent(Event, 10.5) < 0.0f);
	TestEqual(TEXT("Friedlander ends at zero"), EvaluateTemporalEvent(Event, 11.0), 0.0f);

	Event.Parameters.Type = EDynamicWindTemporalEventType::Pulse;
	TestTrue(TEXT("Pulse peaks at midpoint"), FMath::IsNearlyEqual(EvaluateTemporalEvent(Event, 10.5), 100.0f));

	Event.Parameters.Type = EDynamicWindTemporalEventType::Burst;
	Event.Parameters.AttackTime = 0.25f;
	Event.Parameters.HoldTime = 0.5f;
	Event.Parameters.DecayTime = 0.25f;
	TestTrue(TEXT("Burst ramps during attack"), FMath::IsNearlyEqual(EvaluateTemporalEvent(Event, 10.125), 50.0f));
	TestEqual(TEXT("Burst holds peak"), EvaluateTemporalEvent(Event, 10.5), 100.0f);
	TestTrue(TEXT("Burst decays"), FMath::IsNearlyEqual(EvaluateTemporalEvent(Event, 10.875), 50.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDynamicWindForceTemporalEventCompositionTest,
	"DynamicWind.TemporalEvent.Composition", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDynamicWindForceTemporalEventCompositionTest::RunTest(const FString& Parameters)
{
	using namespace UE::DynamicWind;

	FDynamicWindForceTemporalEvent First;
	First.StartTime = 10.0;
	First.Parameters.Type = EDynamicWindTemporalEventType::Pulse;
	First.Strength = 100.0f;
	First.Parameters.Duration = 1.0f;

	FDynamicWindForceTemporalEvent Second = First;
	Second.StartTime = 10.25;
	Second.Strength = 40.0f;

	const double SampleTime = 10.5;
	const TArray<FDynamicWindForceTemporalEvent> Events = {First, Second};
	const float Combined = EvaluateTemporalEvents(Events, SampleTime);
	TestTrue(TEXT("Overlapping events add without replacement"),
		FMath::IsNearlyEqual(Combined, 100.0f + 40.0f * FMath::Sin(UE_PI * 0.25f), 0.001f));
	TestEqual(TEXT("Event duration is finite"), GetTemporalEventDuration(First.Parameters), 1.0f);
	TestFalse(TEXT("Zero history samples reject events"), CanEmitTemporalEvent(0u));
	TestFalse(TEXT("One history sample rejects events"), CanEmitTemporalEvent(1u));
	TestTrue(TEXT("Two history samples accept events"), CanEmitTemporalEvent(2u));
	TestFalse(TEXT("Event remains while its tail overlaps history"), CanDiscardTemporalEvent(First, 12.0, 1.5));
	TestTrue(TEXT("Event is discarded after its tail leaves history"), CanDiscardTemporalEvent(First, 12.6, 1.5));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDynamicWindHistoryResamplingTest,
	"DynamicWind.History.Resampling", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDynamicWindHistoryResamplingTest::RunTest(const FString& Parameters)
{
	using namespace UE::DynamicWind;

	FDynamicWindForceSourceEvent Older;
	Older.Time = 10.0;
	Older.Sample.Origin = FVector3f(0.0f, 0.0f, 0.0f);
	Older.Sample.Strength = 10.0f;
	Older.Sample.LobeDirection = FVector3f::UnitX();
	Older.Sample.Radius = 100.0f;
	Older.Sample.PropagationSpeed = 300.0f;
	SetForceHistoryFalloffAndLobe(Older.Sample, 1.0f, 0.0f);

	FDynamicWindForceSourceEvent Newer = Older;
	Newer.Time = 12.0;
	Newer.Sample.Origin = FVector3f(200.0f, 0.0f, 0.0f);
	Newer.Sample.Strength = 50.0f;

	const TArray<FDynamicWindForceSourceEvent> StateHistory = {Older, Newer};
	const FDynamicWindForceHistorySample Middle = ResampleForceHistory(StateHistory, 11.0);
	TestEqual(TEXT("Origin interpolates between source events"), Middle.Origin.X, 100.0f);
	TestEqual(TEXT("Authored strength remains a step before the newer event"), Middle.Strength, 10.0f);

	const FDynamicWindForceHistorySample AtNewer = ResampleForceHistory(StateHistory, 12.0);
	TestEqual(TEXT("Strength changes at the newer event"), AtNewer.Strength, 50.0f);

	TArray<FDynamicWindForceHistorySample> Samples;
	for (int32 SampleIndex = 0; SampleIndex < 5; ++SampleIndex)
	{
		FDynamicWindForceHistorySample& Sample = Samples.AddDefaulted_GetRef();
		Sample.Origin = FVector3f(float(SampleIndex) * 100.0f, 0.0f, 0.0f);
	}
	ReconstructForceHistoryVelocities(Samples, 1.0f);
	for (const FDynamicWindForceHistorySample& Sample : Samples)
	{
		TestTrue(TEXT("Constant motion reconstructs 100 cm/s"), FMath::IsNearlyEqual(Sample.SourceVelocity.X, 100.0f));
	}

	FDynamicWindForceHistorySample ArrivalSample = {};
	ArrivalSample.Origin = FVector3f::ZeroVector;
	ArrivalSample.SampleTime = 2.0f;
	ArrivalSample.PropagationSpeed = 100.0f;
	TestFalse(TEXT("Sample has not arrived before travel time"),
		HasHistorySampleArrived(ArrivalSample, FVector3f(300.0f, 0.0f, 0.0f), 4.99f));
	TestTrue(TEXT("Sample arrives exactly at travel time"),
		HasHistorySampleArrived(ArrivalSample, FVector3f(300.0f, 0.0f, 0.0f), 5.0f));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDynamicWindForceHistoryLifecycleTest,
	"DynamicWind.History.Lifecycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDynamicWindForceHistoryLifecycleTest::RunTest(const FString& Parameters)
{
	FDynamicWindForceSourceDesc Source;
	Source.SourceId = 1u;
	Source.HistorySampleCount = 4u;
	Source.Force.Strength = 100.0f;
	Source.Force.Radius = 300.0f;
	Source.Force.LobeDirection = FVector3f::UnitX();
	Source.PropagationSpeed = 100.0f;
	SetForceBasis(Source.Force, DYNAMIC_WIND_FORCE_BASIS_RADIAL);
	SetForceFalloffAndLobe(Source.Force, 1.0f, 1.0f);

	FDynamicWindForceSourceHistory History;
	History.Synchronize(Source, 10.0);
	TestEqual(TEXT("Initial synchronization seeds the history endpoints"), History.StateHistory.Num(), 2);

	TArray<FDynamicWindForceHistorySample> Samples;
	TArray<FDynamicWindForceTemporalEventData> TemporalEvents;
	FDynamicWindForce Force;
	TestTrue(TEXT("Steady source rebuilds as active"), History.Rebuild(10.0, Samples, TemporalEvents, Force));
	TestTrue(TEXT("Steady source has no temporal event records"), TemporalEvents.IsEmpty());
	TestEqual(TEXT("Rebuild produces configured sample count"), Samples.Num(), 4);
	TestEqual(TEXT("Rebuild packs configured sample count"), GetForceHistoryCount(Force), 4u);

	FDynamicWindForceTemporalEvent Event;
	Event.Parameters.Type = EDynamicWindTemporalEventType::Friedlander;
	Event.Parameters.Duration = 0.12f;
	Event.Origin = FVector3f(50.0f, 0.0f, 0.0f);
	Event.Strength = 500.0f;
	Event.PropagationSpeed = 100.0f;
	Event.StartTime = 10.0;
	History.TemporalEvents.Add(Event);
	Samples.Reset();
	TemporalEvents.Reset();
	TestTrue(TEXT("Temporal event keeps the source active"), History.Rebuild(10.0, Samples, TemporalEvents, Force));
	TestEqual(TEXT("Temporal event produces one analytical record"), TemporalEvents.Num(), 1);
	TestEqual(TEXT("Force records the temporal event count"), Force.TemporalEventCount, 1u);
	TestEqual(TEXT("Force records the temporal event offset"), Force.TemporalEventOffset, 0u);
	TestFalse(TEXT("Temporal event strength is not baked into state taps"), Samples.ContainsByPredicate(
		[](const FDynamicWindForceHistorySample& Sample)
		{
			return !FMath::IsNearlyEqual(Sample.Strength, 100.0f);
		}));

	Source.Force.Origin = FVector3f(100.0f, 0.0f, 0.0f);
	History.Synchronize(Source, 11.0);
	TestEqual(TEXT("Moved source appends a retained-state bridge and current event"), History.StateHistory.Num(), 4);
	TestFalse(TEXT("Moved source awaits a stop event"), History.bStopEventRecorded);

	Samples.Reset();
	TemporalEvents.Reset();
	History.Rebuild(11.0, Samples, TemporalEvents, Force);
	TestEqual(TEXT("Oldest history tap retains the state before movement"), Samples[0].Origin, FVector3f::ZeroVector);

	History.Rebuild(11.1, Samples, TemporalEvents, Force);
	TestTrue(TEXT("Settled source records its stop event"), History.bStopEventRecorded);

	Source.HistorySampleCount = 1u;
	History.Synchronize(Source, 12.0);
	TestTrue(TEXT("Disabling history clears source events"), History.StateHistory.IsEmpty());
	TestTrue(TEXT("Disabling history clears temporal events"), History.TemporalEvents.IsEmpty());

	Source.HistorySampleCount = 4u;
	Source.PropagationSpeed = UE::DynamicWind::MaxPropagationSpeed * 2.0f;
	for (int32 EventIndex = 0; EventIndex < UE::DynamicWind::MaxForceSourceStateEvents + 64; ++EventIndex)
	{
		Source.Force.Origin.X = float(EventIndex);
		History.Synchronize(Source, 20.0 + double(EventIndex));
	}
	History.Rebuild(20.0 + double(UE::DynamicWind::MaxForceSourceStateEvents + 64), Samples, TemporalEvents, Force);
	TestTrue(TEXT("Source state history is capped"), History.StateHistory.Num() <= UE::DynamicWind::MaxForceSourceStateEvents);
	TestEqual(TEXT("Propagation speed is capped"), History.Desc.PropagationSpeed, UE::DynamicWind::MaxPropagationSpeed);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDynamicWindCullVolumeLayoutTest,
	"DynamicWind.CullVolume.Layout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDynamicWindCullVolumeLayoutTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("Unified cull record stride"), sizeof(FDynamicWindCullVolume), SIZE_T(64));

	FDynamicWindForce Force = {};
	Force.Origin = FVector3f::ZeroVector;
	Force.LobeDirection = FVector3f::UnitX();
	Force.Radius = 100.0f;
	Force.Strength = 0.0f;
	SetForceBasis(Force, DYNAMIC_WIND_FORCE_BASIS_RADIAL);

	FDynamicWindForceHistorySample OldSample = {};
	OldSample.Origin = FVector3f(-200.0f, 0.0f, 0.0f);
	OldSample.Strength = 100.0f;
	OldSample.Radius = 100.0f;
	SetForceHistoryFalloffAndLobe(OldSample, 1.0f, 0.0f);
	FDynamicWindForceHistorySample CurrentSample = OldSample;
	CurrentSample.Origin = FVector3f::ZeroVector;
	CurrentSample.Strength = 0.0f;
	const TArray<FDynamicWindForceHistorySample> History = {OldSample, CurrentSample};

	FDynamicWindForceTemporalEventData Event;
	Event.Origin = FVector3f(-400.0f, 0.0f, 0.0f);
	const FDynamicWindCullVolume InactiveCullVolume = UE::DynamicWind::BuildForceCullVolume(Force, History, {});
	TestTrue(TEXT("Inactive current force disables promotion"), InactiveCullVolume.PromotionStart.W < 0.0f);

	Force.Origin = FVector3f(500.0f, 0.0f, 0.0f);
	const TArray<FDynamicWindForceTemporalEventData> Events = {Event};
	const FDynamicWindCullVolume CullVolume = UE::DynamicWind::BuildForceCullVolume(Force, History, Events);
	TestTrue(TEXT("Active temporal event enables promotion"), CullVolume.PromotionStart.W > 0.0f);
	TestEqual(TEXT("Temporal event enables the current primary promotion volume"), CullVolume.PromotionStart.X, Force.Origin.X);
	TestEqual(TEXT("History remains available for pairing"), CullVolume.PairingStart.X, -200.0f);
	TestTrue(TEXT("History pairing volume has positive radius"), CullVolume.PairingStart.W > 0.0f);
	TestTrue(TEXT("Analytical event origin expands pairing"), CullVolume.PairingStart.W >= 300.0f);
	TestTrue(TEXT("Pairing includes the current promotion origin"),
		FVector3f::Distance(FVector3f(CullVolume.PairingStart), Force.Origin) <= CullVolume.PairingStart.W);

	Force.Origin = FVector3f::ZeroVector;
	Force.LobeDirection = FVector3f::UnitX();
	Force.Radius = 100.0f;
	Force.Strength = 100.0f;
	Force.LobeAmount = FMath::DegreesToRadians(89.0f);
	SetForceBasis(Force, DYNAMIC_WIND_FORCE_BASIS_CONE);
	const FDynamicWindCullVolume ConeCullVolume = UE::DynamicWind::BuildForceCullVolume(Force, History, {});
	const FVector3f ConeBase = Force.Origin + Force.LobeDirection * Force.Radius;
	const FVector3f ConeRim = ConeBase + FVector3f::UnitY() * Force.Radius * FMath::Tan(Force.LobeAmount);
	const float ConePairingDistance = float(FMath::PointDistToSegment(
		FVector(ConeRim),
		FVector(FVector3f(ConeCullVolume.PairingStart)),
		FVector(FVector3f(ConeCullVolume.PairingEnd))));
	TestTrue(TEXT("Cone pairing contains the wide promotion rim"), ConePairingDistance <= ConeCullVolume.PairingStart.W);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDynamicWindMultipleTrunkModalPathsTest,
	"DynamicWind.Structural.MultipleTrunkModalPaths", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDynamicWindMultipleTrunkModalPathsTest::RunTest(const FString& Parameters)
{
	TArray<FDynamicWindMeshBoneData> Bones;
	Bones.SetNum(6);
	for (int32 BoneIndex = 1; BoneIndex < Bones.Num(); ++BoneIndex)
	{
		Bones[BoneIndex] = MakeSection();
		Bones[BoneIndex].LongestPathArcLength = 0.1f;
	}
	Bones[1].LongestPathArcLength = 8.0f;
	Bones[3].LongestPathArcLength = 3.0f;
	Bones[5].LongestPathArcLength = 2.0f;
	Bones[5].SubtreeCenterOfMassOffset.Z = 200.0f;

	FDynamicWindBakeSkeletonSnapshot Snapshot;
	Snapshot.TrunkFlags = {1, 1, 1, 1, 1, 0};
	Snapshot.ParentIndices = {INDEX_NONE, 0, 1, 0, 3, 2};
	Snapshot.BindPosePositions = {
		FVector3f(0.0f, 0.0f, 0.0f),
		FVector3f(0.0f, 0.0f, 100.0f),
		FVector3f(0.0f, 0.0f, 200.0f),
		FVector3f(0.0f, 0.0f, 100.0f),
		FVector3f(0.0f, 0.0f, 200.0f),
		FVector3f(0.0f, 0.0f, 300.0f)};
	DynamicWindBuildBakedModalInputs(Bones, Snapshot);

	TestEqual(TEXT("Long stem bones share their component modal length"), Bones[1].ModalFrequencyHz, Bones[2].ModalFrequencyHz);
	TestEqual(TEXT("Short stem bones share their component modal length"), Bones[3].ModalFrequencyHz, Bones[4].ModalFrequencyHz);
	TestTrue(TEXT("Short stem uses its three-meter modal path"), FMath::IsNearlyEqual(
		Bones[3].ModalFrequencyHz / Bones[1].ModalFrequencyHz, FMath::Sqrt(8.0f / 3.0f), 1.0e-4f));
	TestTrue(TEXT("Non-trunk branch uses its own two-meter modal path"), FMath::IsNearlyEqual(
		Bones[5].ModalFrequencyHz / Bones[1].ModalFrequencyHz, FMath::Sqrt(8.0f / 2.0f), 1.0e-4f));
	TestEqual(TEXT("Modal grouping does not overwrite long stem authored path"), Bones[1].LongestPathArcLength, 8.0f);
	TestEqual(TEXT("Modal grouping does not overwrite short stem helper path"), Bones[4].LongestPathArcLength, 0.1f);
	TestEqual(TEXT("Long stem modal length is exported input"), Bones[1].ModalLengthM, 8.0f);
	TestEqual(TEXT("Short stem modal length is exported input"), Bones[3].ModalLengthM, 3.0f);
	TestEqual(TEXT("Branch modal length is exported input"), Bones[5].ModalLengthM, 2.0f);
	TestEqual(TEXT("Parent-pivot inertia includes the incoming one-meter segment"), Bones[1].StructuralJointInertiaKgM2, 8.0f);

	TArray<FDynamicWindMeshBoneData> InvalidBones = Bones;
	InvalidBones[1].SubtreeMass = std::numeric_limits<float>::infinity();
	DynamicWindBuildBakedModalInputs(InvalidBones, Snapshot);
	TestEqual(TEXT("Invalid parent-pivot inertia is sanitized"), InvalidBones[1].StructuralJointInertiaKgM2, 0.0f);

	Bones[1].ModalLengthM = 8.0f;
	TArray<uint8> SerializedData;
	{
		FMemoryWriter Writer(SerializedData);
		Writer << Bones[1];
	}
	FDynamicWindMeshBoneData RoundTripped;
	{
		FMemoryReader Reader(SerializedData);
		Reader << RoundTripped;
	}
	TestEqual(TEXT("Modal length survives mesh-bone serialization"), RoundTripped.ModalLengthM, 8.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDynamicWindFrequencyComplianceNormalizationTest,
	"DynamicWind.Structural.FrequencyComplianceNormalization", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDynamicWindFrequencyComplianceNormalizationTest::RunTest(const FString& Parameters)
{
	IConsoleVariable* Compensation = IConsoleManager::Get().FindConsoleVariable(TEXT("DynamicWind.Branch.StiffnessCompensation"));
	IConsoleVariable* BranchReference = IConsoleManager::Get().FindConsoleVariable(TEXT("DynamicWind.Branch.LengthReference"));
	IConsoleVariable* BranchFrequencyMin = IConsoleManager::Get().FindConsoleVariable(TEXT("DynamicWind.Branch.LengthFrequencyMin"));
	IConsoleVariable* BranchFrequencyMax = IConsoleManager::Get().FindConsoleVariable(TEXT("DynamicWind.Branch.LengthFrequencyMax"));
	if (!TestNotNull(TEXT("Branch stiffness compensation exists"), Compensation)
		|| !TestNotNull(TEXT("Branch length reference exists"), BranchReference)
		|| !TestNotNull(TEXT("Branch frequency minimum exists"), BranchFrequencyMin)
		|| !TestNotNull(TEXT("Branch frequency maximum exists"), BranchFrequencyMax))
	{
		return false;
	}

	const float SavedCompensation = Compensation->GetFloat();
	const float SavedBranchReference = BranchReference->GetFloat();
	const float SavedBranchFrequencyMin = BranchFrequencyMin->GetFloat();
	const float SavedBranchFrequencyMax = BranchFrequencyMax->GetFloat();
	const EConsoleVariableFlags CompensationPriority = static_cast<EConsoleVariableFlags>(Compensation->GetFlags() & ECVF_SetByMask);
	const EConsoleVariableFlags ReferencePriority = static_cast<EConsoleVariableFlags>(BranchReference->GetFlags() & ECVF_SetByMask);
	const EConsoleVariableFlags FrequencyMinPriority = static_cast<EConsoleVariableFlags>(BranchFrequencyMin->GetFlags() & ECVF_SetByMask);
	const EConsoleVariableFlags FrequencyMaxPriority = static_cast<EConsoleVariableFlags>(BranchFrequencyMax->GetFlags() & ECVF_SetByMask);
	ON_SCOPE_EXIT
	{
		Compensation->Set(SavedCompensation, CompensationPriority);
		BranchReference->Set(SavedBranchReference, ReferencePriority);
		BranchFrequencyMin->Set(SavedBranchFrequencyMin, FrequencyMinPriority);
		BranchFrequencyMax->Set(SavedBranchFrequencyMax, FrequencyMaxPriority);
	};

	BranchReference->Set(1.0f, ReferencePriority);
	BranchFrequencyMin->Set(0.01f, FrequencyMinPriority);
	BranchFrequencyMax->Set(100.0f, FrequencyMaxPriority);

	FDynamicWindBonePhysicsParameters Base;
	Base.Frequency = 2.0f;
	Base.LengthFrequencyVariation = 1.0f;
	Base.StiffnessCompensationScale = 0.7f;
	FDynamicWindBonePhysicsParameters Tip = Base;
	FDynamicWindBonePhysicsParameters Short = Base;
	Short.Frequency = 4.0f;

	Compensation->Set(0.0f, CompensationPriority);
	const FDynamicWindResolvedBonePhysics Uncompensated = DynamicWindResolveBonePhysics(
		Short, Base, Tip, 0.5f, false);
	TestTrue(TEXT("Length ramp changes frequency"), Uncompensated.FrequencyHz > Short.Frequency);
	TestEqual(TEXT("No automatic compensation leaves authored scale"), Uncompensated.CurvatureGain, 0.7f);

	Compensation->Set(1.0f, CompensationPriority);
	const FDynamicWindResolvedBonePhysics Compensated = DynamicWindResolveBonePhysics(
		Short, Base, Tip, 0.5f, false);
	const float FrequencyMultiplier = Compensated.FrequencyHz / Short.Frequency;
	TestTrue(TEXT("Full compensation restores multiplier-squared compliance"), FMath::IsNearlyEqual(
		Compensated.CurvatureGain, 0.7f * FrequencyMultiplier * FrequencyMultiplier));
	return true;
}
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
