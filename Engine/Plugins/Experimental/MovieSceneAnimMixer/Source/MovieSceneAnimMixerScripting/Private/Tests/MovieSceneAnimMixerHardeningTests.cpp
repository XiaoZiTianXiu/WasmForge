// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerTrackExtensions.h"
#include "MovieSceneAnimMixerTransitionExtensions.h"
#include "MovieSceneDecorationContainerExtensions.h"
#include "MovieSceneRootMotionDecorationExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "ReferenceSkeleton.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "Containers/Array.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Engine/SkeletalMesh.h"
#include "Features/IModularFeatures.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameRate.h"
#include "MovieScene.h"
#include "MovieSceneAnimCrossfadeTransitionSection.h"
#include "MovieSceneAnimInertialDeadBlendTransitionSection.h"
#include "MovieSceneAnimTransitionSectionBase.h"
#include "MovieSceneRootMotionTargetDecoration.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Sections/MovieSceneSkeletalAnimationSection.h"
#include "Misc/ScopeExit.h"
#include "Templates/UnrealTemplate.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::MovieSceneAnimMixerScripting::HardeningTests
{
	/** Runs Calls inside a script frame and returns each script error it raised, in order. */
	TArray<FString> CaptureErrors(TFunction<void()>&& Calls)
	{
		TArray<FString> Errors;
		const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
			[&Errors](const UObject*, const FFrame&, const FBlueprintExceptionInfo& Info)
			{
				TArray<FString> Lines;
				Info.GetDescription().ToString().ParseIntoArrayLines(Lines);
				Errors.Append(MoveTemp(Lines));
			});
		{
			// RaiseScriptError only reports when a script frame is on the stack.
			FScopedClaimScriptException Claim;
			FFrame Frame(GetMutableDefault<UMovieSceneAnimMixerTrackExtensions>(),
				UMovieSceneAnimMixerTrackExtensions::StaticClass()->FindFunctionByName("GetLayers"), nullptr);
			Calls();
		}
		FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
		return Errors;
	}

	/** Expects exactly one error per entry, each containing the corresponding text. */
	void TestErrors(FAutomationTestBase& Test, const TCHAR* What, const TArray<FString>& Errors, const TArray<FString>& Expected)
	{
		if (!Test.TestEqual(FString::Printf(TEXT("%s: error count"), What), Errors.Num(), Expected.Num()))
		{
			for (const FString& Error : Errors)
			{
				Test.AddInfo(FString::Printf(TEXT("%s: raised '%s'"), What, *Error));
			}
			return;
		}
		for (int32 Index = 0; Index < Expected.Num(); ++Index)
		{
			Test.TestTrue(FString::Printf(TEXT("%s: error %d '%s' contains '%s'"), What, Index, *Errors[Index], *Expected[Index]),
				Errors[Index].Contains(Expected[Index]));
		}
	}

	/**
	 * Hand-authored animations evaluate as a reference pose while the sequencer backed data model is
	 * registered, because only a real import sets up its control rig track. Suspending it makes them
	 * fall back to the direct track model, whose keys evaluate and compress.
	 */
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

	/**
	 * A transient root-motion animation of NumFrames at thirty frames per second on the skeleton of an engine
	 * mesh. The root travels TravelDistance along X and every other bone moves, so the clip has real keys and a
	 * known length. Returns null when that mesh is unavailable.
	 */
	UAnimSequence* MakeTimedAnimation(int32 NumFrames, float TravelDistance = 100.0f)
	{
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
		USkeleton* Skeleton = Mesh ? Mesh->GetSkeleton() : nullptr;
		if (!Skeleton)
		{
			return nullptr;
		}

		const FScopedLegacyAnimDataModel ScopedLegacyModel;
		UAnimSequence* Animation = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Animation->SetSkeleton(Skeleton);
		Animation->bEnableRootMotion = true;

		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		IAnimationDataController& Controller = Animation->GetController();
		Controller.OpenBracket(NSLOCTEXT("MovieSceneAnimMixerHardeningTests", "TimedAnimation", "Timed animation"), false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(30, 1), false);
		Controller.SetNumberOfFrames(FFrameNumber(NumFrames), false);
		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			const FTransform RefTransform = RefSkeleton.GetRefBonePose()[BoneIndex];
			TArray<FVector3f> PositionKeys;
			TArray<FQuat4f> RotationKeys;
			TArray<FVector3f> ScaleKeys;
			for (int32 Key = 0; Key <= NumFrames; ++Key)
			{
				const float Alpha = static_cast<float>(Key) / static_cast<float>(NumFrames);
				FVector Offset = FVector::ZeroVector;
				if (BoneIndex == 0)
				{
					Offset.X = TravelDistance * Alpha;
				}
				else
				{
					Offset.Z = 2.0f * FMath::Sin(Alpha * 2.0f * PI + 0.11f * BoneIndex);
				}
				PositionKeys.Add(FVector3f(RefTransform.GetTranslation() + Offset));
				RotationKeys.Add(FQuat4f(RefTransform.GetRotation()));
				ScaleKeys.Add(FVector3f(RefTransform.GetScale3D()));
			}
			Controller.AddBoneCurve(RefSkeleton.GetBoneName(BoneIndex), false);
			Controller.SetBoneTrackKeys(RefSkeleton.GetBoneName(BoneIndex), PositionKeys, RotationKeys, ScaleKeys, false);
		}
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);

		Animation->CacheDerivedDataForCurrentPlatform();
		Animation->WaitOnExistingCompression();
		return Animation;
	}

	/** Whether the section's current channel proxy has a channel with the given metadata name. */
	bool HasChannelNamed(const UMovieSceneSection* Section, FName Name)
	{
		for (const FMovieSceneChannelEntry& Entry : Section->GetChannelProxy().GetAllEntries())
		{
			for (const FMovieSceneChannelMetaData& MetaData : Entry.GetMetaData())
			{
				if (MetaData.Name == Name)
				{
					return true;
				}
			}
		}
		return false;
	}

	/** A level sequence with a mixer track owned by a possessable binding; persistent when OwnerPackage is given. */
	struct FMixerFixture
	{
		explicit FMixerFixture(UPackage* OwnerPackage = nullptr)
		{
			const EObjectFlags Flags = OwnerPackage ? RF_Public | RF_Standalone | RF_Transactional : RF_Transactional;
			Sequence.Reset(NewObject<ULevelSequence>(OwnerPackage ? static_cast<UObject*>(OwnerPackage) : GetTransientPackage(),
				OwnerPackage ? FName("Sequence") : NAME_None, Flags));
			Sequence->Initialize();
			UMovieScene* MovieScene = Sequence->GetMovieScene();
			Binding = MovieScene->AddPossessable(TEXT("Animation mixer test object"), UObject::StaticClass());
			Track.Reset(NewObject<UMovieSceneAnimationMixerTrack>(MovieScene, NAME_None, RF_Transactional));
			bTrackOwned = MovieScene->AddGivenTrack(Track.Get(), Binding);
			Sequence->GetOutermost()->SetDirtyFlag(false);
		}

		~FMixerFixture()
		{
			if (Sequence && Sequence->HasAnyFlags(RF_Standalone))
			{
				Sequence->ClearFlags(RF_Public | RF_Standalone);
				Sequence->GetOutermost()->SetDirtyFlag(false);
			}
		}

		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneAnimationMixerTrack> Track;
		FGuid Binding;
		bool bTrackOwned = false;
	};

	/** Swaps GEditor's transaction buffer for a private one so a test can undo only its own steps. */
	struct FScopedTestTransactionBuffer
	{
		FScopedTestTransactionBuffer()
			: Buffer(NewObject<UTransBuffer>(GetTransientPackage()))
			, BufferGuard(GEditor->Trans, InitializeBuffer(Buffer.Get()))
		{
		}

		static UTransactor* InitializeBuffer(UTransBuffer* InBuffer)
		{
			InBuffer->Initialize(1024 * 1024);
			return InBuffer;
		}

		TStrongObjectPtr<UTransBuffer> Buffer;
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard;
	};

	/**
	 * Adds an animation through AddSkeletalAnimationSectionAsync and returns the section it added, or null with OutError
	 * set to the result's error. The track changes before the call returns, so the section can be checked straight away.
	 */
	UMovieSceneSkeletalAnimationSection* AddSkeletalAnimation(UMovieSceneAnimationMixerTrack* Track, int32 LayerIndex, int32 StartFrame,
		UAnimSequenceBase* Animation, FString& OutError)
	{
		const TArray<UMovieSceneSection*> Before = Track ? Track->GetAllSections() : TArray<UMovieSceneSection*>();
		OutError = UMovieSceneAnimMixerTrackExtensions::AddSkeletalAnimationSectionAsync(Track, LayerIndex, StartFrame, Animation)->Error;
		if (Track)
		{
			for (UMovieSceneSection* Section : Track->GetAllSections())
			{
				UMovieSceneSkeletalAnimationSection* AnimationSection = Cast<UMovieSceneSkeletalAnimationSection>(Section);
				if (AnimationSection && !Before.Contains(Section))
				{
					return AnimationSection;
				}
			}
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAnimMixerAddAnimationHardeningTest,
	"Sequencer.MovieSceneAnimMixerScripting.Hardening.AddAnimation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneAnimMixerAddAnimationHardeningTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieSceneAnimMixerScripting::HardeningTests;

	FMixerFixture Fixture;
	if (!TestTrue(TEXT("Mixer track belongs to binding"), Fixture.bTrackOwned))
	{
		return false;
	}
	UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
	TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(60));
	if (!TestNotNull(TEXT("The engine skeletal cube mesh loads and the fixture animation is authored"), Animation.Get()))
	{
		return false;
	}
	TestTrue(TEXT("The fixture animation has bone keys"), Animation->GetDataModel()->GetNumBoneTracks() > 0);
	TestTrue(TEXT("The fixture animation has root motion enabled"), Animation->HasRootMotion());
	if (!TestNotNull(TEXT("First layer"), UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get())))
	{
		return false;
	}

	UMovieSceneAnimationMixerTrack* Unowned = NewObject<UMovieSceneAnimationMixerTrack>(MovieScene, NAME_None, RF_Transactional);
	FString Error;
	TestNull(TEXT("A track without a binding is denied"), AddSkeletalAnimation(Unowned, 0, 0, Animation.Get(), Error));
	TestTrue(FString::Printf(TEXT("Unowned track: '%s'"), *Error), Error.Contains(TEXT("no object binding owns the animation mixer track")));

	UMovieSceneTrack* Child = Fixture.Track->AddChildTrack(Fixture.Binding, UMovieSceneFloatTrack::StaticClass(), 1);
	const int32 LayerCountBeforeAdditions = Fixture.Track->GetLayers().Num();
	if (TestNotNull(TEXT("Child track fixture"), Child))
	{
		TestNull(TEXT("A layer holding a child track is denied"), AddSkeletalAnimation(Fixture.Track.Get(), 1, 0, Animation.Get(), Error));
		TestTrue(FString::Printf(TEXT("Child-occupied layer: '%s'"), *Error), Error.Contains(TEXT("holds a child track")));
	}
	TestEqual(TEXT("Rejected additions add no sections"), Fixture.Track->GetAllSections().Num(), 0);
	if (Child)
	{
		TestTrue(TEXT("The child track stays on its layer"), Fixture.Track->GetLayer(1) && Fixture.Track->GetLayer(1)->GetChildTrack() == Child);
	}
	TestEqual(TEXT("Rejected additions add no layers"), Fixture.Track->GetLayers().Num(), LayerCountBeforeAdditions);

	const FFrameNumber StartFrame = FFrameRate::TransformTime(FFrameTime(15), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).FloorToFrame();
	UMovieSceneSkeletalAnimationSection* AnimationSection = AddSkeletalAnimation(Fixture.Track.Get(), 0, 15, Animation.Get(), Error);
	TestTrue(FString::Printf(TEXT("Accepted addition: '%s'"), *Error), Error.IsEmpty());
	if (TestNotNull(TEXT("An animation section is added"), AnimationSection))
	{
		TestTrue(TEXT("The section is on the track"), Fixture.Track->GetAllSections().Contains(AnimationSection));
		TestEqual(TEXT("The section is on layer 0"), AnimationSection->GetRowIndex(), 0);
		TestTrue(TEXT("The layer holds the section"), Fixture.Track->GetLayer(0)->GetSections().Contains(AnimationSection));
		TestTrue(TEXT("The section starts at the requested frame"), AnimationSection->GetInclusiveStartFrame() == StartFrame);
		TestTrue(TEXT("The section plays the requested animation"), AnimationSection->Params.Animation == Animation.Get());
		const FFrameTime AnimationLength = Animation->GetPlayLength() * MovieScene->GetTickResolution();
		const FFrameNumber ExpectedEnd = StartFrame + AnimationLength.FrameNumber.Value + static_cast<int32>(AnimationLength.GetSubFrame() + 0.5f) + 1;
		TestTrue(TEXT("The section spans the animation's length"), AnimationSection->GetExclusiveEndFrame() == ExpectedEnd);
		TestEqual(TEXT("Only the new section was added"), Fixture.Track->GetAllSections().Num(), 1);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAnimMixerTransientAnimationHardeningTest,
	"Sequencer.MovieSceneAnimMixerScripting.Hardening.AddAnimationTransientReference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneAnimMixerTransientAnimationHardeningTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieSceneAnimMixerScripting::HardeningTests;

	const FString PackagePath = FString::Printf(TEXT("/Game/Automation/AnimMixerHardening/%s"), *FGuid::NewGuid().ToString());
	TStrongObjectPtr<UPackage> SequencePackage(CreatePackage(*(PackagePath + TEXT("/Sequence"))));
	FMixerFixture Fixture(SequencePackage.Get());
	if (!TestTrue(TEXT("Mixer track belongs to binding"), Fixture.bTrackOwned))
	{
		return false;
	}
	SequencePackage->SetDirtyFlag(false);

	TStrongObjectPtr<UAnimSequence> TransientAnimation(MakeTimedAnimation(60));
	if (!TestNotNull(TEXT("The engine skeletal cube mesh loads and the fixture animation is authored"), TransientAnimation.Get()))
	{
		return false;
	}
	FString Error;
	UMovieSceneSection* Section = AddSkeletalAnimation(Fixture.Track.Get(), 0, 0, TransientAnimation.Get(), Error);
	TestTrue(FString::Printf(TEXT("Transient reference: '%s'"), *Error), Error.IsEmpty());
	if (!TestNotNull(TEXT("A persistent sequence accepts a transient animation"), Section))
	{
		return false;
	}
	TestEqual(TEXT("The new section is the only section"), Fixture.Track->GetAllSections().Num(), 1);
	TestEqual(TEXT("The section starts at the requested frame"), Section->GetInclusiveStartFrame(), FFrameNumber(0));
	const UMovieSceneSkeletalAnimationSection* AnimationSection = Cast<UMovieSceneSkeletalAnimationSection>(Section);
	TestTrue(TEXT("The section plays the transient animation"), AnimationSection && AnimationSection->Params.Animation == TransientAnimation.Get());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAnimMixerAddDecorationHardeningTest,
	"Sequencer.MovieSceneAnimMixerScripting.Hardening.AddDecoration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneAnimMixerAddDecorationHardeningTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieSceneAnimMixerScripting::HardeningTests;

	const TSubclassOf<UObject> SettingsClass = UMovieSceneRootMotionSettingsDecoration::StaticClass();

	TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(60));
	if (!TestNotNull(TEXT("The engine skeletal cube mesh loads and the fixture animation is authored"), Animation.Get()))
	{
		return false;
	}
	FMixerFixture Fixture;
	UMovieSceneSkeletalAnimationSection* Section = NewObject<UMovieSceneSkeletalAnimationSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
	Section->Params.Animation = Animation.Get();
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(Fixture.Sequence->GetMovieScene()->GetTickResolution().AsFrameNumber(Animation->GetPlayLength()).Value)));

	TestErrors(*this, TEXT("Null arguments"), CaptureErrors([this, Section, SettingsClass]()
	{
		TestNull(TEXT("A null container is denied"), UMovieSceneDecorationContainerExtensions::AddDecoration(nullptr, SettingsClass));
		TestNull(TEXT("A null class is denied"), UMovieSceneDecorationContainerExtensions::AddDecoration(Section, nullptr));
	}), { TEXT("null container"), TEXT("null class") });
	TestNull(TEXT("Denied calls add no decoration"), Section->FindDecoration(SettingsClass));

	// Building the proxy first means the call must invalidate it for the decoration's channels to appear.
	TestFalse(TEXT("The proxy has no decoration channels before the add"), HasChannelNamed(Section, TEXT("RootMotionSource")));
	TestNull(TEXT("The mixer track has no root motion target before the add"), Fixture.Track->FindDecoration(UMovieSceneRootMotionTargetDecoration::StaticClass()));

	FScopedTestTransactionBuffer TransactionBuffer;
	UObject* Added = nullptr;
	TestErrors(*this, TEXT("Add"), CaptureErrors([&Added, Section, SettingsClass]()
	{
		Added = UMovieSceneDecorationContainerExtensions::AddDecoration(Section, SettingsClass);
	}), {});
	if (!TestNotNull(TEXT("The decoration is added"), Added))
	{
		return false;
	}
	TestTrue(TEXT("The decoration is an instance of the requested class"), Added->IsA(SettingsClass));
	TestTrue(TEXT("The decoration is found on the section"), Section->FindDecoration(SettingsClass) == Added);
	TestTrue(TEXT("The decoration is owned by the section"), Added->GetTypedOuter<UMovieSceneSection>() == Section);
	TestTrue(TEXT("The section's channel proxy was rebuilt with the decoration's channels"), HasChannelNamed(Section, TEXT("RootMotionSource")));
	TestNotNull(TEXT("The mixer track gained the root motion target the decoration requires"),
		Fixture.Track->FindDecoration(UMovieSceneRootMotionTargetDecoration::StaticClass()));

	UObject* AddedAgain = nullptr;
	TestErrors(*this, TEXT("Add again"), CaptureErrors([Section, SettingsClass, &AddedAgain]()
	{
		AddedAgain = UMovieSceneDecorationContainerExtensions::AddDecoration(Section, SettingsClass);
	}), {});
	TestTrue(TEXT("Adding an existing decoration returns it"), AddedAgain == Added);
	TestEqual(TEXT("Adding an existing decoration opens no second transaction"), TransactionBuffer.Buffer->GetQueueLength(), 1);

	TestTrue(TEXT("The addition undoes as one step"), TransactionBuffer.Buffer->Undo());
	TestNull(TEXT("Undo removes the decoration"), Section->FindDecoration(SettingsClass));
	TestNull(TEXT("Undo also removes the root motion target the decoration added to the mixer track"),
		Fixture.Track->FindDecoration(UMovieSceneRootMotionTargetDecoration::StaticClass()));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAnimMixerAddDecorationNotifiesSequencerTest,
	"Sequencer.MovieSceneAnimMixerScripting.Hardening.AddDecorationNotifiesSequencer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneAnimMixerAddDecorationNotifiesSequencerTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieSceneAnimMixerScripting::HardeningTests;

	const FString PackagePath = FString::Printf(TEXT("/Game/Automation/AnimMixerHardening/%s"), *FGuid::NewGuid().ToString());
	TStrongObjectPtr<UPackage> SequencePackage(CreatePackage(*(PackagePath + TEXT("/Sequence"))));
	FMixerFixture Fixture(SequencePackage.Get());
	if (!TestTrue(TEXT("Mixer track belongs to binding"), Fixture.bTrackOwned))
	{
		return false;
	}
	TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(60));
	if (!TestNotNull(TEXT("The engine skeletal cube mesh loads and the fixture animation is authored"), Animation.Get()))
	{
		return false;
	}
	UMovieSceneSkeletalAnimationSection* Section = Cast<UMovieSceneSkeletalAnimationSection>(Fixture.Track->CreateNewSection());
	if (!TestNotNull(TEXT("Animation section"), Section))
	{
		return false;
	}
	Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), Fixture.Sequence->GetMovieScene()->GetTickResolution().AsFrameNumber(Animation->GetPlayLength())));
	Fixture.Track->AddSectionWithAutoRow(Section);
	// The mixer track gives an animation section with root motion its settings decoration when the section is added,
	// so the animation is assigned afterwards to leave the decoration for AddDecoration to create.
	Section->Params.Animation = Animation.Get();
	if (!TestNull(TEXT("The section starts without a settings decoration"), Section->FindDecoration(UMovieSceneRootMotionSettingsDecoration::StaticClass())))
	{
		return false;
	}
	SequencePackage->SetDirtyFlag(false);

	if (!TestTrue(TEXT("Sequence opens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
	};
	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	if (!TestTrue(TEXT("Sequencer is open on the sequence"), Sequencer.IsValid() && Sequencer->GetFocusedMovieSceneSequence() == Fixture.Sequence.Get()))
	{
		return false;
	}

	const TSubclassOf<UObject> SettingsClass = UMovieSceneRootMotionSettingsDecoration::StaticClass();
	TestFalse(TEXT("The proxy has no decoration channels before the add"), HasChannelNamed(Section, TEXT("RootMotionSource")));

	int32 StructureChanges = 0;
	const FDelegateHandle Handle = Sequencer->OnMovieSceneDataChanged().AddLambda([&StructureChanges](EMovieSceneDataChangeType ChangeType)
	{
		if (ChangeType == EMovieSceneDataChangeType::MovieSceneStructureItemsChanged)
		{
			++StructureChanges;
		}
	});
	UObject* Added = nullptr;
	TestErrors(*this, TEXT("Add"), CaptureErrors([&Added, Section, SettingsClass]()
	{
		Added = UMovieSceneDecorationContainerExtensions::AddDecoration(Section, SettingsClass);
	}), {});
	Sequencer->OnMovieSceneDataChanged().Remove(Handle);

	TestNotNull(TEXT("The decoration is added"), Added);
	TestTrue(TEXT("Sequencer is told the structure changed"), StructureChanges >= 1);
	TestTrue(TEXT("The section's channel proxy includes the decoration's channels"), HasChannelNamed(Section, TEXT("RootMotionSource")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAnimMixerRootMotionPairingHardeningTest,
	"Sequencer.MovieSceneAnimMixerScripting.Hardening.RootMotionSettingsPairing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneAnimMixerRootMotionPairingHardeningTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieSceneAnimMixerScripting::HardeningTests;

	TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(60));
	if (!TestNotNull(TEXT("The engine skeletal cube mesh loads and the fixture animation is authored"), Animation.Get()))
	{
		return false;
	}
	FMixerFixture Fixture;
	UMovieSceneSkeletalAnimationSection* SectionA = NewObject<UMovieSceneSkeletalAnimationSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
	UMovieSceneSkeletalAnimationSection* SectionB = NewObject<UMovieSceneSkeletalAnimationSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
	SectionA->Params.Animation = Animation.Get();
	SectionB->Params.Animation = Animation.Get();
	UMovieSceneRootMotionSettingsDecoration* SettingsB = NewObject<UMovieSceneRootMotionSettingsDecoration>(SectionB, NAME_None, RF_Transactional);
	SettingsB->RootOriginLocation = FVector(1.0, 2.0, 3.0);
	const EMovieSceneRootMotionTransformMode ModeBefore = SettingsB->GetRootTransformMode();
	const FMovieSceneBoneMatchData MatchDefaults;

	bool bSetBoneMatch = true;
	bool bClearBoneMatch = true;
	bool bRecenter = true;
	TestErrors(*this, TEXT("Mismatched pairs"), CaptureErrors([&]()
	{
		bSetBoneMatch = UMovieSceneRootMotionDecorationExtensions::SetBoneMatch(SettingsB, SectionA, TEXT("root"), nullptr,
			MatchDefaults.MatchTimeMode, true, true, true, false, false, false, MatchDefaults.RotationReference);
		bClearBoneMatch = UMovieSceneRootMotionDecorationExtensions::ClearBoneMatch(SettingsB, SectionA);
		bRecenter = UMovieSceneRootMotionDecorationExtensions::RecenterRootTransform(SettingsB, SectionA);
	}), {
		TEXT("SetBoneMatch: Settings must be the root motion settings decoration"),
		TEXT("ClearBoneMatch: Settings must be the root motion settings decoration"),
		TEXT("RecenterRootTransform: Settings must be the root motion settings decoration") });

	TestFalse(TEXT("SetBoneMatch rejects another section's settings"), bSetBoneMatch);
	TestFalse(TEXT("ClearBoneMatch rejects another section's settings"), bClearBoneMatch);
	TestFalse(TEXT("RecenterRootTransform rejects another section's settings"), bRecenter);
	TestTrue(TEXT("The other decoration keeps its mode"), SettingsB->GetRootTransformMode() == ModeBefore);
	TestEqual(TEXT("The other decoration keeps its origin"), SettingsB->RootOriginLocation, FVector(1.0, 2.0, 3.0));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAnimMixerChangeTransitionHardeningTest,
	"Sequencer.MovieSceneAnimMixerScripting.Hardening.ChangeTransitionTypeFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMovieSceneAnimMixerChangeTransitionHardeningTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieSceneAnimMixerScripting::HardeningTests;

	TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(60));
	if (!TestNotNull(TEXT("The engine skeletal cube mesh loads and the fixture animation is authored"), Animation.Get()))
	{
		return false;
	}

	TestTrue(TEXT("The clips carry real bone motion"), Animation->GetDataModel()->GetNumBoneTracks() > 0 && Animation->HasRootMotion());
	FMixerFixture Fixture;
	if (!TestTrue(TEXT("Mixer track belongs to binding"), Fixture.bTrackOwned)
		|| !TestNotNull(TEXT("First layer"), UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get())))
	{
		return false;
	}
	const int32 Length = Fixture.Sequence->GetMovieScene()->GetTickResolution().AsFrameNumber(Animation->GetPlayLength()).Value;
	UMovieSceneSection* From = Fixture.Track->AddNewAnimationOnRow(FFrameNumber(0), Animation.Get(), 0);
	UMovieSceneSection* To = Fixture.Track->AddNewAnimationOnRow(FFrameNumber(Length / 2), Animation.Get(), 0);
	if (!TestNotNull(TEXT("From section"), From) || !TestNotNull(TEXT("To section"), To))
	{
		return false;
	}

	UMovieSceneAnimTransitionSectionBase* Transition = Fixture.Track->CreateTransitionSectionOfType(From, To, UMovieSceneAnimCrossfadeTransitionSection::StaticClass());
	if (!TestNotNull(TEXT("Transition between overlapping sections"), Transition))
	{
		return false;
	}

	// A successful change replaces the transition with one of the new type between the same sections.
	UMovieSceneAnimTransitionSectionBase* Replacement = nullptr;
	TestErrors(*this, TEXT("Successful change"), CaptureErrors([&Replacement, Transition]()
	{
		Replacement = UMovieSceneAnimMixerTransitionExtensions::ChangeTransitionType(Transition, UMovieSceneAnimInertialDeadBlendTransitionSection::StaticClass());
	}), {});
	if (!TestNotNull(TEXT("The transition is replaced"), Replacement))
	{
		return false;
	}
	TestTrue(TEXT("The replacement has the new type"), Replacement->GetClass() == UMovieSceneAnimInertialDeadBlendTransitionSection::StaticClass());
	TestTrue(TEXT("The replacement links the same sections"), Replacement->FromSection == From && Replacement->ToSection == To);
	TestTrue(TEXT("The replacement is on the track"), Fixture.Track->GetAllSections().Contains(Replacement));
	TestFalse(TEXT("The old transition is gone"), Fixture.Track->GetAllSections().Contains(Transition));
	Transition = Replacement;

	// Moving the second section clear of the first leaves no overlap for a replacement transition.
	To->SetRange(TRange<FFrameNumber>(FFrameNumber(Length * 2), FFrameNumber(Length * 3)));

	UMovieSceneAnimTransitionSectionBase* Changed = nullptr;
	TestErrors(*this, TEXT("Failed change"), CaptureErrors([&Changed, Transition]()
	{
		Changed = UMovieSceneAnimMixerTransitionExtensions::ChangeTransitionType(Transition, UMovieSceneAnimCrossfadeTransitionSection::StaticClass());
	}), { TEXT("failed to create new transition") });
	TestNull(TEXT("The change fails"), Changed);
	TestTrue(TEXT("The original transition stays on the track"), Fixture.Track->GetAllSections().Contains(Transition));
	TestTrue(TEXT("The original transition keeps its type"), Transition->GetClass() == UMovieSceneAnimInertialDeadBlendTransitionSection::StaticClass());
	TestTrue(TEXT("The original transition still links the from section"), Transition->FromSection == From);
	TestTrue(TEXT("The original transition still links the to section"), Transition->ToSection == To);
	TestTrue(TEXT("The track still reports the transition for the from section"), Fixture.Track->FindTransitionsForSection(From).Contains(Transition));
	TestEqual(TEXT("No other transition was added"), Fixture.Track->GetAllSections().Num(), 3);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
