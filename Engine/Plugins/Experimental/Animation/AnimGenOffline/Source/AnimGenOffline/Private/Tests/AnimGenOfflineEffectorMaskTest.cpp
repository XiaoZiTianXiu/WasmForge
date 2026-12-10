// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Internationalization/Text.h"
#include "Math/Range.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "Serialization/ArchiveProxy.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::AnimGenOffline::Tests::EffectorMask
{
	// Masks of zero to five effectors, so every stored form a pose can carry is covered.
	constexpr EAnimGenOfflineEffector FirstMasks[] =
	{
		EAnimGenOfflineEffector::None,
		EAnimGenOfflineEffector::LeftHand,
		EAnimGenOfflineEffector::LeftFoot | EAnimGenOfflineEffector::RightFoot,
		EAnimGenOfflineEffector::LeftHand | EAnimGenOfflineEffector::RightHand | EAnimGenOfflineEffector::Hips,
		EAnimGenOfflineEffector::LeftHand | EAnimGenOfflineEffector::RightHand | EAnimGenOfflineEffector::LeftFoot
			| EAnimGenOfflineEffector::RightFoot | EAnimGenOfflineEffector::Hips
	};

	// Different masks for the same poses, so an undo and a redo each have to restore a combined mask.
	constexpr EAnimGenOfflineEffector SecondMasks[] =
	{
		EAnimGenOfflineEffector::RightHand | EAnimGenOfflineEffector::LeftFoot,
		EAnimGenOfflineEffector::Hips,
		EAnimGenOfflineEffector::LeftHand | EAnimGenOfflineEffector::RightFoot,
		EAnimGenOfflineEffector::None,
		EAnimGenOfflineEffector::RightHand | EAnimGenOfflineEffector::LeftFoot | EAnimGenOfflineEffector::RightFoot
			| EAnimGenOfflineEffector::Hips
	};

	// Stored targets with one pose per mask. A pose without effectors is a full body target.
	FAnimGenOfflineTargetPoseData MakeTargets(TConstArrayView<EAnimGenOfflineEffector> Masks)
	{
		FAnimGenOfflineTargetPoseData Data;
		Data.BoneNames = {FName("root")};
		Data.PoseKeyframes.Reserve(Masks.Num());
		for (int32 PoseIndex = 0; PoseIndex < Masks.Num(); ++PoseIndex)
		{
			FAnimGenOfflineTargetPoseKeyframe& Pose = Data.PoseKeyframes.AddDefaulted_GetRef();
			Pose.KeyTick = FFrameNumber(800 * (PoseIndex + 1));
			Pose.FrameIndex = PoseIndex + 1;
			Pose.BonePositions.Add(FVector3f(static_cast<float>(PoseIndex), 0.0f, 90.0f));
			Pose.BoneRotations.Add(FQuat4f::Identity);
			Pose.Effectors = Masks[PoseIndex];
			Pose.bIsFullBodyTarget = Masks[PoseIndex] == EAnimGenOfflineEffector::None;
			Pose.SourceKeyTicks.Add(Pose.KeyTick);
		}
		return Data;
	}

	// Whether every stored pose carries the mask at its index, with an error that names the first pose that differs.
	bool HasMasks(FAutomationTestBase& Test, const TCHAR* What, const FAnimGenOfflineTargetPoseData& Data, TConstArrayView<EAnimGenOfflineEffector> Masks)
	{
		if (Data.PoseKeyframes.Num() != Masks.Num())
		{
			Test.AddError(FString::Printf(TEXT("%s: %d stored poses where %d are expected"), What, Data.PoseKeyframes.Num(), Masks.Num()));
			return false;
		}
		for (int32 PoseIndex = 0; PoseIndex < Masks.Num(); ++PoseIndex)
		{
			const EAnimGenOfflineEffector StoredMask = Data.PoseKeyframes[PoseIndex].Effectors;
			if (StoredMask != Masks[PoseIndex])
			{
				Test.AddError(FString::Printf(TEXT("%s: pose %d stores the mask %d where %d is expected"), What, PoseIndex,
					static_cast<int32>(StoredMask), static_cast<int32>(Masks[PoseIndex])));
				return false;
			}
		}
		return true;
	}

	// A transient movie scene with one transactional Generated Animation section.
	struct FSectionFixture
	{
		FSectionFixture()
			: MovieScene(NewObject<UMovieScene>(GetTransientPackage(), NAME_None, RF_Transactional))
		{
			UMovieScene* NewMovieScene = MovieScene.Get();
			if (NewMovieScene == nullptr)
			{
				return;
			}
			NewMovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
			NewMovieScene->SetDisplayRate(FFrameRate(30, 1));
			Section.Reset(NewObject<UAnimGenOfflineGeneratorSection>(NewMovieScene, NAME_None, RF_Transactional));
			UAnimGenOfflineGeneratorSection* NewSection = Section.Get();
			if (NewSection != nullptr)
			{
				NewSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000 * 2)));
			}
		}

		TStrongObjectPtr<UMovieScene> MovieScene;
		TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section;
	};

	// Records every name a save writes, so a test can read the saved form of the masks.
	class FNameRecordingArchive : public FArchiveProxy
	{
	public:
		explicit FNameRecordingArchive(FArchive& InInnerArchive)
			: FArchiveProxy(InInnerArchive)
		{
		}

		virtual FArchive& operator<<(FName& Value) override
		{
			FArchiveProxy::operator<<(Value);
			WrittenNames.Add(Value);
			return *this;
		}

		TArray<FName> WrittenNames;
	};

	// Loads through an inner archive and replaces the saved name of the marker effector, in its current and its earlier
	// spelling, with a name an older version saved. The other names load unchanged.
	class FNameReplacingArchive : public FArchiveProxy
	{
	public:
		FNameReplacingArchive(FArchive& InInnerArchive, FName InReplacementName)
			: FArchiveProxy(InInnerArchive)
			, ReplacementName(InReplacementName)
		{
		}

		virtual FArchive& operator<<(FName& Value) override
		{
			FArchiveProxy::operator<<(Value);
			if (Value == ShortMarkerName || Value == FullMarkerName)
			{
				Value = ReplacementName;
				++NumReplaced;
			}
			return *this;
		}

		static constexpr EAnimGenOfflineEffector MarkerEffector = EAnimGenOfflineEffector::RightHand;
		const FName ShortMarkerName = FName("RightHand");
		const FName FullMarkerName = FName("EAnimGenOfflineEffector::RightHand");
		FName ReplacementName;
		int32 NumReplaced = 0;
	};

	void SaveTargets(FArchive& Writer, FAnimGenOfflineTargetPoseData& Data)
	{
		UScriptStruct* TargetStruct = FAnimGenOfflineTargetPoseData::StaticStruct();
		if (TargetStruct == nullptr)
		{
			return;
		}
		TargetStruct->SerializeItem(Writer, &Data, nullptr);
	}

	void LoadTargets(FArchive& Reader, FAnimGenOfflineTargetPoseData& OutData)
	{
		UScriptStruct* TargetStruct = FAnimGenOfflineTargetPoseData::StaticStruct();
		if (TargetStruct == nullptr)
		{
			return;
		}
		TargetStruct->SerializeItem(Reader, &OutData, nullptr);
	}
}

// 1. Swap the editor transaction buffer for one of the test and give a transactional section stored targets with masks of zero to five effectors.
// 2. Replace the targets with other combined masks in one transaction and expect one undo step.
// 3. Undo and expect every first mask back, then redo and expect every second mask back.
// 4. The guard restores the editor transaction buffer and the fixture releases the section.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineEffectorMaskUndoTest, "Animation.AnimGenOffline.Core.Data.EffectorMaskUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineEffectorMaskUndoTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests::EffectorMask;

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

	const FSectionFixture Fixture;
	UAnimGenOfflineGeneratorSection* Section = Fixture.Section.Get();
	if (!TestNotNull(TEXT("The test section exists"), Section) || Section == nullptr)
	{
		return false;
	}
	Section->SetTargetPoseData(MakeTargets(FirstMasks));

	{
		const FScopedTransaction Transaction(FText::FromString(TEXT("Change effector masks")));
		Section->Modify();
		Section->SetTargetPoseData(MakeTargets(SecondMasks));
	}
	TestEqual(TEXT("The change is one undo step"), TransactionBuffer->GetQueueLength(), 1);
	HasMasks(*this, TEXT("After the change"), Section->GetTargetPoseData(), SecondMasks);

	if (!GEditor->UndoTransaction())
	{
		AddError(TEXT("The undo of the mask change failed"));
		return false;
	}
	TestTrue(TEXT("Undo restores every combined mask"), HasMasks(*this, TEXT("After undo"), Section->GetTargetPoseData(), FirstMasks));

	if (!GEditor->RedoTransaction())
	{
		AddError(TEXT("The redo of the mask change failed"));
		return false;
	}
	TestTrue(TEXT("Redo restores every combined mask"), HasMasks(*this, TEXT("After redo"), Section->GetTargetPoseData(), SecondMasks));
	return true;
}

// 1. Save stored targets with masks of zero to five effectors by tagged property serialization, as a package save does, and record the names written.
// 2. Expect single and combined masks to be saved as their effector names.
// 3. Load the bytes and expect every mask back, then save a section, load it into another section and expect every mask back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineEffectorMaskSaveLoadTest, "Animation.AnimGenOffline.Core.Data.EffectorMaskSaveLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineEffectorMaskSaveLoadTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests::EffectorMask;

	FAnimGenOfflineTargetPoseData SavedData = MakeTargets(FirstMasks);
	TArray<uint8> Bytes;
	FMemoryWriter MemoryWriter(Bytes);
	FNameRecordingArchive Writer(MemoryWriter);
	SaveTargets(Writer, SavedData);

	const FString WrittenText = FString::JoinBy(Writer.WrittenNames, TEXT(", "), [](const FName Name) { return Name.ToString(); });
	AddInfo(FString::Printf(TEXT("Saved names: %s"), *WrittenText));
	TestTrue(TEXT("A single effector is saved by its name"), Writer.WrittenNames.Contains(FName("LeftHand")));
	TestTrue(TEXT("Two effectors are saved by both names"), Writer.WrittenNames.Contains(FName("LeftFoot | RightFoot")));
	TestTrue(TEXT("Three effectors are saved by their names"), Writer.WrittenNames.Contains(FName("LeftHand | RightHand | Hips")));

	FAnimGenOfflineTargetPoseData LoadedData;
	FMemoryReader Reader(Bytes);
	LoadTargets(Reader, LoadedData);
	TestTrue(TEXT("Every mask survives a save and a load"), HasMasks(*this, TEXT("After a load"), LoadedData, FirstMasks));

	const FSectionFixture SavedFixture;
	const FSectionFixture LoadedFixture;
	UAnimGenOfflineGeneratorSection* SavedSection = SavedFixture.Section.Get();
	UAnimGenOfflineGeneratorSection* LoadedSection = LoadedFixture.Section.Get();
	if (!TestNotNull(TEXT("The saved section exists"), SavedSection) || SavedSection == nullptr
		|| !TestNotNull(TEXT("The loaded section exists"), LoadedSection) || LoadedSection == nullptr)
	{
		return false;
	}
	SavedSection->SetTargetPoseData(MakeTargets(SecondMasks));
	TArray<uint8> SectionBytes;
	FObjectWriter SectionWriter(SavedSection, SectionBytes);
	FObjectReader SectionReader(LoadedSection, SectionBytes);
	TestTrue(TEXT("Every mask survives a section save and load"),
		HasMasks(*this, TEXT("After a section load"), LoadedSection->GetTargetPoseData(), SecondMasks));
	return true;
}

// 1. Save stored targets with a right hand marker pose and a combined pose after it.
// 2. Load them five times, replacing the saved marker name with the full enumerator name of one effector, of the hips and of no effector, a short name and the empty name.
// 3. Expect one replacement per load, each old form to load as the mask it held before, and the combined pose to load unchanged.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineEffectorMaskOldFormatTest, "Animation.AnimGenOffline.Core.Data.EffectorMaskOldFormat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineEffectorMaskOldFormatTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests::EffectorMask;

	struct FOldForm
	{
		const TCHAR* Description;
		FName SavedName;
		EAnimGenOfflineEffector ExpectedMask;
	};
	const FOldForm OldForms[] =
	{
		{TEXT("The full name of one effector"), FName("EAnimGenOfflineEffector::LeftHand"), EAnimGenOfflineEffector::LeftHand},
		{TEXT("The full name of the hips"), FName("EAnimGenOfflineEffector::Hips"), EAnimGenOfflineEffector::Hips},
		{TEXT("The full name of no effector"), FName("EAnimGenOfflineEffector::None"), EAnimGenOfflineEffector::None},
		{TEXT("The short name of one effector"), FName("LeftFoot"), EAnimGenOfflineEffector::LeftFoot},
		{TEXT("The empty name of several effectors"), NAME_None, EAnimGenOfflineEffector::None}
	};

	// The marker pose takes the old name, the pose after it shows the rest of the data loads unchanged.
	constexpr EAnimGenOfflineEffector SavedMasks[] =
	{
		FNameReplacingArchive::MarkerEffector,
		EAnimGenOfflineEffector::LeftFoot | EAnimGenOfflineEffector::Hips
	};
	FAnimGenOfflineTargetPoseData SavedData = MakeTargets(SavedMasks);
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	SaveTargets(Writer, SavedData);

	FAnimGenOfflineTargetPoseData LoadedData;
	for (const FOldForm& OldForm : OldForms)
	{
		LoadedData.Reset();
		FMemoryReader MemoryReader(Bytes);
		FNameReplacingArchive Reader(MemoryReader, OldForm.SavedName);
		LoadTargets(Reader, LoadedData);
		TestEqual(FString::Printf(TEXT("%s replaces one saved name"), OldForm.Description), Reader.NumReplaced, 1);
		const EAnimGenOfflineEffector ExpectedMasks[] = {OldForm.ExpectedMask, SavedMasks[1]};
		TestTrue(FString::Printf(TEXT("%s loads as before"), OldForm.Description), HasMasks(*this, OldForm.Description, LoadedData, ExpectedMasks));
	}
	return true;
}

#endif
