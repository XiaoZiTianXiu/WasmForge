// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimSequenceTrackRootMotion.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Components/InstancedSkinnedMeshComponent.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/FortniteMainBranchObjectVersion.h"
#include "UObject/Package.h"

#if WITH_EDITOR
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Features/IModularFeatures.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimSequenceTrack::RootMotionTests
{
	constexpr double Tolerance = 1.0e-3;

	// A track from explicit keys; the evaluation tests don't need assets.
	TSharedRef<FAnimSequenceRootTrack> MakeTrack(float PlayLength, int32 NumKeys, const FVector& Velocity, float YawDegreesPerSecond = 0.0f)
	{
		TSharedRef<FAnimSequenceRootTrack> Track = MakeShared<FAnimSequenceRootTrack>();
		Track->PlayLength = PlayLength;
		for (int32 KeyIndex = 0; KeyIndex < NumKeys; ++KeyIndex)
		{
			const float Time = NumKeys > 1 ? PlayLength * KeyIndex / (NumKeys - 1) : 0.0f;
			Track->Translations.Add(FVector3f(Velocity * Time));
			Track->Rotations.Add(FQuat4f(FRotator3f(0.0f, YawDegreesPerSecond * Time, 0.0f)));
		}
		return Track;
	}

	// Slots used by the evaluation matrix:
	// 0: +X 100 cm/s, 1 s.  1: +Y 50 cm/s, 2 s.  2: no root motion (identity).  3: slot 0 mirrored.
	struct FFixture
	{
		UE_NONCOPYABLE(FFixture);

		TSharedRef<FAnimSequenceRootTrack> TrackX = MakeTrack(1.0f, 31, FVector(100.0, 0.0, 0.0));
		TSharedRef<FAnimSequenceRootTrack> TrackY = MakeTrack(2.0f, 61, FVector(0.0, 50.0, 0.0));
		TArray<FRootMotionSlot> Slots;
		FRootMotionContext Context;

		FFixture()
		{
			Slots.SetNum(4);
			Slots[0].Track = TrackX;
			Slots[0].PlayLength = 1.0f;
			Slots[1].Track = TrackY;
			Slots[1].PlayLength = 2.0f;
			Slots[2].PlayLength = 1.0f;
			Slots[3].Track = TrackX;
			Slots[3].PlayLength = 1.0f;
			Slots[3].bMirrored = true;
			Context.Slots = Slots;
			Context.MirrorAxis = EAxis::X;
		}
	};

	FAnimSequenceTrackPackedData MakeAutoPlay(int32 SequenceIndex, double AnchorTime, float Position = 0.0f, float PlayRate = 1.0f,
		EAnimSequenceTrackLoopMode LoopMode = EAnimSequenceTrackLoopMode::Loop, float BlendTime = 0.0f, EAnimSequenceTrackRootMotionBlend RootMotionBlend = EAnimSequenceTrackRootMotionBlend::Blend)
	{
		FAnimSequenceTrackAutoPlayData Data;
		Data.SequenceIndex = SequenceIndex;
		Data.Position = Position;
		Data.PlayRate = PlayRate;
		Data.LoopMode = LoopMode;
		Data.BlendTime = BlendTime;
		Data.RootMotionBlend = RootMotionBlend;
		return FAnimSequenceTrackPackedData::Pack(Data, AnchorTime);
	}

	FAnimSequenceTrackPackedData MakeManual(int32 SequenceIndex, float Position, EAnimSequenceTrackManualRootMotion ManualRootMotion, float SequenceLength = 1.0f,
		EAnimSequenceTrackLoopMode LoopMode = EAnimSequenceTrackLoopMode::Loop)
	{
		FAnimSequenceTrackManualData Data;
		Data.SequenceIndex = SequenceIndex;
		Data.Position = Position;
		Data.LoopMode = LoopMode;
		Data.ManualRootMotion = ManualRootMotion;
		return FAnimSequenceTrackPackedData::Pack(Data, SequenceLength);
	}

	// Blend space with slot 0 and slot 1 at the given weights (non-legacy cycle length).
	FAnimSequenceTrackPackedData MakeBlendSpace(double AnchorTime, float Weight0, float Weight1, EAnimSequenceTrackLoopMode LoopMode = EAnimSequenceTrackLoopMode::Loop)
	{
		FAnimSequenceTrackBlendSpaceData Data;
		Data.LoopMode = LoopMode;
		FAnimSequenceTrackPackedData Packed = FAnimSequenceTrackPackedData::Pack(Data, AnchorTime);
		Packed.SetNumSamples(2);
		Packed.SetLegacyCycleLength(false);
		Packed.SetSampleData(0, 0, FFloat16(Weight0));
		Packed.SetSampleData(1, 1, FFloat16(Weight1));
		return Packed;
	}

	FAnimSequenceTrackBlendState MakeBlend(const FAnimSequenceTrackPackedData& Source, double StartTime, float Duration)
	{
		FAnimSequenceTrackBlendState BlendState;
		BlendState.Source = Source;
		BlendState.StartTime = StartTime;
		BlendState.Duration = FFloat16(Duration);
		return BlendState;
	}

	bool TestTranslation(FAutomationTestBase& Test, const FString& What, const FTransform& Actual, const FVector& Expected, double InTolerance = Tolerance)
	{
		const bool bEqual = Actual.GetTranslation().Equals(Expected, InTolerance);
		if (!bEqual)
		{
			Test.AddError(FString::Printf(TEXT("%s: translation %s, expected %s"), *What, *Actual.GetTranslation().ToString(), *Expected.ToString()));
		}
		return bEqual;
	}
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Root track sampling and extraction against analytic expectations.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimSequenceRootTrackExtractionTest,
	"System.Engine.Animation.AnimSequenceTrackRootMotion.TrackExtraction",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceRootTrackExtractionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTrack::RootMotionTests;

	const TSharedRef<FAnimSequenceRootTrack> Track = MakeTrack(1.0f, 31, FVector(100.0, 0.0, 0.0));

	struct FCase
	{
		const TCHAR* Name;
		float Start;
		float Delta;
		bool bLooping;
		double ExpectedX;
	};

	const FCase Cases[] =
	{
		{ TEXT("Forward inside"),                 0.2f,  0.3f, true,   30.0 },
		{ TEXT("Forward across the loop end"),    0.9f,  0.2f, true,   20.0 },
		{ TEXT("Forward over several loops"),     0.5f,  2.5f, true,  250.0 },
		{ TEXT("Forward clamped at the end"),     0.9f,  0.2f, false,  10.0 },
		{ TEXT("Forward from the end, clamped"),  1.0f,  0.2f, false,   0.0 },
		{ TEXT("Backward inside"),                0.5f, -0.3f, true,  -30.0 },
		{ TEXT("Backward across the loop start"), 0.1f, -0.2f, true,  -20.0 },
		{ TEXT("Backward onto the start"),        0.1f, -0.1f, true,  -10.0 },
		{ TEXT("Backward clamped at the start"),  0.1f, -0.2f, false, -10.0 },
		{ TEXT("Zero delta"),                     0.4f,  0.0f, true,    0.0 },
	};

	for (const FCase& Case : Cases)
	{
		TestTranslation(*this, Case.Name, Track->ExtractRootMotion(Case.Start, Case.Delta, Case.bLooping), FVector(Case.ExpectedX, 0.0, 0.0));
	}

	// Rotation accumulates across the loop like translation (root motion composed per step).
	const TSharedRef<FAnimSequenceRootTrack> TurnTrack = MakeTrack(1.0f, 31, FVector::ZeroVector, 90.0f);
	const FTransform Turn = TurnTrack->ExtractRootMotion(0.8f, 0.4f, true);
	TestEqual(TEXT("Turn across the loop end accumulates yaw"), Turn.GetRotation().Rotator().Yaw, 36.0, 1.0e-2);

	// Step interpolation holds the lower key.
	TSharedRef<FAnimSequenceRootTrack> StepTrack = MakeTrack(1.0f, 3, FVector(100.0, 0.0, 0.0));
	StepTrack->bStepInterpolation = true;
	TestTranslation(*this, TEXT("Step interpolation holds the key"), StepTrack->Sample(0.49f), FVector::ZeroVector);
	return true;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Track layer evaluation matrix: sample set x blend state x policy.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimSequenceTrackRootMotionEvaluationTest,
	"System.Engine.Animation.AnimSequenceTrackRootMotion.Evaluation",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTrackRootMotionEvaluationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTrack;
	using namespace UE::AnimSequenceTrack::RootMotionTests;

	FFixture F;
	const FRootMotionContext& Context = F.Context;

	// Auto play: position anchored at t = 1 (the previous frame time of the change).
	{
		const FAnimSequenceTrackPackedData Target = MakeAutoPlay(0, 1.0);
		TestTranslation(*this, TEXT("Auto play, no blend"), EvaluateLayerRootMotion(Context, Target, nullptr, nullptr, 1.5, 1.6), FVector(10.0, 0.0, 0.0));
		TestTranslation(*this, TEXT("Auto play, loop wrap"), EvaluateLayerRootMotion(Context, Target, nullptr, nullptr, 1.95, 2.05), FVector(10.0, 0.0, 0.0));
		TestTranslation(*this, TEXT("Empty interval"), EvaluateLayerRootMotion(Context, Target, nullptr, nullptr, 1.5, 1.5), FVector::ZeroVector);

		const FAnimSequenceTrackPackedData Clamped = MakeAutoPlay(0, 1.0, 0.0f, 1.0f, EAnimSequenceTrackLoopMode::Clamp);
		TestTranslation(*this, TEXT("Auto play, clamped at the end"), EvaluateLayerRootMotion(Context, Clamped, nullptr, nullptr, 1.95, 2.05), FVector(5.0, 0.0, 0.0));
		TestTranslation(*this, TEXT("Auto play, clamped past the end"), EvaluateLayerRootMotion(Context, Clamped, nullptr, nullptr, 2.5, 2.6), FVector::ZeroVector);

		const FAnimSequenceTrackPackedData Reverse = MakeAutoPlay(0, 1.0, 1.0f, -1.0f);
		TestTranslation(*this, TEXT("Auto play, reverse"), EvaluateLayerRootMotion(Context, Reverse, nullptr, nullptr, 1.2, 1.3), FVector(-10.0, 0.0, 0.0));
		TestTranslation(*this, TEXT("Auto play, reverse across the start"), EvaluateLayerRootMotion(Context, Reverse, nullptr, nullptr, 1.95, 2.05), FVector(-10.0, 0.0, 0.0));

		const FAnimSequenceTrackPackedData NoRootMotion = MakeAutoPlay(2, 1.0);
		TestTranslation(*this, TEXT("Slot without root motion"), EvaluateLayerRootMotion(Context, NoRootMotion, nullptr, nullptr, 1.5, 1.6), FVector::ZeroVector);

		const FAnimSequenceTrackPackedData Mirrored = MakeAutoPlay(3, 1.0);
		TestTranslation(*this, TEXT("Mirrored slot"), EvaluateLayerRootMotion(Context, Mirrored, nullptr, nullptr, 1.5, 1.6), FVector(-10.0, 0.0, 0.0));
	}

	// Blends: Source X from 0, Target Y from t = 1 over 0.2 s. Weights at the interval midpoint.
	{
		const FAnimSequenceTrackPackedData Source = MakeAutoPlay(0, 0.0);
		const FAnimSequenceTrackPackedData Target = MakeAutoPlay(1, 1.0);
		const FAnimSequenceTrackBlendState Blend = MakeBlend(Source, 1.0, 0.2f);

		TestTranslation(*this, TEXT("Running blend weights at the midpoint"), EvaluateLayerRootMotion(Context, Target, &Blend, nullptr, 1.0, 1.1), FVector(7.5, 1.25, 0.0));
		TestTranslation(*this, TEXT("Finished blend plays the Target"), EvaluateLayerRootMotion(Context, Target, &Blend, nullptr, 1.3, 1.4), FVector(0.0, 5.0, 0.0));

		const FAnimSequenceTrackPackedData TargetOnly = MakeAutoPlay(1, 1.0, 0.0f, 1.0f, EAnimSequenceTrackLoopMode::Loop, 0.2f, EAnimSequenceTrackRootMotionBlend::TargetOnly);
		TestTranslation(*this, TEXT("Target-only blend: only the Target moves"), EvaluateLayerRootMotion(Context, TargetOnly, &Blend, nullptr, 1.0, 1.1), FVector(0.0, 5.0, 0.0));

		const FAnimSequenceTrackBlendState Instant = MakeBlend(Source, 1.0, 0.0f);
		TestTranslation(*this, TEXT("Instant switch at T0: Target only"), EvaluateLayerRootMotion(Context, Target, &Instant, nullptr, 1.0, 1.1), FVector(0.0, 5.0, 0.0));
	}

	// Manual: positions don't move with time; opted-in position changes on the same sequence do.
	{
		constexpr EAnimSequenceTrackManualRootMotion TeleportMode = EAnimSequenceTrackManualRootMotion::Teleport;
		constexpr EAnimSequenceTrackManualRootMotion AdvanceMode = EAnimSequenceTrackManualRootMotion::Advance;
		const FAnimSequenceTrackPackedData Previous = MakeManual(0, 0.2f, TeleportMode);
		const FAnimSequenceTrackPackedData Teleport = MakeManual(0, 0.5f, TeleportMode);
		const FAnimSequenceTrackPackedData Advance = MakeManual(0, 0.5f, AdvanceMode);
		const FAnimSequenceTrackBlendState Instant = MakeBlend(Previous, 1.0, 0.0f);

		TestTranslation(*this, TEXT("Manual holds still"), EvaluateLayerRootMotion(Context, Previous, nullptr, nullptr, 1.0, 1.1), FVector::ZeroVector);
		TestTranslation(*this, TEXT("Manual position change teleports by default"), EvaluateLayerRootMotion(Context, Teleport, &Instant, &Previous, 1.0, 1.1), FVector::ZeroVector);
		TestTranslation(*this, TEXT("Manual position change advances when opted in"), EvaluateLayerRootMotion(Context, Advance, &Instant, &Previous, 1.0, 1.1), FVector(30.0, 0.0, 0.0));
		TestTranslation(*this, TEXT("Advance applies only with the pre-patch Target"), EvaluateLayerRootMotion(Context, Advance, &Instant, nullptr, 1.0, 1.1), FVector::ZeroVector);

		// The move is only known in the frame of the change, so all of it lands there, whatever the blend time.
		const FAnimSequenceTrackBlendState Blended = MakeBlend(Previous, 1.0, 0.2f);
		TestTranslation(*this, TEXT("Advance with a blend time lands whole in the frame of the change"), EvaluateLayerRootMotion(Context, Advance, &Blended, &Previous, 1.0, 1.1), FVector(30.0, 0.0, 0.0));

		// A position change moves the instance even when no time passes (paused).
		TestTranslation(*this, TEXT("Advance while paused still moves"), EvaluateLayerRootMotion(Context, Advance, &Instant, &Previous, 1.0, 1.0), FVector(30.0, 0.0, 0.0));

		// While blending in, an Advance track keeps the Source's share of the motion.
		const FAnimSequenceTrackPackedData Walking = MakeAutoPlay(0, 0.0);
		const FAnimSequenceTrackBlendState FromWalking = MakeBlend(Walking, 1.0, 0.2f);
		TestTranslation(*this, TEXT("Advance keeps the blend's Source motion"), EvaluateLayerRootMotion(Context, Advance, &FromWalking, &Advance, 1.0, 1.1), FVector(7.5, 0.0, 0.0));

		const FAnimSequenceTrackPackedData NearEnd = MakeManual(0, 0.9f, TeleportMode);
		const FAnimSequenceTrackPackedData Wrapped = MakeManual(0, 0.1f, AdvanceMode);
		TestTranslation(*this, TEXT("Looping advance takes the shorter way"), EvaluateLayerRootMotion(Context, Wrapped, &Instant, &NearEnd, 1.0, 1.1), FVector(20.0, 0.0, 0.0));

		const FAnimSequenceTrackPackedData OtherSequence = MakeManual(1, 0.1f, TeleportMode, 2.0f);
		const FAnimSequenceTrackPackedData SwitchAdvance = MakeManual(0, 0.5f, AdvanceMode);
		TestTranslation(*this, TEXT("Advance across sequences teleports"), EvaluateLayerRootMotion(Context, SwitchAdvance, &Instant, &OtherSequence, 1.0, 1.1), FVector::ZeroVector);
	}

	// Blend space: samples stay in phase over a cycle of length 1 / (0.5 / 1 + 0.5 / 2) = 4/3 s.
	{
		const FAnimSequenceTrackPackedData BlendSpace = MakeBlendSpace(1.0, 0.5f, 0.5f);
		TestTranslation(*this, TEXT("Blend space samples in phase"), EvaluateLayerRootMotion(Context, BlendSpace, nullptr, nullptr, 1.0, 1.1), FVector(3.75, 3.75, 0.0));

		const FAnimSequenceTrackPackedData Clamped = MakeBlendSpace(1.0, 0.5f, 0.5f, EAnimSequenceTrackLoopMode::Clamp);
		TestTranslation(*this, TEXT("Clamped blend space stops together"), EvaluateLayerRootMotion(Context, Clamped, nullptr, nullptr, 3.0, 3.1), FVector::ZeroVector);
	}

	return true;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Layer composition and pose mirroring.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimSequenceTrackRootMotionCompositionTest,
	"System.Engine.Animation.AnimSequenceTrackRootMotion.Composition",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTrackRootMotionCompositionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTrack;
	using namespace UE::AnimSequenceTrack::RootMotionTests;

	const FTransform Base(FVector(10.0, 0.0, 0.0));
	const FTransform Layer(FVector(0.0, 10.0, 0.0));
	const FTransform Turn(FRotator(0.0, 90.0, 0.0));

	TestTranslation(*this, TEXT("Base layer alone"), ComposeRootMotion({ { Base, 1.0f } }), FVector(10.0, 0.0, 0.0));
	TestTranslation(*this, TEXT("Base layer at half weight blends with identity"), ComposeRootMotion({ { Base, 0.5f } }), FVector(5.0, 0.0, 0.0));
	TestTranslation(*this, TEXT("Override layer at half weight"), ComposeRootMotion({ { Base, 1.0f }, { Layer, 0.5f } }), FVector(5.0, 5.0, 0.0));
	TestTranslation(*this, TEXT("Override layer at full weight replaces"), ComposeRootMotion({ { Base, 1.0f }, { Layer, 1.0f } }), FVector(0.0, 10.0, 0.0));
	TestTranslation(*this, TEXT("Zero-weight layer is skipped"), ComposeRootMotion({ { Base, 1.0f }, { Layer, 0.0f } }), FVector(10.0, 0.0, 0.0));
	TestEqual(TEXT("Rotation blends by weight"), ComposeRootMotion({ { FTransform::Identity, 1.0f }, { Turn, 0.5f } }).GetRotation().Rotator().Yaw, 45.0, 1.0e-2);
	TestTranslation(*this, TEXT("No layers: identity"), ComposeRootMotion({}), FVector::ZeroVector);

	const FTransform Mirrored = MirrorRootMotion(FTransform(FRotator(0.0, 30.0, 0.0), FVector(10.0, 5.0, 0.0)), EAxis::X);
	TestTranslation(*this, TEXT("Mirror across X negates X"), Mirrored, FVector(-10.0, 5.0, 0.0));
	TestEqual(TEXT("Mirror across X negates yaw"), Mirrored.GetRotation().Rotator().Yaw, -30.0, 1.0e-2);
	TestTranslation(*this, TEXT("No mirror axis: unchanged"), MirrorRootMotion(Base, EAxis::None), FVector(10.0, 0.0, 0.0));
	return true;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// The request flags survive serialization, and data saved before them reads the defaults.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimSequenceTrackRootMotionSerializationTest,
	"System.Engine.Animation.AnimSequenceTrackRootMotion.Serialization",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTrackRootMotionSerializationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTrack::RootMotionTests;

	const auto RoundTrip = [](FAnimSequenceTrackPackedData Source, bool bClearRootMotionBits)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes);
		Writer.UsingCustomVersion(FFortniteMainBranchObjectVersion::GUID);
		Source.Serialize(Writer);

		// The packed word is written first; data saved before the flags existed has zeros at bits 24/25.
		if (bClearRootMotionBits)
		{
			uint32 PackedBits = 0;
			FMemory::Memcpy(&PackedBits, Bytes.GetData(), sizeof(PackedBits));
			PackedBits &= ~((1u << 24) | (1u << 25));
			FMemory::Memcpy(Bytes.GetData(), &PackedBits, sizeof(PackedBits));
		}

		FMemoryReader Reader(Bytes);
		Reader.SetCustomVersions(Writer.GetCustomVersions());
		FAnimSequenceTrackPackedData Loaded;
		Loaded.Serialize(Reader);
		return Loaded;
	};

	const FAnimSequenceTrackPackedData Manual = MakeManual(3, 0.25f, EAnimSequenceTrackManualRootMotion::Advance);
	FAnimSequenceTrackManualData TargetOnlyData;
	TargetOnlyData.SequenceIndex = 3;
	TargetOnlyData.RootMotionBlend = EAnimSequenceTrackRootMotionBlend::TargetOnly;
	TargetOnlyData.ManualRootMotion = EAnimSequenceTrackManualRootMotion::Advance;
	const FAnimSequenceTrackPackedData Flagged = FAnimSequenceTrackPackedData::Pack(TargetOnlyData, 1.0f);

	const FAnimSequenceTrackPackedData Loaded = RoundTrip(Flagged, false);
	TestTrue(TEXT("Target-only survives"), Loaded.GetRootMotionBlend() == EAnimSequenceTrackRootMotionBlend::TargetOnly);
	TestTrue(TEXT("Advance survives"), Loaded.GetManualRootMotion() == EAnimSequenceTrackManualRootMotion::Advance);
	TestEqual(TEXT("Sequence index survives"), Loaded.GetSequenceIndex(), 3);

	const FAnimSequenceTrackPackedData Legacy = RoundTrip(Flagged, true);
	TestFalse(TEXT("Old data: not target-only"), Legacy.GetRootMotionBlend() == EAnimSequenceTrackRootMotionBlend::TargetOnly);
	TestFalse(TEXT("Old data: teleports"), Legacy.GetManualRootMotion() == EAnimSequenceTrackManualRootMotion::Advance);
	TestEqual(TEXT("Old data: sequence index"), Legacy.GetSequenceIndex(), 3);

	const FAnimSequenceTrackPackedData Auto = RoundTrip(MakeAutoPlay(2, 1.0, 0.0f, 1.0f, EAnimSequenceTrackLoopMode::Loop, 0.0f, EAnimSequenceTrackRootMotionBlend::TargetOnly), false);
	TestTrue(TEXT("Auto play target-only survives"), Auto.GetRootMotionBlend() == EAnimSequenceTrackRootMotionBlend::TargetOnly);
	TestTrue(TEXT("Manual advance survives"), RoundTrip(Manual, false).GetManualRootMotion() == EAnimSequenceTrackManualRootMotion::Advance);

	// Data saved before track layers (older layout, bits 24/25 meant nothing) loads with the defaults, even when loaded
	// into a request that had the options set.
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes);
		uint32 LegacyPackedBits = 3u | (1u << 24) | (1u << 25);
		float LegacyPosition = 0.25f;
		float LegacyPreviousPosition = 0.0f;
		Writer << LegacyPackedBits << LegacyPosition << LegacyPreviousPosition;

		FMemoryReader Reader(Bytes);
		Reader.SetCustomVersion(FFortniteMainBranchObjectVersion::GUID, FFortniteMainBranchObjectVersion::AnimSequenceTrackTimestamps, TEXT("FortniteMainBranchObjectVersion"));
		FAnimSequenceTrackPackedData LegacyLoaded = Flagged;
		LegacyLoaded.Serialize(Reader);
		TestFalse(TEXT("Legacy layout: not target-only"), LegacyLoaded.GetRootMotionBlend() == EAnimSequenceTrackRootMotionBlend::TargetOnly);
		TestFalse(TEXT("Legacy layout: teleports"), LegacyLoaded.GetManualRootMotion() == EAnimSequenceTrackManualRootMotion::Advance);
		TestEqual(TEXT("Legacy layout: sequence index"), LegacyLoaded.GetSequenceIndex(), 3);
		TestEqual(TEXT("Legacy layout: manual position"), LegacyLoaded.GetManualPosition(), 0.25f);
	}
	return true;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Loaded tracks are initialized before the first root motion query reads them (the frame's submit comes after it).

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimSequenceTrackRootMotionLoadTest,
	"System.Engine.Animation.AnimSequenceTrackRootMotion.LoadedTracksBeforeExtraction",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTrackRootMotionLoadTest::RunTest(const FString& Parameters)
{
	UAnimSequenceTransformProviderData* Provider = NewObject<UAnimSequenceTransformProviderData>();
	Provider->Sequences.SetNum(1);
	Provider->Layers.SetNum(1);
	Provider->bEnableRootMotion = true;

	UInstancedSkinnedMeshComponent* Owner = NewObject<UInstancedSkinnedMeshComponent>();
	UAnimSequenceTransformProviderDataInstance* Instance = UAnimSequenceTransformProviderDataInstance::CreateAnimSequenceTransformProviderDataInstance(Provider, Owner);
	if (!TestNotNull(TEXT("Instance"), Instance))
	{
		return false;
	}
	// A clamped auto-play track from the start of the sequence. The play anchor isn't saved: until the loaded track is
	// rebased, it reads as if it had been playing since time 0 and sits clamped at the end, without motion.
	const int32 Track = Instance->AllocateTrack();
	FAnimSequenceTrackAutoPlayData Data;
	Data.SequenceIndex = 0;
	Data.LoopMode = EAnimSequenceTrackLoopMode::Clamp;
	Instance->TrackPools[0].UpdateTrack(Track, FAnimSequenceTrackPackedData::Pack(Data, 0.0));
	Instance->SubmitChanges();

	TArray<uint8> Bytes;
	FObjectWriter Writer(Instance, Bytes);

	UInstancedSkinnedMeshComponent* LoadedOwner = NewObject<UInstancedSkinnedMeshComponent>();
	UAnimSequenceTransformProviderDataInstance* Loaded = NewObject<UAnimSequenceTransformProviderDataInstance>(LoadedOwner);
	FObjectReader Reader(Loaded, Bytes);
	Loaded->PostLoad();
	if (!TestTrue(TEXT("Loaded tracks start uninitialized"), Loaded->bNeedsPostLoadInit) || !TestTrue(TEXT("Root motion state"), Loaded->RootMotionState.IsValid() && Loaded->RootMotionState->Slots.Num() == 1))
	{
		return false;
	}

	const TSharedRef<FAnimSequenceRootTrack> RootTrack = UE::AnimSequenceTrack::RootMotionTests::MakeTrack(1.0f, 31, FVector(100.0, 0.0, 0.0));
	Loaded->RootMotionState->Slots[0].Track = RootTrack;
	Loaded->RootMotionState->Slots[0].PlayLength = 1.0f;

	Loaded->PrepareRootMotionAt(10.0, 10.1);
	TestFalse(TEXT("Preparing initializes loaded tracks"), Loaded->bNeedsPostLoadInit);
	TestEqual(TEXT("The first query reads the rebased track (moves one frame from the start)"), Loaded->GetRootMotion(Track).GetTranslation().X, 10.0, 1.0e-2);
	return true;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// A mirrored track mirrors its root motion even when the base layer contributes none.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimSequenceTrackRootMotionPoseMirrorTest,
	"System.Engine.Animation.AnimSequenceTrackRootMotion.PoseMirrorWithoutBaseRootMotion",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceTrackRootMotionPoseMirrorTest::RunTest(const FString& Parameters)
{
	UAnimSequenceTransformProviderData* Provider = NewObject<UAnimSequenceTransformProviderData>();
	Provider->Sequences.SetNum(1);
	Provider->Layers.SetNum(2);
	Provider->Layers[0].RootMotionWeight = 0.0f;
	Provider->bEnableRootMotion = true;

	UInstancedSkinnedMeshComponent* Owner = NewObject<UInstancedSkinnedMeshComponent>();
	UAnimSequenceTransformProviderDataInstance* Instance = UAnimSequenceTransformProviderDataInstance::CreateAnimSequenceTransformProviderDataInstance(Provider, Owner);
	if (!TestNotNull(TEXT("Instance"), Instance) || !TestTrue(TEXT("Root motion state"), Instance->RootMotionState.IsValid() && Instance->RootMotionState->Slots.Num() == 1))
	{
		return false;
	}

	const int32 Track = Instance->AllocateTrack();
	FAnimSequenceTrackAutoPlayData Data;
	Data.SequenceIndex = 0;
	Instance->TrackPools[1].UpdateTrack(Track, FAnimSequenceTrackPackedData::Pack(Data, 0.0));
	Instance->TrackPools[0].GetData(Track).SetPoseMirrored(true);

	Instance->RootMotionState->Slots[0].Track = UE::AnimSequenceTrack::RootMotionTests::MakeTrack(1.0f, 31, FVector(100.0, 0.0, 0.0));
	Instance->RootMotionState->Slots[0].PlayLength = 1.0f;
	Instance->RootMotionState->MirrorAxis = EAxis::X;

	Instance->PrepareRootMotionAt(1.0, 1.1);
	TestEqual(TEXT("The override layer's motion is mirrored with the pose"), Instance->GetRootMotion(Track).GetTranslation().X, -10.0, 1.0e-2);

	TArray<FAnimSequenceRootMotion> RootMotions;
	Instance->GetRootMotions(RootMotions);
	if (TestTrue(TEXT("GetRootMotions covers every track"), RootMotions.IsValidIndex(Track)))
	{
		TestEqual(TEXT("GetRootMotions matches GetRootMotion"), RootMotions[Track].Translation.X, -10.0f, 1.0e-2f);
	}
	return true;
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// Baked tracks match UAnimSequence::ExtractRootMotion on compressed data, and the cache shares them.

#if WITH_EDITOR
namespace UE::AnimSequenceTrack::RootMotionTests
{
	// Hand-authored sequences evaluate as reference pose under the sequencer data model; the legacy model compresses keys.
	struct FScopedLegacyAnimDataModel
	{
		TArray<UE::Anim::DataModel::IAnimationDataModels*> SuspendedFeatures;

		FScopedLegacyAnimDataModel()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName FeatureName = UE::Anim::DataModel::IAnimationDataModels::GetModularFeatureName();
			SuspendedFeatures = Features.GetModularFeatureImplementations<UE::Anim::DataModel::IAnimationDataModels>(FeatureName);
			for (UE::Anim::DataModel::IAnimationDataModels* Feature : SuspendedFeatures)
			{
				Features.UnregisterModularFeature(FeatureName, Feature);
			}
		}

		~FScopedLegacyAnimDataModel()
		{
			IModularFeatures& Features = IModularFeatures::Get();
			const FName FeatureName = UE::Anim::DataModel::IAnimationDataModels::GetModularFeatureName();
			for (UE::Anim::DataModel::IAnimationDataModels* Feature : SuspendedFeatures)
			{
				Features.RegisterModularFeature(FeatureName, Feature);
			}
		}
	};

	// Root travels and turns along a curve (not linear), so interpolation differences show.
	UAnimSequence* MakeCompressedRootMotionSequence(USkeleton* Skeleton, float DurationSeconds)
	{
		constexpr int32 Fps = 30;
		const FScopedLegacyAnimDataModel ScopedLegacyModel;

		UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Sequence->SetSkeleton(Skeleton);
		Sequence->bEnableRootMotion = true;

		const int32 NumFrames = FMath::Max(1, FMath::CeilToInt(DurationSeconds * Fps));
		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();

		IAnimationDataController& Controller = Sequence->GetController();
		Controller.OpenBracket(NSLOCTEXT("AnimSequenceTrackRootMotionTests", "Init", "Init"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(Fps, 1), false);
		Controller.SetNumberOfFrames(NumFrames, false);

		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			const FTransform RefTransform = RefSkeleton.GetRefBonePose()[BoneIndex];
			TArray<FVector3f> PosKeys;
			TArray<FQuat4f> RotKeys;
			TArray<FVector3f> ScaleKeys;

			for (int32 Key = 0; Key <= NumFrames; ++Key)
			{
				const float Alpha = static_cast<float>(Key) / static_cast<float>(NumFrames);
				FTransform Local = RefTransform;
				if (BoneIndex == 0)
				{
					const FQuat Yaw(FVector::UpVector, FMath::DegreesToRadians(120.0f * Alpha * Alpha));
					Local.SetRotation(Yaw * RefTransform.GetRotation());
					Local.SetTranslation(RefTransform.GetTranslation() + FVector(300.0f * Alpha, 80.0f * FMath::Sin(Alpha * UE_PI), 0.0f));
				}
				PosKeys.Add(FVector3f(Local.GetTranslation()));
				RotKeys.Add(FQuat4f(Local.GetRotation()));
				ScaleKeys.Add(FVector3f(Local.GetScale3D()));
			}

			const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);
			Controller.AddBoneCurve(BoneName, false);
			Controller.SetBoneTrackKeys(BoneName, PosKeys, RotKeys, ScaleKeys, false);
		}

		Controller.NotifyPopulated();
		Controller.CloseBracket(false);

		Sequence->CacheDerivedDataForCurrentPlatform();
		Sequence->WaitOnExistingCompression();
		return Sequence;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimSequenceRootTrackParityTest,
	"System.Engine.Animation.AnimSequenceTrackRootMotion.CompressedParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimSequenceRootTrackParityTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimSequenceTrack::RootMotionTests;

	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("Engine skeletal cube"), Mesh) || !TestNotNull(TEXT("Skeleton"), Mesh->GetSkeleton()))
	{
		return false;
	}

	UAnimSequence* Sequence = MakeCompressedRootMotionSequence(Mesh->GetSkeleton(), 1.5f);
	if (!TestTrue(TEXT("Compressed data is ready"), Sequence->IsBoneCompressedDataValid()))
	{
		return false;
	}

	const TUniquePtr<FAnimSequenceRootTrack> Track = FAnimSequenceRootTrack::Bake(*Sequence);
	if (!TestTrue(TEXT("Baked"), Track.IsValid()))
	{
		return false;
	}

	// Interval matrix: shape (forward: inside, across the end, from the end; backward: inside, across the start, from the
	// start) x looping. Crossing a boundary loops or clamps; starting on it steps straight into the next loop or stays.
	const float Length = Sequence->GetPlayLength();
	struct FShape
	{
		const TCHAR* Name;
		float Start;
		float Delta;
	};
	const FShape Shapes[] =
	{
		{ TEXT("forward inside"),        0.37f,          0.23f },
		{ TEXT("forward across end"),    Length - 0.05f, 0.21f },
		{ TEXT("forward from end"),      Length,         0.1f },
		{ TEXT("backward inside"),       0.6f,           -0.23f },
		{ TEXT("backward across start"), 0.04f,          -0.19f },
		{ TEXT("backward from start"),   0.0f,           -0.1f },
	};

	double MaxTranslationError = 0.0;
	double MaxRotationError = 0.0;
	for (const FShape& Shape : Shapes)
	{
		for (const bool bLooping : { true, false })
		{
			FAnimExtractContext Context;
			Context.bEnforceCompressedDataSampling = true;
			Context.bLooping = bLooping;
			Context.CurrentTime = Shape.Start;
			Context.DeltaTimeRecord.Set(Shape.Start, Shape.Delta);
			const FTransform Expected = Sequence->ExtractRootMotion(Context);
			const FTransform Actual = Track->ExtractRootMotion(Shape.Start, Shape.Delta, bLooping);

			const double TranslationError = (Expected.GetTranslation() - Actual.GetTranslation()).Size();
			// FQuat::AngularDistance goes through acos near 1 and reports ~0.05 deg for float-identical rotations; the
			// half-angle from the vector part is stable at small angles.
			FQuat Difference = Expected.GetRotation().Inverse() * Actual.GetRotation();
			if (Difference.W < 0.0)
			{
				Difference = FQuat(-Difference.X, -Difference.Y, -Difference.Z, -Difference.W);
			}
			const double RotationError = FMath::RadiansToDegrees(2.0 * FMath::Atan2(FVector(Difference.X, Difference.Y, Difference.Z).Size(), Difference.W));
			MaxTranslationError = FMath::Max(MaxTranslationError, TranslationError);
			MaxRotationError = FMath::Max(MaxRotationError, RotationError);

			if (TranslationError > 1.0e-2 || RotationError > 1.0e-2)
			{
				AddError(FString::Printf(TEXT("%s, %s: baked %s vs sequence %s (%.5f cm, %.5f deg)"),
					Shape.Name, bLooping ? TEXT("looping") : TEXT("clamped"),
					*Actual.ToString(), *Expected.ToString(), TranslationError, RotationError));
			}
		}
	}
	AddInfo(FString::Printf(TEXT("Max error vs sequence extraction: %.6f cm, %.6f deg"), MaxTranslationError, MaxRotationError));

	// One copy per sequence: a second lookup shares the track, and releasing every holder frees the entry.
	FAnimSequenceRootTrackCache& Cache = FAnimSequenceRootTrackCache::Get();
	const int32 LiveBefore = Cache.GetNumLiveEntries();
	{
		TSharedPtr<const FAnimSequenceRootTrack> First;
		TSharedPtr<const FAnimSequenceRootTrack> Second;
		TestTrue(TEXT("First lookup bakes"), Cache.FindOrBake(*Sequence, First) == FAnimSequenceRootTrackCache::EResult::Ready);
		TestTrue(TEXT("Second lookup is ready"), Cache.FindOrBake(*Sequence, Second) == FAnimSequenceRootTrackCache::EResult::Ready);
		TestTrue(TEXT("Both holders share one track"), First.IsValid() && First == Second);
		TestEqual(TEXT("One live entry added"), Cache.GetNumLiveEntries(), LiveBefore + 1);
	}
	TestEqual(TEXT("Released entries are not live"), Cache.GetNumLiveEntries(), LiveBefore);
	return true;
}
#endif // WITH_EDITOR

#endif // WITH_DEV_AUTOMATION_TESTS
