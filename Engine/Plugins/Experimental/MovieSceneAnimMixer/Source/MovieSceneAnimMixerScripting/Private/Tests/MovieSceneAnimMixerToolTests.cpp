// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerLayerExtensions.h"
#include "MovieSceneAnimMixerTrackExtensions.h"
#include "MovieSceneAnimMixerTransitionExtensions.h"
#include "MovieSceneDecorationContainerExtensions.h"
#include "MovieSceneRootMotionDecorationExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimData/IAnimationDataController.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AsyncFunctionResult/AsyncFunctionResultContext.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/EditorEngine.h"
#include "Editor/TransBuffer.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/PlatformTime.h"
#include "IAssetTools.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameRate.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneAnimMixerTestDecorations.h"
#include "MovieSceneAnimTransitionSectionBase.h"
#include "MovieSceneAnimCrossfadeTransitionSection.h"
#include "MovieSceneAnimInertialDeadBlendTransitionSection.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "MovieSceneBinding.h"
#include "MovieSceneScriptingChannel.h"
#include "MovieSceneLayerWeightDecoration.h"
#include "MovieSceneTrack.h"
#include "ScopedTransaction.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Sections/MovieSceneSkeletalAnimationSection.h"
#include "Algo/AllOf.h"
#include "Tasks/Task.h"
#include "Templates/UniquePtr.h"
#include "Tests/AnimMixerSequenceParityFixture.h"
#include "Templates/UnrealTemplate.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Package.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::MovieSceneAnimMixerScripting::Tests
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
	 * A transient animation with keyed bone and root motion whose play length is NumFrames at thirty frames per
	 * second, on the skeleton of an engine mesh. Returns null when that mesh is unavailable.
	 */
	UAnimSequence* MakeTimedAnimation(int32 NumFrames, int32 Variant = 0)
	{
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
		USkeleton* Skeleton = Mesh ? Mesh->GetSkeleton() : nullptr;
		if (!Skeleton)
		{
			return nullptr;
		}
		// Every bone, root included, is keyed with distinct motion over time, shared with the mixer parity tests.
		return UE::MovieScene::Tests::MakeTestAnimSequence(Skeleton, static_cast<float>(NumFrames) / 30.0f, Variant);
	}

	/** Number of tracks bound to Binding, or INDEX_NONE when the scene has no such binding. */
	int32 CountBindingTracks(const UMovieScene* MovieScene, const FGuid& Binding)
	{
		const FMovieSceneBinding* Found = MovieScene->FindBinding(Binding);
		return Found ? Found->GetTracks().Num() : INDEX_NONE;
	}

	/** The exclusive end the mixer track gives an animation added at StartTick. */
	FFrameNumber ExpectedAnimationEnd(const UMovieScene* MovieScene, const UAnimSequenceBase* Animation, FFrameNumber StartTick)
	{
		const FFrameTime Length = Animation->GetPlayLength() * MovieScene->GetTickResolution();
		return StartTick + Length.FrameNumber.Value + static_cast<int32>(Length.GetSubFrame() + 0.5f) + 1;
	}

	struct FToolFixture
	{
		explicit FToolFixture(UPackage* OwnerPackage = nullptr)
		{
			const EObjectFlags Flags = OwnerPackage ? RF_Public | RF_Standalone | RF_Transactional : RF_Transactional;
			Sequence.Reset(NewObject<ULevelSequence>(OwnerPackage ? static_cast<UObject*>(OwnerPackage) : GetTransientPackage(),
				OwnerPackage ? FName("Sequence") : NAME_None, Flags));
			Sequence->Initialize();
			Track.Reset(NewObject<UMovieSceneAnimationMixerTrack>(Sequence->GetMovieScene(), NAME_None, RF_Transactional));
			Sequence->GetOutermost()->SetDirtyFlag(false);
		}

		~FToolFixture()
		{
			if (Sequence && Sequence->HasAnyFlags(RF_Standalone))
			{
				Sequence->ClearFlags(RF_Public | RF_Standalone);
				Sequence->GetOutermost()->SetDirtyFlag(false);
			}
		}

		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneAnimationMixerTrack> Track;
	};

	/** A mixer track bound to a possessable, with a keyed animation, for tests that edit layers. */
	struct FLayerRemovalFixture
	{
		FLayerRemovalFixture()
		{
			UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
			Binding = MovieScene->AddPossessable(TEXT("Animation mixer test object"), UObject::StaticClass());
			bBound = MovieScene->AddGivenTrack(Fixture.Track.Get(), Binding);
			Animation.Reset(MakeTimedAnimation(30));
		}

		bool IsReady() const
		{
			return bBound && Animation.IsValid();
		}

		UMovieSceneSection* AddAnimationOnLayer(int32 LayerIndex, int32 StartTick = 0) const
		{
			return Fixture.Track->AddNewAnimationOnRow(FFrameNumber(StartTick), Animation.Get(), LayerIndex);
		}

		FToolFixture Fixture;
		FGuid Binding;
		bool bBound = false;
		TStrongObjectPtr<UAnimSequence> Animation;
	};

	/** Swaps GEditor's transaction buffer for a private one so a test can undo and redo only its own steps. */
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

	class FRejectAnimationReferenceFilter final : public IAssetReferenceFilter
	{
	public:
		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			if (OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = FText::FromString(TEXT("Rejected for mixer test"));
			}
			return false;
		}
	};

	struct FScopedRejectAnimationReferences
	{
		FScopedRejectAnimationReferences()
			: Original(GEditor->OnMakeAssetReferenceFilter())
		{
			GEditor->OnMakeAssetReferenceFilter().BindLambda(
				[](const FAssetReferenceFilterContext& Context) -> TSharedPtr<IAssetReferenceFilter>
				{
					return MakeShared<FRejectAnimationReferenceFilter>();
				});
		}

		~FScopedRejectAnimationReferences()
		{
			GEditor->OnMakeAssetReferenceFilter() = Original;
		}

		UEditorEngine::FOnMakeAssetReferenceFilter Original;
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

	/** Adds a child mixer track through AddChildMixerTrackAsync and returns it, or null with OutError set to the result's error. */
	UMovieSceneTrack* AddChildMixerTrack(UMovieSceneAnimationMixerTrack* Track, int32 LayerIndex, FString& OutError)
	{
		OutError = UMovieSceneAnimMixerTrackExtensions::AddChildMixerTrackAsync(Track, LayerIndex)->Error;
		const UMovieSceneAnimationMixerLayer* Layer = OutError.IsEmpty() && Track ? Track->GetLayer(LayerIndex) : nullptr;
		return Layer ? Layer->GetChildTrack() : nullptr;
	}

	/** The tick frame a display-rate frame of the movie scene starts at. */
	FFrameNumber DisplayFrameToTick(const UMovieScene* MovieScene, int32 DisplayFrame)
	{
		return FFrameRate::TransformTime(FFrameTime(DisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).FloorToFrame();
	}

	void CheckProviderFunctions(FAutomationTestBase& Test, UClass* Provider, const TSet<FName>& ReadNames,
		const TSet<FName>& WriteNames, const TSet<FName>& PythonOnlyNames, int32 ExpectedCount)
	{
		Test.TestTrue(TEXT("Provider interface"), Provider->ImplementsInterface(UToolsetProvider::StaticClass()));
		int32 Count = 0;
		for (TFieldIterator<UFunction> Function(Provider, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			if (!Function->HasMetaData("AICallable"))
			{
				continue;
			}
			++Count;
			const FName Name = Function->GetFName();
			Test.TestTrue(FString::Printf(TEXT("Only reviewed methods: %s"), *Name.ToString()), ReadNames.Contains(Name) || WriteNames.Contains(Name));
			Test.TestTrue(TEXT("Static dispatch"), Function->HasAnyFunctionFlags(FUNC_Static));
			const bool bPythonOnly = PythonOnlyNames.Contains(Name);
			Test.TestEqual(FString::Printf(TEXT("Blueprint exposure is unchanged: %s"), *Name.ToString()),
				Function->HasAnyFunctionFlags(FUNC_BlueprintCallable), !bPythonOnly);
			if (bPythonOnly)
			{
				Test.TestTrue(FString::Printf(TEXT("Python exposure: %s"), *Name.ToString()), Function->HasMetaData("PythonCallable"));
			}
			Test.TestEqual(FString::Printf(TEXT("Access mode: %s"), *Name.ToString()), Function->GetMetaData("AIAccessMode"),
				ReadNames.Contains(Name) ? FString(TEXT("Read")) : FString(TEXT("Write")));
		}
		Test.TestEqual(FString::Printf(TEXT("Selected tool count: %s"), *Provider->GetName()), Count, ExpectedCount);
	}
}

BEGIN_DEFINE_SPEC(FMovieSceneAnimMixerToolsSpec, "AI.Sequencer.MovieSceneAnimMixerTools",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FMovieSceneAnimMixerToolsSpec)

void FMovieSceneAnimMixerToolsSpec::Define()
{
	using namespace UE::MovieSceneAnimMixerScripting::Tests;

	It("exposes exactly the reviewed methods of five providers", [this]()
	{
		CheckProviderFunctions(*this, UMovieSceneAnimMixerTrackExtensions::StaticClass(),
			{ "GetLayers", "GetLayerCount", "GetTransitionsForSection", "GetTransitionBetween" },
			{ "AddLayer", "InsertLayer", "RemoveLayer", "MoveLayerAsync", "AddSkeletalAnimationSectionAsync", "AddChildMixerTrackAsync" },
			{ "RemoveLayer", "MoveLayerAsync", "AddSkeletalAnimationSectionAsync", "AddChildMixerTrackAsync" }, 10);
		CheckProviderFunctions(*this, UMovieSceneAnimMixerLayerExtensions::StaticClass(),
			{ "GetDisplayName", "GetLayerIndex", "GetSections", "IsEmpty" }, { "SetDisplayName" }, {}, 5);
		CheckProviderFunctions(*this, UMovieSceneAnimMixerTransitionExtensions::StaticClass(),
			{ "GetTransitionDisplayName", "IsTransitionValid", "GetFromSection", "GetToSection" },
			{ "ChangeTransitionType" }, {}, 5);
		CheckProviderFunctions(*this, UMovieSceneDecorationContainerExtensions::StaticClass(),
			{ "GetCompatibleDecorations", "GetDecorations", "FindDecoration", "GetDecorationSections",
				"GetDecorationHostSection", "GetDecorationChannels" },
			{ "AddDecorationWithSections", "CreateAndAddDecorationSection", "RemoveDecoration" },
			{ "AddDecorationWithSections" }, 9);
		CheckProviderFunctions(*this, UMovieSceneRootMotionDecorationExtensions::StaticClass(),
			{ "GetBoneMatch", "ComputeBoneMatchDiagnosticsAsync", "EvaluateMixerPoseAsync", "GetRootTransformMode", "GetShowSkeleton" },
			{ "SetBoneMatchAsync", "ClearBoneMatchAsync", "RecenterRootTransformAsync", "MoveRootAsync", "SetRootTransformModeAsync",
				"SetShowSkeleton" },
			{ "SetBoneMatchAsync", "ClearBoneMatchAsync", "RecenterRootTransformAsync", "MoveRootAsync",
				"ComputeBoneMatchDiagnosticsAsync", "EvaluateMixerPoseAsync", "GetRootTransformMode", "SetRootTransformModeAsync",
				"GetShowSkeleton", "SetShowSkeleton" }, 11);
	});

	It("returns safe defaults and one null diagnostic per selected method", [this]()
	{
		const TArray<FString> Errors = CaptureErrors([this]()
		{
			TestTrue(TEXT("Null layers"), UMovieSceneAnimMixerTrackExtensions::GetLayers(nullptr).IsEmpty());
			TestEqual(TEXT("Null layer count"), UMovieSceneAnimMixerTrackExtensions::GetLayerCount(nullptr), 0);
			TestNull(TEXT("Null add"), UMovieSceneAnimMixerTrackExtensions::AddLayer(nullptr));
			TestNull(TEXT("Null insert"), UMovieSceneAnimMixerTrackExtensions::InsertLayer(nullptr, 0));
			TestTrue(TEXT("Null transition list"), UMovieSceneAnimMixerTrackExtensions::GetTransitionsForSection(nullptr, nullptr).IsEmpty());
			TestNull(TEXT("Null transition pair"), UMovieSceneAnimMixerTrackExtensions::GetTransitionBetween(nullptr, nullptr, nullptr));
			TestTrue(TEXT("Null display name"), UMovieSceneAnimMixerLayerExtensions::GetDisplayName(nullptr).IsEmpty());
			UMovieSceneAnimMixerLayerExtensions::SetDisplayName(nullptr, FText::FromString(TEXT("Ignored")));
			TestEqual(TEXT("Null layer index"), UMovieSceneAnimMixerLayerExtensions::GetLayerIndex(nullptr), INDEX_NONE);
			TestTrue(TEXT("Null sections"), UMovieSceneAnimMixerLayerExtensions::GetSections(nullptr).IsEmpty());
			TestTrue(TEXT("Null layer is safely empty"), UMovieSceneAnimMixerLayerExtensions::IsEmpty(nullptr));
			TestTrue(TEXT("Null transition name"), UMovieSceneAnimMixerTransitionExtensions::GetTransitionDisplayName(nullptr).IsEmpty());
			TestFalse(TEXT("Null transition validity"), UMovieSceneAnimMixerTransitionExtensions::IsTransitionValid(nullptr));
			TestNull(TEXT("Null transition source"), UMovieSceneAnimMixerTransitionExtensions::GetFromSection(nullptr));
			TestNull(TEXT("Null transition destination"), UMovieSceneAnimMixerTransitionExtensions::GetToSection(nullptr));
			TestNull(TEXT("Null transition replacement"), UMovieSceneAnimMixerTransitionExtensions::ChangeTransitionType(nullptr, nullptr));
		});
		TestEqual(TEXT("One error per method"), Errors.Num(), 16);
		for (const FString& Error : Errors)
		{
			TestTrue(FString::Printf(TEXT("Null diagnostic: %s"), *Error), Error.Contains(TEXT("null")));
		}
	});

	It("adds and inserts layers in native order and reads layer state", [this]()
	{
		FToolFixture Fixture;
		TestEqual(TEXT("Initial layer count"), UMovieSceneAnimMixerTrackExtensions::GetLayerCount(Fixture.Track.Get()), 0);
		UMovieSceneAnimationMixerLayer* First = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		UMovieSceneAnimationMixerLayer* Last = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		UMovieSceneAnimationMixerLayer* Middle = UMovieSceneAnimMixerTrackExtensions::InsertLayer(Fixture.Track.Get(), 1);
		if (!TestNotNull(TEXT("First layer"), First) || !TestNotNull(TEXT("Last layer"), Last)
			|| !TestNotNull(TEXT("Inserted layer"), Middle))
		{
			return;
		}
		const TArray<UMovieSceneAnimationMixerLayer*> Layers = UMovieSceneAnimMixerTrackExtensions::GetLayers(Fixture.Track.Get());
		if (!TestEqual(TEXT("Layer count"), Layers.Num(), 3))
		{
			return;
		}
		TestEqual(TEXT("First position"), Layers[0], First);
		TestEqual(TEXT("Middle position"), Layers[1], Middle);
		TestEqual(TEXT("Last position"), Layers[2], Last);
		TestEqual(TEXT("Count method"), UMovieSceneAnimMixerTrackExtensions::GetLayerCount(Fixture.Track.Get()), 3);
		TestEqual(TEXT("Middle index"), UMovieSceneAnimMixerLayerExtensions::GetLayerIndex(Middle), 1);
		TestTrue(TEXT("New layer empty"), UMovieSceneAnimMixerLayerExtensions::IsEmpty(Middle));
		TestTrue(TEXT("New layer has no sections"), UMovieSceneAnimMixerLayerExtensions::GetSections(Middle).IsEmpty());

		const FText CustomName = FText::FromString(TEXT("Action layer"));
		UMovieSceneAnimMixerLayerExtensions::SetDisplayName(Middle, CustomName);
		TestTrue(TEXT("Custom display name"), UMovieSceneAnimMixerLayerExtensions::GetDisplayName(Middle).EqualTo(CustomName));
		UMovieSceneFloatSection* Section = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		Middle->AddSection(Section);
		TestFalse(TEXT("Layer with a section is nonempty"), UMovieSceneAnimMixerLayerExtensions::IsEmpty(Middle));
		const TArray<UMovieSceneSection*> Sections = UMovieSceneAnimMixerLayerExtensions::GetSections(Middle);
		if (TestEqual(TEXT("Section count"), Sections.Num(), 1))
		{
			TestEqual(TEXT("Exact section"), Sections[0], static_cast<UMovieSceneSection*>(Section));
		}
	});

	It("rejects invalid layers and read-only movie scene writes", [this]()
	{
		FToolFixture Fixture;
		UMovieSceneAnimationMixerLayer* Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("Owned layer"), Layer))
		{
			return;
		}
		UMovieSceneAnimationMixerLayer* Orphan = NewObject<UMovieSceneAnimationMixerLayer>(Fixture.Track.Get());
		Fixture.Sequence->GetMovieScene()->SetReadOnly(true);
		const TArray<FString> Errors = CaptureErrors([this, &Fixture, Layer, Orphan]()
		{
			TestEqual(TEXT("Read-only layer count still readable"), UMovieSceneAnimMixerTrackExtensions::GetLayerCount(Fixture.Track.Get()), 1);
			TestNull(TEXT("Read-only add denied"), UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get()));
			TestNull(TEXT("Read-only insert denied"), UMovieSceneAnimMixerTrackExtensions::InsertLayer(Fixture.Track.Get(), 0));
			UMovieSceneAnimMixerLayerExtensions::SetDisplayName(Layer, FText::FromString(TEXT("Denied")));
			TestEqual(TEXT("Orphan index denied"), UMovieSceneAnimMixerLayerExtensions::GetLayerIndex(Orphan), INDEX_NONE);
		});
		TestErrors(*this, TEXT("Denied operations"), Errors,
			{ TEXT("read-only"), TEXT("read-only"), TEXT("read-only"), TEXT("not in its owning animation mixer track") });
		TestEqual(TEXT("Layer count unchanged"), UMovieSceneAnimMixerTrackExtensions::GetLayerCount(Fixture.Track.Get()), 1);
		TestFalse(TEXT("Layer name unchanged"), UMovieSceneAnimMixerLayerExtensions::GetDisplayName(Layer).EqualTo(FText::FromString(TEXT("Denied"))));
		Fixture.Sequence->GetMovieScene()->SetReadOnly(false);
	});

	It("rejects a negative insertion without mutation and appends above the count", [this]()
	{
		const FString PackageName = FString::Printf(TEXT("/Game/Automation/AnimMixerToolIndices/%s/Sequence"), *FGuid::NewGuid().ToString());
		TStrongObjectPtr<UPackage> Package(CreatePackage(*PackageName));
		FToolFixture Fixture(Package.Get());
		UMovieSceneAnimationMixerLayer* First = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		UMovieSceneAnimationMixerLayer* Second = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("First layer"), First) || !TestNotNull(TEXT("Second layer"), Second))
		{
			return;
		}
		Package->SetDirtyFlag(false);
		const TArray<FString> Errors = CaptureErrors([this, &Fixture]()
		{
			TestNull(TEXT("Negative index denied"), UMovieSceneAnimMixerTrackExtensions::InsertLayer(Fixture.Track.Get(), -1));
		});
		TestErrors(*this, TEXT("Negative insertion"), Errors, { TEXT("Layer insertion index must be nonnegative") });
		TestEqual(TEXT("Count unchanged"), Fixture.Track->GetLayers().Num(), 2);
		TestEqual(TEXT("First layer unchanged"), Fixture.Track->GetLayers()[0].Get(), First);
		TestEqual(TEXT("Second layer unchanged"), Fixture.Track->GetLayers()[1].Get(), Second);
		TestFalse(TEXT("Rejected insertion leaves package clean"), Package->IsDirty());
		UMovieSceneAnimationMixerLayer* Appended = UMovieSceneAnimMixerTrackExtensions::InsertLayer(Fixture.Track.Get(), 99);
		if (TestNotNull(TEXT("Above-count insertion appends"), Appended))
		{
			TestEqual(TEXT("Appended layer index"), UMovieSceneAnimMixerLayerExtensions::GetLayerIndex(Appended), 2);
			TestEqual(TEXT("Count after append"), Fixture.Track->GetLayers().Num(), 3);
		}
	});

	It("adds a skeletal animation at a display frame to an appended layer and then the same layer", [this]()
	{
		FToolFixture Fixture;
		UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FGuid Binding = MovieScene->AddPossessable(TEXT("Animation mixer test object"), UObject::StaticClass());
		if (!TestTrue(TEXT("Mixer track belongs to binding"), MovieScene->AddGivenTrack(Fixture.Track.Get(), Binding)))
		{
			return;
		}
		TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(30));
		if (!TestNotNull(TEXT("Keyed animation"), Animation.Get()))
		{
			return;
		}
		const FFrameNumber StartFrame = DisplayFrameToTick(MovieScene, 4);
		FString FirstError;
		FString SecondError;
		UMovieSceneSkeletalAnimationSection* First = AddSkeletalAnimation(Fixture.Track.Get(), 0, 4, Animation.Get(), FirstError);
		UMovieSceneSection* Second = AddSkeletalAnimation(Fixture.Track.Get(), 0, 6, Animation.Get(), SecondError);
		TestTrue(FString::Printf(TEXT("First addition: '%s'"), *FirstError), FirstError.IsEmpty());
		TestTrue(FString::Printf(TEXT("Second addition: '%s'"), *SecondError), SecondError.IsEmpty());
		if (!TestNotNull(TEXT("Animation section"), First) || !TestNotNull(TEXT("Second animation on existing layer"), Second))
		{
			return;
		}
		TestEqual(TEXT("One layer appended and then reused"), Fixture.Track->GetLayers().Num(), 1);
		TestEqual(TEXT("Section starts at the requested display frame"), First->GetInclusiveStartFrame(), StartFrame);
		TestEqual(TEXT("Section spans the animation length"), First->GetExclusiveEndFrame(), ExpectedAnimationEnd(MovieScene, Animation.Get(), StartFrame));
		TestEqual(TEXT("Animation asset retained"), First->Params.Animation.Get(), static_cast<UAnimSequenceBase*>(Animation.Get()));
		TestEqual(TEXT("Section belongs to first layer"), Fixture.Track->GetLayer(0)->GetSections()[0].Get(), static_cast<UMovieSceneSection*>(First));
		// The keyed animation is long enough for the two sections to overlap, so the layer also holds their transition.
		const TArray<UMovieSceneSection*> LayerSections = UMovieSceneAnimMixerLayerExtensions::GetSections(Fixture.Track->GetLayer(0));
		TestEqual(TEXT("Both animation sections and their transition are in the first layer"), LayerSections.Num(), 3);
		TestTrue(TEXT("Second section is in the first layer"), LayerSections.Contains(Second));
		UMovieSceneAnimTransitionSectionBase* Transition = Fixture.Track->FindTransitionForPair(First, Second);
		if (TestNotNull(TEXT("Overlapping sections share a transition"), Transition))
		{
			TestTrue(TEXT("The transition is in the first layer"), LayerSections.Contains(Transition));
		}
	});

	It("adds animation at a display frame in its final position before computing transitions", [this]()
	{
		FToolFixture Fixture;
		UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FGuid Binding = MovieScene->AddPossessable(TEXT("Animation mixer test object"), UObject::StaticClass());
		if (!TestTrue(TEXT("Mixer track belongs to binding"), MovieScene->AddGivenTrack(Fixture.Track.Get(), Binding)))
		{
			return;
		}
		TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(30));
		if (!TestNotNull(TEXT("Engine skeleton for the timed animation"), Animation.Get())
			|| !TestTrue(TEXT("Animation has a play length"), Animation->GetPlayLength() > 0.0))
		{
			return;
		}

		// Occupies the start of row 0, where a section added at frame zero would overlap it.
		UMovieSceneFloatSection* Early = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		Early->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(36000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*Early);

		const auto ToTick = [MovieScene](int32 DisplayFrame)
		{
			return FFrameRate::TransformTime(FFrameTime(DisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).FloorToFrame();
		};
		FString Error;
		UMovieSceneSection* First = AddSkeletalAnimation(Fixture.Track.Get(), 0, 300, Animation.Get(), Error);
		TestTrue(FString::Printf(TEXT("First display-frame addition: '%s'"), *Error), Error.IsEmpty());
		UMovieSceneSection* Second = AddSkeletalAnimation(Fixture.Track.Get(), 0, 315, Animation.Get(), Error);
		TestTrue(FString::Printf(TEXT("Second display-frame addition: '%s'"), *Error), Error.IsEmpty());
		if (!TestNotNull(TEXT("First display-frame section"), First) || !TestNotNull(TEXT("Second display-frame section"), Second))
		{
			return;
		}
		TestEqual(TEXT("First starts at the converted display frame"), First->GetInclusiveStartFrame(), ToTick(300));
		TestEqual(TEXT("First keeps the animation length"), First->GetExclusiveEndFrame(),
			ExpectedAnimationEnd(MovieScene, Animation.Get(), ToTick(300)));
		TestEqual(TEXT("Second starts at the converted display frame"), Second->GetInclusiveStartFrame(), ToTick(315));
		TestEqual(TEXT("Second keeps the animation length"), Second->GetExclusiveEndFrame(),
			ExpectedAnimationEnd(MovieScene, Animation.Get(), ToTick(315)));

		TestTrue(TEXT("The distant early section has no transitions"),
			UMovieSceneAnimMixerTrackExtensions::GetTransitionsForSection(Fixture.Track.Get(), Early).IsEmpty());
		TestNull(TEXT("No transition from the early section"),
			UMovieSceneAnimMixerTrackExtensions::GetTransitionBetween(Fixture.Track.Get(), Early, First));
		UMovieSceneAnimTransitionSectionBase* Transition =
			UMovieSceneAnimMixerTrackExtensions::GetTransitionBetween(Fixture.Track.Get(), First, Second);
		if (TestNotNull(TEXT("Overlapping display-frame sections share a transition"), Transition))
		{
			const TArray<UMovieSceneAnimTransitionSectionBase*> FirstTransitions =
				UMovieSceneAnimMixerTrackExtensions::GetTransitionsForSection(Fixture.Track.Get(), First);
			if (TestEqual(TEXT("First has only the overlap transition"), FirstTransitions.Num(), 1))
			{
				TestEqual(TEXT("First transition is the overlap"), FirstTransitions[0], Transition);
			}
			TestEqual(TEXT("Second has only the overlap transition"),
				UMovieSceneAnimMixerTrackExtensions::GetTransitionsForSection(Fixture.Track.Get(), Second).Num(), 1);
		}
	});

	It("appends a layer when the display-frame layer index equals the layer count", [this]()
	{
		FToolFixture Fixture;
		UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FGuid Binding = MovieScene->AddPossessable(TEXT("Animation mixer test object"), UObject::StaticClass());
		if (!TestTrue(TEXT("Mixer track belongs to binding"), MovieScene->AddGivenTrack(Fixture.Track.Get(), Binding)))
		{
			return;
		}
		TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(30));
		if (!TestNotNull(TEXT("Keyed animation"), Animation.Get()))
		{
			return;
		}
		UMovieSceneAnimationMixerLayer* Existing = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("Existing layer"), Existing))
		{
			return;
		}
		FString Error;
		TestNull(TEXT("Sparse layer denied"), AddSkeletalAnimation(Fixture.Track.Get(), 2, 0, Animation.Get(), Error));
		TestTrue(FString::Printf(TEXT("Sparse layer: '%s'"), *Error), Error.Contains(TEXT("between zero and the layer count")));
		TestNull(TEXT("Negative layer denied"), AddSkeletalAnimation(Fixture.Track.Get(), -1, 0, Animation.Get(), Error));
		TestTrue(FString::Printf(TEXT("Negative layer: '%s'"), *Error), Error.Contains(TEXT("between zero and the layer count")));
		UMovieSceneSection* Appended = AddSkeletalAnimation(Fixture.Track.Get(), 1, 0, Animation.Get(), Error);
		if (!TestNotNull(TEXT("Layer count index appends"), Appended))
		{
			return;
		}
		TestEqual(TEXT("One layer appended"), Fixture.Track->GetLayers().Num(), 2);
		TestTrue(TEXT("Existing layer untouched"), Existing->IsEmpty());
		TestTrue(TEXT("Section is on the appended layer"), Fixture.Track->GetLayer(1)->GetSections().Contains(Appended));
	});

	It("rejects display frames whose tick range does not fit a frame number", [this]()
	{
		FToolFixture Fixture;
		UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FGuid Binding = MovieScene->AddPossessable(TEXT("Animation mixer test object"), UObject::StaticClass());
		if (!TestTrue(TEXT("Mixer track belongs to binding"), MovieScene->AddGivenTrack(Fixture.Track.Get(), Binding)))
		{
			return;
		}
		TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(30));
		if (!TestNotNull(TEXT("Keyed animation"), Animation.Get()))
		{
			return;
		}
		FString Error;
		TestNull(TEXT("Overflowing start denied"), AddSkeletalAnimation(Fixture.Track.Get(), 0, MAX_int32, Animation.Get(), Error));
		TestTrue(FString::Printf(TEXT("Overflowing display frame: '%s'"), *Error), Error.Contains(TEXT("outside the supported frame range")));
		TestTrue(TEXT("No section added"), Fixture.Track->GetAllSections().IsEmpty());
		TestEqual(TEXT("No layer added"), Fixture.Track->GetLayers().Num(), 0);
	});

	It("rejects invalid animation additions before changing layers or sections", [this]()
	{
		FToolFixture Fixture;
		UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FGuid Binding = MovieScene->AddPossessable(TEXT("Animation mixer test object"), UObject::StaticClass());
		if (!TestTrue(TEXT("Mixer track belongs to binding"), MovieScene->AddGivenTrack(Fixture.Track.Get(), Binding)))
		{
			return;
		}
		TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(30));
		if (!TestNotNull(TEXT("Keyed animation"), Animation.Get()))
		{
			return;
		}
		UMovieSceneAnimationMixerLayer* EmptyLayer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("Empty layer"), EmptyLayer))
		{
			return;
		}
		const auto Denied = [this, &Fixture](const TCHAR* What, int32 LayerIndex, UAnimSequenceBase* InAnimation, const TCHAR* Expected)
		{
			FString Error;
			TestNull(What, AddSkeletalAnimation(Fixture.Track.Get(), LayerIndex, 0, InAnimation, Error));
			TestTrue(FString::Printf(TEXT("%s: '%s'"), What, *Error), Error.Contains(Expected));
		};
		Denied(TEXT("Null animation denied"), 0, nullptr, TEXT("null or invalid"));
		Denied(TEXT("Negative layer denied"), -2, Animation.Get(), TEXT("between zero and the layer count"));
		Denied(TEXT("Sparse layer denied"), 2, Animation.Get(), TEXT("between zero and the layer count"));
		MovieScene->SetReadOnly(true);
		Denied(TEXT("Read-only scene denied"), 0, Animation.Get(), TEXT("read-only"));
		MovieScene->SetReadOnly(false);
		TestEqual(TEXT("No animation section added"), Fixture.Track->GetAllSections().Num(), 0);
		TestEqual(TEXT("No extra layers added"), Fixture.Track->GetLayers().Num(), 1);
		TestTrue(TEXT("Original layer stays empty"), EmptyLayer->IsEmpty());
	});

	It("checks animation visibility and reference policy before mutation", [this]()
	{
		const FName PermissionOwner(*FGuid::NewGuid().ToString());
		const FString BasePath = FString::Printf(TEXT("/Game/Automation/AnimMixerReference/%s"), *PermissionOwner.ToString());
		TStrongObjectPtr<UPackage> SequencePackage(CreatePackage(*(BasePath + TEXT("/Sequence"))));
		TStrongObjectPtr<UPackage> AnimationPackage(CreatePackage(*(BasePath + TEXT("/Animations/Anim"))));
		FToolFixture Fixture(SequencePackage.Get());
		UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FGuid Binding = MovieScene->AddPossessable(TEXT("Animation mixer test object"), UObject::StaticClass());
		if (!TestTrue(TEXT("Mixer track belongs to binding"), MovieScene->AddGivenTrack(Fixture.Track.Get(), Binding)))
		{
			return;
		}
		TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(30));
		if (!TestNotNull(TEXT("Keyed animation"), Animation.Get()))
		{
			return;
		}
		// Moves the keyed animation into the asset package so visibility and reference policy apply to it.
		Animation->Rename(TEXT("Anim"), AnimationPackage.Get(), REN_DontCreateRedirectors);
		Animation->ClearFlags(RF_Transient);
		Animation->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
		SequencePackage->SetDirtyFlag(false);
		AnimationPackage->SetDirtyFlag(false);
		IAssetTools& AssetTools = IAssetTools::Get();
		TSharedRef<FPathPermissionList> Visibility = AssetTools.GetFolderPermissionList();
		Visibility->AddDenyListItem(PermissionOwner, BasePath + TEXT("/Animations"));
		FString Error;
		TestNull(TEXT("Hidden animation denied"), AddSkeletalAnimation(Fixture.Track.Get(), 0, 0, Animation.Get(), Error));
		TestTrue(FString::Printf(TEXT("Hidden animation: '%s'"), *Error), Error.Contains(TEXT("not visible")));
		Visibility->UnregisterOwner(PermissionOwner);
		{
			FScopedRejectAnimationReferences RejectReferences;
			TestNull(TEXT("Forbidden animation reference denied"), AddSkeletalAnimation(Fixture.Track.Get(), 0, 0, Animation.Get(), Error));
			TestTrue(FString::Printf(TEXT("Forbidden reference: '%s'"), *Error), Error.Contains(TEXT("Rejected for mixer test")));
		}
		TestEqual(TEXT("No layer appended by rejected calls"), Fixture.Track->GetLayers().Num(), 0);
		TestTrue(TEXT("No section added by rejected calls"), Fixture.Track->GetAllSections().IsEmpty());
		TestFalse(TEXT("Rejected writes leave sequence clean"), SequencePackage->IsDirty());
		Animation->ClearFlags(RF_Public | RF_Standalone);
	});

	It("returns owned transitions and valid empty query results", [this]()
	{
		FToolFixture Fixture;
		UMovieSceneFloatSection* FromSection = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		FromSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(50000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*FromSection);
		UMovieSceneFloatSection* ToSection = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		ToSection->SetRange(TRange<FFrameNumber>(FFrameNumber(25000), FFrameNumber(75000)));
		const TArray<FString> Errors = CaptureErrors([this, &Fixture, FromSection, ToSection]()
		{
			TestTrue(TEXT("No transitions before an overlap"),
				UMovieSceneAnimMixerTrackExtensions::GetTransitionsForSection(Fixture.Track.Get(), FromSection).IsEmpty());
			TestNull(TEXT("No transition for the same section"),
				UMovieSceneAnimMixerTrackExtensions::GetTransitionBetween(Fixture.Track.Get(), FromSection, FromSection));

			Fixture.Track->UMovieSceneTrack::AddSection(*ToSection);
			UMovieSceneAnimTransitionSectionBase* Transition =
				UMovieSceneAnimMixerTrackExtensions::GetTransitionBetween(Fixture.Track.Get(), FromSection, ToSection);
			if (!TestNotNull(TEXT("Owned overlap transition"), Transition))
			{
				return;
			}
			TestEqual(TEXT("Transition source"), Transition->FromSection.Get(), static_cast<UMovieSceneSection*>(FromSection));
			TestEqual(TEXT("Transition destination"), Transition->ToSection.Get(), static_cast<UMovieSceneSection*>(ToSection));
			const TArray<UMovieSceneAnimTransitionSectionBase*> Transitions =
				UMovieSceneAnimMixerTrackExtensions::GetTransitionsForSection(Fixture.Track.Get(), FromSection);
			if (TestEqual(TEXT("One transition for source"), Transitions.Num(), 1))
			{
				TestEqual(TEXT("Exact owned transition"), Transitions[0], Transition);
			}
			const TArray<UMovieSceneAnimTransitionSectionBase*> DestinationTransitions =
				UMovieSceneAnimMixerTrackExtensions::GetTransitionsForSection(Fixture.Track.Get(), ToSection);
			if (TestEqual(TEXT("One transition for destination"), DestinationTransitions.Num(), 1))
			{
				TestEqual(TEXT("Same transition for destination"), DestinationTransitions[0], Transition);
			}
			TestNull(TEXT("Reverse direction has no transition"),
				UMovieSceneAnimMixerTrackExtensions::GetTransitionBetween(Fixture.Track.Get(), ToSection, FromSection));
		});
		TestErrors(*this, TEXT("Valid queries"), Errors, {});
	});

	It("reads and replaces a live transition while preserving track ownership", [this]()
	{
		FToolFixture Fixture;
		UMovieSceneFloatSection* FromSection = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		FromSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(50000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*FromSection);
		UMovieSceneFloatSection* ToSection = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		ToSection->SetRange(TRange<FFrameNumber>(FFrameNumber(25000), FFrameNumber(75000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*ToSection);
		UMovieSceneAnimTransitionSectionBase* Transition =
			UMovieSceneAnimMixerTrackExtensions::GetTransitionBetween(Fixture.Track.Get(), FromSection, ToSection);
		if (!TestNotNull(TEXT("Overlapping sections create a transition"), Transition))
		{
			return;
		}

		TestFalse(TEXT("Display name is populated"), UMovieSceneAnimMixerTransitionExtensions::GetTransitionDisplayName(Transition).IsEmpty());
		TestTrue(TEXT("Transition is valid"), UMovieSceneAnimMixerTransitionExtensions::IsTransitionValid(Transition));
		TestEqual(TEXT("From section"), UMovieSceneAnimMixerTransitionExtensions::GetFromSection(Transition),
			static_cast<UMovieSceneSection*>(FromSection));
		TestEqual(TEXT("To section"), UMovieSceneAnimMixerTransitionExtensions::GetToSection(Transition),
			static_cast<UMovieSceneSection*>(ToSection));
		TestEqual(TEXT("Same-class replacement is a no-op"),
			UMovieSceneAnimMixerTransitionExtensions::ChangeTransitionType(Transition, Transition->GetClass()), Transition);

		TestErrors(*this, TEXT("Null replacement class"), CaptureErrors([this, Transition]()
		{
			TestNull(TEXT("Null replacement class rejected"),
				UMovieSceneAnimMixerTransitionExtensions::ChangeTransitionType(Transition, nullptr));
		}), { TEXT("null class") });
		TestEqual(TEXT("Rejected replacement preserves transition"),
			UMovieSceneAnimMixerTrackExtensions::GetTransitionBetween(Fixture.Track.Get(), FromSection, ToSection), Transition);

		Fixture.Sequence->GetMovieScene()->SetReadOnly(true);
		TestErrors(*this, TEXT("Read-only replacement"), CaptureErrors([this, Transition]()
		{
			TestNull(TEXT("Read-only replacement rejected"),
				UMovieSceneAnimMixerTransitionExtensions::ChangeTransitionType(
					Transition, UMovieSceneAnimInertialDeadBlendTransitionSection::StaticClass()));
		}), { TEXT("read-only") });
		Fixture.Sequence->GetMovieScene()->SetReadOnly(false);

		UMovieSceneAnimTransitionSectionBase* Replacement =
			UMovieSceneAnimMixerTransitionExtensions::ChangeTransitionType(
				Transition, UMovieSceneAnimInertialDeadBlendTransitionSection::StaticClass());
		if (!TestNotNull(TEXT("New transition created"), Replacement))
		{
			return;
		}
		TestTrue(TEXT("Replacement is a different object"), Replacement != Transition);
		TestEqual(TEXT("Replacement type"), Replacement->GetClass(),
			UMovieSceneAnimInertialDeadBlendTransitionSection::StaticClass());
		TestTrue(TEXT("Replacement remains valid"), UMovieSceneAnimMixerTransitionExtensions::IsTransitionValid(Replacement));
		TestEqual(TEXT("Replacement source"), UMovieSceneAnimMixerTransitionExtensions::GetFromSection(Replacement),
			static_cast<UMovieSceneSection*>(FromSection));
		TestEqual(TEXT("Replacement destination"), UMovieSceneAnimMixerTransitionExtensions::GetToSection(Replacement),
			static_cast<UMovieSceneSection*>(ToSection));
		TestEqual(TEXT("Track query returns the replacement"),
			UMovieSceneAnimMixerTrackExtensions::GetTransitionBetween(Fixture.Track.Get(), FromSection, ToSection), Replacement);
		TestFalse(TEXT("Old transition is no longer on the track"), Fixture.Track->GetAllSections().Contains(Transition));
	});

	It("rejects foreign sections and invalid transition results", [this]()
	{
		FToolFixture Fixture;
		FToolFixture OtherFixture;
		UMovieSceneFloatSection* FromSection = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get());
		FromSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(50000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*FromSection);
		UMovieSceneFloatSection* ToSection = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get());
		ToSection->SetRange(TRange<FFrameNumber>(FFrameNumber(25000), FFrameNumber(75000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*ToSection);
		UMovieSceneAnimTransitionSectionBase* Transition = Fixture.Track->FindTransitionForPair(FromSection, ToSection);
		if (!TestNotNull(TEXT("Transition fixture"), Transition))
		{
			return;
		}
		UMovieSceneFloatSection* Orphan = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get());
		UMovieSceneFloatSection* Foreign = NewObject<UMovieSceneFloatSection>(OtherFixture.Track.Get());
		OtherFixture.Track->UMovieSceneTrack::AddSection(*Foreign);

		TestErrors(*this, TEXT("Input checks"), CaptureErrors([this, &Fixture, FromSection, ToSection, Orphan, Foreign]()
		{
			TestTrue(TEXT("Null track query denied"),
				UMovieSceneAnimMixerTrackExtensions::GetTransitionsForSection(nullptr, FromSection).IsEmpty());
			TestNull(TEXT("Null section query denied"),
				UMovieSceneAnimMixerTrackExtensions::GetTransitionBetween(Fixture.Track.Get(), nullptr, ToSection));
			TestTrue(TEXT("Unregistered local section denied"),
				UMovieSceneAnimMixerTrackExtensions::GetTransitionsForSection(Fixture.Track.Get(), Orphan).IsEmpty());
			TestNull(TEXT("Foreign section denied"),
				UMovieSceneAnimMixerTrackExtensions::GetTransitionBetween(Fixture.Track.Get(), FromSection, Foreign));
		}), {
			TEXT("null animation mixer track"),
			TEXT("null animation mixer section"),
			TEXT("does not belong to the animation mixer track"),
			TEXT("does not belong to the animation mixer track") });

		Transition->ToSection = Orphan;
		TestErrors(*this, TEXT("Orphan endpoint"), CaptureErrors([this, &Fixture, Transition, FromSection]()
		{
			TestFalse(TEXT("Orphan endpoint makes transition invalid"),
				UMovieSceneAnimMixerTransitionExtensions::IsTransitionValid(Transition));
			TestNull(TEXT("Orphan endpoint is not returned"),
				UMovieSceneAnimMixerTransitionExtensions::GetToSection(Transition));
			TestTrue(TEXT("Transition with an unregistered endpoint denied"),
				UMovieSceneAnimMixerTrackExtensions::GetTransitionsForSection(Fixture.Track.Get(), FromSection).IsEmpty());
		}), {
			TEXT("endpoint does not belong to its animation mixer track"),
			TEXT("does not belong to the animation mixer track") });
		Transition->ToSection = ToSection;
	});

	It("adds a child mixer track only to an owned empty layer with a contiguous index", [this]()
	{
		FToolFixture Fixture;
		UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FGuid Binding = MovieScene->AddPossessable(TEXT("Mixer test object"), UObject::StaticClass());
		if (!TestTrue(TEXT("Mixer binding"), MovieScene->AddGivenTrack(Fixture.Track.Get(), Binding)))
		{
			return;
		}
		UMovieSceneAnimationMixerLayer* FirstLayer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("First empty layer"), FirstLayer))
		{
			return;
		}
		const auto Denied = [this](const TCHAR* What, UMovieSceneAnimationMixerTrack* Track, int32 LayerIndex, const TCHAR* Expected)
		{
			FString Error;
			TestNull(What, AddChildMixerTrack(Track, LayerIndex, Error));
			TestTrue(FString::Printf(TEXT("%s: '%s'"), What, *Error), Error.Contains(Expected));
		};
		Denied(TEXT("Negative index denied"), Fixture.Track.Get(), -1, TEXT("between zero and the layer count"));
		Denied(TEXT("Sparse index denied"), Fixture.Track.Get(), 2, TEXT("between zero and the layer count"));
		UMovieSceneAnimationMixerTrack* UnboundTrack = NewObject<UMovieSceneAnimationMixerTrack>(MovieScene, NAME_None, RF_Transactional);
		Denied(TEXT("Track without a binding denied"), UnboundTrack, 0, TEXT("no object binding owns the animation mixer track"));
		UMovieSceneAnimationMixerTrack* UnownedTrack = NewObject<UMovieSceneAnimationMixerTrack>(GetTransientPackage());
		Denied(TEXT("Track without a sequence denied"), UnownedTrack, 0, TEXT("no owning sequence"));
		MovieScene->SetReadOnly(true);
		Denied(TEXT("Read-only scene denied"), Fixture.Track.Get(), 0, TEXT("read-only"));
		MovieScene->SetReadOnly(false);
		TestEqual(TEXT("No layers inserted by rejected calls"), Fixture.Track->GetLayers().Num(), 1);
		TestTrue(TEXT("Existing layer still empty"), FirstLayer->IsEmpty());
		TestEqual(TEXT("No child track registered by rejected calls"), CountBindingTracks(MovieScene, Binding), 1);

		FString Error;
		UMovieSceneTrack* FirstChild = AddChildMixerTrack(Fixture.Track.Get(), 0, Error);
		if (!TestNotNull(FString::Printf(TEXT("Child in existing layer: '%s'"), *Error), FirstChild))
		{
			return;
		}
		TestTrue(TEXT("The child is an animation mixer track"), FirstChild->IsA<UMovieSceneAnimationMixerTrack>());
		TestEqual(TEXT("Existing layer owns child"), FirstLayer->GetChildTrack(), FirstChild);
		TestEqual(TEXT("Core child association"), Fixture.Track->GetLayerForChildTrack(FirstChild), FirstLayer);
		TestEqual(TEXT("Child registered with binding"), CountBindingTracks(MovieScene, Binding), 2);
		TestEqual(TEXT("Child outer is movie scene"), FirstChild->GetOuter(), static_cast<UObject*>(MovieScene));
		Denied(TEXT("Occupied layer denied"), Fixture.Track.Get(), 0, TEXT("not empty"));

		UMovieSceneTrack* AppendedChild = AddChildMixerTrack(Fixture.Track.Get(), 1, Error);
		if (TestNotNull(FString::Printf(TEXT("Child appends one layer: '%s'"), *Error), AppendedChild))
		{
			TestEqual(TEXT("Only one layer appended"), Fixture.Track->GetLayers().Num(), 2);
			TestEqual(TEXT("Appended layer owns child"), Fixture.Track->GetLayer(1)->GetChildTrack(), AppendedChild);
			TestEqual(TEXT("Appended child registered"), CountBindingTracks(MovieScene, Binding), 3);
		}
	});

	It("records layer insertion and renaming in caller-owned transactions", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		FToolFixture Fixture;
		UMovieSceneAnimationMixerLayer* First = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("Initial layer"), First))
		{
			return;
		}
		const FText OriginalName = UMovieSceneAnimMixerLayerExtensions::GetDisplayName(First);
		const FText EditedName = FText::FromString(TEXT("Hero"));
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		TStrongObjectPtr<UMovieSceneAnimationMixerLayer> Inserted;
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneAnimMixerToolTests", "EditLayers", "Edit animation mixer layers"));
			Inserted.Reset(UMovieSceneAnimMixerTrackExtensions::InsertLayer(Fixture.Track.Get(), 0));
			UMovieSceneAnimMixerLayerExtensions::SetDisplayName(First, EditedName);
		}
		if (!TestNotNull(TEXT("Inserted layer"), Inserted.Get()))
		{
			return;
		}
		TestEqual(TEXT("Inserted first"), Fixture.Track->GetLayers()[0].Get(), Inserted.Get());
		TestTrue(TEXT("Renamed layer"), UMovieSceneAnimMixerLayerExtensions::GetDisplayName(First).EqualTo(EditedName));
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("Original layer restored"), Fixture.Track->GetLayers().Num(), 1);
		TestEqual(TEXT("Original layer identity"), Fixture.Track->GetLayers()[0].Get(), First);
		TestTrue(TEXT("Name restored"), UMovieSceneAnimMixerLayerExtensions::GetDisplayName(First).EqualTo(OriginalName));
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestEqual(TEXT("Inserted layer restored"), Fixture.Track->GetLayers().Num(), 2);
		TestEqual(TEXT("Inserted identity restored"), Fixture.Track->GetLayers()[0].Get(), Inserted.Get());
		TestTrue(TEXT("Name redone"), UMovieSceneAnimMixerLayerExtensions::GetDisplayName(First).EqualTo(EditedName));
	});

	It("undoes a decoration and its created section in one step", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		FToolFixture Fixture;
		UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FGuid Binding = MovieScene->AddPossessable(TEXT("Mixer test object"), UObject::StaticClass());
		if (!TestTrue(TEXT("Mixer binding"), MovieScene->AddGivenTrack(Fixture.Track.Get(), Binding)))
		{
			return;
		}
		UMovieSceneAnimationMixerLayer* Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("Layer"), Layer))
		{
			return;
		}
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());

		UObject* Decoration = nullptr;
		TestErrors(*this, TEXT("Add decoration with sections"), CaptureErrors([Layer, &Decoration]()
		{
			Decoration = UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(
				Layer, UMovieSceneLayerWeightDecoration::StaticClass());
		}), {});
		if (!TestNotNull(TEXT("Decoration added"), Decoration))
		{
			return;
		}
		const TArray<UMovieSceneSection*> HostedSections = UMovieSceneDecorationContainerExtensions::GetDecorationSections(Decoration);
		if (TestEqual(TEXT("Decoration hosts one section"), HostedSections.Num(), 1))
		{
			TestEqual(TEXT("Hosted section is the host section"), UMovieSceneDecorationContainerExtensions::GetDecorationHostSection(Decoration), HostedSections[0]);
			TestEqual(TEXT("Hosted section belongs to the decoration's sequence"), HostedSections[0]->GetTypedOuter<UMovieScene>(), MovieScene);
		}
		TestTrue(TEXT("The channel proxy exposes the weight channel"),
			UMovieSceneDecorationContainerExtensions::GetDecorationChannels(Decoration).ContainsByPredicate([](const UMovieSceneScriptingChannel* Channel)
			{
				return Channel && Channel->ChannelName == TEXT("WeightChannel");
			}));
		TestEqual(TEXT("One undo step recorded"), TestBuffer->GetQueueLength(), 1);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestNull(TEXT("Undo removes the decoration"), Layer->FindDecoration(UMovieSceneLayerWeightDecoration::StaticClass()));
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		UObject* Redone = Layer->FindDecoration(UMovieSceneLayerWeightDecoration::StaticClass());
		if (TestNotNull(TEXT("Redo restores the decoration"), Redone))
		{
			TestFalse(TEXT("Redo restores its section"), UMovieSceneDecorationContainerExtensions::GetDecorationSections(Redone).IsEmpty());
		}
	});

	It("rejects null bone-match reads with a structured error", [this]()
	{
		TestErrors(*this, TEXT("Null bone match"), CaptureErrors([this]()
		{
			TestFalse(TEXT("No bone match on invalid settings"), UMovieSceneRootMotionDecorationExtensions::GetBoneMatch(nullptr).bHasBoneMatch);
		}), { TEXT("null decoration object") });
	});

	It("fails async root-motion results for missing inputs without raising", [this]()
	{
		TStrongObjectPtr<UAsyncFunctionResultVoid> SetMatch;
		TStrongObjectPtr<UAsyncFunctionResultVoid> ClearMatch;
		TStrongObjectPtr<UAsyncFunctionResultVoid> Recenter;
		TStrongObjectPtr<UMovieSceneBoneMatchDiagnosticsAsyncResult> Diagnostics;
		TStrongObjectPtr<UMovieSceneMixerPoseAsyncResult> Pose;
		TestErrors(*this, TEXT("Async null inputs"), CaptureErrors([&SetMatch, &ClearMatch, &Recenter, &Diagnostics, &Pose]()
		{
			SetMatch.Reset(UMovieSceneRootMotionDecorationExtensions::SetBoneMatchAsync(
				nullptr, nullptr, NAME_None, nullptr, EBoneMatchTimeMode::AtCurrentTime));
			ClearMatch.Reset(UMovieSceneRootMotionDecorationExtensions::ClearBoneMatchAsync(nullptr, nullptr));
			Recenter.Reset(UMovieSceneRootMotionDecorationExtensions::RecenterRootTransformAsync(nullptr, nullptr));
			Diagnostics.Reset(UMovieSceneRootMotionDecorationExtensions::ComputeBoneMatchDiagnosticsAsync(
				nullptr, NAME_None, nullptr, EBoneMatchTimeMode::AtCurrentTime));
			Pose.Reset(UMovieSceneRootMotionDecorationExtensions::EvaluateMixerPoseAsync(
				nullptr, 0.0, TArray<FName>(), TArray<UMovieSceneSection*>(), TArray<UMovieSceneSection*>()));
		}), {});
		const TPair<const TCHAR*, const UAsyncFunctionResult*> Results[] = {
			{ TEXT("SetBoneMatch requires settings"), SetMatch.Get() },
			{ TEXT("ClearBoneMatch requires settings"), ClearMatch.Get() },
			{ TEXT("RecenterRootTransform requires settings"), Recenter.Get() },
			{ TEXT("ComputeBoneMatchDiagnostics requires a target section"), Diagnostics.Get() },
			{ TEXT("EvaluateMixerPose requires a mixer track"), Pose.Get() },
		};
		for (const TPair<const TCHAR*, const UAsyncFunctionResult*>& Entry : Results)
		{
			if (TestNotNull(Entry.Key, Entry.Value))
			{
				TestTrue(FString::Printf(TEXT("%s: complete"), Entry.Key), Entry.Value->bIsComplete);
				TestTrue(FString::Printf(TEXT("%s: error '%s'"), Entry.Key, *Entry.Value->Error), Entry.Value->Error.Contains(Entry.Key));
			}
		}
	});

	It("fails async root-motion results for hidden assets without raising", [this]()
	{
		const FName Owner(*FGuid::NewGuid().ToString());
		const FString FolderPath = FString::Printf(TEXT("/Game/Automation/AnimMixerAsyncPermissions/%s"), *Owner.ToString());
		TStrongObjectPtr<UPackage> Package(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
		FToolFixture Fixture(Package.Get());
		UMovieSceneAnimationMixerLayer* Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("Layer"), Layer))
		{
			return;
		}
		UMovieSceneFloatSection* Section = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*Section);
		const TStrongObjectPtr<UMovieSceneRootMotionSettingsDecoration> Settings(NewObject<UMovieSceneRootMotionSettingsDecoration>(Layer));
		Package->SetDirtyFlag(false);
		TSharedRef<FPathPermissionList> Visibility = IAssetTools::Get().GetFolderPermissionList();
		Visibility->AddDenyListItem(Owner, FolderPath);
		ON_SCOPE_EXIT
		{
			Visibility->UnregisterOwner(Owner);
		};

		TStrongObjectPtr<UAsyncFunctionResultVoid> SetMatch;
		TStrongObjectPtr<UAsyncFunctionResultVoid> ClearMatch;
		TStrongObjectPtr<UAsyncFunctionResultVoid> Recenter;
		TStrongObjectPtr<UMovieSceneBoneMatchDiagnosticsAsyncResult> Diagnostics;
		TStrongObjectPtr<UMovieSceneMixerPoseAsyncResult> Pose;
		TestErrors(*this, TEXT("Async hidden assets"), CaptureErrors(
			[&Fixture, &Settings, Section, &SetMatch, &ClearMatch, &Recenter, &Diagnostics, &Pose]()
		{
			SetMatch.Reset(UMovieSceneRootMotionDecorationExtensions::SetBoneMatchAsync(
				Settings.Get(), Section, TEXT("root"), nullptr, EBoneMatchTimeMode::AtCurrentTime));
			ClearMatch.Reset(UMovieSceneRootMotionDecorationExtensions::ClearBoneMatchAsync(Settings.Get(), Section));
			Recenter.Reset(UMovieSceneRootMotionDecorationExtensions::RecenterRootTransformAsync(Settings.Get(), Section));
			Diagnostics.Reset(UMovieSceneRootMotionDecorationExtensions::ComputeBoneMatchDiagnosticsAsync(
				Section, TEXT("root"), nullptr, EBoneMatchTimeMode::AtCurrentTime));
			Pose.Reset(UMovieSceneRootMotionDecorationExtensions::EvaluateMixerPoseAsync(
				Fixture.Track.Get(), 0.0, TArray<FName>(), TArray<UMovieSceneSection*>(), TArray<UMovieSceneSection*>()));
		}), {});
		const TPair<const TCHAR*, const UAsyncFunctionResult*> Results[] = {
			{ TEXT("SetBoneMatchAsync"), SetMatch.Get() },
			{ TEXT("ClearBoneMatchAsync"), ClearMatch.Get() },
			{ TEXT("RecenterRootTransformAsync"), Recenter.Get() },
			{ TEXT("ComputeBoneMatchDiagnosticsAsync"), Diagnostics.Get() },
			{ TEXT("EvaluateMixerPoseAsync"), Pose.Get() },
		};
		for (const TPair<const TCHAR*, const UAsyncFunctionResult*>& Entry : Results)
		{
			if (TestNotNull(Entry.Key, Entry.Value))
			{
				TestTrue(FString::Printf(TEXT("%s: complete"), Entry.Key), Entry.Value->bIsComplete);
				TestTrue(FString::Printf(TEXT("%s: access error '%s'"), Entry.Key, *Entry.Value->Error),
					Entry.Value->Error.Contains(TEXT("owning asset")));
			}
		}
		TestFalse(TEXT("No asset write"), Package->IsDirty());
	});

	It("fails bone-match diagnostics and pose evaluation without a focused Sequencer, without raising or logging", [this]()
	{
		FToolFixture Fixture;
		UMovieSceneFloatSection* Section = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*Section);

		TStrongObjectPtr<UMovieSceneBoneMatchDiagnosticsAsyncResult> Diagnostics;
		TStrongObjectPtr<UMovieSceneMixerPoseAsyncResult> Pose;
		TestErrors(*this, TEXT("Unfocused evaluation"), CaptureErrors([&Fixture, Section, &Diagnostics, &Pose]()
		{
			Diagnostics.Reset(UMovieSceneRootMotionDecorationExtensions::ComputeBoneMatchDiagnosticsAsync(
				Section, TEXT("root"), nullptr, EBoneMatchTimeMode::AtCurrentTime));
			Pose.Reset(UMovieSceneRootMotionDecorationExtensions::EvaluateMixerPoseAsync(
				Fixture.Track.Get(), 0.0, { FName(TEXT("root")) }, TArray<UMovieSceneSection*>(), TArray<UMovieSceneSection*>()));
		}), {});
		const TPair<const TCHAR*, const UAsyncFunctionResult*> Results[] = {
			{ TEXT("ComputeBoneMatchDiagnostics:"), Diagnostics.Get() },
			{ TEXT("EvaluateMixerPose:"), Pose.Get() },
		};
		for (const TPair<const TCHAR*, const UAsyncFunctionResult*>& Entry : Results)
		{
			if (TestNotNull(Entry.Key, Entry.Value))
			{
				TestTrue(FString::Printf(TEXT("%s complete"), Entry.Key), Entry.Value->bIsComplete);
				TestTrue(FString::Printf(TEXT("%s error '%s'"), Entry.Key, *Entry.Value->Error), Entry.Value->Error.Contains(Entry.Key));
			}
		}
	});

	It("undoes an added animation, an added child track and a transition replacement", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		FToolFixture Fixture;
		UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FGuid Binding = MovieScene->AddPossessable(TEXT("Animation mixer test object"), UObject::StaticClass());
		if (!TestTrue(TEXT("Mixer track belongs to binding"), MovieScene->AddGivenTrack(Fixture.Track.Get(), Binding)))
		{
			return;
		}
		TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(30));
		if (!TestNotNull(TEXT("Keyed animation"), Animation.Get()))
		{
			return;
		}
		FScopedTestTransactionBuffer TestBuffer;

		UMovieSceneSection* Added = nullptr;
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneAnimMixerToolTests", "AddAnimation", "Add animation"));
			FString Error;
			Added = AddSkeletalAnimation(Fixture.Track.Get(), 0, 0, Animation.Get(), Error);
		}
		if (!TestNotNull(TEXT("Added animation"), Added))
		{
			return;
		}
		TestEqual(TEXT("Section added"), Fixture.Track->GetAllSections().Num(), 1);
		if (TestEqual(TEXT("Exactly the added section is on the track"), Fixture.Track->GetAllSections().Num(), 1))
		{
			TestEqual(TEXT("Section is the added one"), Fixture.Track->GetAllSections()[0], Added);
		}
		TestEqual(TEXT("Section starts at the requested frame"), Added->GetInclusiveStartFrame(), FFrameNumber(0));
		if (const UMovieSceneSkeletalAnimationSection* AnimationSection = Cast<UMovieSceneSkeletalAnimationSection>(Added))
		{
			TestEqual(TEXT("Animation asset retained"), AnimationSection->Params.Animation.Get(), static_cast<UAnimSequenceBase*>(Animation.Get()));
		}
		TestTrue(TEXT("Undo of the animation"), GEditor->UndoTransaction());
		TestEqual(TEXT("Section removed"), Fixture.Track->GetAllSections().Num(), 0);
		TestEqual(TEXT("Layer removed"), Fixture.Track->GetLayers().Num(), 0);
		TestTrue(TEXT("Redo of the animation"), GEditor->RedoTransaction());
		if (TestEqual(TEXT("Section restored"), Fixture.Track->GetAllSections().Num(), 1))
		{
			TestEqual(TEXT("Restored section keeps its start"), Fixture.Track->GetAllSections()[0]->GetInclusiveStartFrame(), FFrameNumber(0));
		}
		TestTrue(TEXT("Undo again"), GEditor->UndoTransaction());

		UMovieSceneTrack* Child = nullptr;
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneAnimMixerToolTests", "AddChildTrack", "Add child track"));
			FString Error;
			Child = AddChildMixerTrack(Fixture.Track.Get(), 0, Error);
		}
		if (!TestNotNull(TEXT("Added child track"), Child))
		{
			return;
		}
		TestEqual(TEXT("Child registered with the binding"), CountBindingTracks(MovieScene, Binding), 2);
		TestTrue(TEXT("Undo of the child track"), GEditor->UndoTransaction());
		TestEqual(TEXT("Child unregistered from the binding"), CountBindingTracks(MovieScene, Binding), 1);
		TestEqual(TEXT("Child layer removed"), Fixture.Track->GetLayers().Num(), 0);

		UMovieSceneFloatSection* FromSection = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		FromSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(50000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*FromSection);
		UMovieSceneFloatSection* ToSection = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		ToSection->SetRange(TRange<FFrameNumber>(FFrameNumber(25000), FFrameNumber(75000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*ToSection);
		UMovieSceneAnimTransitionSectionBase* Original = Fixture.Track->FindTransitionForPair(FromSection, ToSection);
		if (!TestNotNull(TEXT("Transition fixture"), Original))
		{
			return;
		}
		UClass* ReplacementClass = Original->GetClass() == UMovieSceneAnimInertialDeadBlendTransitionSection::StaticClass()
			? UMovieSceneAnimCrossfadeTransitionSection::StaticClass()
			: UMovieSceneAnimInertialDeadBlendTransitionSection::StaticClass();
		UMovieSceneAnimTransitionSectionBase* Replacement = nullptr;
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneAnimMixerToolTests", "ChangeTransition", "Change transition"));
			Replacement = UMovieSceneAnimMixerTransitionExtensions::ChangeTransitionType(Original, ReplacementClass);
		}
		if (!TestNotNull(TEXT("Replacement"), Replacement))
		{
			return;
		}
		TestEqual(TEXT("Replacement is current"), Fixture.Track->FindTransitionForPair(FromSection, ToSection), Replacement);
		TestEqual(TEXT("Replacement type"), Replacement->GetClass(), ReplacementClass);
		TestEqual(TEXT("Replacement source"), Replacement->FromSection.Get(), static_cast<UMovieSceneSection*>(FromSection));
		TestEqual(TEXT("Replacement destination"), Replacement->ToSection.Get(), static_cast<UMovieSceneSection*>(ToSection));
		TestTrue(TEXT("Undo of the replacement"), GEditor->UndoTransaction());
		TestEqual(TEXT("Original transition restored"), Fixture.Track->FindTransitionForPair(FromSection, ToSection), Original);
		TestEqual(TEXT("Original source restored"), Original->FromSection.Get(), static_cast<UMovieSceneSection*>(FromSection));
		TestEqual(TEXT("Original destination restored"), Original->ToSection.Get(), static_cast<UMovieSceneSection*>(ToSection));
		TestFalse(TEXT("Replacement is no longer on the track"), Fixture.Track->GetAllSections().Contains(Replacement));
		TestTrue(TEXT("Redo of the replacement"), GEditor->RedoTransaction());
		const UMovieSceneAnimTransitionSectionBase* Redone = Fixture.Track->FindTransitionForPair(FromSection, ToSection);
		if (TestNotNull(TEXT("Replacement restored"), Redone))
		{
			TestEqual(TEXT("Restored replacement type"), Redone->GetClass(), ReplacementClass);
		}
	});

	It("removes a decoration by class, undoably, and resolves host section and channels", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		FToolFixture Fixture;
		UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FGuid Binding = MovieScene->AddPossessable(TEXT("Mixer test object"), UObject::StaticClass());
		if (!TestTrue(TEXT("Mixer binding"), MovieScene->AddGivenTrack(Fixture.Track.Get(), Binding)))
		{
			return;
		}
		UMovieSceneAnimationMixerLayer* Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("Layer"), Layer))
		{
			return;
		}
		UClass* WeightClass = UMovieSceneLayerWeightDecoration::StaticClass();
		UObject* Decoration = nullptr;
		TestErrors(*this, TEXT("Add decoration"), CaptureErrors([Layer, WeightClass, &Decoration]()
		{
			Decoration = UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(Layer, WeightClass);
		}), {});
		if (!TestNotNull(TEXT("Decoration"), Decoration))
		{
			return;
		}

		TArray<UMovieSceneSection*> Sections;
		UMovieSceneSection* Host = nullptr;
		TArray<UMovieSceneScriptingChannel*> Channels;
		TestErrors(*this, TEXT("Decoration reads"), CaptureErrors([Decoration, &Sections, &Host, &Channels]()
		{
			Sections = UMovieSceneDecorationContainerExtensions::GetDecorationSections(Decoration);
			Host = UMovieSceneDecorationContainerExtensions::GetDecorationHostSection(Decoration);
			Channels = UMovieSceneDecorationContainerExtensions::GetDecorationChannels(Decoration);
		}), {});
		if (TestEqual(TEXT("One hosted section"), Sections.Num(), 1))
		{
			TestEqual(TEXT("Host section is the hosted section"), Host, Sections[0]);
		}
		TestTrue(TEXT("Weight channel is reachable"), Channels.ContainsByPredicate([](const UMovieSceneScriptingChannel* Channel)
		{
			return Channel && Channel->ChannelName == TEXT("WeightChannel");
		}));

		FScopedTestTransactionBuffer TestBuffer;
		TestErrors(*this, TEXT("Remove decoration"), CaptureErrors([Layer, WeightClass]()
		{
			UMovieSceneDecorationContainerExtensions::RemoveDecoration(Layer, WeightClass);
		}), {});
		TestNull(TEXT("Decoration removed"), Layer->FindDecoration(WeightClass));
		TestEqual(TEXT("One undo step recorded"), TestBuffer.Buffer->GetQueueLength(), 1);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("Undo restores the decoration"), Layer->FindDecoration(WeightClass), Decoration);
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestNull(TEXT("Redo removes it again"), Layer->FindDecoration(WeightClass));
		TestErrors(*this, TEXT("Absent decoration"), CaptureErrors([Layer, WeightClass]()
		{
			UMovieSceneDecorationContainerExtensions::RemoveDecoration(Layer, WeightClass);
		}), {});
		TestEqual(TEXT("Removing an absent decoration records no step"), TestBuffer.Buffer->GetQueueLength(), 1);
	});

	It("names the null argument in decoration container errors", [this]()
	{
		FToolFixture Fixture;
		UMovieSceneAnimationMixerLayer* Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("Layer"), Layer))
		{
			return;
		}
		TestErrors(*this, TEXT("Null decoration container arguments"), CaptureErrors([Layer]()
		{
			UMovieSceneDecorationContainerExtensions::GetDecorations(nullptr);
			UMovieSceneDecorationContainerExtensions::FindDecoration(Layer, nullptr);
			UMovieSceneDecorationContainerExtensions::GetDecorationSections(nullptr);
			UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(nullptr, UMovieSceneLayerWeightDecoration::StaticClass());
			UMovieSceneDecorationContainerExtensions::RemoveDecoration(Layer, nullptr);
			UMovieSceneDecorationContainerExtensions::CreateAndAddDecorationSection(nullptr);
		}), {
			TEXT("(Container)"),
			TEXT("(DecorationClass)"),
			TEXT("(Decoration)"),
			TEXT("(Container)"),
			TEXT("(DecorationClass)"),
			TEXT("null decoration") });
	});

	It("refuses a second section on a single-section decoration, naming the reason", [this]()
	{
		FToolFixture Fixture;
		UMovieSceneAnimationMixerLayer* Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		UObject* Weight = Layer ? UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(Layer, UMovieSceneLayerWeightDecoration::StaticClass()) : nullptr;
		if (!TestNotNull(TEXT("Weight decoration"), Weight)
			|| !TestEqual(TEXT("One weight section"), UMovieSceneDecorationContainerExtensions::GetDecorationSections(Weight).Num(), 1))
		{
			return;
		}
		UMovieSceneSection* Second = nullptr;
		TestErrors(*this, TEXT("Second weight section"), CaptureErrors([Weight, &Second]()
		{
			Second = UMovieSceneDecorationContainerExtensions::CreateAndAddDecorationSection(Weight);
		}), { TEXT("hosts only one section") });
		TestNull(TEXT("No second section"), Second);
		TestEqual(TEXT("Still one weight section"), UMovieSceneDecorationContainerExtensions::GetDecorationSections(Weight).Num(), 1);
	});

	It("fails async root-motion writes for a Settings decoration of another section or without Sequencer, naming the reason", [this]()
	{
		FToolFixture Fixture;
		UMovieSceneAnimationMixerLayer* Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("Layer"), Layer))
		{
			return;
		}
		UMovieSceneFloatSection* Section = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*Section);
		const TStrongObjectPtr<UMovieSceneRootMotionSettingsDecoration> Foreign(NewObject<UMovieSceneRootMotionSettingsDecoration>(Layer));
		const TStrongObjectPtr<UMovieSceneRootMotionSettingsDecoration> Owned(NewObject<UMovieSceneRootMotionSettingsDecoration>(Section));

		const auto ExpectFailure = [this](const TCHAR* What, const UAsyncFunctionResult* Result, const TCHAR* Expected)
		{
			if (TestNotNull(What, Result))
			{
				TestTrue(FString::Printf(TEXT("%s: complete"), What), Result->bIsComplete);
				TestTrue(FString::Printf(TEXT("%s: error '%s' contains '%s'"), What, *Result->Error, Expected), Result->Error.Contains(Expected));
			}
		};
		TStrongObjectPtr<UAsyncFunctionResultVoid> ForeignSet;
		TStrongObjectPtr<UAsyncFunctionResultVoid> ForeignClear;
		TStrongObjectPtr<UAsyncFunctionResultVoid> ForeignRecenter;
		TStrongObjectPtr<UAsyncFunctionResultVoid> OwnedSet;
		TStrongObjectPtr<UAsyncFunctionResultVoid> OwnedClear;
		TStrongObjectPtr<UAsyncFunctionResultVoid> OwnedRecenter;
		TestErrors(*this, TEXT("Async mismatches"), CaptureErrors([&ForeignSet, &ForeignClear, &ForeignRecenter, &OwnedSet, &OwnedClear, &OwnedRecenter, &Foreign, &Owned, Section]()
		{
			ForeignSet.Reset(UMovieSceneRootMotionDecorationExtensions::SetBoneMatchAsync(
				Foreign.Get(), Section, TEXT("root"), nullptr, EBoneMatchTimeMode::AtCurrentTime));
			ForeignClear.Reset(UMovieSceneRootMotionDecorationExtensions::ClearBoneMatchAsync(Foreign.Get(), Section));
			ForeignRecenter.Reset(UMovieSceneRootMotionDecorationExtensions::RecenterRootTransformAsync(Foreign.Get(), Section));
			OwnedSet.Reset(UMovieSceneRootMotionDecorationExtensions::SetBoneMatchAsync(
				Owned.Get(), Section, TEXT("root"), nullptr, EBoneMatchTimeMode::AtCurrentTime));
			OwnedClear.Reset(UMovieSceneRootMotionDecorationExtensions::ClearBoneMatchAsync(Owned.Get(), Section));
			OwnedRecenter.Reset(UMovieSceneRootMotionDecorationExtensions::RecenterRootTransformAsync(Owned.Get(), Section));
		}), {});
		ExpectFailure(TEXT("Foreign set"), ForeignSet.Get(), TEXT("Root Motion Settings decoration of TargetSection"));
		ExpectFailure(TEXT("Foreign clear"), ForeignClear.Get(), TEXT("Root Motion Settings decoration of Section"));
		ExpectFailure(TEXT("Foreign recenter"), ForeignRecenter.Get(), TEXT("Root Motion Settings decoration of Section"));
		ExpectFailure(TEXT("Owned set"), OwnedSet.Get(), TEXT("SetBoneMatch:"));
		ExpectFailure(TEXT("Owned clear"), OwnedClear.Get(), TEXT("ClearBoneMatch:"));
		ExpectFailure(TEXT("Owned recenter"), OwnedRecenter.Get(), TEXT("RecenterRootTransform:"));
		TestFalse(TEXT("Foreign settings gained no bone match"), UMovieSceneRootMotionDecorationExtensions::GetBoneMatch(Foreign.Get()).bHasBoneMatch);
	});

	It("removes a decoration it added and raises when the provider does not register its section", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		FToolFixture Fixture;
		UMovieSceneAnimationMixerLayer* Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("Layer"), Layer))
		{
			return;
		}
		UClass* ProviderClass = UMovieSceneUnregisteredSectionTestDecoration::StaticClass();
		FScopedTestTransactionBuffer TestBuffer;

		UObject* Result = Layer;
		TestErrors(*this, TEXT("Unregistered section on a new decoration"), CaptureErrors([Layer, ProviderClass, &Result]()
		{
			Result = UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(Layer, ProviderClass);
		}), { TEXT("did not register") });
		TestNull(TEXT("Nothing is returned"), Result);
		TestNull(TEXT("The decoration the call added is removed again"), Layer->FindDecoration(ProviderClass));
		TestEqual(TEXT("The failed call leaves no undo step"), TestBuffer.Buffer->GetQueueLength(), 0);

		UObject* Existing = Layer->GetOrCreateDecoration(ProviderClass);
		if (!TestNotNull(TEXT("Pre-existing decoration"), Existing))
		{
			return;
		}
		Result = Layer;
		TestErrors(*this, TEXT("Unregistered section on an existing decoration"), CaptureErrors([Layer, ProviderClass, &Result]()
		{
			Result = UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(Layer, ProviderClass);
		}), { TEXT("did not register") });
		TestNull(TEXT("Nothing is returned for the existing decoration"), Result);
		TestEqual(TEXT("A decoration the caller already had is kept"), Layer->FindDecoration(ProviderClass), Existing);
	});

	It("returns the decoration without error when the provider declines to create a section", [this]()
	{
		FToolFixture Fixture;
		UMovieSceneAnimationMixerLayer* Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("Layer"), Layer))
		{
			return;
		}
		UClass* ProviderClass = UMovieSceneDecliningSectionTestDecoration::StaticClass();
		UObject* Result = nullptr;
		TestErrors(*this, TEXT("Declined section"), CaptureErrors([Layer, ProviderClass, &Result]()
		{
			Result = UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(Layer, ProviderClass);
		}), {});
		if (TestNotNull(TEXT("Decoration"), Result))
		{
			TestEqual(TEXT("Decoration is on the layer"), Layer->FindDecoration(ProviderClass), Result);
			TestTrue(TEXT("No section was hosted"), UMovieSceneDecorationContainerExtensions::GetDecorationSections(Result).IsEmpty());
		}
	});

	It("rejects an abstract decoration class before creating anything", [this]()
	{
		FToolFixture Fixture;
		UMovieSceneAnimationMixerLayer* Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
		if (!TestNotNull(TEXT("Layer"), Layer))
		{
			return;
		}
		UClass* AbstractClass = UMovieSceneAnimTransitionSectionBase::StaticClass();
		if (!TestTrue(TEXT("The fixture class is abstract"), AbstractClass->HasAnyClassFlags(CLASS_Abstract)))
		{
			return;
		}
		const int32 DecorationsBefore = UMovieSceneDecorationContainerExtensions::GetDecorations(Layer).Num();
		UObject* Result = Layer;
		TestErrors(*this, TEXT("Abstract decoration class"), CaptureErrors([Layer, AbstractClass, &Result]()
		{
			Result = UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(Layer, AbstractClass);
		}), { TEXT("nonabstract") });
		TestNull(TEXT("Nothing is returned"), Result);
		TestNull(TEXT("No decoration of that class exists"), Layer->FindDecoration(AbstractClass));
		TestEqual(TEXT("The layer's decorations are unchanged"), UMovieSceneDecorationContainerExtensions::GetDecorations(Layer).Num(), DecorationsBefore);
	});

	It("keeps a caller's earlier edits undoable when AddDecorationWithSections fails inside the caller's transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		FToolFixture Fixture;
		FScopedTestTransactionBuffer TestBuffer;
		UClass* ProviderClass = UMovieSceneUnregisteredSectionTestDecoration::StaticClass();
		UMovieSceneAnimationMixerLayer* Layer = nullptr;
		{
			FScopedTransaction Outer(NSLOCTEXT("MovieSceneAnimMixerToolTests", "OuterEdits", "Caller edits"));
			Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
			TestErrors(*this, TEXT("Failure inside a caller's transaction"), CaptureErrors([Layer, ProviderClass]()
			{
				UMovieSceneDecorationContainerExtensions::AddDecorationWithSections(Layer, ProviderClass);
			}), { TEXT("did not register") });
		}
		if (!TestNotNull(TEXT("Layer added by the caller"), Layer))
		{
			return;
		}
		TestNull(TEXT("The failed add left no decoration"), Layer->FindDecoration(ProviderClass));
		TestEqual(TEXT("The caller's transaction is still recorded"), TestBuffer.Buffer->GetQueueLength(), 1);
		TestTrue(TEXT("Undo of the caller's transaction"), GEditor->UndoTransaction());
		TestEqual(TEXT("The caller's earlier edit is undone"), Fixture.Track->GetLayers().Num(), 0);
	});

	It("fails an async pose evaluation whose include-only list holds a null section instead of evaluating everything", [this]()
	{
		FToolFixture Fixture;
		TStrongObjectPtr<UMovieSceneMixerPoseAsyncResult> Pose;
		TestErrors(*this, TEXT("Null include-only entry"), CaptureErrors([&Fixture, &Pose]()
		{
			Pose.Reset(UMovieSceneRootMotionDecorationExtensions::EvaluateMixerPoseAsync(
				Fixture.Track.Get(), 0.0, TArray<FName>(), TArray<UMovieSceneSection*>{ nullptr }, TArray<UMovieSceneSection*>()));
		}), {});
		if (TestNotNull(TEXT("Pose result"), Pose.Get()))
		{
			TestTrue(TEXT("The result completes immediately"), Pose->bIsComplete);
			TestTrue(FString::Printf(TEXT("Error '%s' names the null section"), *Pose->Error), Pose->Error.Contains(TEXT("null section")));
			TestFalse(TEXT("The pose is not valid"), Pose->Value.bIsValid);
		}
	});

	It("changes a transition's type in one undo step and keeps its endpoints", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		FToolFixture Fixture;
		UMovieSceneFloatSection* FromSection = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		FromSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(50000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*FromSection);
		UMovieSceneFloatSection* ToSection = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
		ToSection->SetRange(TRange<FFrameNumber>(FFrameNumber(25000), FFrameNumber(75000)));
		Fixture.Track->UMovieSceneTrack::AddSection(*ToSection);
		UMovieSceneAnimTransitionSectionBase* Original = Fixture.Track->FindTransitionForPair(FromSection, ToSection);
		if (!TestNotNull(TEXT("Transition fixture"), Original))
		{
			return;
		}
		UClass* ReplacementClass = Original->GetClass() == UMovieSceneAnimInertialDeadBlendTransitionSection::StaticClass()
			? UMovieSceneAnimCrossfadeTransitionSection::StaticClass()
			: UMovieSceneAnimInertialDeadBlendTransitionSection::StaticClass();
		FScopedTestTransactionBuffer TestBuffer;
		const UMovieSceneAnimTransitionSectionBase* Replacement = UMovieSceneAnimMixerTransitionExtensions::ChangeTransitionType(Original, ReplacementClass);
		if (!TestNotNull(TEXT("Replacement"), Replacement))
		{
			return;
		}
		TestEqual(TEXT("The call records exactly one undo step"), TestBuffer.Buffer->GetQueueLength(), 1);
		TestEqual(TEXT("Replacement source"), Replacement->FromSection.Get(), static_cast<UMovieSceneSection*>(FromSection));
		TestEqual(TEXT("Replacement destination"), Replacement->ToSection.Get(), static_cast<UMovieSceneSection*>(ToSection));
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("Undo restores the original transition"), Fixture.Track->FindTransitionForPair(FromSection, ToSection), Original);
		TestEqual(TEXT("Exactly the two sections and the transition remain"), Fixture.Track->GetAllSections().Num(), 3);
	});

	It("refreshes a host section's channels when a section-level decoration is removed", [this]()
	{
		FToolFixture Fixture;
		UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
		const FGuid Binding = MovieScene->AddPossessable(TEXT("Animation mixer test object"), UObject::StaticClass());
		if (!TestTrue(TEXT("Mixer track belongs to binding"), MovieScene->AddGivenTrack(Fixture.Track.Get(), Binding)))
		{
			return;
		}
		TStrongObjectPtr<UAnimSequence> Animation(MakeTimedAnimation(30));
		if (!TestNotNull(TEXT("Keyed animation"), Animation.Get()))
		{
			return;
		}
		UMovieSceneSection* Section = Fixture.Track->AddNewAnimationOnRow(FFrameNumber(0), Animation.Get(), 0);
		if (!TestNotNull(TEXT("Animation section"), Section))
		{
			return;
		}
		// Mixer animation sections receive their Root Motion Settings decoration when they are added.
		UClass* SettingsClass = UMovieSceneRootMotionSettingsDecoration::StaticClass();
		UObject* Decoration = Section->FindDecoration(SettingsClass);
		if (!TestNotNull(TEXT("The animation section hosts a Root Motion Settings decoration"), Decoration))
		{
			return;
		}
		const auto HasModeChannel = [Section]()
		{
			return UMovieSceneSectionExtensions::GetAllChannels(Section).ContainsByPredicate([](const UMovieSceneScriptingChannel* Channel)
			{
				return Channel && Channel->ChannelName == TEXT("Root Mode");
			});
		};
		const int32 ChannelsWithDecoration = UMovieSceneSectionExtensions::GetAllChannels(Section).Num();
		TestTrue(TEXT("The decoration contributes channels to its host section"), HasModeChannel());
		TestErrors(*this, TEXT("Remove section-level decoration"), CaptureErrors([Section, SettingsClass]()
		{
			UMovieSceneDecorationContainerExtensions::RemoveDecoration(Section, SettingsClass);
		}), {});
		TestNull(TEXT("Decoration removed"), Section->FindDecoration(SettingsClass));
		TestFalse(TEXT("The host section no longer lists the removed decoration's channels"), HasModeChannel());
		TestTrue(TEXT("Only the decoration's channels left the section"),
			UMovieSceneSectionExtensions::GetAllChannels(Section).Num() < ChannelsWithDecoration
			&& UMovieSceneSectionExtensions::GetAllChannels(Section).Num() > 0);
	});

	It("removes a middle layer with its sections and transitions and moves the layers above down", [this]()
	{
		FLayerRemovalFixture Setup;
		if (!TestTrue(TEXT("Keyed animation on a bound mixer track"), Setup.IsReady()))
		{
			return;
		}
		UMovieSceneAnimationMixerTrack* Track = Setup.Fixture.Track.Get();
		UMovieSceneSection* Bottom = Setup.AddAnimationOnLayer(0);
		UMovieSceneSection* MiddleFirst = Setup.AddAnimationOnLayer(1, 0);
		UMovieSceneSection* MiddleSecond = Setup.AddAnimationOnLayer(1, 10000);
		UMovieSceneSection* Top = Setup.AddAnimationOnLayer(2);
		if (!TestNotNull(TEXT("Bottom"), Bottom) || !TestNotNull(TEXT("Middle first"), MiddleFirst)
			|| !TestNotNull(TEXT("Middle second"), MiddleSecond) || !TestNotNull(TEXT("Top"), Top)
			|| !TestEqual(TEXT("Three layers"), Track->GetLayers().Num(), 3))
		{
			return;
		}
		UMovieSceneAnimationMixerLayer* BottomLayer = Track->GetLayer(0);
		UMovieSceneAnimationMixerLayer* TopLayer = Track->GetLayer(2);
		TestNotNull(TEXT("The overlapping middle sections share a transition"), Track->FindTransitionForPair(MiddleFirst, MiddleSecond));

		TestErrors(*this, TEXT("Remove the middle layer"), CaptureErrors([Track]()
		{
			UMovieSceneAnimMixerTrackExtensions::RemoveLayer(Track, 1);
		}), {});

		if (TestEqual(TEXT("Two layers remain"), Track->GetLayers().Num(), 2))
		{
			TestEqual(TEXT("The bottom layer keeps its place"), Track->GetLayer(0), BottomLayer);
			TestEqual(TEXT("The top layer moved down"), Track->GetLayer(1), TopLayer);
			TestEqual(TEXT("The moved layer reports its new index"), TopLayer->GetLayerIndex(), 1);
		}
		TestEqual(TEXT("The bottom section keeps its row"), Bottom->GetRowIndex(), 0);
		TestEqual(TEXT("The top section moved down a row"), Top->GetRowIndex(), 1);
		TestEqual(TEXT("Only the surviving sections remain on the track"), Track->GetAllSections().Num(), 2);
		TestTrue(TEXT("Bottom survives"), Track->GetAllSections().Contains(Bottom));
		TestTrue(TEXT("Top survives"), Track->GetAllSections().Contains(Top));
		TestFalse(TEXT("The removed layer's first section is gone"), Track->GetAllSections().Contains(MiddleFirst));
		TestFalse(TEXT("The removed layer's second section is gone"), Track->GetAllSections().Contains(MiddleSecond));
		TestTrue(TEXT("The moved layer still holds its section"), UMovieSceneAnimMixerLayerExtensions::GetSections(TopLayer) == TArray<UMovieSceneSection*>{ Top });
	});

	It("removes a layer's child track with the layer", [this]()
	{
		FLayerRemovalFixture Setup;
		if (!TestTrue(TEXT("Keyed animation on a bound mixer track"), Setup.IsReady()))
		{
			return;
		}
		UMovieSceneAnimationMixerTrack* Track = Setup.Fixture.Track.Get();
		UMovieScene* MovieScene = Setup.Fixture.Sequence->GetMovieScene();
		UMovieSceneSection* Bottom = Setup.AddAnimationOnLayer(0);
		UMovieSceneTrack* Child = Track->AddChildTrack(Setup.Binding, UMovieSceneFloatTrack::StaticClass(), 1);
		if (!TestNotNull(TEXT("Bottom"), Bottom) || !TestNotNull(TEXT("Child track"), Child))
		{
			return;
		}
		TestEqual(TEXT("The child track is bound"), CountBindingTracks(MovieScene, Setup.Binding), 2);
		TestErrors(*this, TEXT("Remove the child track's layer"), CaptureErrors([Track]()
		{
			UMovieSceneAnimMixerTrackExtensions::RemoveLayer(Track, 1);
		}), {});
		TestEqual(TEXT("One layer remains"), Track->GetLayers().Num(), 1);
		TestEqual(TEXT("The child track left the binding"), CountBindingTracks(MovieScene, Setup.Binding), 1);
		TestFalse(TEXT("The track no longer treats it as a child"), Track->IsChildTrack(Child));
		TestTrue(TEXT("The bottom section is untouched"), Track->GetAllSections().Contains(Bottom));
	});

	It("rejects an out-of-range layer removal without changing the track", [this]()
	{
		FLayerRemovalFixture Setup;
		if (!TestTrue(TEXT("Keyed animation on a bound mixer track"), Setup.IsReady()))
		{
			return;
		}
		UMovieSceneAnimationMixerTrack* Track = Setup.Fixture.Track.Get();
		UMovieSceneSection* Bottom = Setup.AddAnimationOnLayer(0);
		UMovieSceneSection* Top = Setup.AddAnimationOnLayer(1);
		if (!TestNotNull(TEXT("Bottom"), Bottom) || !TestNotNull(TEXT("Top"), Top))
		{
			return;
		}
		TestErrors(*this, TEXT("Out-of-range layer indices"), CaptureErrors([Track]()
		{
			UMovieSceneAnimMixerTrackExtensions::RemoveLayer(Track, -1);
			UMovieSceneAnimMixerTrackExtensions::RemoveLayer(Track, 2);
			UMovieSceneAnimMixerTrackExtensions::RemoveLayer(nullptr, 0);
		}), { TEXT("between zero and the layer count"), TEXT("between zero and the layer count"), TEXT("null") });
		TestEqual(TEXT("Both layers remain"), Track->GetLayers().Num(), 2);
		TestEqual(TEXT("Both sections remain"), Track->GetAllSections().Num(), 2);
		TestEqual(TEXT("The bottom row is unchanged"), Bottom->GetRowIndex(), 0);
		TestEqual(TEXT("The top row is unchanged"), Top->GetRowIndex(), 1);
	});

	It("undoes a layer removal back to the exact prior layers and sections", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		FLayerRemovalFixture Setup;
		if (!TestTrue(TEXT("Keyed animation on a bound mixer track"), Setup.IsReady()))
		{
			return;
		}
		UMovieSceneAnimationMixerTrack* Track = Setup.Fixture.Track.Get();
		UMovieSceneSection* Bottom = Setup.AddAnimationOnLayer(0);
		UMovieSceneSection* Middle = Setup.AddAnimationOnLayer(1);
		UMovieSceneSection* Top = Setup.AddAnimationOnLayer(2);
		if (!TestNotNull(TEXT("Bottom"), Bottom) || !TestNotNull(TEXT("Middle"), Middle) || !TestNotNull(TEXT("Top"), Top))
		{
			return;
		}
		const TArray<UMovieSceneAnimationMixerLayer*> LayersBefore = UMovieSceneAnimMixerTrackExtensions::GetLayers(Track);
		FScopedTestTransactionBuffer TestBuffer;
		TestErrors(*this, TEXT("Remove the middle layer"), CaptureErrors([Track]()
		{
			UMovieSceneAnimMixerTrackExtensions::RemoveLayer(Track, 1);
		}), {});
		TestEqual(TEXT("One undo step recorded"), TestBuffer.Buffer->GetQueueLength(), 1);
		TestEqual(TEXT("The layer is removed"), Track->GetLayers().Num(), 2);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("The same layers return in order"), UMovieSceneAnimMixerTrackExtensions::GetLayers(Track) == LayersBefore);
		TestEqual(TEXT("All three sections return"), Track->GetAllSections().Num(), 3);
		TestEqual(TEXT("Bottom row restored"), Bottom->GetRowIndex(), 0);
		TestEqual(TEXT("Middle row restored"), Middle->GetRowIndex(), 1);
		TestEqual(TEXT("Top row restored"), Top->GetRowIndex(), 2);
		TestTrue(TEXT("The middle layer holds its section again"),
			UMovieSceneAnimMixerLayerExtensions::GetSections(LayersBefore[1]) == TArray<UMovieSceneSection*>{ Middle });
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestEqual(TEXT("Redo removes the layer again"), Track->GetLayers().Num(), 2);
		TestEqual(TEXT("Redo moves the top section down"), Top->GetRowIndex(), 1);
	});

	It("refuses a layer removal on a read-only movie scene", [this]()
	{
		FLayerRemovalFixture Setup;
		if (!TestTrue(TEXT("Keyed animation on a bound mixer track"), Setup.IsReady()))
		{
			return;
		}
		UMovieSceneAnimationMixerTrack* Track = Setup.Fixture.Track.Get();
		UMovieSceneSection* Bottom = Setup.AddAnimationOnLayer(0);
		if (!TestNotNull(TEXT("Bottom"), Bottom))
		{
			return;
		}
		Setup.Fixture.Sequence->GetMovieScene()->SetReadOnly(true);
		TestErrors(*this, TEXT("Read-only removal"), CaptureErrors([Track]()
		{
			UMovieSceneAnimMixerTrackExtensions::RemoveLayer(Track, 0);
		}), { TEXT("read-only") });
		Setup.Fixture.Sequence->GetMovieScene()->SetReadOnly(false);
		TestEqual(TEXT("The layer remains"), Track->GetLayers().Num(), 1);
		TestTrue(TEXT("Its section remains"), Track->GetAllSections().Contains(Bottom));
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("denies hidden asset synchronous root-motion operations") : TEXT("denies synchronous root-motion writes on a read-only asset"), [this, bHidden]()
		{
			const FName Owner(*FGuid::NewGuid().ToString());
			const FString FolderPath = FString::Printf(TEXT("/Game/Automation/AnimMixerSyncPermissions/%s"), *Owner.ToString());
			TStrongObjectPtr<UPackage> Package(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			FToolFixture Fixture(Package.Get());
			UMovieSceneAnimationMixerLayer* Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
			if (!TestNotNull(TEXT("Layer"), Layer))
			{
				return;
			}
			UMovieSceneFloatSection* Section = NewObject<UMovieSceneFloatSection>(Fixture.Track.Get(), NAME_None, RF_Transactional);
			Section->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000)));
			Fixture.Track->UMovieSceneTrack::AddSection(*Section);
			const TStrongObjectPtr<UMovieSceneRootMotionSettingsDecoration> Settings(NewObject<UMovieSceneRootMotionSettingsDecoration>(Section));
			Package->SetDirtyFlag(false);
			IAssetTools& AssetTools = IAssetTools::Get();
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? AssetTools.GetFolderPermissionList() : AssetTools.GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Owner, FolderPath);
			ON_SCOPE_EXIT
			{
				Permissions->UnregisterOwner(Owner);
			};

			bool bSet = true;
			bool bCleared = true;
			bool bRecentered = true;
			const TArray<FString> Errors = CaptureErrors([&bSet, &bCleared, &bRecentered, &Settings, &Fixture, Section, bHidden]()
			{
				bSet = UMovieSceneRootMotionDecorationExtensions::SetBoneMatch(
					Settings.Get(), Section, TEXT("root"), nullptr, EBoneMatchTimeMode::AtCurrentTime);
				bCleared = UMovieSceneRootMotionDecorationExtensions::ClearBoneMatch(Settings.Get(), Section);
				bRecentered = UMovieSceneRootMotionDecorationExtensions::RecenterRootTransform(Settings.Get(), Section);
				if (bHidden)
				{
					UMovieSceneRootMotionDecorationExtensions::ComputeBoneMatchDiagnostics(
						Section, TEXT("root"), nullptr, EBoneMatchTimeMode::AtCurrentTime);
					UMovieSceneRootMotionDecorationExtensions::EvaluateMixerPose(
						Fixture.Track.Get(), 0.0, TArray<FName>(), TArray<UMovieSceneSection*>(), TArray<UMovieSceneSection*>());
				}
			});
			TestFalse(TEXT("Set denied"), bSet);
			TestFalse(TEXT("Clear denied"), bCleared);
			TestFalse(TEXT("Recenter denied"), bRecentered);
			if (bHidden)
			{
				TestErrors(*this, TEXT("Hidden asset"), Errors,
					{ TEXT("owning asset"), TEXT("owning asset"), TEXT("owning asset"), TEXT("owning asset"), TEXT("owning asset") });
			}
			else
			{
				TestErrors(*this, TEXT("Read-only asset"), Errors, { TEXT("read-only"), TEXT("read-only"), TEXT("read-only") });
			}
			TestFalse(TEXT("No asset write"), Package->IsDirty());
		});
	}

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("denies hidden asset reads and writes") : TEXT("allows read-only asset reads but denies writes"), [this, bHidden]()
		{
			const FName Owner(*FGuid::NewGuid().ToString());
			const FString FolderPath = FString::Printf(TEXT("/Game/Automation/AnimMixerToolPermissions/%s"), *Owner.ToString());
			TStrongObjectPtr<UPackage> Package(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			FToolFixture Fixture(Package.Get());
			UMovieSceneAnimationMixerLayer* Layer = UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get());
			if (!TestNotNull(TEXT("Initial layer"), Layer))
			{
				return;
			}
			const TStrongObjectPtr<UMovieSceneRootMotionSettingsDecoration> Settings(NewObject<UMovieSceneRootMotionSettingsDecoration>(Layer));
			Package->SetDirtyFlag(false);
			IAssetTools& AssetTools = IAssetTools::Get();
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? AssetTools.GetFolderPermissionList() : AssetTools.GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Owner, FolderPath);
			const TArray<FString> Errors = CaptureErrors([this, &Fixture, &Settings, Layer, bHidden]()
			{
				TestEqual(TEXT("Read result"), UMovieSceneAnimMixerTrackExtensions::GetLayerCount(Fixture.Track.Get()), bHidden ? 0 : 1);
				TestFalse(TEXT("No stored bone match"), UMovieSceneRootMotionDecorationExtensions::GetBoneMatch(Settings.Get()).bHasBoneMatch);
				TestNull(TEXT("Layer add denied"), UMovieSceneAnimMixerTrackExtensions::AddLayer(Fixture.Track.Get()));
				UMovieSceneAnimMixerLayerExtensions::SetDisplayName(Layer, FText::FromString(TEXT("Denied")));
			});
			if (bHidden)
			{
				TestErrors(*this, TEXT("Hidden asset"), Errors,
					{ TEXT("owning asset"), TEXT("owning asset"), TEXT("owning asset"), TEXT("owning asset") });
			}
			else
			{
				TestErrors(*this, TEXT("Read-only asset"), Errors, { TEXT("read-only"), TEXT("read-only") });
			}
			TestEqual(TEXT("Native membership unchanged"), Fixture.Track->GetLayers().Num(), 1);
			TestFalse(TEXT("No asset write"), Package->IsDirty());
			Permissions->UnregisterOwner(Owner);
		});
	}
}

namespace UE::MovieSceneAnimMixerScripting::Tests
{
	/** A persistent level sequence holding a mixer track, opened in Sequencer for the fixture's lifetime. */
	struct FOpenMixerSequenceFixture
	{
		FOpenMixerSequenceFixture()
		{
			const FString FolderPath = FString::Printf(TEXT("/Game/Automation/AnimMixerAsyncCancel/%s"), *FGuid::NewGuid().ToString());
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();
			Track.Reset(NewObject<UMovieSceneAnimationMixerTrack>(Sequence->GetMovieScene(), NAME_None, RF_Transactional));
			Package->SetDirtyFlag(false);
			bOpened = ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence.Get());
			Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		}

		~FOpenMixerSequenceFixture()
		{
			if (bOpened)
			{
				ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
			}
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		bool IsOpen() const
		{
			const TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin();
			return bOpened && PinnedSequencer && PinnedSequencer->GetRootMovieSceneSequence() == Sequence.Get();
		}

		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneAnimationMixerTrack> Track;
		/** Weak because Sequencer requires its owner to hold the only persistent reference. */
		TWeakPtr<ISequencer> Sequencer;
		bool bOpened = false;
	};

	/** Waits for a canceled async root-motion result, then checks that the wrapper surfaced the cancellation. */
	class FCheckCanceledEvaluation final : public IAutomationLatentCommand
	{
	public:
		FCheckCanceledEvaluation(FAutomationTestBase* InTest, TUniquePtr<FOpenMixerSequenceFixture> InFixture, UAsyncFunctionResult* InResult)
			: Test(InTest)
			, Fixture(MoveTemp(InFixture))
			, Result(InResult)
			, Deadline(FPlatformTime::Seconds() + 10.0)
		{
		}

		virtual bool Update() override
		{
			const bool bTimedOut = FPlatformTime::Seconds() >= Deadline;
			if (!bTimedOut && !Result->bIsComplete)
			{
				return false;
			}
			Test->TestFalse(TEXT("The canceled evaluation finishes within ten seconds"), bTimedOut);
			Test->TestTrue(TEXT("The result is canceled"), Result->IsCanceled());
			Test->TestTrue(FString::Printf(TEXT("The result reports the cancellation: '%s'"), *Result->Error), Result->Error.Contains(TEXT("canceled")));
			Fixture.Reset();
			return true;
		}

	private:
		FAutomationTestBase* Test;
		TUniquePtr<FOpenMixerSequenceFixture> Fixture;
		TStrongObjectPtr<UAsyncFunctionResult> Result;
		double Deadline;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAnimMixerAsyncCancelTests,
	"AI.Sequencer.MovieSceneAnimMixerTools.AsyncCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMovieSceneAnimMixerAsyncCancelTests::RunTest(const FString& Parameters)
{
	using namespace UE::MovieSceneAnimMixerScripting::Tests;
	TUniquePtr<FOpenMixerSequenceFixture> Fixture = MakeUnique<FOpenMixerSequenceFixture>();
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture->IsOpen()))
	{
		return false;
	}

	TStrongObjectPtr<UMovieSceneMixerPoseAsyncResult> Result(UMovieSceneRootMotionDecorationExtensions::EvaluateMixerPoseAsync(
		Fixture->Track.Get(), 0.0, TArray<FName>(), TArray<UMovieSceneSection*>(), TArray<UMovieSceneSection*>()));
	if (!TestNotNull(TEXT("Pose result"), Result.Get()) || !TestFalse(TEXT("The evaluation is pending"), Result->bIsComplete))
	{
		return false;
	}

	UE::AsyncFunctionResult::FCancellationSource Source = MakeShared<UE::Tasks::FCancellationToken>();
	UE::AsyncFunctionResult::FAsyncFunctionResultContext Context;
	Context.CancellationToken = Source;
	Result->SetToolCallContext(MoveTemp(Context));
	Source->Cancel();

	UAsyncFunctionResult* Pending = Result.Get();
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckCanceledEvaluation>(this, MoveTemp(Fixture), Pending));
	return true;
}

namespace UE::MovieSceneAnimMixerScripting::Tests
{
	/** Waits for async results that must fail, then checks each reports its specific reason. */
	class FCheckAsyncFailures final : public IAutomationLatentCommand
	{
	public:
		struct FExpectation
		{
			TStrongObjectPtr<UAsyncFunctionResult> Result;
			FString ExpectedText;
		};

		FCheckAsyncFailures(FAutomationTestBase* InTest, TUniquePtr<FOpenMixerSequenceFixture> InFixture, TArray<FExpectation>&& InExpectations)
			: Test(InTest)
			, Fixture(MoveTemp(InFixture))
			, Expectations(MoveTemp(InExpectations))
			, Deadline(FPlatformTime::Seconds() + 10.0)
		{
		}

		virtual bool Update() override
		{
			const bool bTimedOut = FPlatformTime::Seconds() >= Deadline;
			const bool bAllComplete = Algo::AllOf(Expectations, [](const FExpectation& Expectation)
			{
				return Expectation.Result->bIsComplete;
			});
			if (!bTimedOut && !bAllComplete)
			{
				return false;
			}
			Test->TestFalse(TEXT("The failing evaluations finish within ten seconds"), bTimedOut);
			for (const FExpectation& Expectation : Expectations)
			{
				Test->TestTrue(FString::Printf(TEXT("Error '%s' contains '%s'"), *Expectation.Result->Error, *Expectation.ExpectedText),
					Expectation.Result->Error.Contains(Expectation.ExpectedText));
			}
			Fixture.Reset();
			return true;
		}

	private:
		FAutomationTestBase* Test;
		TUniquePtr<FOpenMixerSequenceFixture> Fixture;
		TArray<FExpectation> Expectations;
		double Deadline;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneAnimMixerAsyncDestroyedSectionTests,
	"AI.Sequencer.MovieSceneAnimMixerTools.AsyncDestroyedSections",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FMovieSceneAnimMixerAsyncDestroyedSectionTests::RunTest(const FString& Parameters)
{
	using namespace UE::MovieSceneAnimMixerScripting::Tests;
	TUniquePtr<FOpenMixerSequenceFixture> Fixture = MakeUnique<FOpenMixerSequenceFixture>();
	if (!TestTrue(TEXT("The fixture sequence is open in Sequencer"), Fixture->IsOpen()))
	{
		return false;
	}
	UMovieSceneFloatSection* Target = NewObject<UMovieSceneFloatSection>(Fixture->Track.Get(), NAME_None, RF_Transactional);
	Target->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000)));
	Fixture->Track->UMovieSceneTrack::AddSection(*Target);
	UMovieSceneFloatSection* Reference = NewObject<UMovieSceneFloatSection>(Fixture->Track.Get(), NAME_None, RF_Transactional);
	Reference->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000)));
	Fixture->Track->UMovieSceneTrack::AddSection(*Reference);
	UMovieSceneFloatSection* IncludeOnly = NewObject<UMovieSceneFloatSection>(Fixture->Track.Get(), NAME_None, RF_Transactional);
	IncludeOnly->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(24000)));
	Fixture->Track->UMovieSceneTrack::AddSection(*IncludeOnly);

	TStrongObjectPtr<UMovieSceneBoneMatchDiagnosticsAsyncResult> Diagnostics(
		UMovieSceneRootMotionDecorationExtensions::ComputeBoneMatchDiagnosticsAsync(
			Target, TEXT("root"), Reference, EBoneMatchTimeMode::AtStartOfReferenceSection));
	TStrongObjectPtr<UMovieSceneMixerPoseAsyncResult> Pose(UMovieSceneRootMotionDecorationExtensions::EvaluateMixerPoseAsync(
		Fixture->Track.Get(), 0.0, TArray<FName>(), TArray<UMovieSceneSection*>{ IncludeOnly }, TArray<UMovieSceneSection*>()));
	if (!TestNotNull(TEXT("Diagnostics result"), Diagnostics.Get()) || !TestNotNull(TEXT("Pose result"), Pose.Get())
		|| !TestFalse(TEXT("Diagnostics are pending"), Diagnostics->bIsComplete) || !TestFalse(TEXT("Pose is pending"), Pose->bIsComplete))
	{
		return false;
	}

	// Sections leave the track before they are destroyed, so evaluation never reaches a dead section through the
	// track; the pending calls hold the only remaining (weak) references, as they would after a real deletion.
	for (UMovieSceneSection* Section : { static_cast<UMovieSceneSection*>(Reference), static_cast<UMovieSceneSection*>(IncludeOnly) })
	{
		Fixture->Track->RemoveSection(*Section);
		Section->MarkAsGarbage();
	}

	TArray<FCheckAsyncFailures::FExpectation> Expectations;
	Expectations.Add({ TStrongObjectPtr<UAsyncFunctionResult>(Diagnostics.Get()), TEXT("reference section was destroyed") });
	Expectations.Add({ TStrongObjectPtr<UAsyncFunctionResult>(Pose.Get()), TEXT("include-only section was destroyed") });
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FCheckAsyncFailures>(this, MoveTemp(Fixture), MoveTemp(Expectations)));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
