// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneSectionEasingExtensions.h"
#include "ExtensionLibraries/MovieSceneSectionExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "Channels/MovieSceneBoolChannel.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/EditorEngine.h"
#include "Editor/TransBuffer.h"
#include "IAssetTools.h"
#include "LevelSequence.h"
#include "Math/Range.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreMisc.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneSection.h"
#include "ScopedTransaction.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "Sections/MovieSceneCinematicShotSection.h"
#include "Sections/MovieSceneSubSection.h"
#include "Sections/MovieSceneSkeletalAnimationSection.h"
#include "SequencerScriptingAccess.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "Tracks/MovieSceneCinematicShotTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Tracks/MovieSceneSkeletalAnimationTrack.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::SequencerScripting::Tests
{
	/** A one-second transient animation on Skeleton that holds its Root bone at RootLocation. */
	UAnimSequence* MakeRootAnimation(USkeleton* Skeleton, const FVector& RootLocation)
	{
		UAnimSequence* Animation = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
		Animation->SetSkeleton(Skeleton);
		IAnimationDataController& Controller = Animation->GetController();
		Controller.OpenBracket(NSLOCTEXT("MovieSceneSectionExtensionsTests", "CreateAnimation", "Create animation"), /*bShouldTransact=*/false);
		Controller.InitializeModel();
		Controller.SetFrameRate(FFrameRate(30, 1), /*bShouldTransact=*/false);
		Controller.SetNumberOfFrames(FFrameNumber(30), /*bShouldTransact=*/false);
		Controller.AddBoneCurve(TEXT("Root"), /*bShouldTransact=*/false);
		TArray<FVector> Locations;
		Locations.Init(RootLocation, 31);
		TArray<FQuat> Rotations;
		Rotations.Init(FQuat::Identity, 31);
		TArray<FVector> Scales;
		Scales.Init(FVector::OneVector, 31);
		Controller.SetBoneTrackKeys(TEXT("Root"), Locations, Rotations, Scales, /*bShouldTransact=*/false);
		Controller.NotifyPopulated();
		Controller.CloseBracket(/*bShouldTransact=*/false);
		// Root motion matching samples compressed data, so it has to exist before the test matches.
		Animation->CacheDerivedDataForCurrentPlatform();
		Animation->WaitOnExistingCompression();
		return Animation;
	}

	/** Two back-to-back skeletal animation sections whose Root bones are 100 units apart in X. */
	struct FRootMotionMatchFixture
	{
		explicit FRootMotionMatchFixture(UMovieScene* MovieScene)
		{
			Skeleton.Reset(NewObject<USkeleton>(GetTransientPackage(), NAME_None, RF_Transient));
			{
				FReferenceSkeletonModifier SkeletonModifier(Skeleton.Get());
				SkeletonModifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
			}
			FirstAnimation.Reset(MakeRootAnimation(Skeleton.Get(), FVector(100.0, 0.0, 0.0)));
			SecondAnimation.Reset(MakeRootAnimation(Skeleton.Get(), FVector::ZeroVector));

			Track = MovieScene->AddTrack<UMovieSceneSkeletalAnimationTrack>();
			First = CastChecked<UMovieSceneSkeletalAnimationSection>(Track->CreateNewSection());
			Second = CastChecked<UMovieSceneSkeletalAnimationSection>(Track->CreateNewSection());
			First->Params.Animation = FirstAnimation.Get();
			Second->Params.Animation = SecondAnimation.Get();
			Track->AddSection(*First);
			Track->AddSection(*Second);
			UMovieSceneSectionExtensions::SetRange(First, 0, 24);
			UMovieSceneSectionExtensions::SetRange(Second, 24, 48);
		}

		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<UAnimSequence> FirstAnimation;
		TStrongObjectPtr<UAnimSequence> SecondAnimation;
		UMovieSceneSkeletalAnimationTrack* Track = nullptr;
		UMovieSceneSkeletalAnimationSection* First = nullptr;
		UMovieSceneSkeletalAnimationSection* Second = nullptr;
	};

	struct FSectionAssetFixture
	{
		FSectionAssetFixture()
			: AssetTools(FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get())
			, Owner(*FGuid::NewGuid().ToString())
			, FolderPath(FString::Printf(TEXT("/Game/Automation/SectionPermissions/%s"), *Owner.ToString()))
		{
			UPackage* Package = CreatePackage(*(FolderPath + TEXT("/Sequence")));
			Sequence.Reset(NewObject<ULevelSequence>(Package, "Sequence", RF_Public | RF_Standalone));
			Sequence->Initialize();
			Track.Reset(Sequence->GetMovieScene()->AddTrack<UMovieSceneBoolTrack>());
			if (Track)
			{
				Section.Reset(Track->CreateNewSection());
			}
			if (Section)
			{
				Track->AddSection(*Section.Get());
				UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
			}
		}

		~FSectionAssetFixture()
		{
			AssetTools.GetFolderPermissionList()->UnregisterOwner(Owner);
			AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(Owner);
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Sequence->GetOutermost()->SetDirtyFlag(false);
		}

		IAssetTools& AssetTools;
		FName Owner;
		FString FolderPath;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneBoolTrack> Track;
		TStrongObjectPtr<UMovieSceneSection> Section;
	};

	class FSelectiveAnimationReferenceFilter final : public IAssetReferenceFilter
	{
	public:
		explicit FSelectiveAnimationReferenceFilter(const FString& InDeniedPath)
			: DeniedPath(InDeniedPath)
		{
		}

		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			if (AssetData.GetSoftObjectPath().ToString() != DeniedPath)
			{
				return true;
			}
			if (OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = FText::FromString(TEXT("Rejected animation reference for section test"));
			}
			return false;
		}

	private:
		FString DeniedPath;
	};

	struct FScopedSelectiveAnimationReferences
	{
		FScopedSelectiveAnimationReferences(const UObject* InSourceSequence, const FString& InDeniedPath)
			: Original(GEditor->OnMakeAssetReferenceFilter())
			, SourcePath(InSourceSequence->GetPathName())
			, DeniedPath(InDeniedPath)
		{
			GEditor->OnMakeAssetReferenceFilter().BindLambda(
				[this](const FAssetReferenceFilterContext& Context) -> TSharedPtr<IAssetReferenceFilter>
				{
					for (const FAssetReferenceFilterReferencerInfo& Referencer : Context.GetReferencingAssets())
					{
						bSawSourceSequence |= Referencer.Data.GetSoftObjectPath().ToString() == SourcePath;
					}
					return MakeShared<FSelectiveAnimationReferenceFilter>(DeniedPath);
				});
		}

		~FScopedSelectiveAnimationReferences()
		{
			GEditor->OnMakeAssetReferenceFilter() = Original;
		}

		UEditorEngine::FOnMakeAssetReferenceFilter Original;
		FString SourcePath;
		FString DeniedPath;
		bool bSawSourceSequence = false;
	};
}

BEGIN_DEFINE_SPEC(FMovieSceneSectionExtensionsSpec, "AI.Sequencer.MovieSceneSectionExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<UMovieSceneBoolTrack> Track;
	TStrongObjectPtr<UMovieSceneSection> Section;
	UMovieScene::FIsTrackClassAllowedEvent PreviousClassFilter;
END_DEFINE_SPEC(FMovieSceneSectionExtensionsSpec)

void FMovieSceneSectionExtensionsSpec::Define()
{
	BeforeEach([this]()
	{
		// A project's track class filter must not make track creation fail underneath the specs or their asset fixture.
		PreviousClassFilter = UMovieScene::IsTrackClassAllowedEvent;
		UMovieScene::IsTrackClassAllowedEvent.BindLambda([](UClass*)
		{
			return true;
		});
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		MovieScene->SetDisplayRate(FFrameRate(24, 1));
		MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
		MovieScene->SetPlaybackRange(FFrameNumber(2000), 10000);
		Track.Reset(MovieScene->AddTrack<UMovieSceneBoolTrack>());
		if (TestNotNull(TEXT("Track"), Track.Get()))
		{
			Section.Reset(Track->CreateNewSection());
			if (TestNotNull(TEXT("Section"), Section.Get()))
			{
				Track->AddSection(*Section.Get());
			}
		}
	});

	AfterEach([this]()
	{
		Section.Reset();
		Track.Reset();
		Sequence.Reset();
		UMovieScene::IsTrackClassAllowedEvent = PreviousClassFilter;
	});

	It("exposes reviewed static section tools", [this]()
	{
		UClass* LibraryClass = UMovieSceneSectionExtensions::StaticClass();
		TestTrue(TEXT("Provider interface"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));
		const TArray<FString> ReadNames = { TEXT("GetChannelNames"), TEXT("GetChannelKeys"), TEXT("GetChannelKeysByIndex"), TEXT("EvaluateChannelKeys"),
			TEXT("GetStartFrame"), TEXT("GetEndFrame"), TEXT("HasStartFrame"), TEXT("HasEndFrame"),
			TEXT("GetPreRollFrames"), TEXT("GetPostRollFrames"), TEXT("GetBlendType"), TEXT("GetCompletionMode"), TEXT("GetSectionRowIndex"),
			TEXT("GetNumericChannels"), TEXT("GetKeys"), TEXT("GetKeyTime"), TEXT("GetFloatKeyValue"), TEXT("GetDoubleKeyValue"), TEXT("HasDefault"), TEXT("GetFloatDefault"), TEXT("GetDoubleDefault"),
			TEXT("IsDeactivated"), TEXT("GetShowCurve"),
			TEXT("GetSkeletalAnimationMatchSettings"), TEXT("GetTransformMask"), TEXT("GetOriginOverrideMask"), TEXT("GetThumbnailReferenceOffset"),
			TEXT("GetOverriddenChannelNames"), TEXT("GetChannelOverrideClasses"), TEXT("GetChannelOverrideClass"), TEXT("GetPerlinNoiseParams") };
		const TArray<FString> WriteNames = { TEXT("SetCameraCutBinding"), TEXT("RemoveChannelKeyAtFrame"), TEXT("SetRange"), TEXT("SetStartFrameBounded"), TEXT("SetEndFrameBounded"),
			TEXT("SetPreRollFrames"), TEXT("SetPostRollFrames"), TEXT("SetBlendType"), TEXT("SetCompletionMode"),
			TEXT("SetSectionRowIndex"), TEXT("SetSkeletalAnimation"),
			TEXT("AddFloatKey"), TEXT("AddDoubleKey"), TEXT("RemoveKey"), TEXT("SetKeyTime"), TEXT("SetFloatKeyValue"), TEXT("SetDoubleKeyValue"), TEXT("SetFloatDefault"), TEXT("SetDoubleDefault"), TEXT("RemoveDefault"), TEXT("AddBoolKey"), TEXT("AddIntegerKey"), TEXT("AddStringKey"), TEXT("SetShowCurve"),
			TEXT("MatchSkeletalAnimationSection"), TEXT("ClearSkeletalAnimationMatch"), TEXT("SetTransformMask"), TEXT("SetOriginOverrideMask"), TEXT("SetThumbnailReferenceOffset"),
			TEXT("AddChannelOverride"), TEXT("RemoveChannelOverride"), TEXT("SetPerlinNoiseParams"),
			TEXT("SplitSection"), TEXT("TrimSection") };
		const TArray<FString> PythonOnlyNames = { TEXT("SetCameraCutBinding"), TEXT("GetChannelNames"), TEXT("GetChannelKeys"), TEXT("GetChannelKeysByIndex"), TEXT("EvaluateChannelKeys"), TEXT("RemoveChannelKeyAtFrame"), TEXT("GetPreRollFrames"), TEXT("SetPreRollFrames"), TEXT("GetPostRollFrames"),
			TEXT("SetPostRollFrames"), TEXT("GetBlendType"), TEXT("SetBlendType"), TEXT("GetCompletionMode"), TEXT("SetCompletionMode"),
			TEXT("SetSectionRowIndex"), TEXT("GetSectionRowIndex"), TEXT("SetSkeletalAnimation"),
			TEXT("GetNumericChannels"), TEXT("AddFloatKey"), TEXT("AddDoubleKey"), TEXT("GetKeys"), TEXT("RemoveKey"), TEXT("GetKeyTime"), TEXT("SetKeyTime"), TEXT("GetFloatKeyValue"), TEXT("SetFloatKeyValue"), TEXT("GetDoubleKeyValue"), TEXT("SetDoubleKeyValue"), TEXT("HasDefault"), TEXT("GetFloatDefault"), TEXT("GetDoubleDefault"), TEXT("SetFloatDefault"), TEXT("SetDoubleDefault"), TEXT("RemoveDefault"), TEXT("AddBoolKey"), TEXT("AddIntegerKey"), TEXT("AddStringKey"), TEXT("GetShowCurve"), TEXT("SetShowCurve"),
			TEXT("GetSkeletalAnimationMatchSettings"), TEXT("MatchSkeletalAnimationSection"), TEXT("ClearSkeletalAnimationMatch"), TEXT("GetTransformMask"), TEXT("SetTransformMask"),
			TEXT("GetOriginOverrideMask"), TEXT("SetOriginOverrideMask"), TEXT("GetThumbnailReferenceOffset"), TEXT("SetThumbnailReferenceOffset"),
			TEXT("GetOverriddenChannelNames"), TEXT("GetChannelOverrideClasses"), TEXT("GetChannelOverrideClass"), TEXT("AddChannelOverride"), TEXT("RemoveChannelOverride"), TEXT("GetPerlinNoiseParams"), TEXT("SetPerlinNoiseParams"),
			TEXT("SplitSection"), TEXT("TrimSection") };
		int32 ToolCount = 0;
		for (TFieldIterator<UFunction> Function(LibraryClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			if (Function->HasMetaData("AICallable"))
			{
				++ToolCount;
				const bool bRead = ReadNames.Contains(Function->GetName());
				const bool bPythonOnly = PythonOnlyNames.Contains(Function->GetName());
				TestTrue(TEXT("Approved section method"), bRead || WriteNames.Contains(Function->GetName()));
				TestTrue(TEXT("Static"), Function->HasAnyFunctionFlags(FUNC_Static));
				TestEqual(TEXT("Blueprint callable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable), !bPythonOnly);
				TestTrue(TEXT("Python exposure"), Function->HasMetaData(bPythonOnly ? "PythonCallable" : "ScriptMethod"));
				TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"), bRead ? FString(TEXT("Read")) : FString(TEXT("Write")));
			}
		}
		TestEqual(TEXT("Tool count"), ToolCount, ReadNames.Num() + WriteNames.Num());
	});

	It("reports a section as deactivated through its own flag, its row or its track", [this]()
	{
		TestFalse(TEXT("Active"), UMovieSceneSectionExtensions::IsDeactivated(Section.Get()));

		Section->SetIsActive(false);
		TestTrue(TEXT("Own flag"), UMovieSceneSectionExtensions::IsDeactivated(Section.Get()));
		Section->SetIsActive(true);

		Track->SetRowEvalDisabled(true, Section->GetRowIndex());
		TestTrue(TEXT("Row"), UMovieSceneSectionExtensions::IsDeactivated(Section.Get()));
		Track->SetRowEvalDisabled(false, Section->GetRowIndex());

		Track->SetEvalDisabled(true);
		TestTrue(TEXT("Track"), UMovieSceneSectionExtensions::IsDeactivated(Section.Get()));
	});

	It("converts display frames to tick bounds and permits an empty range", [this]()
	{
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 21);
		TestEqual(TEXT("Tick start"), Section->GetRange().GetLowerBoundValue().Value, 10000);
		TestEqual(TEXT("Tick end"), Section->GetRange().GetUpperBoundValue().Value, 21000);
		TestTrue(TEXT("Start inclusive"), Section->GetRange().GetLowerBound().IsInclusive());
		TestTrue(TEXT("End exclusive"), Section->GetRange().GetUpperBound().IsExclusive());
		TestEqual(TEXT("Display start"), UMovieSceneSectionExtensions::GetStartFrame(Section.Get()), 10);
		TestEqual(TEXT("Display end"), UMovieSceneSectionExtensions::GetEndFrame(Section.Get()), 21);
		Section->SetRange(TRange<FFrameNumber>(FFrameNumber(10500), FFrameNumber(21999)));
		TestEqual(TEXT("Floor converted start"), UMovieSceneSectionExtensions::GetStartFrame(Section.Get()), 10);
		TestEqual(TEXT("Floor converted end"), UMovieSceneSectionExtensions::GetEndFrame(Section.Get()), 21);
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 8, 8);
		TestEqual(TEXT("Empty start"), Section->GetRange().GetLowerBoundValue().Value, 8000);
		TestEqual(TEXT("Empty end"), Section->GetRange().GetUpperBoundValue().Value, 8000);
	});

	It("rejects an inverted range without changing the section", [this]()
	{
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
		const TRange<FFrameNumber> OriginalRange = Section->GetRange();
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneSectionExtensions::SetRange(Section.Get(), 20, 10);
		});
		TestTrue(TEXT("One range error"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Invalid range specified")));
		TestTrue(TEXT("Range retained"), Section->GetRange() == OriginalRange);
	});

	It("rejects a range whose frames overflow the tick resolution", [this]()
	{
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
		const TRange<FFrameNumber> OriginalRange = Section->GetRange();
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneSectionExtensions::SetRange(Section.Get(), 0, 2000000000);
			UMovieSceneSectionExtensions::SetRange(Section.Get(), -2000000000, 0);
			TestNull(TEXT("Overflowing split"), UMovieSceneSectionExtensions::SplitSection(Section.Get(), 2000000000));
			UMovieSceneSectionExtensions::TrimSection(Section.Get(), 2000000000, false);
		});
		TestEqual(TEXT("One error per overflowing frame"), Errors.Num(), 4);
		TestTrue(TEXT("Overflow diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("The frame range is too large for the sequence tick resolution")));
		TestTrue(TEXT("Range unchanged"), Section->GetRange() == OriginalRange);
	});

	It("splits a section at a display frame and keeps every key in both parts", [this]()
	{
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
		UMovieSceneSectionExtensions::AddBoolKey(Section.Get(), NAME_None, 12, true);
		UMovieSceneSectionExtensions::AddBoolKey(Section.Get(), NAME_None, 18, false);
		UMovieSceneSection* const Tail = UMovieSceneSectionExtensions::SplitSection(Section.Get(), 15);
		if (!TestNotNull(TEXT("Tail"), Tail))
		{
			return;
		}

		TestEqual(TEXT("Head start"), UMovieSceneSectionExtensions::GetStartFrame(Section.Get()), 10);
		TestEqual(TEXT("Head end"), UMovieSceneSectionExtensions::GetEndFrame(Section.Get()), 15);
		TestEqual(TEXT("Tail start"), UMovieSceneSectionExtensions::GetStartFrame(Tail), 15);
		TestEqual(TEXT("Tail end"), UMovieSceneSectionExtensions::GetEndFrame(Tail), 20);
		TestEqual(TEXT("Tail row"), Tail->GetRowIndex(), Section->GetRowIndex());
		TestEqual(TEXT("Two sections"), Track->GetAllSections().Num(), 2);
		TestTrue(TEXT("Tail on track"), Track->GetAllSections().Contains(Tail));
		TestEqual(TEXT("Head keys"), CastChecked<UMovieSceneBoolSection>(Section.Get())->GetChannel().GetNumKeys(), 2);
		TestEqual(TEXT("Tail keys"), CastChecked<UMovieSceneBoolSection>(Tail)->GetChannel().GetNumKeys(), 2);
	});

	It("keys each part at the split frame and drops the keys beyond it when a split deletes keys", [this]()
	{
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
		UMovieSceneSectionExtensions::AddBoolKey(Section.Get(), NAME_None, 12, true);
		UMovieSceneSectionExtensions::AddBoolKey(Section.Get(), NAME_None, 18, false);
		UMovieSceneSection* const Tail = UMovieSceneSectionExtensions::SplitSection(Section.Get(), 15, true);
		if (!TestNotNull(TEXT("Tail"), Tail))
		{
			return;
		}

		const FMovieSceneBoolChannel& HeadChannel = CastChecked<UMovieSceneBoolSection>(Section.Get())->GetChannel();
		const FMovieSceneBoolChannel& TailChannel = CastChecked<UMovieSceneBoolSection>(Tail)->GetChannel();
		const int32 HeadKeys = HeadChannel.GetNumKeys();
		const int32 TailKeys = TailChannel.GetNumKeys();
		TestEqual(TEXT("Head keys"), HeadKeys, 2);
		TestEqual(TEXT("Tail keys"), TailKeys, 2);
		if (HeadKeys == 2 && TailKeys == 2)
		{
			TestEqual(TEXT("Head first key tick"), HeadChannel.GetTimes()[0].Value, 12000);
			TestEqual(TEXT("Head split key tick"), HeadChannel.GetTimes()[1].Value, 15000);
			TestEqual(TEXT("Tail split key tick"), TailChannel.GetTimes()[0].Value, 15000);
			TestEqual(TEXT("Tail last key tick"), TailChannel.GetTimes()[1].Value, 18000);
		}
	});

	It("trims either edge of a section and replaces the keys beyond the cut when asked", [this]()
	{
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
		UMovieSceneSectionExtensions::AddBoolKey(Section.Get(), NAME_None, 12, true);
		UMovieSceneSectionExtensions::AddBoolKey(Section.Get(), NAME_None, 18, false);
		const FMovieSceneBoolChannel& Channel = CastChecked<UMovieSceneBoolSection>(Section.Get())->GetChannel();
		UMovieSceneSectionExtensions::TrimSection(Section.Get(), 14, true);
		TestEqual(TEXT("Trimmed start"), UMovieSceneSectionExtensions::GetStartFrame(Section.Get()), 14);
		TestEqual(TEXT("End kept"), UMovieSceneSectionExtensions::GetEndFrame(Section.Get()), 20);
		TestEqual(TEXT("Keys kept"), Channel.GetNumKeys(), 2);
		UMovieSceneSectionExtensions::TrimSection(Section.Get(), 17, false, true);
		TestEqual(TEXT("Start kept"), UMovieSceneSectionExtensions::GetStartFrame(Section.Get()), 14);
		TestEqual(TEXT("Trimmed end"), UMovieSceneSectionExtensions::GetEndFrame(Section.Get()), 17);
		const int32 TrimmedKeys = Channel.GetNumKeys();
		TestEqual(TEXT("Key after the end replaced by one at the end"), TrimmedKeys, 2);
		if (TrimmedKeys == 2)
		{
			TestEqual(TEXT("End key tick"), Channel.GetTimes()[1].Value, 17000);
		}

		TestEqual(TEXT("Single section"), Track->GetAllSections().Num(), 1);
	});

	It("splits a skeletal animation section and offsets the new part into its animation", [this]()
	{
		UE::SequencerScripting::Tests::FRootMotionMatchFixture Fixture(Sequence->GetMovieScene());
		UMovieSceneSkeletalAnimationSection* const Tail = Cast<UMovieSceneSkeletalAnimationSection>(UMovieSceneSectionExtensions::SplitSection(Fixture.First, 12));
		if (!TestNotNull(TEXT("Tail"), Tail))
		{
			return;
		}

		TestEqual(TEXT("Head end"), UMovieSceneSectionExtensions::GetEndFrame(Fixture.First), 12);
		TestEqual(TEXT("Tail start"), UMovieSceneSectionExtensions::GetStartFrame(Tail), 12);
		TestEqual(TEXT("Head offset"), Fixture.First->Params.FirstLoopStartFrameOffset.Value, 0);
		TestEqual(TEXT("Tail offset"), Tail->Params.FirstLoopStartFrameOffset.Value, 12000);
		TestEqual(TEXT("Three sections"), Fixture.Track->GetAllSections().Num(), 3);
	});

	It("rejects a split or trim at a frame outside the section without changing it", [this]()
	{
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
		const TRange<FFrameNumber> OriginalRange = Section->GetRange();
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			TestNull(TEXT("Split at start"), UMovieSceneSectionExtensions::SplitSection(Section.Get(), 10));
			TestNull(TEXT("Split at end"), UMovieSceneSectionExtensions::SplitSection(Section.Get(), 20));
			TestNull(TEXT("Split past end"), UMovieSceneSectionExtensions::SplitSection(Section.Get(), 25));
			UMovieSceneSectionExtensions::TrimSection(Section.Get(), 20, false);
			UMovieSceneSectionExtensions::TrimSection(Section.Get(), 10, false);
			UMovieSceneSectionExtensions::TrimSection(Section.Get(), 5, true);
		});
		TestEqual(TEXT("One error per rejected call"), Errors.Num(), 6);
		TestTrue(TEXT("Range diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("the section's range")));
		TestTrue(TEXT("Range unchanged"), Section->GetRange() == OriginalRange);
		TestEqual(TEXT("Single section"), Track->GetAllSections().Num(), 1);
	});

	It("rejects a split or trim of a section open on either side before the skeletal offset is computed", [this]()
	{
		UE::SequencerScripting::Tests::FRootMotionMatchFixture Fixture(Sequence->GetMovieScene());
		UMovieSceneSectionExtensions::SetStartFrameBounded(Fixture.First, false);
		UMovieSceneSectionExtensions::SetEndFrameBounded(Fixture.Second, false);
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &Fixture]()
		{
			TestNull(TEXT("Open start split"), UMovieSceneSectionExtensions::SplitSection(Fixture.First, 12));
			UMovieSceneSectionExtensions::TrimSection(Fixture.First, 12, true);
			TestNull(TEXT("Open end split"), UMovieSceneSectionExtensions::SplitSection(Fixture.Second, 36));
			UMovieSceneSectionExtensions::TrimSection(Fixture.Second, 36, false);
		});
		TestEqual(TEXT("One error per open section call"), Errors.Num(), 4);
		TestTrue(TEXT("Bound diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("The section must have a start and end frame")));
		TestFalse(TEXT("Start still open"), Fixture.First->HasStartFrame());
		TestFalse(TEXT("End still open"), Fixture.Second->HasEndFrame());
		TestEqual(TEXT("Two sections"), Fixture.Track->GetAllSections().Num(), 2);
	});

	It("rejects a split at an inclusive end frame", [this]()
	{
		Section->SetRange(TRange<FFrameNumber>::Inclusive(FFrameNumber(10000), FFrameNumber(20000)));
		const TRange<FFrameNumber> OriginalRange = Section->GetRange();
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			TestNull(TEXT("Split at inclusive end"), UMovieSceneSectionExtensions::SplitSection(Section.Get(), 20));
		});
		TestTrue(TEXT("Range diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("does not lie strictly inside the section's range")));
		TestTrue(TEXT("Range unchanged"), Section->GetRange() == OriginalRange);
		TestEqual(TEXT("Single section"), Track->GetAllSections().Num(), 1);
	});

	It("rejects a split or end trim at the first frame after an exclusive start", [this]()
	{
		// The bound sits one tick before frame 10, so frame 10 is the first tick the section includes
		Section->SetRange(TRange<FFrameNumber>(TRangeBound<FFrameNumber>::Exclusive(FFrameNumber(9999)), TRangeBound<FFrameNumber>::Exclusive(FFrameNumber(20000))));
		const TRange<FFrameNumber> OriginalRange = Section->GetRange();
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			TestNull(TEXT("Split at first frame"), UMovieSceneSectionExtensions::SplitSection(Section.Get(), 10));
			UMovieSceneSectionExtensions::TrimSection(Section.Get(), 10, false);
		});
		TestEqual(TEXT("One error per rejected call"), Errors.Num(), 2);
		TestTrue(TEXT("Range diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("the section's range")));
		TestTrue(TEXT("Range unchanged"), Section->GetRange() == OriginalRange);
		TestEqual(TEXT("Single section"), Track->GetAllSections().Num(), 1);
	});

	It("raises for split and trim on null and orphan sections", [this]()
	{
		const TStrongObjectPtr<UMovieSceneBoolSection> Orphan(NewObject<UMovieSceneBoolSection>(GetTransientPackage()));
		Orphan->SetRange(TRange<FFrameNumber>(FFrameNumber(1000), FFrameNumber(3000)));
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Orphan]()
		{
			UMovieSceneSectionExtensions::SplitSection(nullptr, 2);
			UMovieSceneSectionExtensions::TrimSection(nullptr, 2, true);
			UMovieSceneSectionExtensions::SplitSection(Orphan.Get(), 2);
			UMovieSceneSectionExtensions::TrimSection(Orphan.Get(), 2, true);
		});
		TestEqual(TEXT("One error per invalid call"), Errors.Num(), 4);
		for (int32 Index = 0; Index < Errors.Num(); ++Index)
		{
			TestTrue(TEXT("Null or orphan diagnostic"), Errors[Index].Contains(Index < 2
				? TEXT("on a null section")
				: TEXT("Section does not belong to a movie scene")));
		}
	});

	It("raises when the section's owner cannot hold the new section", [this]()
	{
		// A section outered to the movie scene itself passes the access and orphan checks but has no track or section provider to receive the second half
		const TStrongObjectPtr<UMovieSceneBoolSection> Unowned(NewObject<UMovieSceneBoolSection>(Sequence->GetMovieScene()));
		Unowned->SetRange(TRange<FFrameNumber>(FFrameNumber(10000), FFrameNumber(20000)));
		const TRange<FFrameNumber> OriginalRange = Unowned->GetRange();
		const bool bWasDirty = Unowned->GetOutermost()->IsDirty();
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &Unowned]()
		{
			TestNull(TEXT("No split section"), UMovieSceneSectionExtensions::SplitSection(Unowned.Get(), 15));
		});
		TestTrue(TEXT("Owner diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("The section's owner cannot hold the new section")));
		TestTrue(TEXT("Range unchanged"), Unowned->GetRange() == OriginalRange);
		TestEqual(TEXT("Rejected split leaves the package as it was"), Unowned->GetOutermost()->IsDirty(), bWasDirty);
	});

	It("returns false without an error when no key is at the requested frame", [this]()
	{
		const TArray<FString> Names = UMovieSceneSectionExtensions::GetChannelNames(Section.Get());
		if (!TestEqual(TEXT("One bool channel"), Names.Num(), 1))
		{
			return;
		}
		bool bRemoved = true;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &Names, &bRemoved]()
		{
			bRemoved = UMovieSceneSectionExtensions::RemoveChannelKeyAtFrame(Section.Get(), FName(*Names[0]), 5);
		});
		TestFalse(TEXT("Missing key is not removed"), bRemoved);
		TestEqual(TEXT("Missing key raises nothing"), Errors.Num(), 0);
	});

	It("returns false when key removal is rejected by a locked section", [this]()
	{
		const TArray<FString> Names = UMovieSceneSectionExtensions::GetChannelNames(Section.Get());
		if (!TestEqual(TEXT("One bool channel"), Names.Num(), 1))
		{
			return;
		}
		CastChecked<UMovieSceneBoolSection>(Section.Get())->GetChannel().GetData().AddKey(FFrameNumber(5000), true);
		Section->SetIsLocked(true);
		bool bRemoved = true;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &Names, &bRemoved]()
		{
			bRemoved = UMovieSceneSectionExtensions::RemoveChannelKeyAtFrame(Section.Get(), FName(*Names[0]), 5);
		});
		Section->SetIsLocked(false);
		TestFalse(TEXT("Locked key is not removed"), bRemoved);
		TestTrue(TEXT("Locked section diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("The owning section is locked and read-only")));
		TestEqual(TEXT("Key retained"), CastChecked<UMovieSceneBoolSection>(Section.Get())->GetChannel().GetNumKeys(), 1);
	});

	It("raises when a camera binding cannot be resolved for the destination sequence", [this]()
	{
		TStrongObjectPtr<ULevelSequence> Source(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Source->Initialize();
		const FGuid CameraGuid = Source->GetMovieScene()->AddPossessable(TEXT("Camera"), UObject::StaticClass());
		const FMovieSceneBindingProxy CameraBinding(CameraGuid, Source.Get());
		UMovieSceneCameraCutTrack* CutTrack = Cast<UMovieSceneCameraCutTrack>(Sequence->GetMovieScene()->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass()));
		if (!TestNotNull(TEXT("Camera cut track"), CutTrack))
		{
			return;
		}
		UMovieSceneCameraCutSection* CutSection = Cast<UMovieSceneCameraCutSection>(CutTrack->CreateNewSection());
		if (!TestNotNull(TEXT("Camera cut section"), CutSection))
		{
			return;
		}
		CutTrack->AddSection(*CutSection);
		const FMovieSceneObjectBindingID OriginalBinding = CutSection->GetCameraBindingID();
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, CutSection, &CameraBinding]()
		{
			UMovieSceneSectionExtensions::SetCameraCutBinding(CutSection, CameraBinding, Sequence.Get());
		});
		TestEqual(TEXT("One resolution error"), Errors.Num(), 1);
		TestTrue(TEXT("Hierarchy diagnostic"), UE::SequencerScripting::Tests::HasError(Errors, TEXT("Root Sequence")));
		TestTrue(TEXT("Camera binding unchanged"), CutSection->GetCameraBindingID() == OriginalBinding);
	});

	It("opens bounds and restores playback bounds", [this]()
	{
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
		UMovieSceneSectionExtensions::SetStartFrameBounded(Section.Get(), false);
		UMovieSceneSectionExtensions::SetEndFrameBounded(Section.Get(), false);
		TestFalse(TEXT("Start open"), UMovieSceneSectionExtensions::HasStartFrame(Section.Get()));
		TestFalse(TEXT("End open"), UMovieSceneSectionExtensions::HasEndFrame(Section.Get()));
		{
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
			{
				TestEqual(TEXT("Open start default"), UMovieSceneSectionExtensions::GetStartFrame(Section.Get()), -1);
				TestEqual(TEXT("Open end default"), UMovieSceneSectionExtensions::GetEndFrame(Section.Get()), -1);
			});
			TestEqual(TEXT("Two open-bound errors"), Errors.Num(), 2);
			if (Errors.Num() == 2)
			{
				TestTrue(TEXT("Open start diagnostic"), Errors[0].Contains(TEXT("Section does not have a start frame")));
				TestTrue(TEXT("Open end diagnostic"), Errors[1].Contains(TEXT("Section does not have an end frame")));
			}
		}
		UMovieSceneSectionExtensions::SetStartFrameBounded(Section.Get(), true);
		UMovieSceneSectionExtensions::SetEndFrameBounded(Section.Get(), true);
		TestTrue(TEXT("Start bounded"), UMovieSceneSectionExtensions::HasStartFrame(Section.Get()));
		TestTrue(TEXT("End bounded"), UMovieSceneSectionExtensions::HasEndFrame(Section.Get()));
		TestEqual(TEXT("Playback start restored"), Section->GetRange().GetLowerBoundValue().Value, 2000);
		TestEqual(TEXT("Playback end restored"), Section->GetRange().GetUpperBoundValue().Value, 12000);
		TestTrue(TEXT("Start inclusive"), Section->GetRange().GetLowerBound().IsInclusive());
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 6, 7);
		UMovieSceneSectionExtensions::SetStartFrameBounded(Section.Get(), true);
		UMovieSceneSectionExtensions::SetEndFrameBounded(Section.Get(), true);
		TestEqual(TEXT("Bounded start resets again"), Section->GetRange().GetLowerBoundValue().Value, 2000);
		TestEqual(TEXT("Bounded end resets again"), Section->GetRange().GetUpperBoundValue().Value, 12000);
	});

	It("returns safe results and diagnostics for null and orphan sections", [this]()
	{
		const TStrongObjectPtr<UMovieSceneBoolSection> Orphan(NewObject<UMovieSceneBoolSection>(GetTransientPackage()));
		Orphan->SetRange(TRange<FFrameNumber>(FFrameNumber(1), FFrameNumber(2)));
		const TRange<FFrameNumber> OriginalRange = Orphan->GetRange();
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &Orphan]()
		{
			TestFalse(TEXT("Null has start"), UMovieSceneSectionExtensions::HasStartFrame(nullptr));
			TestFalse(TEXT("Null has end"), UMovieSceneSectionExtensions::HasEndFrame(nullptr));
			TestEqual(TEXT("Null get start"), UMovieSceneSectionExtensions::GetStartFrame(nullptr), -1);
			TestEqual(TEXT("Null get end"), UMovieSceneSectionExtensions::GetEndFrame(nullptr), -1);
			UMovieSceneSectionExtensions::SetRange(nullptr, 1, 2);
			UMovieSceneSectionExtensions::SetStartFrameBounded(nullptr, true);
			UMovieSceneSectionExtensions::SetEndFrameBounded(nullptr, true);
			TestTrue(TEXT("Standalone section has start"), UMovieSceneSectionExtensions::HasStartFrame(Orphan.Get()));
			TestTrue(TEXT("Standalone section has end"), UMovieSceneSectionExtensions::HasEndFrame(Orphan.Get()));
			TestEqual(TEXT("Orphan get start"), UMovieSceneSectionExtensions::GetStartFrame(Orphan.Get()), -1);
			TestEqual(TEXT("Orphan get end"), UMovieSceneSectionExtensions::GetEndFrame(Orphan.Get()), -1);
			UMovieSceneSectionExtensions::SetRange(Orphan.Get(), 1, 2);
			UMovieSceneSectionExtensions::SetStartFrameBounded(Orphan.Get(), true);
			UMovieSceneSectionExtensions::SetEndFrameBounded(Orphan.Get(), true);
		});
		TestEqual(TEXT("One error per invalid call"), Errors.Num(), 12);
		for (int32 Index = 0; Index < Errors.Num(); ++Index)
		{
			TestTrue(TEXT("Null or orphan diagnostic"), Errors[Index].Contains(Index < 7
				? TEXT("on a null section")
				: TEXT("Section does not belong to a movie scene")));
		}
		TestTrue(TEXT("Orphan unchanged"), Orphan->GetRange() == OriginalRange);
	});

	for (bool bLockSection : { true, false })
	{
		It(bLockSection ? TEXT("rejects range edits on locked sections") : TEXT("rejects range edits on read-only scenes"), [this, bLockSection]()
		{
			UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
			const TRange<FFrameNumber> OriginalRange = Section->GetRange();
			if (bLockSection)
			{
				Section->SetIsLocked(true);
			}
			else
			{
				Sequence->GetMovieScene()->SetReadOnly(true);
			}
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
			{
				UMovieSceneSectionExtensions::SetRange(Section.Get(), 30, 40);
				UMovieSceneSectionExtensions::SetStartFrameBounded(Section.Get(), false);
				UMovieSceneSectionExtensions::SetEndFrameBounded(Section.Get(), false);
				UMovieSceneSectionExtensions::SplitSection(Section.Get(), 15);
				UMovieSceneSectionExtensions::TrimSection(Section.Get(), 15, true);
			});
			TestEqual(TEXT("Five read-only errors"), Errors.Num(), 5);
			TestTrue(TEXT("Read-only diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, bLockSection
				? TEXT("The owning section is locked and read-only")
				: TEXT("The owning movie scene is read-only")));
			TestTrue(TEXT("Range unchanged"), Section->GetRange() == OriginalRange);
			TestEqual(TEXT("Single section"), Track->GetAllSections().Num(), 1);
		});
	}

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("denies reads and writes on hidden assets") : TEXT("allows reads but denies writes on read-only assets"), [this, bHidden]()
		{
			UE::SequencerScripting::Tests::FSectionAssetFixture Asset;
			const TRange<FFrameNumber> OriginalRange = Asset.Section->GetRange();
			Asset.Sequence->GetOutermost()->SetDirtyFlag(false);
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? Asset.AssetTools.GetFolderPermissionList()
				: Asset.AssetTools.GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Asset.Owner, Asset.FolderPath);
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &Asset, bHidden]()
			{
				TestEqual(TEXT("Read start"), UMovieSceneSectionExtensions::GetStartFrame(Asset.Section.Get()), bHidden ? -1 : 10);
				TestEqual(TEXT("Read end"), UMovieSceneSectionExtensions::GetEndFrame(Asset.Section.Get()), bHidden ? -1 : 20);
				TestEqual(TEXT("Has start"), UMovieSceneSectionExtensions::HasStartFrame(Asset.Section.Get()), !bHidden);
				TestEqual(TEXT("Has end"), UMovieSceneSectionExtensions::HasEndFrame(Asset.Section.Get()), !bHidden);
				UMovieSceneSectionExtensions::SetRange(Asset.Section.Get(), 30, 40);
				UMovieSceneSectionExtensions::SetStartFrameBounded(Asset.Section.Get(), false);
				UMovieSceneSectionExtensions::SetEndFrameBounded(Asset.Section.Get(), false);
				UMovieSceneSectionExtensions::SplitSection(Asset.Section.Get(), 15);
				UMovieSceneSectionExtensions::TrimSection(Asset.Section.Get(), 15, true);
			});
			TestEqual(TEXT("Permission errors"), Errors.Num(), bHidden ? 9 : 5);
			TestTrue(TEXT("Permission diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, bHidden
				? TEXT("The owning asset is not visible in this editor")
				: TEXT("The owning asset is read-only in this editor")));
			TestTrue(TEXT("Range unchanged"), Asset.Section->GetRange() == OriginalRange);
			TestEqual(TEXT("Single section"), Asset.Track->GetAllSections().Num(), 1);
			TestFalse(TEXT("Package stays clean"), Asset.Sequence->GetOutermost()->IsDirty());
		});
	}

	It("allows a skeletal animation reference and rejects a filtered one without mutation", [this]()
	{
		UE::SequencerScripting::Tests::FSectionAssetFixture Asset;
		UMovieSceneSkeletalAnimationTrack* SkeletalTrack = Asset.Sequence->GetMovieScene()->AddTrack<UMovieSceneSkeletalAnimationTrack>();
		UMovieSceneSkeletalAnimationSection* SkeletalSection = CastChecked<UMovieSceneSkeletalAnimationSection>(SkeletalTrack->CreateNewSection());
		SkeletalTrack->AddSection(*SkeletalSection);

		UPackage* AllowedPackage = CreatePackage(*(Asset.FolderPath + TEXT("/AllowedAnim")));
		UPackage* DeniedPackage = CreatePackage(*(Asset.FolderPath + TEXT("/DeniedAnim")));
		const TStrongObjectPtr<UAnimSequence> Allowed(NewObject<UAnimSequence>(AllowedPackage, TEXT("AllowedAnim"), RF_Public | RF_Standalone));
		const TStrongObjectPtr<UAnimSequence> Denied(NewObject<UAnimSequence>(DeniedPackage, TEXT("DeniedAnim"), RF_Public | RF_Standalone));
		{
			UE::SequencerScripting::Tests::FScopedSelectiveAnimationReferences Filter(Asset.Sequence.Get(), Denied->GetPathName());
			UMovieSceneSectionExtensions::SetSkeletalAnimation(SkeletalSection, Allowed->GetPathName());
			TestEqual(TEXT("Allowed animation assigned"), SkeletalSection->Params.Animation.Get(), static_cast<UAnimSequenceBase*>(Allowed.Get()));
			Asset.Sequence->GetOutermost()->SetDirtyFlag(false);
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([SkeletalSection, &Denied]()
			{
				UMovieSceneSectionExtensions::SetSkeletalAnimation(SkeletalSection, Denied->GetPathName());
			});
			TestTrue(TEXT("Reference policy diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Rejected animation reference")));
			TestEqual(TEXT("Original animation retained"), SkeletalSection->Params.Animation.Get(), static_cast<UAnimSequenceBase*>(Allowed.Get()));
			TestFalse(TEXT("Denied reference did not dirty sequence"), Asset.Sequence->GetOutermost()->IsDirty());
			TestTrue(TEXT("Reference filter received source sequence"), Filter.bSawSourceSequence);
		}
		Allowed->ClearFlags(RF_Public | RF_Standalone);
		Denied->ClearFlags(RF_Public | RF_Standalone);
		AllowedPackage->SetDirtyFlag(false);
		DeniedPackage->SetDirtyFlag(false);
	});

	for (bool bLockSection : { true, false })
	{
		It(bLockSection ? TEXT("rejects single-bound and seconds edits on locked sections") : TEXT("rejects single-bound and seconds edits on read-only scenes"), [this, bLockSection]()
		{
			UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
			const TRange<FFrameNumber> OriginalRange = Section->GetRange();
			if (bLockSection)
			{
				Section->SetIsLocked(true);
			}
			else
			{
				Sequence->GetMovieScene()->SetReadOnly(true);
			}
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
			{
				UMovieSceneSectionExtensions::SetStartFrame(Section.Get(), 12);
				UMovieSceneSectionExtensions::SetStartFrameSeconds(Section.Get(), 0.5f);
				UMovieSceneSectionExtensions::SetEndFrame(Section.Get(), 30);
				UMovieSceneSectionExtensions::SetEndFrameSeconds(Section.Get(), 2.f);
				UMovieSceneSectionExtensions::SetRangeSeconds(Section.Get(), 0.f, 3.f);
			});
			TestEqual(TEXT("One error per write"), Errors.Num(), 5);
			TestTrue(TEXT("Read-only diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, bLockSection
				? TEXT("The owning section is locked and read-only")
				: TEXT("The owning movie scene is read-only")));
			TestTrue(TEXT("Range unchanged"), Section->GetRange() == OriginalRange);
		});
	}

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("denies seconds, single-bound and auto-size access on hidden assets") : TEXT("denies seconds and single-bound writes on read-only assets"), [this, bHidden]()
		{
			UE::SequencerScripting::Tests::FSectionAssetFixture Asset;
			const TRange<FFrameNumber> OriginalRange = Asset.Section->GetRange();
			Asset.Sequence->GetOutermost()->SetDirtyFlag(false);
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? Asset.AssetTools.GetFolderPermissionList()
				: Asset.AssetTools.GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Asset.Owner, Asset.FolderPath);
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Asset, bHidden]()
			{
				if (bHidden)
				{
					UMovieSceneSectionExtensions::GetStartFrameSeconds(Asset.Section.Get());
					UMovieSceneSectionExtensions::GetEndFrameSeconds(Asset.Section.Get());
					UMovieSceneSectionExtensions::GetAutoSizeHasStartFrame(Asset.Section.Get());
					UMovieSceneSectionExtensions::GetAutoSizeStartFrame(Asset.Section.Get());
					UMovieSceneSectionExtensions::GetAutoSizeStartFrameSeconds(Asset.Section.Get());
					UMovieSceneSectionExtensions::GetAutoSizeHasEndFrame(Asset.Section.Get());
					UMovieSceneSectionExtensions::GetAutoSizeEndFrame(Asset.Section.Get());
					UMovieSceneSectionExtensions::GetAutoSizeEndFrameSeconds(Asset.Section.Get());
				}
				UMovieSceneSectionExtensions::SetStartFrame(Asset.Section.Get(), 12);
				UMovieSceneSectionExtensions::SetStartFrameSeconds(Asset.Section.Get(), 0.5f);
				UMovieSceneSectionExtensions::SetEndFrame(Asset.Section.Get(), 30);
				UMovieSceneSectionExtensions::SetEndFrameSeconds(Asset.Section.Get(), 2.f);
				UMovieSceneSectionExtensions::SetRangeSeconds(Asset.Section.Get(), 0.f, 3.f);
			});
			TestEqual(TEXT("Permission errors"), Errors.Num(), bHidden ? 13 : 5);
			TestTrue(TEXT("Permission diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, bHidden
				? TEXT("The owning asset is not visible in this editor")
				: TEXT("The owning asset is read-only in this editor")));
			TestTrue(TEXT("Range unchanged"), Asset.Section->GetRange() == OriginalRange);
			TestFalse(TEXT("Package stays clean"), Asset.Sequence->GetOutermost()->IsDirty());
		});
	}

	It("converts the parent sequence frame of a sub-section and denies hidden hierarchies", [this]()
	{
		TStrongObjectPtr<ULevelSequence> Child(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Child->Initialize();
		UMovieSceneSubTrack* SubTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneSubTrack>();
		UMovieSceneSubSection* SubSection = Cast<UMovieSceneSubSection>(SubTrack->CreateNewSection());
		if (!TestNotNull(TEXT("Sub-section"), SubSection))
		{
			return;
		}
		Child->GetMovieScene()->SetDisplayRate(FFrameRate(24, 1));
		Child->GetMovieScene()->SetTickResolutionDirectly(FFrameRate(24000, 1));
		SubSection->SetSequence(Child.Get());
		// The sub-section starts at parent frame 10, so child frame 5 plays at parent frame 15.
		SubSection->SetRange(TRange<FFrameNumber>(FFrameNumber(10000), FFrameNumber(20000)));
		SubTrack->AddSection(*SubSection);
		int32 ParentFrame = -1;
		const TArray<FString> VisibleErrors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, SubSection, &ParentFrame]()
		{
			ParentFrame = UMovieSceneSectionExtensions::GetParentSequenceFrame(SubSection, 5, Sequence.Get());
		});
		TestEqual(TEXT("Visible hierarchy raises nothing"), VisibleErrors.Num(), 0);
		TestEqual(TEXT("Child frame maps to the parent frame"), ParentFrame, 15);

		UE::SequencerScripting::Tests::FSectionAssetFixture Asset;
		UMovieSceneSubTrack* HiddenTrack = Asset.Sequence->GetMovieScene()->AddTrack<UMovieSceneSubTrack>();
		UMovieSceneSubSection* HiddenSubSection = Cast<UMovieSceneSubSection>(HiddenTrack->CreateNewSection());
		if (!TestNotNull(TEXT("Hidden sub-section"), HiddenSubSection))
		{
			return;
		}
		HiddenSubSection->SetSequence(Child.Get());
		HiddenTrack->AddSection(*HiddenSubSection);
		Asset.AssetTools.GetFolderPermissionList()->AddDenyListItem(Asset.Owner, Asset.FolderPath);
		int32 Frame = 0;
		const TArray<FString> HiddenErrors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Asset, HiddenSubSection, &Frame]()
		{
			Frame = UMovieSceneSectionExtensions::GetParentSequenceFrame(HiddenSubSection, 7, Asset.Sequence.Get());
		});
		TestEqual(TEXT("Hidden hierarchy returns the input frame"), Frame, 7);
		TestTrue(TEXT("Hidden diagnostic"), UE::SequencerScripting::Tests::IsSingleError(HiddenErrors, TEXT("The owning asset is not visible in this editor")));
	});

	It("reads and writes roll frames, blend type, completion mode and row index", [this]()
	{
		UMovieSceneFloatTrack* FloatTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneFloatTrack>();
		UMovieSceneSection* FloatSection = FloatTrack->CreateNewSection();
		FloatTrack->AddSection(*FloatSection);
		UMovieSceneSectionExtensions::SetPreRollFrames(FloatSection, 5);
		UMovieSceneSectionExtensions::SetPostRollFrames(FloatSection, 7);
		TestEqual(TEXT("Pre-roll"), UMovieSceneSectionExtensions::GetPreRollFrames(FloatSection), 5);
		TestEqual(TEXT("Post-roll"), UMovieSceneSectionExtensions::GetPostRollFrames(FloatSection), 7);
		UMovieSceneSectionExtensions::SetBlendType(FloatSection, EMovieSceneBlendType::Additive);
		TestTrue(TEXT("Blend type"), UMovieSceneSectionExtensions::GetBlendType(FloatSection) == EMovieSceneBlendType::Additive);
		UMovieSceneSectionExtensions::SetCompletionMode(FloatSection, EMovieSceneCompletionMode::KeepState);
		TestEqual(TEXT("Completion mode"), UMovieSceneSectionExtensions::GetCompletionMode(FloatSection), EMovieSceneCompletionMode::KeepState);
		UMovieSceneSectionExtensions::SetSectionRowIndex(FloatSection, 2);
		TestEqual(TEXT("Row index"), UMovieSceneSectionExtensions::GetSectionRowIndex(FloatSection), 2);

		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([FloatSection]()
		{
			UMovieSceneSectionExtensions::SetPreRollFrames(FloatSection, -1);
			UMovieSceneSectionExtensions::SetPostRollFrames(FloatSection, -1);
			UMovieSceneSectionExtensions::SetSectionRowIndex(FloatSection, -1);
		});
		TestEqual(TEXT("Negative inputs raise"), Errors.Num(), 3);
		TestEqual(TEXT("Pre-roll retained"), UMovieSceneSectionExtensions::GetPreRollFrames(FloatSection), 5);
		TestEqual(TEXT("Post-roll retained"), UMovieSceneSectionExtensions::GetPostRollFrames(FloatSection), 7);
		TestEqual(TEXT("Row retained"), UMovieSceneSectionExtensions::GetSectionRowIndex(FloatSection), 2);

		UMovieSceneBoolTrack* BoolTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneBoolTrack>();
		UMovieSceneSection* BoolSection = BoolTrack->CreateNewSection();
		BoolTrack->AddSection(*BoolSection);
		if (!TestFalse(TEXT("Bool tracks have a single row"), BoolTrack->SupportsMultipleRows()))
		{
			return;
		}
		const TArray<FString> SingleRowErrors = UE::SequencerScripting::Tests::CaptureScriptErrors([BoolSection]()
		{
			UMovieSceneSectionExtensions::SetSectionRowIndex(BoolSection, 1);
		});
		TestTrue(TEXT("A second row on a single-row track raises"), UE::SequencerScripting::Tests::IsSingleError(SingleRowErrors, TEXT("does not support multiple rows")));
		TestEqual(TEXT("Single-row section stays on row 0"), BoolSection->GetRowIndex(), 0);
	});

	It("rejects a blend type the section does not support", [this]()
	{
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneSectionExtensions::SetBlendType(Section.Get(), EMovieSceneBlendType::Additive);
		});
		TestTrue(TEXT("Unsupported blend diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Blend type is not supported by this section")));
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("denies roll, blend, completion and row access on hidden assets") : TEXT("denies roll, blend, completion and row writes on read-only assets"), [this, bHidden]()
		{
			UE::SequencerScripting::Tests::FSectionAssetFixture Asset;
			Asset.Sequence->GetOutermost()->SetDirtyFlag(false);
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? Asset.AssetTools.GetFolderPermissionList()
				: Asset.AssetTools.GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Asset.Owner, Asset.FolderPath);
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Asset, bHidden]()
			{
				if (bHidden)
				{
					UMovieSceneSectionExtensions::GetPreRollFrames(Asset.Section.Get());
					UMovieSceneSectionExtensions::GetPostRollFrames(Asset.Section.Get());
					UMovieSceneSectionExtensions::GetBlendType(Asset.Section.Get());
					UMovieSceneSectionExtensions::GetCompletionMode(Asset.Section.Get());
					UMovieSceneSectionExtensions::GetSectionRowIndex(Asset.Section.Get());
				}
				UMovieSceneSectionExtensions::SetPreRollFrames(Asset.Section.Get(), 4);
				UMovieSceneSectionExtensions::SetPostRollFrames(Asset.Section.Get(), 4);
				UMovieSceneSectionExtensions::SetBlendType(Asset.Section.Get(), EMovieSceneBlendType::Absolute);
				UMovieSceneSectionExtensions::SetCompletionMode(Asset.Section.Get(), EMovieSceneCompletionMode::KeepState);
				UMovieSceneSectionExtensions::SetSectionRowIndex(Asset.Section.Get(), 1);
			});
			TestEqual(TEXT("Permission errors"), Errors.Num(), bHidden ? 10 : 5);
			TestTrue(TEXT("Permission diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, bHidden
				? TEXT("The owning asset is not visible in this editor")
				: TEXT("The owning asset is read-only in this editor")));
			TestEqual(TEXT("Pre-roll unchanged"), Asset.Section->GetPreRollFrames(), 0);
			TestFalse(TEXT("Package stays clean"), Asset.Sequence->GetOutermost()->IsDirty());
		});
	}

	It("reads and writes ease durations and rejects negative values", [this]()
	{
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 0, 100);
		UMovieSceneSectionEasingExtensions::SetEaseInDuration(Section.Get(), 10);
		UMovieSceneSectionEasingExtensions::SetEaseOutDuration(Section.Get(), 20);
		TestEqual(TEXT("Ease in"), UMovieSceneSectionEasingExtensions::GetEaseInDuration(Section.Get()), 10);
		TestEqual(TEXT("Ease out"), UMovieSceneSectionEasingExtensions::GetEaseOutDuration(Section.Get()), 20);
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneSectionEasingExtensions::SetEaseInDuration(Section.Get(), -1);
			UMovieSceneSectionEasingExtensions::SetEaseOutDuration(Section.Get(), -1);
			TestEqual(TEXT("Null ease in"), UMovieSceneSectionEasingExtensions::GetEaseInDuration(nullptr), 0);
		});
		TestEqual(TEXT("Negative and null raise"), Errors.Num(), 3);
		TestEqual(TEXT("Ease in retained"), UMovieSceneSectionEasingExtensions::GetEaseInDuration(Section.Get()), 10);
		TestEqual(TEXT("Ease out retained"), UMovieSceneSectionEasingExtensions::GetEaseOutDuration(Section.Get()), 20);
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("denies ease reads and writes on hidden assets") : TEXT("denies ease writes on read-only assets"), [this, bHidden]()
		{
			UE::SequencerScripting::Tests::FSectionAssetFixture Asset;
			Asset.Sequence->GetOutermost()->SetDirtyFlag(false);
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? Asset.AssetTools.GetFolderPermissionList()
				: Asset.AssetTools.GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Asset.Owner, Asset.FolderPath);
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Asset, bHidden]()
			{
				if (bHidden)
				{
					UMovieSceneSectionEasingExtensions::GetEaseInDuration(Asset.Section.Get());
					UMovieSceneSectionEasingExtensions::GetEaseOutDuration(Asset.Section.Get());
				}
				UMovieSceneSectionEasingExtensions::SetEaseInDuration(Asset.Section.Get(), 3);
				UMovieSceneSectionEasingExtensions::SetEaseOutDuration(Asset.Section.Get(), 3);
			});
			TestEqual(TEXT("Permission errors"), Errors.Num(), bHidden ? 4 : 2);
			TestTrue(TEXT("Permission diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, bHidden
				? TEXT("The owning asset is not visible in this editor")
				: TEXT("The owning asset is read-only in this editor")));
			TestFalse(TEXT("Manual ease-in not set"), Asset.Section->Easing.bManualEaseIn);
			TestFalse(TEXT("Package stays clean"), Asset.Sequence->GetOutermost()->IsDirty());
		});
	}

	for (bool bHiddenDestination : { true, false })
	{
		It(bHiddenDestination ? TEXT("denies camera binding edits on hidden destination sequences") : TEXT("denies camera binding edits on read-only destination sequences"), [this, bHiddenDestination]()
		{
			UE::SequencerScripting::Tests::FSectionAssetFixture Asset;
			UMovieSceneCameraCutTrack* CutTrack = Cast<UMovieSceneCameraCutTrack>(Asset.Sequence->GetMovieScene()->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass()));
			UMovieSceneCameraCutSection* CutSection = CutTrack ? Cast<UMovieSceneCameraCutSection>(CutTrack->CreateNewSection()) : nullptr;
			if (!TestNotNull(TEXT("Camera cut section"), CutSection))
			{
				return;
			}
			CutTrack->AddSection(*CutSection);
			const FGuid CameraGuid = Asset.Sequence->GetMovieScene()->AddPossessable(TEXT("Camera"), UObject::StaticClass());
			const FMovieSceneBindingProxy CameraBinding(CameraGuid, Asset.Sequence.Get());
			const FMovieSceneObjectBindingID OriginalBinding = CutSection->GetCameraBindingID();
			Asset.Sequence->GetOutermost()->SetDirtyFlag(false);
			TSharedRef<FPathPermissionList> Permissions = bHiddenDestination
				? Asset.AssetTools.GetFolderPermissionList()
				: Asset.AssetTools.GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Asset.Owner, Asset.FolderPath);
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([CutSection, &CameraBinding]()
			{
				UMovieSceneSectionExtensions::SetCameraCutBinding(CutSection, CameraBinding);
			});
			TestTrue(TEXT("Permission diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, bHiddenDestination
				? TEXT("The owning asset is not visible in this editor")
				: TEXT("The owning asset is read-only in this editor")));
			TestTrue(TEXT("Camera binding unchanged"), CutSection->GetCameraBindingID() == OriginalBinding);
			TestFalse(TEXT("Package stays clean"), Asset.Sequence->GetOutermost()->IsDirty());
		});
	}

	It("denies a camera binding sourced from a hidden sequence", [this]()
	{
		UE::SequencerScripting::Tests::FSectionAssetFixture Asset;
		const FGuid CameraGuid = Asset.Sequence->GetMovieScene()->AddPossessable(TEXT("Camera"), UObject::StaticClass());
		const FMovieSceneBindingProxy CameraBinding(CameraGuid, Asset.Sequence.Get());
		UMovieSceneCameraCutTrack* CutTrack = Cast<UMovieSceneCameraCutTrack>(Sequence->GetMovieScene()->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass()));
		UMovieSceneCameraCutSection* CutSection = CutTrack ? Cast<UMovieSceneCameraCutSection>(CutTrack->CreateNewSection()) : nullptr;
		if (!TestNotNull(TEXT("Camera cut section"), CutSection))
		{
			return;
		}
		CutTrack->AddSection(*CutSection);
		const FMovieSceneObjectBindingID OriginalBinding = CutSection->GetCameraBindingID();
		Asset.AssetTools.GetFolderPermissionList()->AddDenyListItem(Asset.Owner, Asset.FolderPath);
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, CutSection, &CameraBinding]()
		{
			UMovieSceneSectionExtensions::SetCameraCutBinding(CutSection, CameraBinding, Sequence.Get());
		});
		TestTrue(TEXT("Source visibility diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("The owning asset is not visible in this editor")));
		TestTrue(TEXT("Camera binding unchanged"), CutSection->GetCameraBindingID() == OriginalBinding);
	});

	It("assigns a skeletal animation from a short asset path", [this]()
	{
		UE::SequencerScripting::Tests::FSectionAssetFixture Asset;
		UMovieSceneSkeletalAnimationTrack* SkeletalTrack = Asset.Sequence->GetMovieScene()->AddTrack<UMovieSceneSkeletalAnimationTrack>();
		UMovieSceneSkeletalAnimationSection* SkeletalSection = CastChecked<UMovieSceneSkeletalAnimationSection>(SkeletalTrack->CreateNewSection());
		SkeletalTrack->AddSection(*SkeletalSection);
		UPackage* AnimPackage = CreatePackage(*(Asset.FolderPath + TEXT("/ShortPathAnim")));
		const TStrongObjectPtr<UAnimSequence> Anim(NewObject<UAnimSequence>(AnimPackage, TEXT("ShortPathAnim"), RF_Public | RF_Standalone));
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&SkeletalSection, &Anim]()
		{
			UMovieSceneSectionExtensions::SetSkeletalAnimation(SkeletalSection, Anim->GetOutermost()->GetName());
		});
		TestEqual(TEXT("Short path raises nothing"), Errors.Num(), 0);
		TestEqual(TEXT("Short path resolves the animation"), SkeletalSection->Params.Animation.Get(), static_cast<UAnimSequenceBase*>(Anim.Get()));
		Anim->ClearFlags(RF_Public | RF_Standalone);
		AnimPackage->SetDirtyFlag(false);
	});

	It("reports a missing or path-denied skeletal animation without mutation", [this]()
	{
		UE::SequencerScripting::Tests::FSectionAssetFixture Asset;
		UMovieSceneSkeletalAnimationTrack* SkeletalTrack = Asset.Sequence->GetMovieScene()->AddTrack<UMovieSceneSkeletalAnimationTrack>();
		UMovieSceneSkeletalAnimationSection* SkeletalSection = CastChecked<UMovieSceneSkeletalAnimationSection>(SkeletalTrack->CreateNewSection());
		SkeletalTrack->AddSection(*SkeletalSection);
		UPackage* DeniedPackage = CreatePackage(*(Asset.FolderPath + TEXT("/PathDeniedAnim")));
		const TStrongObjectPtr<UAnimSequence> Denied(NewObject<UAnimSequence>(DeniedPackage, TEXT("PathDeniedAnim"), RF_Public | RF_Standalone));
		Asset.Sequence->GetOutermost()->SetDirtyFlag(false);

		AddExpectedErrorPlain(TEXT("Failed to find object"), EAutomationExpectedErrorFlags::Contains, -1);
		AddExpectedErrorPlain(TEXT("Failed to load"), EAutomationExpectedErrorFlags::Contains, -1);
		const TArray<FString> MissingErrors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Asset, SkeletalSection]()
		{
			UMovieSceneSectionExtensions::SetSkeletalAnimation(SkeletalSection, Asset.FolderPath + TEXT("/PathDeniedAnim.MissingAnim"));
			UMovieSceneSectionExtensions::SetSkeletalAnimation(SkeletalSection, FString());
		});
		TestEqual(TEXT("Missing and empty paths raise"), MissingErrors.Num(), 2);
		TestTrue(TEXT("Not-found diagnostic"), UE::SequencerScripting::Tests::HasError(MissingErrors, TEXT("Animation not found")));
		TestTrue(TEXT("Empty-path diagnostic"), UE::SequencerScripting::Tests::HasError(MissingErrors, TEXT("Animation asset path is empty")));

		const FString DeniedPrefix = Asset.FolderPath + TEXT("/PathDeniedAnim");
		IAssetTools::Get().RegisterIsObjectPathAllowedDelegate(Asset.Owner, FIsObjectPathAllowed::CreateLambda(
			[DeniedPrefix](const FString& Path, FText*) { return !Path.StartsWith(DeniedPrefix); }));
		UE::SequencerScripting::InvalidateAssetAccessCache();
		const TArray<FString> DeniedErrors = UE::SequencerScripting::Tests::CaptureScriptErrors([SkeletalSection, &Denied]()
		{
			UMovieSceneSectionExtensions::SetSkeletalAnimation(SkeletalSection, Denied->GetPathName());
		});
		IAssetTools::Get().UnregisterIsObjectPathAllowedDelegate(Asset.Owner);
		UE::SequencerScripting::InvalidateAssetAccessCache();
		TestTrue(TEXT("Path diagnostic"), UE::SequencerScripting::Tests::IsSingleError(DeniedErrors, TEXT("Animation asset path is not allowed in this editor")));
		TestNull(TEXT("No animation assigned"), SkeletalSection->Params.Animation.Get());
		TestFalse(TEXT("Package stays clean"), Asset.Sequence->GetOutermost()->IsDirty());
		Denied->ClearFlags(RF_Public | RF_Standalone);
		DeniedPackage->SetDirtyFlag(false);
	});

	It("moves single bounds and seconds-based ranges to the requested times", [this]()
	{
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
		UMovieSceneSectionExtensions::SetStartFrame(Section.Get(), 12);
		TestEqual(TEXT("Start frame"), UMovieSceneSectionExtensions::GetStartFrame(Section.Get()), 12);
		TestEqual(TEXT("End frame untouched"), UMovieSceneSectionExtensions::GetEndFrame(Section.Get()), 20);
		UMovieSceneSectionExtensions::SetEndFrame(Section.Get(), 30);
		TestEqual(TEXT("End frame"), UMovieSceneSectionExtensions::GetEndFrame(Section.Get()), 30);
		TestEqual(TEXT("Start frame retained"), UMovieSceneSectionExtensions::GetStartFrame(Section.Get()), 12);
		UMovieSceneSectionExtensions::SetStartFrameSeconds(Section.Get(), 1.f);
		TestEqual(TEXT("Start seconds"), UMovieSceneSectionExtensions::GetStartFrameSeconds(Section.Get()), 1.f, 0.001f);
		TestEqual(TEXT("Start tick"), Section->GetRange().GetLowerBoundValue().Value, 24000);
		UMovieSceneSectionExtensions::SetEndFrameSeconds(Section.Get(), 2.f);
		TestEqual(TEXT("End seconds"), UMovieSceneSectionExtensions::GetEndFrameSeconds(Section.Get()), 2.f, 0.001f);
		TestTrue(TEXT("End exclusive"), Section->GetRange().GetUpperBound().IsExclusive());
		UMovieSceneSectionExtensions::SetRangeSeconds(Section.Get(), 0.5f, 1.5f);
		TestEqual(TEXT("Range start tick"), Section->GetRange().GetLowerBoundValue().Value, 12000);
		TestEqual(TEXT("Range end tick"), Section->GetRange().GetUpperBoundValue().Value, 36000);
	});

	It("reports no auto-size bounds for a section without an auto-size range", [this]()
	{
		TestFalse(TEXT("No auto-size start"), UMovieSceneSectionExtensions::GetAutoSizeHasStartFrame(Section.Get()));
		TestFalse(TEXT("No auto-size end"), UMovieSceneSectionExtensions::GetAutoSizeHasEndFrame(Section.Get()));
	});

	It("assigns a camera binding from the same sequence to the camera cut section", [this]()
	{
		const FGuid CameraGuid = Sequence->GetMovieScene()->AddPossessable(TEXT("Camera"), UObject::StaticClass());
		const FMovieSceneBindingProxy CameraBinding(CameraGuid, Sequence.Get());
		UMovieSceneCameraCutTrack* CutTrack = Cast<UMovieSceneCameraCutTrack>(Sequence->GetMovieScene()->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass()));
		UMovieSceneCameraCutSection* CutSection = CutTrack ? Cast<UMovieSceneCameraCutSection>(CutTrack->CreateNewSection()) : nullptr;
		if (!TestNotNull(TEXT("Camera cut section"), CutSection))
		{
			return;
		}
		CutTrack->AddSection(*CutSection);
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([CutSection, &CameraBinding]()
		{
			UMovieSceneSectionExtensions::SetCameraCutBinding(CutSection, CameraBinding);
		});
		TestEqual(TEXT("Assignment raises nothing"), Errors.Num(), 0);
		TestTrue(TEXT("Camera binding assigned"), CutSection->GetCameraBindingID().IsValid());
		TestEqual(TEXT("Camera binding guid"), CutSection->GetCameraBindingID().GetGuid(), CameraGuid);
	});

	It("rejects bounding a section edge to a playback bound that would invert its range", [this]()
	{
		// The playback range is [2, 12) display frames (ticks 2000 to 12000).
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 0, 1);
		TRange<FFrameNumber> OriginalRange = Section->GetRange();
		TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneSectionExtensions::SetStartFrameBounded(Section.Get(), true);
		});
		TestTrue(TEXT("Start diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("The playback range start lies after the section's end")));
		TestTrue(TEXT("Range unchanged after the start request"), Section->GetRange() == OriginalRange);

		UMovieSceneSectionExtensions::SetRange(Section.Get(), 30, 40);
		OriginalRange = Section->GetRange();
		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneSectionExtensions::SetEndFrameBounded(Section.Get(), true);
		});
		TestTrue(TEXT("End diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("The playback range end lies before the section's start")));
		TestTrue(TEXT("Range unchanged after the end request"), Section->GetRange() == OriginalRange);

		UMovieSceneSectionExtensions::SetRange(Section.Get(), 3, 8);
		UMovieSceneSectionExtensions::SetStartFrameBounded(Section.Get(), true);
		TestEqual(TEXT("A consistent bound is applied"), Section->GetRange().GetLowerBoundValue().Value, 2000);
		TestEqual(TEXT("The other bound is untouched"), Section->GetRange().GetUpperBoundValue().Value, 8000);
	});

	It("rejects a skeletal animation in a hidden folder before loading it", [this]()
	{
		UE::SequencerScripting::Tests::FSectionAssetFixture Asset;
		UMovieSceneSkeletalAnimationTrack* SkeletalTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneSkeletalAnimationTrack>();
		UMovieSceneSkeletalAnimationSection* SkeletalSection = SkeletalTrack ? Cast<UMovieSceneSkeletalAnimationSection>(SkeletalTrack->CreateNewSection()) : nullptr;
		if (!TestNotNull(TEXT("Skeletal section"), SkeletalSection))
		{
			return;
		}
		SkeletalTrack->AddSection(*SkeletalSection);
		UPackage* HiddenPackage = CreatePackage(*(Asset.FolderPath + TEXT("/HiddenAnim")));
		const TStrongObjectPtr<UAnimSequence> Hidden(NewObject<UAnimSequence>(HiddenPackage, TEXT("HiddenAnim"), RF_Public | RF_Standalone));
		// The registry entry is what the check reads, so the asset is rejected without being loaded.
		FAssetRegistryModule::AssetCreated(Hidden.Get());
		Asset.AssetTools.GetFolderPermissionList()->AddDenyListItem(Asset.Owner, Asset.FolderPath);
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([SkeletalSection, &Hidden]()
		{
			UMovieSceneSectionExtensions::SetSkeletalAnimation(SkeletalSection, Hidden->GetPathName());
		});
		TestTrue(TEXT("Hidden diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("The animation asset is not visible in this editor")));
		TestNull(TEXT("No animation assigned"), SkeletalSection->Params.Animation.Get());
		FAssetRegistryModule::AssetDeleted(Hidden.Get());
		Hidden->ClearFlags(RF_Public | RF_Standalone);
		HiddenPackage->SetDirtyFlag(false);
	});

	It("records range and bound edits in the caller's transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
		const TRange<FFrameNumber> OriginalRange = Section->GetRange();
		// Keeps the original undo buffer referenced while the guard swaps it out.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneSectionExtensionsTests", "EditRange", "Edit section range"));
			UMovieSceneSectionExtensions::SetRange(Section.Get(), 30, 40);
			UMovieSceneSectionExtensions::SetStartFrameBounded(Section.Get(), false);
			UMovieSceneSectionExtensions::SetEndFrameBounded(Section.Get(), false);
		}
		TestFalse(TEXT("Edited start open"), Section->HasStartFrame());
		TestFalse(TEXT("Edited end open"), Section->HasEndFrame());
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("Range restored"), Section->GetRange() == OriginalRange);
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestFalse(TEXT("Redo start open"), Section->HasStartFrame());
		TestFalse(TEXT("Redo end open"), Section->HasEndFrame());
	});

	It("records a split in the caller's transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}

		UMovieSceneSectionExtensions::SetRange(Section.Get(), 10, 20);
		const TRange<FFrameNumber> OriginalRange = Section->GetRange();
		// Keeps the original undo buffer referenced while the guard swaps it out
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneSectionExtensionsTests", "SplitSection", "Split section"));
			UMovieSceneSectionExtensions::SplitSection(Section.Get(), 15);
		}

		TestEqual(TEXT("Split sections"), Track->GetAllSections().Num(), 2);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("Undo sections"), Track->GetAllSections().Num(), 1);
		TestTrue(TEXT("Range restored"), Section->GetRange() == OriginalRange);
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestEqual(TEXT("Redo sections"), Track->GetAllSections().Num(), 2);
		TestEqual(TEXT("Redo head end"), UMovieSceneSectionExtensions::GetEndFrame(Section.Get()), 15);
	});

	It("reads and writes the channels a transform section animates", [this]()
	{
		UMovieScene3DTransformTrack* TransformTrack = Sequence->GetMovieScene()->AddTrack<UMovieScene3DTransformTrack>();
		UMovieScene3DTransformSection* TransformSection = CastChecked<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection());
		TransformTrack->AddSection(*TransformSection);
		const FMovieSceneScriptingTransformChannels Default = UMovieSceneSectionExtensions::GetTransformMask(TransformSection);
		TestTrue(TEXT("New section animates translation"), Default.bTranslationX && Default.bTranslationY && Default.bTranslationZ);
		TestTrue(TEXT("New section animates scale"), Default.bScaleX && Default.bScaleY && Default.bScaleZ);

		FMovieSceneScriptingTransformChannels Channels;
		Channels.bTranslationZ = true;
		Channels.bRotationY = true;
		Channels.bWeight = true;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([TransformSection, &Channels]()
		{
			UMovieSceneSectionExtensions::SetTransformMask(TransformSection, Channels);
		});
		TestTrue(TEXT("No errors"), Errors.IsEmpty());
		TestTrue(TEXT("Native mask"), TransformSection->GetMask().GetChannels()
			== (EMovieSceneTransformChannel::TranslationZ | EMovieSceneTransformChannel::RotationY | EMovieSceneTransformChannel::Weight));
		const FMovieSceneScriptingTransformChannels ReadBack = UMovieSceneSectionExtensions::GetTransformMask(TransformSection);
		TestTrue(TEXT("Enabled channels read back"), ReadBack.bTranslationZ && ReadBack.bRotationY && ReadBack.bWeight);
		TestFalse(TEXT("Disabled channels read back"), ReadBack.bTranslationX || ReadBack.bRotationX || ReadBack.bScaleX);
	});

	It("reads and writes a sub-section origin override and rejects scale and weight", [this]()
	{
		UMovieSceneSubTrack* SubTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneSubTrack>();
		UMovieSceneSubSection* SubSection = CastChecked<UMovieSceneSubSection>(SubTrack->CreateNewSection());
		SubTrack->AddSection(*SubSection);
		FMovieSceneScriptingTransformChannels Channels;
		Channels.bTranslationX = true;
		Channels.bRotationZ = true;
		UMovieSceneSectionExtensions::SetOriginOverrideMask(SubSection, Channels);
		const EMovieSceneTransformChannel Expected = EMovieSceneTransformChannel::TranslationX | EMovieSceneTransformChannel::RotationZ;
		TestTrue(TEXT("Native mask"), SubSection->GetMask().GetChannels() == Expected);
		const FMovieSceneScriptingTransformChannels ReadBack = UMovieSceneSectionExtensions::GetOriginOverrideMask(SubSection);
		TestTrue(TEXT("Enabled channels read back"), ReadBack.bTranslationX && ReadBack.bRotationZ);
		TestFalse(TEXT("Disabled channel reads back"), ReadBack.bTranslationY);

		for (const bool bUseWeight : { false, true })
		{
			FMovieSceneScriptingTransformChannels Unsupported = Channels;
			Unsupported.bScaleX = !bUseWeight;
			Unsupported.bWeight = bUseWeight;
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([SubSection, &Unsupported]()
			{
				UMovieSceneSectionExtensions::SetOriginOverrideMask(SubSection, Unsupported);
			});
			TestTrue(TEXT("Unsupported channel rejected"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("only supports translation and rotation")));
			TestTrue(TEXT("Mask unchanged"), SubSection->GetMask().GetChannels() == Expected);
		}
	});

	It("reads and writes thumbnail offsets on camera cut and shot sections only", [this]()
	{
		UMovieSceneCameraCutTrack* CameraCutTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneCameraCutTrack>();
		UMovieSceneSection* CameraCutSection = CameraCutTrack->CreateNewSection();
		CameraCutTrack->AddSection(*CameraCutSection);
		UMovieSceneCinematicShotTrack* ShotTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneCinematicShotTrack>();
		UMovieSceneSection* ShotSection = ShotTrack->CreateNewSection();
		ShotTrack->AddSection(*ShotSection);

		UMovieSceneSectionExtensions::SetThumbnailReferenceOffset(CameraCutSection, 1.5f);
		UMovieSceneSectionExtensions::SetThumbnailReferenceOffset(ShotSection, 2.25f);
		TestEqual(TEXT("Camera cut offset"), UMovieSceneSectionExtensions::GetThumbnailReferenceOffset(CameraCutSection), 1.5f);
		TestEqual(TEXT("Shot offset"), UMovieSceneSectionExtensions::GetThumbnailReferenceOffset(ShotSection), 2.25f);

		TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneSectionExtensions::SetThumbnailReferenceOffset(Section.Get(), 1.f);
		});
		TestTrue(TEXT("Set rejects other sections"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Only camera cut and cinematic shot sections")));
		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneSectionExtensions::GetThumbnailReferenceOffset(Section.Get());
		});
		TestTrue(TEXT("Get rejects other sections"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Only camera cut and cinematic shot sections")));
	});

	It("matches a skeletal animation section's root to the previous section and clears it", [this]()
	{
		UE::SequencerScripting::Tests::FRootMotionMatchFixture Fixture(Sequence->GetMovieScene());
		FMovieSceneSkeletalAnimationMatchSettings Settings;
		Settings.BoneName = TEXT("Root");
		Settings.bMatchWithPrevious = true;
		Settings.bMatchIncludeZHeight = true;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Fixture, &Settings]()
		{
			UMovieSceneSectionExtensions::MatchSkeletalAnimationSection(Fixture.Second, Settings, 24);
		});
		TestTrue(TEXT("No errors"), Errors.IsEmpty());
		TestEqual(TEXT("Offset closes the root gap"), Fixture.Second->MatchedLocationOffset, FVector(100.0, 0.0, 0.0), 0.01f);
		const FMovieSceneSkeletalAnimationMatchSettings ReadBack = UMovieSceneSectionExtensions::GetSkeletalAnimationMatchSettings(Fixture.Second);
		TestEqual(TEXT("Bone read back"), ReadBack.BoneName, FName(TEXT("Root")));
		TestTrue(TEXT("Direction read back"), ReadBack.bMatchWithPrevious);
		TestTrue(TEXT("Z height read back"), ReadBack.bMatchIncludeZHeight);

		UMovieSceneSectionExtensions::ClearSkeletalAnimationMatch(Fixture.Second);
		TestTrue(TEXT("Offset cleared"), Fixture.Second->MatchedLocationOffset.IsNearlyZero());
		TestTrue(TEXT("Bone cleared"), UMovieSceneSectionExtensions::GetSkeletalAnimationMatchSettings(Fixture.Second).BoneName.IsNone());
	});

	It("rejects a root motion match without a neighbor, bone or animation sequence", [this]()
	{
		UE::SequencerScripting::Tests::FRootMotionMatchFixture Fixture(Sequence->GetMovieScene());
		FMovieSceneSkeletalAnimationMatchSettings Settings;
		Settings.BoneName = TEXT("Root");

		Settings.bMatchWithPrevious = true;
		TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Fixture, &Settings]()
		{
			UMovieSceneSectionExtensions::MatchSkeletalAnimationSection(Fixture.First, Settings, 0);
		});
		TestTrue(TEXT("No previous section"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("no previous section")));

		Settings.bMatchWithPrevious = false;
		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Fixture, &Settings]()
		{
			UMovieSceneSectionExtensions::MatchSkeletalAnimationSection(Fixture.Second, Settings, 48);
		});
		TestTrue(TEXT("No next section"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("no next section")));

		Settings.bMatchWithPrevious = true;
		Settings.BoneName = NAME_None;
		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Fixture, &Settings]()
		{
			UMovieSceneSectionExtensions::MatchSkeletalAnimationSection(Fixture.Second, Settings, 24);
		});
		TestTrue(TEXT("Empty bone"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Bone name is empty")));

		Settings.BoneName = TEXT("Pelvis");
		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Fixture, &Settings]()
		{
			UMovieSceneSectionExtensions::MatchSkeletalAnimationSection(Fixture.Second, Settings, 24);
		});
		TestTrue(TEXT("Missing bone"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Bone Pelvis is not in the skeleton")));

		Settings.BoneName = TEXT("Root");
		Fixture.First->Params.Animation = nullptr;
		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Fixture, &Settings]()
		{
			UMovieSceneSectionExtensions::MatchSkeletalAnimationSection(Fixture.Second, Settings, 24);
		});
		TestTrue(TEXT("Neighbor without an animation sequence"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("must use an animation sequence")));
		TestTrue(TEXT("No offset after rejections"), Fixture.Second->MatchedLocationOffset.IsNearlyZero());
		TestTrue(TEXT("No bone after rejections"), Fixture.Second->MatchedBoneName.IsNone());
	});

	It("raises for null sections in the transform, origin, thumbnail and match accessors", [this]()
	{
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([]()
		{
			UMovieSceneSectionExtensions::GetTransformMask(nullptr);
			UMovieSceneSectionExtensions::SetTransformMask(nullptr, FMovieSceneScriptingTransformChannels());
			UMovieSceneSectionExtensions::GetOriginOverrideMask(nullptr);
			UMovieSceneSectionExtensions::SetOriginOverrideMask(nullptr, FMovieSceneScriptingTransformChannels());
			UMovieSceneSectionExtensions::GetThumbnailReferenceOffset(nullptr);
			UMovieSceneSectionExtensions::SetThumbnailReferenceOffset(nullptr, 0.f);
			UMovieSceneSectionExtensions::GetSkeletalAnimationMatchSettings(nullptr);
			UMovieSceneSectionExtensions::MatchSkeletalAnimationSection(nullptr, FMovieSceneSkeletalAnimationMatchSettings(), 0);
			UMovieSceneSectionExtensions::ClearSkeletalAnimationMatch(nullptr);
		});
		TestEqual(TEXT("One error per call"), Errors.Num(), 9);
		TestTrue(TEXT("Null errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("null section")));
	});

	It("records a root motion match in the caller's transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		UE::SequencerScripting::Tests::FRootMotionMatchFixture Fixture(Sequence->GetMovieScene());
		// Keeps the original undo buffer referenced while the guard swaps it out.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		FMovieSceneSkeletalAnimationMatchSettings Settings;
		Settings.BoneName = TEXT("Root");
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneSectionExtensionsTests", "MatchSection", "Match section"));
			UMovieSceneSectionExtensions::MatchSkeletalAnimationSection(Fixture.Second, Settings, 24);
		}
		TestFalse(TEXT("Matched"), Fixture.Second->MatchedBoneName.IsNone());
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("Match undone"), Fixture.Second->MatchedBoneName.IsNone());
		TestTrue(TEXT("Offset undone"), Fixture.Second->MatchedLocationOffset.IsNearlyZero());
	});
}

#endif
