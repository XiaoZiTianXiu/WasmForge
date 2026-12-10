// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorChangeReport.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneChannelData.h"
#include "Channels/MovieSceneStringChannel.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "Curves/KeyHandle.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Internationalization/Text.h"
#include "Math/Quat.h"
#include "Math/Range.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "Scripting/AnimGenOfflineScriptingSectionHelpers.h"
#include "Templates/UnrealTemplate.h"
#include "Tests/AnimGenOfflineAnimDescriptionTestFixtures.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::AnimGenOffline::Tests::GeneratorChange
{
	// The tick resolution of the test movie scenes. A model frame is 800 ticks at 30 and 400 ticks at 60 frames per second.
	const FFrameRate TestTickResolution(24000, 1);

	// A transient movie scene with one Generated Animation section over a closed range that starts at tick zero.
	struct FGeneratorChangeFixture
	{
		explicit FGeneratorChangeFixture(int32 NumSeconds)
			: MovieScene(NewObject<UMovieScene>(GetTransientPackage(), NAME_None, RF_Transactional))
		{
			UMovieScene* NewMovieScene = MovieScene.Get();
			if (NewMovieScene == nullptr)
			{
				return;
			}
			NewMovieScene->SetTickResolutionDirectly(TestTickResolution);
			NewMovieScene->SetDisplayRate(FFrameRate(30, 1));
			Section.Reset(NewObject<UAnimGenOfflineGeneratorSection>(NewMovieScene, NAME_None, RF_Transactional));
			UAnimGenOfflineGeneratorSection* NewSection = Section.Get();
			if (NewSection != nullptr)
			{
				NewSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000 * NumSeconds)));
			}
		}

		TStrongObjectPtr<UMovieScene> MovieScene;
		TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section;
	};

	// A new generator of the class inside the section, as the class picker and the script function make one.
	template <typename GeneratorType>
	GeneratorType* MakeGenerator(UAnimGenOfflineGeneratorSection& Section)
	{
		return NewObject<GeneratorType>(&Section, NAME_None, RF_Transactional);
	}

	// A stored pose of two bones with numbers that follow from Seed, so a test recognizes its captured data again.
	FAnimGenOfflineTargetPoseKeyframe MakePose(int32 KeyTick, int32 FrameIndex, float Seed, bool bIsFullBody, EAnimGenOfflineEffector Effectors)
	{
		FAnimGenOfflineTargetPoseKeyframe Pose;
		Pose.KeyTick = FFrameNumber(KeyTick);
		Pose.FrameIndex = FrameIndex;
		Pose.BonePositions = {FVector3f(Seed, Seed + 0.25f, Seed + 0.5f), FVector3f(Seed * 2.0f, -Seed, 7.0f)};
		Pose.BoneRotations = {FQuat4f(FVector3f::UpVector, Seed * 0.01f), FQuat4f(FVector3f::ForwardVector, Seed * 0.02f)};
		Pose.ActorTransform = FTransform(FRotator(0.0, static_cast<double>(Seed), 0.0), FVector(static_cast<double>(Seed) * 10.0, 20.0, 0.0));
		Pose.bHasActorTransform = true;
		Pose.bAnchorFromGeneratedMotion = FrameIndex % 20 == 0;
		Pose.Effectors = Effectors;
		Pose.bIsFullBodyTarget = bIsFullBody;
		Pose.SourceKeyTicks = {FFrameNumber(KeyTick)};
		return Pose;
	}

	FAnimGenOfflineTargetTransformKeyframe MakeTransform(int32 KeyTick, int32 FrameIndex, double Seed)
	{
		FAnimGenOfflineTargetTransformKeyframe Keyframe;
		Keyframe.KeyTick = FFrameNumber(KeyTick);
		Keyframe.FrameIndex = FrameIndex;
		Keyframe.Transform = FTransform(FRotator(0.0, Seed * 3.0, 0.0), FVector(Seed, Seed * 2.0, 0.0));
		return Keyframe;
	}

	// Whether two stored poses hold the same captured data bit for bit: the bones, the anchor and the anchor flags.
	bool HasSameCapture(const FAnimGenOfflineTargetPoseKeyframe& First, const FAnimGenOfflineTargetPoseKeyframe& Second)
	{
		return First.BonePositions == Second.BonePositions && First.BoneRotations == Second.BoneRotations
			&& First.ActorTransform.Equals(Second.ActorTransform, 0.0) && First.bHasActorTransform == Second.bHasActorTransform
			&& First.bAnchorFromGeneratedMotion == Second.bAnchorFromGeneratedMotion;
	}

	bool HasTicks(TConstArrayView<FFrameNumber> Ticks, const TArray<int32>& ExpectedTicks)
	{
		if (Ticks.Num() != ExpectedTicks.Num())
		{
			return false;
		}
		for (int32 TickIndex = 0; TickIndex < Ticks.Num(); ++TickIndex)
		{
			if (Ticks[TickIndex].Value != ExpectedTicks[TickIndex])
			{
				return false;
			}
		}
		return true;
	}

	void AddKeys(FMovieSceneAudioTriggerChannel* Channel, const TArray<int32>& Ticks)
	{
		if (Channel == nullptr)
		{
			return;
		}
		TMovieSceneChannelData<bool> ChannelData = Channel->GetData();
		for (const int32 Tick : Ticks)
		{
			ChannelData.AddKey(FFrameNumber(Tick), true);
		}
	}

	// Whether a target channel exists and holds keys on exactly these ticks.
	bool HasKeys(const FMovieSceneAudioTriggerChannel* Channel, const TArray<int32>& ExpectedTicks)
	{
		return Channel != nullptr && HasTicks(Channel->GetTimes(), ExpectedTicks);
	}

	const FAnimGenOfflineTargetPoseKeyframe* FindPose(const FAnimGenOfflineTargetPoseData& Data, int32 KeyTick)
	{
		return Data.PoseKeyframes.FindByPredicate([KeyTick](const FAnimGenOfflineTargetPoseKeyframe& Pose)
			{
				return Pose.KeyTick.Value == KeyTick;
			});
	}

	const FAnimGenOfflineGeneratorChangeEntry* FindEntry(const FAnimGenOfflineGeneratorChangeReport& Report, EAnimGenOfflineGeneratorChangeItem Item,
		EAnimGenOfflineGeneratorChangeDropReason DropReason, FName ChannelId = NAME_None)
	{
		return Report.Entries.FindByPredicate([Item, DropReason, ChannelId](const FAnimGenOfflineGeneratorChangeEntry& Entry)
			{
				return Entry.Item == Item && Entry.DropReason == DropReason && Entry.ChannelId == ChannelId;
			});
	}

	// Whether the report has an entry for the item, the reason and the channel that covers exactly these key ticks.
	bool HasEntry(const FAnimGenOfflineGeneratorChangeReport& Report, EAnimGenOfflineGeneratorChangeItem Item, EAnimGenOfflineGeneratorChangeDropReason DropReason,
		FName ChannelId, const TArray<int32>& ExpectedTicks)
	{
		const FAnimGenOfflineGeneratorChangeEntry* Entry = FindEntry(Report, Item, DropReason, ChannelId);
		return Entry != nullptr && Entry->NumItems == ExpectedTicks.Num() && HasTicks(Entry->Ticks, ExpectedTicks);
	}

	// Whether the report has an entry without ticks for the item and the reason, as the text and the movement source get.
	bool HasSingleEntry(const FAnimGenOfflineGeneratorChangeReport& Report, EAnimGenOfflineGeneratorChangeItem Item, EAnimGenOfflineGeneratorChangeDropReason DropReason)
	{
		const FAnimGenOfflineGeneratorChangeEntry* Entry = FindEntry(Report, Item, DropReason);
		return Entry != nullptr && Entry->NumItems == 1 && Entry->Ticks.IsEmpty();
	}

	int32 CountEntries(const FAnimGenOfflineGeneratorChangeReport& Report, EAnimGenOfflineGeneratorChangeItem Item)
	{
		int32 NumEntries = 0;
		for (const FAnimGenOfflineGeneratorChangeEntry& Entry : Report.Entries)
		{
			if (Entry.Item == Item)
			{
				++NumEntries;
			}
		}
		return NumEntries;
	}

	// The ticks of the keys FillKeyedSection puts on each channel, and of the stored targets it makes for them.
	const TArray<int32> FullBodyTicks = {8000, 32000};
	const TArray<int32> LeftHandTicks = {8040};
	const TArray<int32> RightHandTicks = {16000};
	const TArray<int32> LeftFootTicks = {24000};
	const TArray<int32> RightFootTicks = {24000};
	const TArray<int32> HipsTicks = {40000};
	const TArray<int32> TransformTicks = {48000, 56000};
	const TArray<int32> DescriptionTicks = {0, 24000};
	const TArray<int32> StoredPoseTicks = {8040, 16000, 24000, 32000, 40000};

	// Gives a keyed generator a description with two keys, generated movement, keys on all seven target channels and stored
	// targets for them. The pose at frame 10 has a full body key and a left hand key and is owned by the left hand key.
	void FillKeyedSection(UAnimGenOfflineGeneratorSection& Section, UAnimGenOfflineKeyedDescriptionTestGenerator& Generator, const FString& Text)
	{
		Section.SetPoseGenerator(&Generator, false);
		Generator.SetAnimDescription(Text);
		if (FMovieSceneStringChannel* DescriptionKeys = Generator.GetAnimDescriptionKeys())
		{
			TMovieSceneChannelData<FString> DescriptionData = DescriptionKeys->GetData();
			DescriptionData.AddKey(FFrameNumber(0), FString(TEXT("Walk")));
			DescriptionData.AddKey(FFrameNumber(24000), FString(TEXT("Run")));
		}
		Generator.SetMovementSource(EAnimGenOfflineMovementSource::GeneratedAnimation);
		AddKeys(Generator.GetTargetPoseChannel(), FullBodyTicks);
		AddKeys(Generator.GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftHand), LeftHandTicks);
		AddKeys(Generator.GetEffectorTargetChannel(EAnimGenOfflineEffector::RightHand), RightHandTicks);
		AddKeys(Generator.GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftFoot), LeftFootTicks);
		AddKeys(Generator.GetEffectorTargetChannel(EAnimGenOfflineEffector::RightFoot), RightFootTicks);
		AddKeys(Generator.GetEffectorTargetChannel(EAnimGenOfflineEffector::Hips), HipsTicks);
		AddKeys(Generator.GetTargetTransformChannel(), TransformTicks);

		FAnimGenOfflineTargetPoseData Data;
		Data.BoneNames = {FName("root"), FName("pelvis")};
		Data.PoseKeyframes.Reserve(5);
		FAnimGenOfflineTargetPoseKeyframe& SharedPose = Data.PoseKeyframes.Add_GetRef(MakePose(8040, 10, 1.0f, true, EAnimGenOfflineEffector::LeftHand));
		SharedPose.SourceKeyTicks = {FFrameNumber(8040), FFrameNumber(8000)};
		Data.PoseKeyframes.Add(MakePose(16000, 20, 2.0f, false, EAnimGenOfflineEffector::RightHand));
		Data.PoseKeyframes.Add(MakePose(24000, 30, 3.0f, false, EAnimGenOfflineEffector::LeftFoot | EAnimGenOfflineEffector::RightFoot));
		Data.PoseKeyframes.Add(MakePose(32000, 40, 4.0f, true, EAnimGenOfflineEffector::None));
		Data.PoseKeyframes.Add(MakePose(40000, 50, 5.0f, false, EAnimGenOfflineEffector::Hips));
		Data.TransformKeyframes.Add(MakeTransform(48000, 60, 6.0));
		Data.TransformKeyframes.Add(MakeTransform(56000, 70, 7.0));
		Data.PendingRecaptureTicks = {FFrameNumber(16000)};
		Section.SetTargetPoseData(MoveTemp(Data));

		// A record in the key memory, which every switch has to forget.
		Section.GetReconciledTargetChannelKeys().FindOrAdd(0).Add(FKeyHandle(), 8000);
	}

	// Whether two generators hold the same description, movement source and keys on every pose target channel by id.
	bool HaveSameInputs(UAnimGenOfflinePoseGenerator& First, UAnimGenOfflinePoseGenerator& Second)
	{
		if (First.GetAnimDescription() != Second.GetAnimDescription() || First.GetMovementSource() != Second.GetMovementSource())
		{
			return false;
		}
		TArray<FAnimGenOfflinePoseTargetChannel> FirstChannels;
		TArray<FAnimGenOfflinePoseTargetChannel> SecondChannels;
		First.GetPoseTargetChannels(FirstChannels);
		Second.GetPoseTargetChannels(SecondChannels);
		if (FirstChannels.Num() != SecondChannels.Num())
		{
			return false;
		}
		for (int32 ChannelIndex = 0; ChannelIndex < FirstChannels.Num(); ++ChannelIndex)
		{
			const FMovieSceneAudioTriggerChannel* FirstChannel = FirstChannels[ChannelIndex].Channel;
			const FMovieSceneAudioTriggerChannel* SecondChannel = SecondChannels[ChannelIndex].Channel;
			if (FirstChannel == nullptr || SecondChannel == nullptr || FirstChannels[ChannelIndex].Id != SecondChannels[ChannelIndex].Id)
			{
				return false;
			}
			const TArrayView<const FFrameNumber> FirstTimes = FirstChannel->GetTimes();
			const TArrayView<const FFrameNumber> SecondTimes = SecondChannel->GetTimes();
			if (FirstTimes.Num() != SecondTimes.Num())
			{
				return false;
			}
			for (int32 KeyIndex = 0; KeyIndex < FirstTimes.Num(); ++KeyIndex)
			{
				if (FirstTimes[KeyIndex] != SecondTimes[KeyIndex])
				{
					return false;
				}
			}
		}
		return true;
	}

	// Whether two sections store the same targets: every field of every stored pose and transform, and the pending ticks.
	bool HaveSameTargets(const FAnimGenOfflineTargetPoseData& First, const FAnimGenOfflineTargetPoseData& Second)
	{
		if (First.BoneNames != Second.BoneNames || First.PendingRecaptureTicks != Second.PendingRecaptureTicks
			|| First.PoseKeyframes.Num() != Second.PoseKeyframes.Num() || First.TransformKeyframes.Num() != Second.TransformKeyframes.Num())
		{
			return false;
		}
		for (int32 PoseIndex = 0; PoseIndex < First.PoseKeyframes.Num(); ++PoseIndex)
		{
			const FAnimGenOfflineTargetPoseKeyframe& FirstPose = First.PoseKeyframes[PoseIndex];
			const FAnimGenOfflineTargetPoseKeyframe& SecondPose = Second.PoseKeyframes[PoseIndex];
			if (FirstPose.KeyTick != SecondPose.KeyTick || FirstPose.FrameIndex != SecondPose.FrameIndex
				|| FirstPose.SourceKeyTicks != SecondPose.SourceKeyTicks || FirstPose.Effectors != SecondPose.Effectors
				|| FirstPose.bIsFullBodyTarget != SecondPose.bIsFullBodyTarget || !HasSameCapture(FirstPose, SecondPose))
			{
				return false;
			}
		}
		for (int32 TransformIndex = 0; TransformIndex < First.TransformKeyframes.Num(); ++TransformIndex)
		{
			const FAnimGenOfflineTargetTransformKeyframe& FirstTransform = First.TransformKeyframes[TransformIndex];
			const FAnimGenOfflineTargetTransformKeyframe& SecondTransform = Second.TransformKeyframes[TransformIndex];
			if (FirstTransform.KeyTick != SecondTransform.KeyTick || FirstTransform.FrameIndex != SecondTransform.FrameIndex
				|| !FirstTransform.Transform.Equals(SecondTransform.Transform, 0.0))
			{
				return false;
			}
		}
		return true;
	}

	// Whether two switch reports list the same classes and the same entries in the same order.
	bool HaveSameReport(const FAnimGenOfflineGeneratorChangeReport& First, const FAnimGenOfflineGeneratorChangeReport& Second)
	{
		if (First.PreviousClass != Second.PreviousClass || First.NewClass != Second.NewClass || First.Entries.Num() != Second.Entries.Num())
		{
			return false;
		}
		for (int32 EntryIndex = 0; EntryIndex < First.Entries.Num(); ++EntryIndex)
		{
			const FAnimGenOfflineGeneratorChangeEntry& FirstEntry = First.Entries[EntryIndex];
			const FAnimGenOfflineGeneratorChangeEntry& SecondEntry = Second.Entries[EntryIndex];
			if (FirstEntry.Item != SecondEntry.Item || FirstEntry.DropReason != SecondEntry.DropReason || FirstEntry.ChannelId != SecondEntry.ChannelId
				|| FirstEntry.NumItems != SecondEntry.NumItems || FirstEntry.Ticks != SecondEntry.Ticks)
			{
				return false;
			}
		}
		return true;
	}

	// Whether every pose target channel and the target transform channel of a generator are free of keys.
	bool HasNoTargetKeys(UAnimGenOfflinePoseGenerator& Generator)
	{
		TArray<FAnimGenOfflinePoseTargetChannel> TargetChannels;
		Generator.GetPoseTargetChannels(TargetChannels);
		for (const FAnimGenOfflinePoseTargetChannel& TargetChannel : TargetChannels)
		{
			if (TargetChannel.Channel != nullptr && TargetChannel.Channel->GetNumKeys() > 0)
			{
				return false;
			}
		}
		const FMovieSceneAudioTriggerChannel* TransformChannel = Generator.GetTargetTransformChannel();
		return TransformChannel == nullptr || TransformChannel->GetNumKeys() == 0;
	}
}

// 1. Give a section a keyed generator with a description text and keys, generated movement, keys on all seven target channels, stored targets and a key memory record.
// 2. Switch to a second keyed generator.
// 3. Expect the text, the description keys, the movement source and every target key on the new generator, the previous generator unchanged, the stored targets equal and the key memory empty.
// 4. Expect the report to name both classes and list twelve carried entries with their ticks and no drop.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineGeneratorChangeCarryOverTest, "Animation.AnimGenOffline.Core.GeneratorChange.CarryOver",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineGeneratorChangeCarryOverTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::GeneratorChange;

	const FGeneratorChangeFixture Fixture(4);
	UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
	if (!TestNotNull(TEXT("The test section exists"), Section) || Section == nullptr)
	{
		return false;
	}
	UAnimGenOfflineKeyedDescriptionTestGenerator* PreviousGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
	UAnimGenOfflineKeyedDescriptionTestGenerator* NewGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
	if (!TestNotNull(TEXT("The previous generator exists"), PreviousGenerator) || PreviousGenerator == nullptr
		|| !TestNotNull(TEXT("The new generator exists"), NewGenerator) || NewGenerator == nullptr)
	{
		return false;
	}
	FillKeyedSection(*Section, *PreviousGenerator, TEXT("A person walks."));
	const FAnimGenOfflineTargetPoseData TargetsBefore = Section->GetTargetPoseData();

	Section->SwitchPoseGenerator(NewGenerator);

	TestTrue(TEXT("The section has the new generator"), Section->GetPoseGenerator() == NewGenerator);
	TestEqual(TEXT("The description text arrives"), NewGenerator->GetAnimDescription(), FString(TEXT("A person walks.")));
	const FMovieSceneStringChannel* NewDescriptionKeys = NewGenerator->GetAnimDescriptionKeys();
	if (!TestNotNull(TEXT("The new generator has a keys channel"), NewDescriptionKeys) || NewDescriptionKeys == nullptr)
	{
		return false;
	}
	const TMovieSceneChannelData<const FString> NewDescriptionData = NewDescriptionKeys->GetData();
	TestTrue(TEXT("The description keys arrive on their ticks"), HasTicks(NewDescriptionData.GetTimes(), DescriptionTicks));
	const TArrayView<const FString> NewDescriptionTexts = NewDescriptionData.GetValues();
	if (TestEqual(TEXT("The description keys arrive with their texts"), NewDescriptionTexts.Num(), 2))
	{
		TestTrue(TEXT("The key texts are unchanged"), NewDescriptionTexts[0] == TEXT("Walk") && NewDescriptionTexts[1] == TEXT("Run"));
	}
	TestEqual(TEXT("The movement source arrives"), NewGenerator->GetMovementSource(), EAnimGenOfflineMovementSource::GeneratedAnimation);
	TestTrue(TEXT("The full body keys arrive"), HasKeys(NewGenerator->GetTargetPoseChannel(), FullBodyTicks));
	TestTrue(TEXT("The left hand keys arrive"), HasKeys(NewGenerator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftHand), LeftHandTicks));
	TestTrue(TEXT("The right hand keys arrive"), HasKeys(NewGenerator->GetEffectorTargetChannel(EAnimGenOfflineEffector::RightHand), RightHandTicks));
	TestTrue(TEXT("The left foot keys arrive"), HasKeys(NewGenerator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftFoot), LeftFootTicks));
	TestTrue(TEXT("The right foot keys arrive"), HasKeys(NewGenerator->GetEffectorTargetChannel(EAnimGenOfflineEffector::RightFoot), RightFootTicks));
	TestTrue(TEXT("The hips keys arrive"), HasKeys(NewGenerator->GetEffectorTargetChannel(EAnimGenOfflineEffector::Hips), HipsTicks));
	TestTrue(TEXT("The target transform keys arrive"), HasKeys(NewGenerator->GetTargetTransformChannel(), TransformTicks));
	TestTrue(TEXT("The previous generator is only read"), HasKeys(PreviousGenerator->GetTargetPoseChannel(), FullBodyTicks)
		&& HasKeys(PreviousGenerator->GetTargetTransformChannel(), TransformTicks) && PreviousGenerator->GetAnimDescription() == TEXT("A person walks."));

	// The stored targets are the same in every field, which includes the bones, the anchors and the transforms.
	TestTrue(TEXT("The stored targets are unchanged"), HaveSameTargets(Section->GetTargetPoseData(), TargetsBefore));
	TestTrue(TEXT("The key memory is empty"), Section->GetReconciledTargetChannelKeys().IsEmpty());

	const FAnimGenOfflineGeneratorChangeReport& Report = Section->GetLastGeneratorChangeReport();
	const UClass* KeyedClass = UAnimGenOfflineKeyedDescriptionTestGenerator::StaticClass();
	TestTrue(TEXT("The report names both classes"), Report.PreviousClass.Get() == KeyedClass && Report.NewClass.Get() == KeyedClass);
	TestEqual(TEXT("Nothing is dropped"), Report.GetNumDropped(), 0);
	TestEqual(TEXT("The report has one entry per carried input"), Report.Entries.Num(), 12);
	const EAnimGenOfflineGeneratorChangeDropReason Carried = EAnimGenOfflineGeneratorChangeDropReason::None;
	TestTrue(TEXT("The text is listed as carried"), HasSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText, Carried));
	TestTrue(TEXT("The description keys are listed as carried"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionKeys, Carried, NAME_None, DescriptionTicks));
	TestTrue(TEXT("The movement source is listed as carried"), HasSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::MovementSource, Carried));
	TestTrue(TEXT("The full body keys are listed as carried"),
		HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, Carried, GetFullBodyTargetChannelId(), FullBodyTicks));
	TestTrue(TEXT("The left hand keys are listed as carried"),
		HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, Carried, GetEffectorTargetChannelId(EAnimGenOfflineEffector::LeftHand), LeftHandTicks));
	TestTrue(TEXT("The right hand keys are listed as carried"),
		HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, Carried, GetEffectorTargetChannelId(EAnimGenOfflineEffector::RightHand), RightHandTicks));
	TestTrue(TEXT("The left foot keys are listed as carried"),
		HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, Carried, GetEffectorTargetChannelId(EAnimGenOfflineEffector::LeftFoot), LeftFootTicks));
	TestTrue(TEXT("The right foot keys are listed as carried"),
		HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, Carried, GetEffectorTargetChannelId(EAnimGenOfflineEffector::RightFoot), RightFootTicks));
	TestTrue(TEXT("The hips keys are listed as carried"),
		HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, Carried, GetEffectorTargetChannelId(EAnimGenOfflineEffector::Hips), HipsTicks));
	TestTrue(TEXT("The target transform keys are listed as carried"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransformKeys, Carried, NAME_None, TransformTicks));
	TestTrue(TEXT("The stored poses are listed as carried"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetPoses, Carried, NAME_None, StoredPoseTicks));
	TestTrue(TEXT("The stored transforms are listed as carried"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransforms, Carried, NAME_None, TransformTicks));
	return true;
}

// 1. Switch a filled keyed section to a text only generator with full body targets and expect the first key adopted as text, the full body keys and poses kept, and the other keys, poses, transforms and the movement source dropped with ten entries.
// 2. Switch with a set text and expect the text carried and the description keys dropped as not supported.
// 3. Switch to a generator that supports nothing and expect no stored target left and twelve dropped entries.
// 4. Switch from a text only generator with one full body pose to a keyed generator and expect the text, the key and the pose carried with three entries and no drop.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineGeneratorChangeCapabilitiesTest, "Animation.AnimGenOffline.Core.GeneratorChange.Capabilities",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineGeneratorChangeCapabilitiesTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::GeneratorChange;

	const EAnimGenOfflineGeneratorChangeDropReason Carried = EAnimGenOfflineGeneratorChangeDropReason::None;
	const EAnimGenOfflineGeneratorChangeDropReason NotSupported = EAnimGenOfflineGeneratorChangeDropReason::NotSupported;

	// Everything to a generator with a text, full body targets and the same frame rate.
	{
		const FGeneratorChangeFixture Fixture(4);
		UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
		if (!TestNotNull(TEXT("The test section exists"), Section) || Section == nullptr)
		{
			return false;
		}
		UAnimGenOfflineKeyedDescriptionTestGenerator* KeyedGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
		UAnimGenOfflineTextDescriptionTestGenerator* TextGenerator = MakeGenerator<UAnimGenOfflineTextDescriptionTestGenerator>(*Section);
		if (!TestNotNull(TEXT("The keyed generator exists"), KeyedGenerator) || KeyedGenerator == nullptr
			|| !TestNotNull(TEXT("The text generator exists"), TextGenerator) || TextGenerator == nullptr)
		{
			return false;
		}
		TextGenerator->TestModelFrameRate = FFrameRate(30, 1);
		FillKeyedSection(*Section, *KeyedGenerator, FString());
		const FAnimGenOfflineTargetPoseData TargetsBefore = Section->GetTargetPoseData();

		Section->SwitchPoseGenerator(TextGenerator);

		const FAnimGenOfflineTargetPoseData& Targets = Section->GetTargetPoseData();
		const FAnimGenOfflineGeneratorChangeReport& Report = Section->GetLastGeneratorChangeReport();
		TestEqual(TEXT("The text the keys hold at the section start becomes the text"), TextGenerator->TestDescription, FString(TEXT("Walk")));
		TestTrue(TEXT("The description keys are listed as adopted"),
			HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionKeys, EAnimGenOfflineGeneratorChangeDropReason::AdoptedAsText, NAME_None, DescriptionTicks));
		TestEqual(TEXT("An empty text is not listed"), CountEntries(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText), 0);
		TestTrue(TEXT("The lost generated movement is listed as dropped"), HasSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::MovementSource, NotSupported));

		TestTrue(TEXT("The full body keys stay"), HasKeys(TextGenerator->GetTargetPoseChannel(), FullBodyTicks));
		TestTrue(TEXT("The full body keys are listed as carried"),
			HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, Carried, GetFullBodyTargetChannelId(), FullBodyTicks));
		TestTrue(TEXT("The left hand keys are listed as dropped"),
			HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, NotSupported, GetEffectorTargetChannelId(EAnimGenOfflineEffector::LeftHand), LeftHandTicks));
		TestTrue(TEXT("The right hand keys are listed as dropped"),
			HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, NotSupported, GetEffectorTargetChannelId(EAnimGenOfflineEffector::RightHand), RightHandTicks));
		TestTrue(TEXT("The left foot keys are listed as dropped"),
			HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, NotSupported, GetEffectorTargetChannelId(EAnimGenOfflineEffector::LeftFoot), LeftFootTicks));
		TestTrue(TEXT("The right foot keys are listed as dropped"),
			HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, NotSupported, GetEffectorTargetChannelId(EAnimGenOfflineEffector::RightFoot), RightFootTicks));
		TestTrue(TEXT("The hips keys are listed as dropped"),
			HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, NotSupported, GetEffectorTargetChannelId(EAnimGenOfflineEffector::Hips), HipsTicks));
		TestTrue(TEXT("The target transform keys are listed as dropped"),
			HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransformKeys, NotSupported, NAME_None, TransformTicks));

		// The pose with a full body key and a left hand key stays, constrains the full body only and moves to the full body key.
		TestEqual(TEXT("Two stored poses stay"), Targets.PoseKeyframes.Num(), 2);
		const FAnimGenOfflineTargetPoseKeyframe* SharedPose = FindPose(Targets, 8000);
		const FAnimGenOfflineTargetPoseKeyframe* FullBodyPose = FindPose(Targets, 32000);
		if (!TestNotNull(TEXT("The pose with a full body key and an effector key stays on the full body tick"), SharedPose) || SharedPose == nullptr
			|| !TestNotNull(TEXT("The full body pose stays"), FullBodyPose) || FullBodyPose == nullptr)
		{
			return false;
		}
		TestTrue(TEXT("The shared pose constrains the full body only"), SharedPose->bIsFullBodyTarget && SharedPose->Effectors == EAnimGenOfflineEffector::None);
		TestTrue(TEXT("The shared pose is flagged by the full body key only"), HasTicks(SharedPose->SourceKeyTicks, {8000}));
		TestEqual(TEXT("The shared pose keeps its frame"), SharedPose->FrameIndex, 10);
		TestTrue(TEXT("The shared pose keeps its captured data"), HasSameCapture(*SharedPose, TargetsBefore.PoseKeyframes[0]));
		TestTrue(TEXT("The full body pose is unchanged"), HasSameCapture(*FullBodyPose, TargetsBefore.PoseKeyframes[3])
			&& FullBodyPose->bIsFullBodyTarget && FullBodyPose->FrameIndex == 40 && HasTicks(FullBodyPose->SourceKeyTicks, {32000}));
		TestTrue(TEXT("The bone names stay with the poses"), Targets.BoneNames == TargetsBefore.BoneNames);
		TestTrue(TEXT("The stored poses that stay are listed as carried"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetPoses, Carried, NAME_None, {8000, 32000}));
		TestTrue(TEXT("The effector only poses are listed as dropped"),
			HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetPoses, NotSupported, NAME_None, {16000, 24000, 40000}));
		TestTrue(TEXT("The stored transforms are removed"), Targets.TransformKeyframes.IsEmpty());
		TestTrue(TEXT("The stored transforms are listed as dropped"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransforms, NotSupported, NAME_None, TransformTicks));
		TestEqual(TEXT("No stored transform is listed as carried"), CountEntries(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransforms), 1);
		TestTrue(TEXT("A pending recapture of a dropped key is forgotten"), Targets.PendingRecaptureTicks.IsEmpty());
		TestTrue(TEXT("The key memory is empty"), Section->GetReconciledTargetChannelKeys().IsEmpty());
		TestEqual(TEXT("Every drop has its entry"), Report.GetNumDropped(), 10);
	}

	// A text that is set is carried, and keys the new generator cannot use are dropped without changing it.
	{
		const FGeneratorChangeFixture Fixture(4);
		UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
		if (!TestNotNull(TEXT("The second test section exists"), Section) || Section == nullptr)
		{
			return false;
		}
		UAnimGenOfflineKeyedDescriptionTestGenerator* KeyedGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
		UAnimGenOfflineTextDescriptionTestGenerator* TextGenerator = MakeGenerator<UAnimGenOfflineTextDescriptionTestGenerator>(*Section);
		if (!TestNotNull(TEXT("The second keyed generator exists"), KeyedGenerator) || KeyedGenerator == nullptr
			|| !TestNotNull(TEXT("The second text generator exists"), TextGenerator) || TextGenerator == nullptr)
		{
			return false;
		}
		TextGenerator->TestModelFrameRate = FFrameRate(30, 1);
		FillKeyedSection(*Section, *KeyedGenerator, TEXT("A person stands."));

		Section->SwitchPoseGenerator(TextGenerator);

		const FAnimGenOfflineGeneratorChangeReport& Report = Section->GetLastGeneratorChangeReport();
		TestEqual(TEXT("A text that is set is carried"), TextGenerator->TestDescription, FString(TEXT("A person stands.")));
		TestTrue(TEXT("The text is listed as carried"), HasSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText, Carried));
		TestTrue(TEXT("Keys behind a text are listed as not supported"),
			HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionKeys, NotSupported, NAME_None, DescriptionTicks));
	}

	// Everything to a generator that supports nothing.
	{
		const FGeneratorChangeFixture Fixture(4);
		UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
		if (!TestNotNull(TEXT("The third test section exists"), Section) || Section == nullptr)
		{
			return false;
		}
		UAnimGenOfflineKeyedDescriptionTestGenerator* KeyedGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
		UAnimGenOfflinePlainTestGenerator* PlainGenerator = MakeGenerator<UAnimGenOfflinePlainTestGenerator>(*Section);
		if (!TestNotNull(TEXT("The third keyed generator exists"), KeyedGenerator) || KeyedGenerator == nullptr
			|| !TestNotNull(TEXT("The plain generator exists"), PlainGenerator) || PlainGenerator == nullptr)
		{
			return false;
		}
		FillKeyedSection(*Section, *KeyedGenerator, TEXT("A person stands."));

		Section->SwitchPoseGenerator(PlainGenerator);

		const FAnimGenOfflineTargetPoseData& Targets = Section->GetTargetPoseData();
		const FAnimGenOfflineGeneratorChangeReport& Report = Section->GetLastGeneratorChangeReport();
		TestTrue(TEXT("No stored target is left"), Targets.PoseKeyframes.IsEmpty() && Targets.TransformKeyframes.IsEmpty()
			&& Targets.BoneNames.IsEmpty() && Targets.PendingRecaptureTicks.IsEmpty());
		TestTrue(TEXT("The plain class is the new class"), Report.NewClass.Get() == UAnimGenOfflinePlainTestGenerator::StaticClass());
		TestEqual(TEXT("Every entry is a drop"), Report.GetNumDropped(), Report.Entries.Num());
		TestEqual(TEXT("Every input has its drop"), Report.Entries.Num(), 12);
		TestTrue(TEXT("The text is listed as dropped"), HasSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText, NotSupported));
		TestTrue(TEXT("The description keys are listed as dropped"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionKeys, NotSupported, NAME_None, DescriptionTicks));
		TestTrue(TEXT("The movement source is listed as dropped"), HasSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::MovementSource, NotSupported));
		TestEqual(TEXT("Every pose target channel is listed"), CountEntries(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys), 6);
		TestTrue(TEXT("The full body keys are listed as dropped"),
			HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, NotSupported, GetFullBodyTargetChannelId(), FullBodyTicks));
		TestTrue(TEXT("The target transform keys are listed as dropped"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransformKeys, NotSupported, NAME_None, TransformTicks));
		TestTrue(TEXT("The stored poses are listed as dropped"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetPoses, NotSupported, NAME_None, StoredPoseTicks));
		TestTrue(TEXT("The stored transforms are listed as dropped"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransforms, NotSupported, NAME_None, TransformTicks));
	}

	// From a generator with a text and full body targets to one that supports everything.
	{
		const FGeneratorChangeFixture Fixture(4);
		UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
		if (!TestNotNull(TEXT("The fourth test section exists"), Section) || Section == nullptr)
		{
			return false;
		}
		UAnimGenOfflineTextDescriptionTestGenerator* TextGenerator = MakeGenerator<UAnimGenOfflineTextDescriptionTestGenerator>(*Section);
		UAnimGenOfflineKeyedDescriptionTestGenerator* KeyedGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
		if (!TestNotNull(TEXT("The fourth text generator exists"), TextGenerator) || TextGenerator == nullptr
			|| !TestNotNull(TEXT("The fourth keyed generator exists"), KeyedGenerator) || KeyedGenerator == nullptr)
		{
			return false;
		}
		TextGenerator->TestModelFrameRate = FFrameRate(30, 1);
		TextGenerator->TestDescription = TEXT("A person stands.");
		Section->SetPoseGenerator(TextGenerator, false);
		AddKeys(TextGenerator->GetTargetPoseChannel(), {8000});
		FAnimGenOfflineTargetPoseData Data;
		Data.BoneNames = {FName("root"), FName("pelvis")};
		Data.PoseKeyframes.Add(MakePose(8000, 10, 9.0f, true, EAnimGenOfflineEffector::None));
		Section->SetTargetPoseData(Data);

		Section->SwitchPoseGenerator(KeyedGenerator);

		const FAnimGenOfflineTargetPoseData& Targets = Section->GetTargetPoseData();
		const FAnimGenOfflineGeneratorChangeReport& Report = Section->GetLastGeneratorChangeReport();
		const FMovieSceneStringChannel* DescriptionKeys = KeyedGenerator->GetAnimDescriptionKeys();
		TestEqual(TEXT("The text is carried"), KeyedGenerator->GetAnimDescription(), FString(TEXT("A person stands.")));
		TestTrue(TEXT("There are no description keys to carry"), DescriptionKeys != nullptr && DescriptionKeys->GetNumKeys() == 0);
		TestEqual(TEXT("The new generator keeps its own movement source"), KeyedGenerator->GetMovementSource(), EAnimGenOfflineMovementSource::Sequencer);
		TestTrue(TEXT("The full body key is carried"), HasKeys(KeyedGenerator->GetTargetPoseChannel(), {8000}));
		TestTrue(TEXT("The stored pose is unchanged"), HaveSameTargets(Targets, Data));
		TestEqual(TEXT("Nothing is dropped"), Report.GetNumDropped(), 0);
		TestEqual(TEXT("The text, the keys and the pose are listed"), Report.Entries.Num(), 3);
		TestTrue(TEXT("The text is listed as carried"), HasSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText, Carried));
		TestTrue(TEXT("The full body key is listed as carried"),
			HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, Carried, GetFullBodyTargetChannelId(), {8000}));
		TestTrue(TEXT("The stored pose is listed as carried"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetPoses, Carried, NAME_None, {8000}));
	}
	return true;
}

// 1. Give a 60 frames per second generator full body keys and stored poses, and give a 30 frames per second generator a left hand key on a frame a full body key takes.
// 2. Switch to the 30 frames per second generator and expect keys to keep their ticks, frames to follow the new grid, and keys outside the grid or on a taken frame dropped with their poses and reported.
// 3. Switch back to 60 frames per second and expect a key past the fine grid dropped and the first captured data kept.
// 4. Switch between equal rates and expect a key off the grid and a changed frame index kept with nothing dropped.
// 5. Sweep ticks around sections at four model rates and expect FindGridFrameIndex and the frame count to match the target grid of the scripting functions.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineGeneratorChangeGridTest, "Animation.AnimGenOffline.Core.GeneratorChange.Grid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineGeneratorChangeGridTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::GeneratorChange;

	const EAnimGenOfflineGeneratorChangeDropReason Carried = EAnimGenOfflineGeneratorChangeDropReason::None;
	const EAnimGenOfflineGeneratorChangeDropReason OutsideGrid = EAnimGenOfflineGeneratorChangeDropReason::OutsideGrid;
	const EAnimGenOfflineGeneratorChangeDropReason SameFrame = EAnimGenOfflineGeneratorChangeDropReason::SameFrame;
	const FName FullBodyId = GetFullBodyTargetChannelId();
	const FName LeftHandId = GetEffectorTargetChannelId(EAnimGenOfflineEffector::LeftHand);

	const FGeneratorChangeFixture Fixture(1);
	UMovieScene* MovieScene = Fixture.MovieScene.Get();
	UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
	if (!TestNotNull(TEXT("The test movie scene exists"), MovieScene) || MovieScene == nullptr
		|| !TestNotNull(TEXT("The test section exists"), Section) || Section == nullptr)
	{
		return false;
	}
	UAnimGenOfflineTextDescriptionTestGenerator* FineGenerator = MakeGenerator<UAnimGenOfflineTextDescriptionTestGenerator>(*Section);
	UAnimGenOfflineKeyedDescriptionTestGenerator* CoarseGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
	UAnimGenOfflineTextDescriptionTestGenerator* SecondFineGenerator = MakeGenerator<UAnimGenOfflineTextDescriptionTestGenerator>(*Section);
	UAnimGenOfflineTextDescriptionTestGenerator* ThirdFineGenerator = MakeGenerator<UAnimGenOfflineTextDescriptionTestGenerator>(*Section);
	if (!TestNotNull(TEXT("The first 60 frames per second generator exists"), FineGenerator) || FineGenerator == nullptr
		|| !TestNotNull(TEXT("The 30 frames per second generator exists"), CoarseGenerator) || CoarseGenerator == nullptr
		|| !TestNotNull(TEXT("The second 60 frames per second generator exists"), SecondFineGenerator) || SecondFineGenerator == nullptr
		|| !TestNotNull(TEXT("The third 60 frames per second generator exists"), ThirdFineGenerator) || ThirdFineGenerator == nullptr)
	{
		return false;
	}

	// From 60 to 30 frames per second. Ticks 4000 and 4200 are frames 10 and 11 of the fine grid and both frame 5 of the coarse
	// one. Tick 30000 lies past the section on both grids.
	FineGenerator->TestDescription = TEXT("A person stands.");
	Section->SetPoseGenerator(FineGenerator, false);
	AddKeys(FineGenerator->GetTargetPoseChannel(), {4000, 4200, 8300, 16000, 30000});

	// The new generator already holds a left hand key on tick 8000, which is frame 10 of its grid like the full body key on 8300.
	AddKeys(CoarseGenerator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftHand), {8000});
	FAnimGenOfflineTargetPoseData FineData;
	FineData.BoneNames = {FName("root"), FName("pelvis")};
	FineData.PoseKeyframes.Add(MakePose(4000, 10, 1.0f, true, EAnimGenOfflineEffector::None));
	FineData.PoseKeyframes.Add(MakePose(4200, 11, 2.0f, true, EAnimGenOfflineEffector::None));
	FineData.PoseKeyframes.Add(MakePose(8000, 20, 3.0f, false, EAnimGenOfflineEffector::LeftHand));
	FineData.PoseKeyframes.Add(MakePose(8300, 21, 4.0f, true, EAnimGenOfflineEffector::None));
	FineData.PoseKeyframes.Add(MakePose(16000, 40, 5.0f, true, EAnimGenOfflineEffector::None));
	Section->SetTargetPoseData(FineData);

	Section->SwitchPoseGenerator(CoarseGenerator);

	{
		const FAnimGenOfflineTargetPoseData& Targets = Section->GetTargetPoseData();
		const FAnimGenOfflineGeneratorChangeReport& Report = Section->GetLastGeneratorChangeReport();
		TestTrue(TEXT("The keys that stay keep their ticks"), HasKeys(CoarseGenerator->GetTargetPoseChannel(), {4000, 8300, 16000}));
		TestTrue(TEXT("The key outside the new grid is listed"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, OutsideGrid, FullBodyId, {30000}));
		TestTrue(TEXT("The second key on one frame is listed"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, SameFrame, FullBodyId, {4200}));
		TestTrue(TEXT("The keys that stay are listed as carried"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, Carried, FullBodyId, {4000, 8300, 16000}));
		TestTrue(TEXT("The effector key under a full body pose on the same frame is removed"),
			HasKeys(CoarseGenerator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftHand), {}));
		TestTrue(TEXT("The effector key that lost its frame is listed"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, SameFrame, LeftHandId, {8000}));
		TestTrue(TEXT("The text is carried next to the grid change"), CoarseGenerator->GetAnimDescription() == TEXT("A person stands."));

		TestEqual(TEXT("Three stored poses stay"), Targets.PoseKeyframes.Num(), 3);
		const FAnimGenOfflineTargetPoseKeyframe* FirstPose = FindPose(Targets, 4000);
		const FAnimGenOfflineTargetPoseKeyframe* WinningPose = FindPose(Targets, 8300);
		const FAnimGenOfflineTargetPoseKeyframe* LastPose = FindPose(Targets, 16000);
		if (!TestNotNull(TEXT("The first pose stays"), FirstPose) || FirstPose == nullptr
			|| !TestNotNull(TEXT("The full body pose wins over the effector pose on its frame"), WinningPose) || WinningPose == nullptr
			|| !TestNotNull(TEXT("The last pose stays"), LastPose) || LastPose == nullptr)
		{
			return false;
		}
		TestTrue(TEXT("The frames follow the 30 frames per second grid"), FirstPose->FrameIndex == 5 && WinningPose->FrameIndex == 10 && LastPose->FrameIndex == 20);
		TestTrue(TEXT("The captured data is not touched"), HasSameCapture(*FirstPose, FineData.PoseKeyframes[0])
			&& HasSameCapture(*WinningPose, FineData.PoseKeyframes[3]) && HasSameCapture(*LastPose, FineData.PoseKeyframes[4]));
		TestTrue(TEXT("The winning pose is a full body target"), WinningPose->bIsFullBodyTarget && WinningPose->Effectors == EAnimGenOfflineEffector::None);
		TestTrue(TEXT("The poses that stay are listed as carried"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetPoses, Carried, NAME_None, {4000, 8300, 16000}));
		TestTrue(TEXT("The poses that lost their frame are listed"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetPoses, SameFrame, NAME_None, {4200, 8000}));
		TestTrue(TEXT("The key memory is empty"), Section->GetReconciledTargetChannelKeys().IsEmpty());
	}

	// And back from 30 to 60 frames per second. Tick 24300 folds onto the last frame of the coarse grid and lies past the fine one.
	AddKeys(CoarseGenerator->GetTargetPoseChannel(), {24300});
	FAnimGenOfflineTargetPoseData CoarseData = Section->GetTargetPoseData();
	CoarseData.PoseKeyframes.Add(MakePose(24300, 29, 6.0f, true, EAnimGenOfflineEffector::None));
	Section->SetTargetPoseData(CoarseData);

	Section->SwitchPoseGenerator(SecondFineGenerator);

	{
		const FAnimGenOfflineTargetPoseData& Targets = Section->GetTargetPoseData();
		const FAnimGenOfflineGeneratorChangeReport& Report = Section->GetLastGeneratorChangeReport();
		TestTrue(TEXT("The keys keep their ticks on the way back"), HasKeys(SecondFineGenerator->GetTargetPoseChannel(), {4000, 8300, 16000}));
		TestTrue(TEXT("The key past the fine grid is listed"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, OutsideGrid, FullBodyId, {24300}));
		TestTrue(TEXT("The pose of the key past the fine grid is listed"), HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetPoses, OutsideGrid, NAME_None, {24300}));
		TestEqual(TEXT("Three stored poses stay on the way back"), Targets.PoseKeyframes.Num(), 3);
		const FAnimGenOfflineTargetPoseKeyframe* FirstPose = FindPose(Targets, 4000);
		const FAnimGenOfflineTargetPoseKeyframe* MiddlePose = FindPose(Targets, 8300);
		const FAnimGenOfflineTargetPoseKeyframe* LastPose = FindPose(Targets, 16000);
		if (!TestNotNull(TEXT("The first pose stays on the way back"), FirstPose) || FirstPose == nullptr
			|| !TestNotNull(TEXT("The middle pose stays on the way back"), MiddlePose) || MiddlePose == nullptr
			|| !TestNotNull(TEXT("The last pose stays on the way back"), LastPose) || LastPose == nullptr)
		{
			return false;
		}
		TestTrue(TEXT("The frames follow the 60 frames per second grid"), FirstPose->FrameIndex == 10 && MiddlePose->FrameIndex == 21 && LastPose->FrameIndex == 40);
		TestTrue(TEXT("The captured data is still the first capture"), HasSameCapture(*FirstPose, FineData.PoseKeyframes[0])
			&& HasSameCapture(*MiddlePose, FineData.PoseKeyframes[3]) && HasSameCapture(*LastPose, FineData.PoseKeyframes[4]));
		TestTrue(TEXT("The text is carried on the way back"), SecondFineGenerator->TestDescription == TEXT("A person stands."));
	}

	// Equal frame rates run no grid step: a key off the grid stays and a stored frame index is not recomputed.
	AddKeys(SecondFineGenerator->GetTargetPoseChannel(), {30000});
	FAnimGenOfflineTargetPoseData EqualData = Section->GetTargetPoseData();
	if (!TestEqual(TEXT("The poses for the equal rate switch are there"), EqualData.PoseKeyframes.Num(), 3))
	{
		return false;
	}
	EqualData.PoseKeyframes[0].FrameIndex = 77;
	Section->SetTargetPoseData(EqualData);

	Section->SwitchPoseGenerator(ThirdFineGenerator);

	TestTrue(TEXT("Equal rates keep a key off the grid"), HasKeys(ThirdFineGenerator->GetTargetPoseChannel(), {4000, 8300, 16000, 30000}));
	TestTrue(TEXT("Equal rates change no stored target"), HaveSameTargets(Section->GetTargetPoseData(), EqualData));
	TestEqual(TEXT("Equal rates drop nothing"), Section->GetLastGeneratorChangeReport().GetNumDropped(), 0);

	// The snap of the runtime helper is the snap of the target grid of the scripting functions, for every tick around a section.
	const FFrameRate ModelFrameRates[] = {FFrameRate(30, 1), FFrameRate(60, 1), FFrameRate(24, 1), FFrameRate(30000, 1001)};
	const TRange<FFrameNumber> Ranges[] = {
		TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000)),
		TRange<FFrameNumber>(FFrameNumber(1000), FFrameNumber(25001)),
		TRange<FFrameNumber>(FFrameNumber(-5000), FFrameNumber(7000))};
	UE::AnimGenOffline::Scripting::SectionHelpers::FTargetGrid TargetGrid;
	TargetGrid.TickResolution = TestTickResolution;
	int32 NumCompared = 0;
	int32 NumMismatches = 0;
	int32 NumCountMismatches = 0;
	for (const FFrameRate& ModelFrameRate : ModelFrameRates)
	{
		for (const TRange<FFrameNumber>& Range : Ranges)
		{
			TargetGrid.ModelFrameRate = ModelFrameRate;
			FAnimGenOfflineHelpers::GenerateFrameNumbers(Range, ModelFrameRate, TestTickResolution, TargetGrid.FrameNumbers);
			const int32 NumGridFrames = FAnimGenOfflineHelpers::CalcNumFramesForRange(MovieScene, Range, ModelFrameRate);
			if (NumGridFrames != TargetGrid.FrameNumbers.Num())
			{
				++NumCountMismatches;
			}
			const int32 FirstTick = Range.GetLowerBoundValue().Value - 2400;
			const int32 LastTick = Range.GetUpperBoundValue().Value + 2400;
			for (int32 Tick = FirstTick; Tick <= LastTick; Tick += 37)
			{
				const int32 ExpectedFrameIndex = TargetGrid.FindFrameIndex(FFrameNumber(Tick));
				const int32 FrameIndex = FAnimGenOfflineHelpers::FindGridFrameIndex(FFrameNumber(Tick), Range.GetLowerBoundValue(), NumGridFrames,
					TestTickResolution, ModelFrameRate);
				++NumCompared;
				if (FrameIndex != ExpectedFrameIndex)
				{
					++NumMismatches;
				}
			}

			// The exclusive end folds onto the last frame, and one grid frame further is outside.
			const int32 EndFrameIndex = FAnimGenOfflineHelpers::FindGridFrameIndex(Range.GetUpperBoundValue(), Range.GetLowerBoundValue(), NumGridFrames,
				TestTickResolution, ModelFrameRate);
			if (EndFrameIndex != TargetGrid.FindFrameIndex(Range.GetUpperBoundValue()))
			{
				++NumMismatches;
			}
		}
	}
	TestTrue(TEXT("The sweep compared ticks"), NumCompared > 1000);
	TestEqual(TEXT("The runtime grid has the frame count of the target grid"), NumCountMismatches, 0);
	TestEqual(TEXT("FindGridFrameIndex agrees with the target grid on every tick"), NumMismatches, 0);
	TestEqual(TEXT("A grid without frames holds no tick"),
		FAnimGenOfflineHelpers::FindGridFrameIndex(FFrameNumber(0), FFrameNumber(0), 0, TestTickResolution, FFrameRate(30, 1)), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("The exclusive end of a one second section snaps to the last frame"),
		FAnimGenOfflineHelpers::FindGridFrameIndex(FFrameNumber(24000), FFrameNumber(0), 30, TestTickResolution, FFrameRate(30, 1)), 29);
	TestEqual(TEXT("A tick a frame past the end is outside"),
		FAnimGenOfflineHelpers::FindGridFrameIndex(FFrameNumber(24800), FFrameNumber(0), 30, TestTickResolution, FFrameRate(30, 1)), static_cast<int32>(INDEX_NONE));
	return true;
}

// 1. Switch a filled keyed section to no generator and expect every input dropped but the description, which the section holds and scripts read as JSON.
// 2. Move the section, switch to a later generator and expect only the held text and keys carried, moved with the section, and the hold ended.
// 3. Switch to no generator again and expect a plain SetPoseGenerator to carry nothing and end the hold.
// 4. Expect a plain SetPoseGenerator, also after an unfinished pre change, to carry nothing and write no report.
// 5. Expect a pre change of the generator property that ends with the post change of another property, and a post change without its pre change, to carry nothing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineGeneratorChangeNoneTest, "Animation.AnimGenOffline.Core.GeneratorChange.NoneAndPlainAssignment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineGeneratorChangeNoneTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::GeneratorChange;

	const EAnimGenOfflineGeneratorChangeDropReason NoGenerator = EAnimGenOfflineGeneratorChangeDropReason::NoGenerator;
	const UClass* KeyedClass = UAnimGenOfflineKeyedDescriptionTestGenerator::StaticClass();
	FProperty* PoseGeneratorProperty = FindFProperty<FProperty>(UAnimGenOfflineGeneratorSection::StaticClass(),
		UAnimGenOfflineGeneratorSection::GetPoseGeneratorPropertyName());
	FObjectPropertyBase* PoseGeneratorObjectProperty = CastField<FObjectPropertyBase>(PoseGeneratorProperty);
	FProperty* OtherProperty = FindFProperty<FProperty>(UAnimGenOfflineGeneratorSection::StaticClass(),
		UAnimGenOfflineGeneratorSection::GetIncludeInBatchExportPropertyName());
	if (!TestNotNull(TEXT("The section has a pose generator property"), PoseGeneratorProperty) || PoseGeneratorProperty == nullptr
		|| !TestNotNull(TEXT("The pose generator property holds an object"), PoseGeneratorObjectProperty) || PoseGeneratorObjectProperty == nullptr
		|| !TestNotNull(TEXT("The section has another property"), OtherProperty) || OtherProperty == nullptr)
	{
		return false;
	}

	// To none and back.
	{
		const FGeneratorChangeFixture Fixture(4);
		UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
		if (!TestNotNull(TEXT("The test section exists"), Section) || Section == nullptr)
		{
			return false;
		}
		UAnimGenOfflineKeyedDescriptionTestGenerator* PreviousGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
		UAnimGenOfflineKeyedDescriptionTestGenerator* LaterGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
		if (!TestNotNull(TEXT("The previous generator exists"), PreviousGenerator) || PreviousGenerator == nullptr
			|| !TestNotNull(TEXT("The later generator exists"), LaterGenerator) || LaterGenerator == nullptr)
		{
			return false;
		}
		FillKeyedSection(*Section, *PreviousGenerator, TEXT("A person walks."));

		Section->SwitchPoseGenerator(nullptr);

		{
			const FAnimGenOfflineTargetPoseData& Targets = Section->GetTargetPoseData();
			const FAnimGenOfflineGeneratorChangeReport& Report = Section->GetLastGeneratorChangeReport();
			TestNull(TEXT("The section has no generator"), Section->GetPoseGenerator());
			TestTrue(TEXT("No stored target is left"), Targets.PoseKeyframes.IsEmpty() && Targets.TransformKeyframes.IsEmpty()
				&& Targets.BoneNames.IsEmpty() && Targets.PendingRecaptureTicks.IsEmpty());
			TestTrue(TEXT("The key memory is empty"), Section->GetReconciledTargetChannelKeys().IsEmpty());
			TestTrue(TEXT("The report names the previous class and no new class"), Report.PreviousClass.Get() == KeyedClass && !Report.NewClass.IsValid());
			TestEqual(TEXT("Every input has its entry"), Report.Entries.Num(), 12);
			TestEqual(TEXT("Every entry but the anim description is a drop"), Report.GetNumDropped(), Report.Entries.Num() - 2);
			TestTrue(TEXT("The text is carried into the section"),
				HasSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText, EAnimGenOfflineGeneratorChangeDropReason::None));
			TestTrue(TEXT("The description keys are carried into the section"),
				HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionKeys, EAnimGenOfflineGeneratorChangeDropReason::None, NAME_None, DescriptionTicks));
			TestTrue(TEXT("The section holds the text and the keys for the next generator"), Section->HasHeldAnimDescription()
				&& Section->GetHeldAnimDescriptionText() == TEXT("A person walks.") && Section->GetNumHeldAnimDescriptionKeys() == DescriptionTicks.Num());
			const TSharedRef<FJsonValue> HeldJson = UE::AnimGenOffline::Scripting::SectionHelpers::MakeHeldAnimDescriptionJson(*Section);
			const TSharedPtr<FJsonObject>* HeldObject = nullptr;
			TestTrue(TEXT("Scripts read the held description as its text and the number of its keys"), HeldJson->TryGetObject(HeldObject)
				&& HeldObject != nullptr && HeldObject->IsValid() && (*HeldObject)->GetStringField(TEXT("text")) == TEXT("A person walks.")
				&& (*HeldObject)->GetNumberField(TEXT("num_keys")) == static_cast<double>(DescriptionTicks.Num()));
			TestTrue(TEXT("The movement source is dropped for the missing generator"), HasSingleEntry(Report, EAnimGenOfflineGeneratorChangeItem::MovementSource, NoGenerator));
			TestEqual(TEXT("Every pose target channel is listed"), CountEntries(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys), 6);
			TestTrue(TEXT("The full body keys are dropped for the missing generator"),
				HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, NoGenerator, GetFullBodyTargetChannelId(), FullBodyTicks));
			TestTrue(TEXT("The hips keys are dropped for the missing generator"),
				HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::PoseTargetKeys, NoGenerator, GetEffectorTargetChannelId(EAnimGenOfflineEffector::Hips), HipsTicks));
			TestTrue(TEXT("The target transform keys are dropped for the missing generator"),
				HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransformKeys, NoGenerator, NAME_None, TransformTicks));
			TestTrue(TEXT("The stored poses are dropped for the missing generator"),
				HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetPoses, NoGenerator, NAME_None, StoredPoseTicks));
			TestTrue(TEXT("The stored transforms are dropped for the missing generator"),
				HasEntry(Report, EAnimGenOfflineGeneratorChangeItem::TargetTransforms, NoGenerator, NAME_None, TransformTicks));
			TestTrue(TEXT("The previous generator keeps its keys for undo"), HasKeys(PreviousGenerator->GetTargetPoseChannel(), FullBodyTicks));
		}

		// The section moves while it has no generator, and the held keys move with it.
		constexpr int32 MoveTicks = 8000;
		Section->SetRange(TRange<FFrameNumber>(FFrameNumber(MoveTicks), FFrameNumber(24000 * 4 + MoveTicks)));
		TArray<int32> MovedDescriptionTicks = DescriptionTicks;
		for (int32& MovedTick : MovedDescriptionTicks)
		{
			MovedTick += MoveTicks;
		}

		Section->SwitchPoseGenerator(LaterGenerator);

		const FAnimGenOfflineGeneratorChangeReport& LaterReport = Section->GetLastGeneratorChangeReport();
		const FMovieSceneStringChannel* LaterDescriptionKeys = LaterGenerator->GetAnimDescriptionKeys();
		TestTrue(TEXT("The section has the later generator"), Section->GetPoseGenerator() == LaterGenerator);
		TestTrue(TEXT("The report is new and names the later class only"), !LaterReport.PreviousClass.IsValid() && LaterReport.NewClass.Get() == KeyedClass);
		TestEqual(TEXT("Only the held description is carried from no generator"), LaterReport.Entries.Num(), 2);
		TestTrue(TEXT("The held text is carried to the later generator"),
			HasSingleEntry(LaterReport, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionText, EAnimGenOfflineGeneratorChangeDropReason::None));
		TestTrue(TEXT("The held keys are carried to the later generator on the ticks the section moved them to"),
			HasEntry(LaterReport, EAnimGenOfflineGeneratorChangeItem::AnimDescriptionKeys, EAnimGenOfflineGeneratorChangeDropReason::None, NAME_None, MovedDescriptionTicks));
		TestTrue(TEXT("The later generator has the description of the first one"), LaterGenerator->GetAnimDescription() == TEXT("A person walks.")
			&& LaterDescriptionKeys != nullptr && HasTicks(LaterDescriptionKeys->GetTimes(), MovedDescriptionTicks));
		TestFalse(TEXT("The hold ends with the later generator"), Section->HasHeldAnimDescription());
		TestTrue(TEXT("Scripts read no held description once the hold ended"),
			UE::AnimGenOffline::Scripting::SectionHelpers::MakeHeldAnimDescriptionJson(*Section)->IsNull());
		TestTrue(TEXT("The later generator has no target keys"), HasNoTargetKeys(*LaterGenerator));
		TestEqual(TEXT("The later generator keeps its own movement source"), LaterGenerator->GetMovementSource(), EAnimGenOfflineMovementSource::Sequencer);
		TestTrue(TEXT("No stored target came back"), Section->GetTargetPoseData().PoseKeyframes.IsEmpty() && Section->GetTargetPoseData().TransformKeyframes.IsEmpty());

		// A plain assignment after a switch to no generator carries nothing, and the held description ends with it.
		Section->SwitchPoseGenerator(nullptr);
		TestTrue(TEXT("A second switch to no generator holds the description again"), Section->HasHeldAnimDescription());
		UAnimGenOfflineKeyedDescriptionTestGenerator* PlainGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
		if (TestNotNull(TEXT("The plainly assigned generator exists"), PlainGenerator) && PlainGenerator != nullptr)
		{
			Section->SetPoseGenerator(PlainGenerator, true);
			TestTrue(TEXT("The plain assignment carries no held description"), PlainGenerator->GetAnimDescription().IsEmpty());
			TestFalse(TEXT("The plain assignment ends the hold"), Section->HasHeldAnimDescription());
		}
	}

	// The plain assignment, also after a pre change notification that was never followed by its post change.
	for (const bool bAnnounceChangeFirst : {false, true})
	{
		const FGeneratorChangeFixture Fixture(4);
		UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
		if (!TestNotNull(TEXT("The section for the plain assignment exists"), Section) || Section == nullptr)
		{
			return false;
		}
		UAnimGenOfflineKeyedDescriptionTestGenerator* PreviousGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
		UAnimGenOfflineKeyedDescriptionTestGenerator* AssignedGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
		if (!TestNotNull(TEXT("The generator before the plain assignment exists"), PreviousGenerator) || PreviousGenerator == nullptr
			|| !TestNotNull(TEXT("The assigned generator exists"), AssignedGenerator) || AssignedGenerator == nullptr)
		{
			return false;
		}
		FillKeyedSection(*Section, *PreviousGenerator, TEXT("A person walks."));
		if (bAnnounceChangeFirst)
		{
			Section->PreEditChange(PoseGeneratorProperty);
		}

		Section->SetPoseGenerator(AssignedGenerator, true);

		const FMovieSceneStringChannel* AssignedDescriptionKeys = AssignedGenerator->GetAnimDescriptionKeys();
		TestTrue(TEXT("The plain assignment sets the generator"), Section->GetPoseGenerator() == AssignedGenerator);
		TestTrue(TEXT("The plain assignment carries no description"), AssignedGenerator->GetAnimDescription().IsEmpty()
			&& AssignedDescriptionKeys != nullptr && AssignedDescriptionKeys->GetNumKeys() == 0);
		TestTrue(TEXT("The plain assignment carries no target keys"), HasNoTargetKeys(*AssignedGenerator));
		TestEqual(TEXT("The plain assignment carries no movement source"), AssignedGenerator->GetMovementSource(), EAnimGenOfflineMovementSource::Sequencer);
		TestTrue(TEXT("The plain assignment writes no switch report"), Section->GetLastGeneratorChangeReport().Entries.IsEmpty()
			&& !Section->GetLastGeneratorChangeReport().NewClass.IsValid());
	}

	// A pre change of the pose generator property that ends with the post change of another property is forgotten.
	{
		const FGeneratorChangeFixture Fixture(4);
		UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
		if (!TestNotNull(TEXT("The section for the unrelated edit exists"), Section) || Section == nullptr)
		{
			return false;
		}
		UAnimGenOfflineKeyedDescriptionTestGenerator* PreviousGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
		UAnimGenOfflineKeyedDescriptionTestGenerator* WrittenGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
		if (!TestNotNull(TEXT("The generator before the unrelated edit exists"), PreviousGenerator) || PreviousGenerator == nullptr
			|| !TestNotNull(TEXT("The generator written without a pre change exists"), WrittenGenerator) || WrittenGenerator == nullptr)
		{
			return false;
		}
		FillKeyedSection(*Section, *PreviousGenerator, TEXT("A person walks."));
		Section->PreEditChange(PoseGeneratorProperty);
		FPropertyChangedEvent OtherEvent(OtherProperty, EPropertyChangeType::ValueSet);
		Section->PostEditChangeProperty(OtherEvent);
		TestTrue(TEXT("An edit of another property changes no generator input"), HasKeys(PreviousGenerator->GetTargetPoseChannel(), FullBodyTicks)
			&& Section->GetLastGeneratorChangeReport().Entries.IsEmpty());

		PoseGeneratorObjectProperty->SetObjectPropertyValue_InContainer(Section, WrittenGenerator);
		FPropertyChangedEvent GeneratorEvent(PoseGeneratorProperty, EPropertyChangeType::ValueSet);
		Section->PostEditChangeProperty(GeneratorEvent);
		TestTrue(TEXT("A post change without its own pre change carries nothing"), HasNoTargetKeys(*WrittenGenerator)
			&& WrittenGenerator->GetAnimDescription().IsEmpty() && Section->GetLastGeneratorChangeReport().Entries.IsEmpty());
	}
	return true;
}

// 1. Fill two equal sections with a keyed generator, once for a switch to a text only generator and once for a switch to a keyed generator.
// 2. Replace the generator of one section as the details panel does, with the pre change chain, a write through the property and the post change, and switch the other through SwitchPoseGenerator.
// 3. Expect both paths to give the same generator inputs, target transform keys, stored targets and report, an empty key memory, and ten drops for the text only generator and none otherwise.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineGeneratorChangePathParityTest, "Animation.AnimGenOffline.Core.GeneratorChange.PathParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineGeneratorChangePathParityTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::GeneratorChange;

	FProperty* PoseGeneratorProperty = FindFProperty<FProperty>(UAnimGenOfflineGeneratorSection::StaticClass(),
		UAnimGenOfflineGeneratorSection::GetPoseGeneratorPropertyName());
	FObjectPropertyBase* PoseGeneratorObjectProperty = CastField<FObjectPropertyBase>(PoseGeneratorProperty);
	if (!TestNotNull(TEXT("The section has a pose generator property"), PoseGeneratorProperty) || PoseGeneratorProperty == nullptr
		|| !TestNotNull(TEXT("The pose generator property holds an object"), PoseGeneratorObjectProperty) || PoseGeneratorObjectProperty == nullptr)
	{
		return false;
	}

	// The first switch drops what the new generator lacks, the second carries everything.
	for (const bool bToTextGenerator : {true, false})
	{
		const FGeneratorChangeFixture PanelFixture(4);
		const FGeneratorChangeFixture ScriptFixture(4);
		UAnimGenOfflineGeneratorSection* PanelSection = PanelFixture.Section.Get();
		UAnimGenOfflineGeneratorSection* ScriptSection = ScriptFixture.Section.Get();
		if (!TestNotNull(TEXT("The section for the details panel path exists"), PanelSection) || PanelSection == nullptr
			|| !TestNotNull(TEXT("The section for the script path exists"), ScriptSection) || ScriptSection == nullptr)
		{
			return false;
		}
		UAnimGenOfflineKeyedDescriptionTestGenerator* PanelPrevious = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*PanelSection);
		UAnimGenOfflineKeyedDescriptionTestGenerator* ScriptPrevious = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*ScriptSection);
		UAnimGenOfflinePoseGenerator* PanelNew = nullptr;
		UAnimGenOfflinePoseGenerator* ScriptNew = nullptr;
		if (bToTextGenerator)
		{
			UAnimGenOfflineTextDescriptionTestGenerator* PanelText = MakeGenerator<UAnimGenOfflineTextDescriptionTestGenerator>(*PanelSection);
			UAnimGenOfflineTextDescriptionTestGenerator* ScriptText = MakeGenerator<UAnimGenOfflineTextDescriptionTestGenerator>(*ScriptSection);
			if (PanelText != nullptr && ScriptText != nullptr)
			{
				PanelText->TestModelFrameRate = FFrameRate(30, 1);
				ScriptText->TestModelFrameRate = FFrameRate(30, 1);
			}
			PanelNew = PanelText;
			ScriptNew = ScriptText;
		}
		else
		{
			PanelNew = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*PanelSection);
			ScriptNew = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*ScriptSection);
		}
		if (!TestNotNull(TEXT("The previous generator of the details panel path exists"), PanelPrevious) || PanelPrevious == nullptr
			|| !TestNotNull(TEXT("The previous generator of the script path exists"), ScriptPrevious) || ScriptPrevious == nullptr
			|| !TestNotNull(TEXT("The new generator of the details panel path exists"), PanelNew) || PanelNew == nullptr
			|| !TestNotNull(TEXT("The new generator of the script path exists"), ScriptNew) || ScriptNew == nullptr)
		{
			return false;
		}
		FillKeyedSection(*PanelSection, *PanelPrevious, FString());
		FillKeyedSection(*ScriptSection, *ScriptPrevious, FString());

		// The details panel announces the change through the property chain, writes the pointer and announces it again.
		UObject* PanelObject = PanelSection;
		FEditPropertyChain PropertyChain;
		PropertyChain.AddHead(PoseGeneratorProperty);
		PropertyChain.SetActivePropertyNode(PoseGeneratorProperty);
		PropertyChain.SetActiveMemberPropertyNode(PoseGeneratorProperty);
		PanelObject->PreEditChange(PropertyChain);
		PoseGeneratorObjectProperty->SetObjectPropertyValue_InContainer(PanelSection, PanelNew);
		FPropertyChangedEvent ChangedEvent(PoseGeneratorProperty, EPropertyChangeType::ValueSet);
		FPropertyChangedChainEvent ChainEvent(PropertyChain, ChangedEvent);
		PanelObject->PostEditChangeChainProperty(ChainEvent);

		ScriptSection->SwitchPoseGenerator(ScriptNew);

		TestTrue(TEXT("Both paths set the new generator"), PanelSection->GetPoseGenerator() == PanelNew && ScriptSection->GetPoseGenerator() == ScriptNew);
		TestTrue(TEXT("Both paths give the same description, movement source and target keys"), HaveSameInputs(*PanelNew, *ScriptNew));
		const FMovieSceneAudioTriggerChannel* PanelTransformChannel = PanelNew->GetTargetTransformChannel();
		const FMovieSceneAudioTriggerChannel* ScriptTransformChannel = ScriptNew->GetTargetTransformChannel();
		const bool bSameTransformKeys = bToTextGenerator
			? PanelTransformChannel == nullptr && ScriptTransformChannel == nullptr
			: HasKeys(PanelTransformChannel, TransformTicks) && HasKeys(ScriptTransformChannel, TransformTicks);
		TestTrue(TEXT("Both paths give the same target transform keys"), bSameTransformKeys);
		TestTrue(TEXT("Both paths store the same targets"), HaveSameTargets(PanelSection->GetTargetPoseData(), ScriptSection->GetTargetPoseData()));
		TestTrue(TEXT("Both paths write the same report"),
			HaveSameReport(PanelSection->GetLastGeneratorChangeReport(), ScriptSection->GetLastGeneratorChangeReport()));
		TestTrue(TEXT("The report of the details panel path is not empty"), !PanelSection->GetLastGeneratorChangeReport().Entries.IsEmpty());
		TestTrue(TEXT("Both paths empty the key memory"), PanelSection->GetReconciledTargetChannelKeys().IsEmpty()
			&& ScriptSection->GetReconciledTargetChannelKeys().IsEmpty());
		TestTrue(TEXT("The carry over happened on the details panel path"), HasKeys(PanelNew->GetTargetPoseChannel(), FullBodyTicks));
		TestEqual(TEXT("The details panel path drops what the script path drops"),
			PanelSection->GetLastGeneratorChangeReport().GetNumDropped(), bToTextGenerator ? 10 : 0);
	}
	return true;
}

// 1. Swap the editor transaction buffer for one of the test and fill a section with a keyed generator.
// 2. Switch to a text only generator in one transaction and expect the full body keys and the two full body poses carried in one undo step.
// 3. Undo and expect the old generator with its text, keys and movement source, the stored targets as before and an empty key memory.
// 4. Redo and expect the new generator with the carried text, keys and stored targets. The guard restores the editor transaction buffer.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineGeneratorChangeUndoTest, "Animation.AnimGenOffline.Core.GeneratorChange.Undo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineGeneratorChangeUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::GeneratorChange;

	if (!GEditor)
	{
		AddError(TEXT("An editor is required for undo"));
		return false;
	}
	if (GUndo != nullptr || GEditor->IsTransactionActive())
	{
		AddError(TEXT("The undo test requires no active editor transaction"));
		return false;
	}
	const TStrongObjectPtr<UTransBuffer> TestTransactions(NewObject<UTransBuffer>());
	UTransBuffer* TransactionBuffer = TestTransactions.Get();
	if (TransactionBuffer == nullptr)
	{
		AddError(TEXT("The undo test requires a transaction buffer of its own"));
		return false;
	}
	TransactionBuffer->Initialize(1024 * 1024);
	TGuardValue<decltype(GEditor->Trans)> TransactionGuard(GEditor->Trans, TransactionBuffer);

	const FGeneratorChangeFixture Fixture(4);
	UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
	if (!TestNotNull(TEXT("The test section exists"), Section) || Section == nullptr)
	{
		return false;
	}
	UAnimGenOfflineKeyedDescriptionTestGenerator* PreviousGenerator = MakeGenerator<UAnimGenOfflineKeyedDescriptionTestGenerator>(*Section);
	UAnimGenOfflineTextDescriptionTestGenerator* NewGenerator = MakeGenerator<UAnimGenOfflineTextDescriptionTestGenerator>(*Section);
	if (!TestNotNull(TEXT("The previous generator exists"), PreviousGenerator) || PreviousGenerator == nullptr
		|| !TestNotNull(TEXT("The new generator exists"), NewGenerator) || NewGenerator == nullptr)
	{
		return false;
	}
	NewGenerator->TestModelFrameRate = FFrameRate(30, 1);
	FillKeyedSection(*Section, *PreviousGenerator, TEXT("A person walks."));
	const FAnimGenOfflineTargetPoseData TargetsBefore = Section->GetTargetPoseData();

	{
		const FScopedTransaction Transaction(FText::FromString(TEXT("Switch pose generator")));
		Section->SwitchPoseGenerator(NewGenerator);
	}
	const FAnimGenOfflineTargetPoseData TargetsAfter = Section->GetTargetPoseData();
	TestTrue(TEXT("The switch carried the full body keys"), HasKeys(NewGenerator->GetTargetPoseChannel(), FullBodyTicks));
	TestEqual(TEXT("The switch kept the two full body poses"), TargetsAfter.PoseKeyframes.Num(), 2);
	TestEqual(TEXT("The switch is one undo step"), TransactionBuffer->GetQueueLength(), 1);

	if (!GEditor->UndoTransaction())
	{
		AddError(TEXT("The undo of the generator switch failed"));
		return false;
	}
	const FMovieSceneStringChannel* PreviousDescriptionKeys = PreviousGenerator->GetAnimDescriptionKeys();
	TestTrue(TEXT("Undo restores the old generator"), Section->GetPoseGenerator() == PreviousGenerator);
	TestEqual(TEXT("The old generator still has its text"), PreviousGenerator->GetAnimDescription(), FString(TEXT("A person walks.")));
	TestTrue(TEXT("The old generator still has its description keys"), PreviousDescriptionKeys != nullptr
		&& HasTicks(PreviousDescriptionKeys->GetTimes(), DescriptionTicks));
	TestTrue(TEXT("The old generator still has its target keys"), HasKeys(PreviousGenerator->GetTargetPoseChannel(), FullBodyTicks)
		&& HasKeys(PreviousGenerator->GetEffectorTargetChannel(EAnimGenOfflineEffector::LeftHand), LeftHandTicks)
		&& HasKeys(PreviousGenerator->GetEffectorTargetChannel(EAnimGenOfflineEffector::Hips), HipsTicks)
		&& HasKeys(PreviousGenerator->GetTargetTransformChannel(), TransformTicks));
	TestEqual(TEXT("The old generator still moves by generated animation"), PreviousGenerator->GetMovementSource(), EAnimGenOfflineMovementSource::GeneratedAnimation);
	TestTrue(TEXT("Undo restores the stored targets"), HaveSameTargets(TargetsBefore, Section->GetTargetPoseData()));
	TestTrue(TEXT("The key memory is empty after undo"), Section->GetReconciledTargetChannelKeys().IsEmpty());

	if (!GEditor->RedoTransaction())
	{
		AddError(TEXT("The redo of the generator switch failed"));
		return false;
	}
	TestTrue(TEXT("Redo restores the new generator"), Section->GetPoseGenerator() == NewGenerator);
	TestEqual(TEXT("The new generator still has the carried text"), NewGenerator->TestDescription, FString(TEXT("A person walks.")));
	TestTrue(TEXT("The new generator still has the carried keys"), HasKeys(NewGenerator->GetTargetPoseChannel(), FullBodyTicks));
	TestTrue(TEXT("Redo restores the carried stored targets"), HaveSameTargets(Section->GetTargetPoseData(), TargetsAfter));
	return true;
}

#endif
