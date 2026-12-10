// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerBakeExtensions.h"
#include "MovieSceneRootMotionDecorationExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/SkeletalMeshActor.h"
#include "Animation/Skeleton.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneAnimMixerTrackExtensions.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneSection.h"
#include "SequencerAsyncEvaluation.h"
#include "Templates/UnrealTemplate.h"
#include "Tests/AnimMixerSequenceParityFixture.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Package.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"

#include <limits>

namespace UE::MovieSceneAnimMixerScripting::RootMotionEditingTests
{
	TArray<FString> CaptureErrors(TFunction<void()>&& Calls)
	{
		TArray<FString> Errors;
		const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
			[&Errors](const UObject*, const FFrame&, const FBlueprintExceptionInfo& Info)
			{
				Errors.Add(Info.GetDescription().ToString());
			});
		{
			FScopedClaimScriptException Claim;
			FFrame Frame(GetMutableDefault<UMovieSceneRootMotionDecorationExtensions>(),
				UMovieSceneRootMotionDecorationExtensions::StaticClass()->FindFunctionByName("GetBoneMatch"), nullptr);
			Calls();
		}
		FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
		return Errors;
	}

	/**
	 * A mixer track on a skeletal mesh actor in the editor world, with a layer of root motion animation per entry in
	 * LayerVariants, in a sequence under /Game/Automation that Open puts in Sequencer.
	 */
	struct FCharacterFixture
	{
		explicit FCharacterFixture(int32 NumLayers = 1)
		{
			const FString FolderPath = FString::Printf(TEXT("/Game/Automation/AnimMixerRootMotion/%s"), *FGuid::NewGuid().ToString());
			Folder = FolderPath;
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();
			UMovieScene* MovieScene = Sequence->GetMovieScene();
			MovieScene->SetDisplayRate(FFrameRate(30, 1));
			MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));
			MovieScene->SetPlaybackRange(FFrameNumber(0), 24000);

			Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
			UWorld* World = GEditor->GetEditorWorldContext().World();
			if (!Mesh || !Mesh->GetSkeleton() || !World)
			{
				return;
			}
			FActorSpawnParameters SpawnParameters;
			SpawnParameters.ObjectFlags = RF_Transient;
			Actor = World->SpawnActor<ASkeletalMeshActor>(ASkeletalMeshActor::StaticClass(), FTransform::Identity, SpawnParameters);
			if (!Actor)
			{
				return;
			}
			Actor->GetSkeletalMeshComponent()->SetSkeletalMeshAsset(Mesh);

			Binding = MovieScene->AddPossessable(TEXT("Root motion test character"), Actor->GetClass());
			Sequence->BindPossessableObject(Binding, *Actor, World);
			Track.Reset(MovieScene->AddTrack<UMovieSceneAnimationMixerTrack>(Binding));
			for (int32 Layer = 0; Layer < NumLayers; ++Layer)
			{
				UAnimSequence* Animation = UE::MovieScene::Tests::MakeTestAnimSequence(Mesh->GetSkeleton(), 1.0f, Layer);
				Animations.Emplace(Animation);
				Sections.Add(Track->AddNewAnimationOnRow(FFrameNumber(0), Animation, Layer));
			}
			Package->SetDirtyFlag(false);
		}

		~FCharacterFixture()
		{
			if (bOpened)
			{
				ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
			}
			if (Actor)
			{
				Actor->Destroy();
			}
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		bool IsReady() const
		{
			return Track.IsValid() && Sections.Num() > 0 && !Sections.Contains(nullptr) && GetSettings(0);
		}

		bool Open()
		{
			bOpened = ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence.Get());
			const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
			return bOpened && Sequencer && Sequencer->GetFocusedMovieSceneSequence() == Sequence.Get();
		}

		UMovieSceneRootMotionSettingsDecoration* GetSettings(int32 Layer) const
		{
			return Sections.IsValidIndex(Layer) && Sections[Layer] ? Sections[Layer]->FindDecoration<UMovieSceneRootMotionSettingsDecoration>() : nullptr;
		}

		/** A new Anim Sequence asset beside the sequence, on Skeleton or the mesh's own. */
		UAnimSequence* MakeAnimSequenceAsset(const TCHAR* Name, USkeleton* Skeleton = nullptr)
		{
			UPackage* AssetPackage = CreatePackage(*(Folder + TEXT("/") + Name));
			UAnimSequence* Asset = NewObject<UAnimSequence>(AssetPackage, Name, RF_Public | RF_Standalone | RF_Transactional);
			Asset->SetSkeleton(Skeleton ? Skeleton : Mesh->GetSkeleton());
			BakeTargets.Emplace(Asset);
			return Asset;
		}

		FString Folder;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneAnimationMixerTrack> Track;
		TArray<TStrongObjectPtr<UAnimSequence>> Animations;
		TArray<TStrongObjectPtr<UAnimSequence>> BakeTargets;
		TArray<UMovieSceneSection*> Sections;
		USkeletalMesh* Mesh = nullptr;
		ASkeletalMeshActor* Actor = nullptr;
		FGuid Binding;
		bool bOpened = false;
	};

	/** Polls until Result completes or ten seconds pass, then runs Check. */
	void WhenComplete(UAsyncFunctionResult* Result, TFunction<void()>&& Check)
	{
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		FTSTicker::GetCoreTicker().AddTicker(TEXT("AnimMixerRootMotionEditingTest"), 0.0f,
			[StrongResult = TStrongObjectPtr<UAsyncFunctionResult>(Result), Check = MoveTemp(Check), Deadline](float)
		{
			if (FPlatformTime::Seconds() < Deadline && !StrongResult->bIsComplete)
			{
				return true;
			}
			Check();
			return false;
		});
	}

	/** Runs Check after the editor has ticked, so a sequence opened just before is evaluated. */
	void AfterTick(TFunction<void()>&& Check)
	{
		UAsyncFunctionResultVoid* Tick = NewObject<UAsyncFunctionResultVoid>();
		UE::Sequencer::CompleteAfterWorldTick(Tick);
		WhenComplete(Tick, MoveTemp(Check));
	}

	FTransform EvaluateRoot(UMovieSceneAnimationMixerTrack* Track, double Frame)
	{
		return UMovieSceneRootMotionDecorationExtensions::EvaluateMixerPose(Track, Frame, {}, {}, {}).RootMotionTransform;
	}

	/** The root of Section evaluated on its own at a display-rate frame. */
	FTransform EvaluateSectionRoot(UMovieSceneAnimationMixerTrack* Track, UMovieSceneSection* Section, double Frame)
	{
		return UMovieSceneRootMotionDecorationExtensions::EvaluateMixerPose(Track, Frame, {}, { Section }, {}).RootMotionTransform;
	}

	/** Whether any of the decoration's offset channels has a key. */
	bool HasOffsetKeys(const UMovieSceneRootMotionSettingsDecoration* Settings)
	{
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			if (Settings->Location[Axis].GetNumKeys() > 0 || Settings->Rotation[Axis].GetNumKeys() > 0)
			{
				return true;
			}
		}
		return false;
	}
}

BEGIN_DEFINE_SPEC(FMovieSceneAnimMixerRootMotionEditingSpec, "AI.Sequencer.MovieSceneAnimMixerTools.RootMotionEditing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FMovieSceneAnimMixerRootMotionEditingSpec)

void FMovieSceneAnimMixerRootMotionEditingSpec::Define()
{
	using namespace UE::MovieSceneAnimMixerScripting::RootMotionEditingTests;

	It("exposes two reviewed Python-only bake methods", [this]()
	{
		UClass* Provider = UMovieSceneAnimMixerBakeExtensions::StaticClass();
		TestTrue(TEXT("Provider interface"), Provider->ImplementsInterface(UToolsetProvider::StaticClass()));
		int32 Count = 0;
		for (TFieldIterator<UFunction> Function(Provider, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			const FName Name = Function->GetFName();
			TestTrue(FString::Printf(TEXT("Reviewed: %s"), *Name.ToString()), Name == "BakeToAnimSequenceAsync" || Name == "BakeToControlRigAsync");
			TestTrue(FString::Printf(TEXT("Python and AI callable: %s"), *Name.ToString()), Function->HasMetaData("PythonCallable") && Function->HasMetaData("AICallable"));
			TestFalse(FString::Printf(TEXT("Not Blueprint callable: %s"), *Name.ToString()), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
			TestEqual(FString::Printf(TEXT("Write access: %s"), *Name.ToString()), Function->GetMetaData("AIAccessMode"), FString(TEXT("Write")));
			++Count;
		}
		TestEqual(TEXT("Method count"), Count, 2);
	});

	It("sets the Root Transform Mode without Sequencer and marks the decoration's channels for rebuilding", [this]()
	{
		FCharacterFixture Fixture;
		if (!TestTrue(TEXT("Fixture ready"), Fixture.IsReady()))
		{
			return;
		}
		UMovieSceneRootMotionSettingsDecoration* Settings = Fixture.GetSettings(0);
		Settings->ConsumeDecorationChannelProxyDirty();
		TestTrue(TEXT("New sections start in Offset"), UMovieSceneRootMotionDecorationExtensions::GetRootTransformMode(Settings) == EMovieSceneRootMotionTransformMode::Offset);

		UAsyncFunctionResultVoid* Result = UMovieSceneRootMotionDecorationExtensions::SetRootTransformModeAsync(Settings, EMovieSceneRootMotionTransformMode::Override);
		TestTrue(FString::Printf(TEXT("No error: '%s'"), *Result->Error), Result->Error.IsEmpty());
		TestTrue(TEXT("Mode set"), Settings->GetRootTransformMode() == EMovieSceneRootMotionTransformMode::Override);
		TestTrue(TEXT("Channels marked for rebuilding"), Settings->ConsumeDecorationChannelProxyDirty());
		TestTrue(TEXT("Getter agrees"), UMovieSceneRootMotionDecorationExtensions::GetRootTransformMode(Settings) == EMovieSceneRootMotionTransformMode::Override);

		const FString BoneMatch = UMovieSceneRootMotionDecorationExtensions::SetRootTransformModeAsync(Settings, EMovieSceneRootMotionTransformMode::BoneMatch)->Error;
		TestTrue(FString::Printf(TEXT("BoneMatch refused: '%s'"), *BoneMatch), BoneMatch.Contains(TEXT("SetBoneMatchAsync")));
		const FString Invalid = UMovieSceneRootMotionDecorationExtensions::SetRootTransformModeAsync(Settings, static_cast<EMovieSceneRootMotionTransformMode>(200))->Error;
		TestTrue(FString::Printf(TEXT("Invalid mode refused: '%s'"), *Invalid), Invalid.Contains(TEXT("not a Root Transform Mode")));
		TestTrue(TEXT("Null settings"), UMovieSceneRootMotionDecorationExtensions::SetRootTransformModeAsync(nullptr, EMovieSceneRootMotionTransformMode::Asset)->Error.Contains(TEXT("requires settings")));

		Fixture.Sequence->GetMovieScene()->SetReadOnly(true);
		const FString ReadOnly = UMovieSceneRootMotionDecorationExtensions::SetRootTransformModeAsync(Settings, EMovieSceneRootMotionTransformMode::Asset)->Error;
		Fixture.Sequence->GetMovieScene()->SetReadOnly(false);
		TestTrue(FString::Printf(TEXT("Read-only refused: '%s'"), *ReadOnly), ReadOnly.Contains(TEXT("read-only")));
		TestTrue(TEXT("Mode unchanged by refusals"), Settings->GetRootTransformMode() == EMovieSceneRootMotionTransformMode::Override);
	});

	It("shows and hides a section's skeleton", [this]()
	{
		FCharacterFixture Fixture;
		if (!TestTrue(TEXT("Fixture ready"), Fixture.IsReady()))
		{
			return;
		}
		UMovieSceneRootMotionSettingsDecoration* Settings = Fixture.GetSettings(0);
		TestFalse(TEXT("Hidden by default"), UMovieSceneRootMotionDecorationExtensions::GetShowSkeleton(Settings));
		UMovieSceneRootMotionDecorationExtensions::SetShowSkeleton(Settings, true);
		TestTrue(TEXT("Shown"), Settings->bShowSkeleton);
		TestTrue(TEXT("Getter agrees"), UMovieSceneRootMotionDecorationExtensions::GetShowSkeleton(Settings));
		UMovieSceneRootMotionDecorationExtensions::SetShowSkeleton(Settings, false);
		TestFalse(TEXT("Hidden again"), Settings->bShowSkeleton);

		const TArray<FString> Errors = CaptureErrors([]()
		{
			UMovieSceneRootMotionDecorationExtensions::SetShowSkeleton(nullptr, true);
			UMovieSceneRootMotionDecorationExtensions::GetShowSkeleton(nullptr);
			UMovieSceneRootMotionDecorationExtensions::GetRootTransformMode(nullptr);
		});
		TestEqual(TEXT("One error per null call"), Errors.Num(), 3);
	});

	LatentIt("bakes a run of layers to an Anim Sequence and refuses bad ranges and skeletons", FTimespan::FromSeconds(60), [this](const FDoneDelegate& Done)
	{
		TSharedPtr<FCharacterFixture> Fixture = MakeShared<FCharacterFixture>(2);
		if (!TestTrue(TEXT("Fixture ready"), Fixture->IsReady()))
		{
			Done.Execute();
			return;
		}
		UAnimSequence* Target = Fixture->MakeAnimSequenceAsset(TEXT("A_Baked"));
		TestTrue(TEXT("No Sequencer"), UMovieSceneAnimMixerBakeExtensions::BakeToAnimSequenceAsync(Fixture->Track.Get(), Target, nullptr)->Error.Contains(TEXT("equencer")));
		if (!TestTrue(TEXT("Open in Sequencer"), Fixture->Open()))
		{
			Done.Execute();
			return;
		}
		AfterTick([this, Fixture, Target, Done]()
		{
			USkeleton* OtherSkeleton = NewObject<USkeleton>(GetTransientPackage());
			UAnimSequence* Mismatched = Fixture->MakeAnimSequenceAsset(TEXT("A_OtherSkeleton"), OtherSkeleton);
			{
				// Skeletons stay incompatible even when the editor preference allows incompatible skeleton selection.
				TGuardValue<FAreAllSkeletonsCompatible> AllSkeletonsCompatibleGuard(USkeleton::AreAllSkeletonsCompatibleDelegate, FAreAllSkeletonsCompatible());
				TestTrue(TEXT("Incompatible skeleton"), UMovieSceneAnimMixerBakeExtensions::BakeToAnimSequenceAsync(Fixture->Track.Get(), Mismatched, nullptr)->Error.Contains(TEXT("not compatible")));
			}
			{
				TGuardValue<FAreAllSkeletonsCompatible> AllSkeletonsCompatibleGuard(USkeleton::AreAllSkeletonsCompatibleDelegate, FAreAllSkeletonsCompatible::CreateLambda([]() { return true; }));
				TestTrue(TEXT("Incompatible skeleton with incompatible skeletons allowed"), UMovieSceneAnimMixerBakeExtensions::BakeToAnimSequenceAsync(Fixture->Track.Get(), Mismatched, nullptr)->Error.Contains(TEXT("not compatible")));
			}
			TestTrue(TEXT("Reversed range"), UMovieSceneAnimMixerBakeExtensions::BakeToAnimSequenceAsync(Fixture->Track.Get(), Target, nullptr, 1, 0)->Error.Contains(TEXT("FirstLayer <= LastLayer")));
			TestTrue(TEXT("Range past the layers"), UMovieSceneAnimMixerBakeExtensions::BakeToAnimSequenceAsync(Fixture->Track.Get(), Target, nullptr, 0, 2)->Error.Contains(TEXT("existing layers")));

			UAsyncFunctionResultVoid* Baked = UMovieSceneAnimMixerBakeExtensions::BakeToAnimSequenceAsync(Fixture->Track.Get(), Target, nullptr, 1, 1);
			TestTrue(FString::Printf(TEXT("Layer bake: '%s'"), *Baked->Error), Baked->Error.IsEmpty());
			WhenComplete(Baked, [this, Fixture, Target, Done]()
			{
				const IAnimationDataModel* DataModel = Target->GetDataModel();
				TestTrue(TEXT("Baked a second at thirty frames per second"), DataModel && DataModel->GetNumberOfFrames() == 30);
				TestTrue(TEXT("Every bone has a track"), DataModel && DataModel->GetNumBoneTracks() == Fixture->Mesh->GetSkeleton()->GetReferenceSkeleton().GetNum());
				TestEqual(TEXT("The baked layers are left as they are"), Fixture->Track->GetLayers().Num(), 2);
				Done.Execute();
			});
		});
	});

	LatentIt("bakes a layer to a new FK Control Rig layer right after it", FTimespan::FromSeconds(60), [this](const FDoneDelegate& Done)
	{
		TSharedPtr<FCharacterFixture> Fixture = MakeShared<FCharacterFixture>(2);
		UClass* FKControlRig = FindObject<UClass>(nullptr, TEXT("/Script/ControlRig.FKControlRig"));
		if (!TestTrue(TEXT("Fixture ready"), Fixture->IsReady()) || !TestNotNull(TEXT("FK Control Rig class"), FKControlRig)
			|| !TestTrue(TEXT("Open in Sequencer"), Fixture->Open()))
		{
			Done.Execute();
			return;
		}
		AfterTick([this, Fixture, FKControlRig, Done]()
		{
			TestTrue(TEXT("Not a Control Rig"), UMovieSceneAnimMixerBakeExtensions::BakeToControlRigAsync(Fixture->Track.Get(), UObject::StaticClass(), 0, 0)->Error.Contains(TEXT("not a Control Rig")));
			TestEqual(TEXT("A refused bake leaves the layers"), Fixture->Track->GetLayers().Num(), 2);

			UMovieSceneAnimMixerBakedTrackAsyncResult* Baked = UMovieSceneAnimMixerBakeExtensions::BakeToControlRigAsync(Fixture->Track.Get(), FKControlRig, 0, 0);
			TestTrue(FString::Printf(TEXT("Bake: '%s'"), *Baked->Error), Baked->Error.IsEmpty());
			WhenComplete(Baked, [this, Fixture, Baked, Done]()
			{
				UMovieSceneTrack* ChildTrack = Baked->Value;
				if (TestNotNull(TEXT("Baked track"), ChildTrack))
				{
					TestEqual(TEXT("A Control Rig track"), ChildTrack->GetClass()->GetName(), FString(TEXT("MovieSceneControlRigParameterTrack")));
					TestEqual(TEXT("A new layer was inserted"), Fixture->Track->GetLayers().Num(), 3);
					TestTrue(TEXT("The new layer follows the baked one"), Fixture->Track->GetLayer(1) && Fixture->Track->GetLayer(1)->GetChildTrack() == ChildTrack);
					TestTrue(TEXT("The rig is keyed"), ChildTrack->GetAllSections().Num() > 0);
					TestTrue(TEXT("The baked layer keeps its animation"), Fixture->Track->GetLayer(0)->ContainsSection(Fixture->Sections[0]));
				}
				Done.Execute();
			});
		});
	});

	LatentIt("moves a section's root at the playhead by a world-space translation", FTimespan::FromSeconds(60), [this](const FDoneDelegate& Done)
	{
		TSharedPtr<FCharacterFixture> Fixture = MakeShared<FCharacterFixture>(2);
		if (!TestTrue(TEXT("Fixture ready"), Fixture->IsReady()))
		{
			Done.Execute();
			return;
		}
		UMovieSceneSection* Section = Fixture->Sections[0];
		UMovieSceneRootMotionSettingsDecoration* Settings = Fixture->GetSettings(0);
		const FString NoSequencer = UMovieSceneRootMotionDecorationExtensions::MoveRootAsync(Settings, Section, FVector(10.0, 0.0, 0.0))->Error;
		TestTrue(FString::Printf(TEXT("No Sequencer: '%s'"), *NoSequencer), NoSequencer.Contains(TEXT("equencer")));
		if (!TestTrue(TEXT("Open in Sequencer"), Fixture->Open()))
		{
			Done.Execute();
			return;
		}
		AfterTick([this, Fixture, Section, Settings, Done]()
		{
			// Display frame 10 at 30 fps, in the fixture's 24000 ticks per second.
			constexpr double Frame = 10.0;
			const FFrameNumber KeyTime(8000);
			ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer()->SetLocalTime(FFrameTime(KeyTime));

			TestTrue(TEXT("Null settings"), UMovieSceneRootMotionDecorationExtensions::MoveRootAsync(nullptr, Section, FVector(10.0, 0.0, 0.0))->Error.Contains(TEXT("requires settings")));
			const FString Mismatched = UMovieSceneRootMotionDecorationExtensions::MoveRootAsync(Fixture->GetSettings(1), Section, FVector(10.0, 0.0, 0.0))->Error;
			TestTrue(FString::Printf(TEXT("Another section's settings: '%s'"), *Mismatched), Mismatched.Contains(TEXT("Root Motion Settings decoration of Section")));
			Fixture->Sequence->GetMovieScene()->SetReadOnly(true);
			const FString ReadOnly = UMovieSceneRootMotionDecorationExtensions::MoveRootAsync(Settings, Section, FVector(10.0, 0.0, 0.0))->Error;
			Fixture->Sequence->GetMovieScene()->SetReadOnly(false);
			TestTrue(FString::Printf(TEXT("Read-only: '%s'"), *ReadOnly), ReadOnly.Contains(TEXT("read-only")));
			TestFalse(TEXT("Refusals key nothing"), HasOffsetKeys(Settings) || HasOffsetKeys(Fixture->GetSettings(1)));
			TestFalse(TEXT("Refusals leave the offset"), Settings->Location[0].GetDefault().IsSet() && Settings->Location[0].GetDefault().GetValue() != 0.0);

			// The offset channels start without keys, so the move sets their defaults.
			const FVector Before = EvaluateSectionRoot(Fixture->Track.Get(), Section, Frame).GetTranslation();
			const FVector Delta(40.0, -25.0, 5.0);
			UAsyncFunctionResultVoid* Moved = UMovieSceneRootMotionDecorationExtensions::MoveRootAsync(Settings, Section, Delta);
			TestTrue(FString::Printf(TEXT("Move: '%s'"), *Moved->Error), Moved->Error.IsEmpty());
			WhenComplete(Moved, [this, Fixture, Section, Settings, Done, Before, Delta, Frame, KeyTime]()
			{
				const FVector After = EvaluateSectionRoot(Fixture->Track.Get(), Section, Frame).GetTranslation();
				TestTrue(FString::Printf(TEXT("The root moved by the translation: %s to %s"), *Before.ToString(), *After.ToString()), After.Equals(Before + Delta, 0.1));
				TestFalse(TEXT("Unkeyed channels get defaults, not keys"), HasOffsetKeys(Settings));
				FVector Offset = FVector::ZeroVector;
				for (int32 Axis = 0; Axis < 3; ++Axis)
				{
					Settings->Location[Axis].Evaluate(FFrameTime(KeyTime), Offset[Axis]);
				}
				TestFalse(FString::Printf(TEXT("The location offset holds the move: %s"), *Offset.ToString()), Offset.IsNearlyZero());

				// A keyed channel is keyed at the playhead instead.
				Settings->Location[0].AddCubicKey(FFrameNumber(0), Offset.X);
				const FVector KeyedBefore = EvaluateSectionRoot(Fixture->Track.Get(), Section, Frame).GetTranslation();
				const FVector KeyedDelta(-30.0, 0.0, 0.0);
				UAsyncFunctionResultVoid* KeyedMove = UMovieSceneRootMotionDecorationExtensions::MoveRootAsync(Settings, Section, KeyedDelta);
				TestTrue(FString::Printf(TEXT("Keyed move: '%s'"), *KeyedMove->Error), KeyedMove->Error.IsEmpty());
				WhenComplete(KeyedMove, [this, Fixture, Section, Settings, Done, KeyedBefore, KeyedDelta, Frame, KeyTime]()
				{
					const FVector KeyedAfter = EvaluateSectionRoot(Fixture->Track.Get(), Section, Frame).GetTranslation();
					TestTrue(FString::Printf(TEXT("The root moved again: %s to %s"), *KeyedBefore.ToString(), *KeyedAfter.ToString()), KeyedAfter.Equals(KeyedBefore + KeyedDelta, 0.1));
					TestTrue(TEXT("The keyed channel is keyed at the playhead"), Settings->Location[0].GetData().FindKey(KeyTime) != INDEX_NONE);
					TestTrue(TEXT("Moving does not turn"), Settings->Rotation[0].GetNumKeys() == 0 && Settings->Rotation[1].GetNumKeys() == 0 && Settings->Rotation[2].GetNumKeys() == 0);

					// A decoration in the Asset mode ignores the offset, so moving its root switches it to Offset, with
					// the channels that mode shows.
					UMovieSceneSection* AssetSection = Fixture->Sections[1];
					UMovieSceneRootMotionSettingsDecoration* AssetSettings = Fixture->GetSettings(1);
					AssetSettings->TransformMode.SetDefault((uint8)EMovieSceneRootMotionTransformMode::Asset);
					Fixture->Track->InvalidateAccumulatedOffsetCache();
					AssetSettings->ConsumeDecorationChannelProxyDirty();
					UAsyncFunctionResultVoid* FromAsset = UMovieSceneRootMotionDecorationExtensions::MoveRootAsync(AssetSettings, AssetSection, FVector(0.0, 30.0, 0.0));
					TestTrue(FString::Printf(TEXT("Move from Asset: '%s'"), *FromAsset->Error), FromAsset->Error.IsEmpty());
					TestTrue(TEXT("Switched to Offset"), AssetSettings->GetRootTransformMode() == EMovieSceneRootMotionTransformMode::Offset);
					TestTrue(TEXT("Channels marked for rebuilding"), AssetSettings->ConsumeDecorationChannelProxyDirty());
					WhenComplete(FromAsset, [Done]()
					{
						Done.Execute();
					});
				});
			});
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
