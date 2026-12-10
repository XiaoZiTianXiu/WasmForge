// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/SkeletalMeshActor.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "ControlRigSequencerEditorLibrary.h"
#include "Delegates/IDelegateInstance.h"
#include "EditMode/ControlRigEditMode.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "ISequencer.h"
#include "KeyParams.h"
#include "Kismet/KismetSystemLibrary.h"
#include "LevelEditorViewport.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Logging/LogMacros.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "Rigs/FKControlRig.h"
#include "Rigs/RigHierarchy.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "SequencerSettings.h"
#include "Templates/Function.h"
#include "Tests/ScopedConfigRestore.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::ControlRigEditor::Tests
{
	/**
	 * Collects script errors raised while alive. Pushes a script frame so UKismetSystemLibrary::RaiseScriptError reports,
	 * and claims the exception broadcast. Same mechanism as UE::SequencerScripting::Tests::FScriptErrorCapture.
	 */
	struct FScriptErrorCapture
	{
		FScriptErrorCapture()
			: Frame(GetMutableDefault<UKismetSystemLibrary>(),
				UKismetSystemLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UKismetSystemLibrary, RaiseScriptError)), nullptr)
		{
			Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
				[this](const UObject*, const FFrame&, const FBlueprintExceptionInfo& Info)
				{
					Errors.Add(Info.GetDescription().ToString());
				});
		}

		~FScriptErrorCapture()
		{
			FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
		}

		FScriptErrorCapture(const FScriptErrorCapture&) = delete;
		FScriptErrorCapture& operator=(const FScriptErrorCapture&) = delete;

		TArray<FString> Errors;
		FScopedClaimScriptException Claim;
		FFrame Frame;
		FDelegateHandle Handle;
	};

	/** Runs Func inside a script frame and returns each script error it raised, in order. */
	inline TArray<FString> CaptureScriptErrors(TFunctionRef<void()> Func)
	{
		FScriptErrorCapture Capture;
		Func();
		return MoveTemp(Capture.Errors);
	}

	/** True when exactly one error was raised and it contains Text. */
	inline bool IsSingleError(const TArray<FString>& Errors, const TCHAR* Text)
	{
		return Errors.Num() == 1 && Errors[0].Contains(Text);
	}

	/** True when any raised error contains Text. */
	inline bool HasError(const TArray<FString>& Errors, const TCHAR* Text)
	{
		return Errors.ContainsByPredicate([Text](const FString& Error) { return Error.Contains(Text); });
	}

	/** Sets the ControlRig.Overrides console variable while alive and restores it after. */
	struct FScopedOverridesEnabled
	{
		explicit FScopedOverridesEnabled(bool bInEnabled)
			: Variable(IConsoleManager::Get().FindConsoleVariable(TEXT("ControlRig.Overrides")))
		{
			if (Variable)
			{
				bWasEnabled = Variable->GetBool();
				Variable->Set(bInEnabled, ECVF_SetByCode);
			}
		}

		~FScopedOverridesEnabled()
		{
			if (Variable)
			{
				Variable->Set(bWasEnabled, ECVF_SetByCode);
			}
		}

		IConsoleVariable* Variable = nullptr;
		bool bWasEnabled = false;
	};

	/** Restores the level sequence open in Sequencer, and whether Animation Mode was active, as they were when this was constructed. */
	struct FRestoreOpenSequence
	{
		FRestoreOpenSequence()
			: PreviousSequence(ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence())
			, bAnimationModeWasActive(GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName))
		{
		}

		~FRestoreOpenSequence()
		{
			ULevelSequence* Sequence = PreviousSequence.Get();
			if (Sequence && ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() != Sequence)
			{
				ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence);
			}
			const bool bAnimationModeIsActive = GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName);
			if (bAnimationModeWasActive && !bAnimationModeIsActive)
			{
				GLevelEditorModeTools().ActivateMode(FControlRigEditMode::ModeName);
			}
			else if (!bAnimationModeWasActive && bAnimationModeIsActive)
			{
				GLevelEditorModeTools().DeactivateMode(FControlRigEditMode::ModeName);
			}
		}

		TWeakObjectPtr<ULevelSequence> PreviousSequence;
		bool bAnimationModeWasActive = false;
	};

	/**
	 * A level sequence opened in Sequencer, binding a SkeletalCube actor with an FK Control Rig track, for the fixture's lifetime.
	 * Check IsValid() before use.
	 */
	struct FControlRigSequenceFixture
	{
		FControlRigSequenceFixture()
			: FControlRigSequenceFixture(LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube")),
				FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass())))
		{
		}

		/** Binds InMesh on a spawned actor and adds a track for InRig; IsValid() is false when either is missing. */
		FControlRigSequenceFixture(USkeletalMesh* InMesh, const FControlRigAssetStrongReference& InRig)
		{
			World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			USkeletalMesh* Mesh = InMesh;
			if (!World || !Mesh)
			{
				return;
			}
			bWorldWasDirty = World->GetOutermost()->IsDirty();

			const FString FolderPath = FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s"), *FGuid::NewGuid().ToString());
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();
			UMovieScene* MovieScene = Sequence->GetMovieScene();
			MovieScene->SetPlaybackRange(FFrameNumber(0), MovieScene->GetTickResolution().AsFrameNumber(4.0).Value);

			Actor = World->SpawnActor<ASkeletalMeshActor>();
			if (!Actor.IsValid())
			{
				return;
			}
			Actor->GetSkeletalMeshComponent()->SetSkeletalMeshAsset(Mesh);
			const FGuid Guid = MovieScene->AddPossessable(Actor->GetActorLabel(), Actor->GetClass());
			Sequence->BindPossessableObject(Guid, *Actor, World);
			Binding = FMovieSceneBindingProxy(Guid, Sequence.Get());

			Package->SetDirtyFlag(false);

			// Exits the level editor modes pending deactivation, such as an Animation Mode left by a closed sequence.
			if (!GEditor->GetLevelViewportClients().IsEmpty())
			{
				GLevelEditorModeTools().Tick(GEditor->GetLevelViewportClients()[0], 0.0f);
			}
			bOpened = ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence.Get());
			if (!bOpened)
			{
				return;
			}

			Track = Cast<UMovieSceneControlRigParameterTrack>(UControlRigSequencerEditorLibrary::FindOrCreateControlRigTrackFromReference(
				World, Sequence.Get(), InRig, Binding));
			if (Track)
			{
				ControlRig = Track->GetControlRig();
				Section = Cast<UMovieSceneControlRigParameterSection>(Track->GetSectionToKey());
				if (!Section && Track->GetAllSections().Num() > 0)
				{
					Section = Cast<UMovieSceneControlRigParameterSection>(Track->GetAllSections()[0]);
				}
			}
			if (ControlRig)
			{
				// Prefer an EulerTransform control so value round trips can run.
				for (FRigControlElement* Control : ControlRig->GetAvailableControls())
				{
					if (ControlName == NAME_None)
					{
						ControlName = Control->GetFName();
					}
					if (ControlRig->GetHierarchy()->GetControlSettingsTopology(Control).ControlType == ERigControlType::EulerTransform)
					{
						ControlName = Control->GetFName();
						break;
					}
				}
				// A control with a parent, whose space can be switched to world.
				for (FRigControlElement* Control : ControlRig->GetAvailableControls())
				{
					const URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
					if (Hierarchy->GetControlSettingsTopology(Control).ControlType == ERigControlType::EulerTransform
						&& Hierarchy->GetFirstParent(Control->GetKey()).IsValid())
					{
						ParentedControlName = Control->GetFName();
						break;
					}
				}
			}
		}

		~FControlRigSequenceFixture()
		{
			if (bOpened)
			{
				ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
			}
			if (GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName))
			{
				GLevelEditorModeTools().DeactivateMode(FControlRigEditMode::ModeName);
			}
			if (World && Actor.IsValid())
			{
				World->DestroyActor(Actor.Get());
			}
			if (World)
			{
				World->GetOutermost()->SetDirtyFlag(bWorldWasDirty);
			}
			if (Sequence)
			{
				Sequence->ClearFlags(RF_Public | RF_Standalone);
			}
			if (Package)
			{
				Package->SetDirtyFlag(false);
			}
		}

		FControlRigSequenceFixture(const FControlRigSequenceFixture&) = delete;
		FControlRigSequenceFixture& operator=(const FControlRigSequenceFixture&) = delete;

		/** True when the sequence is open in Sequencer and the Control Rig track, section, and a control exist. */
		bool IsValid() const
		{
			const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
			TArray<FString> Missing;
			if (!World)
			{
				Missing.Add(TEXT("editor world"));
			}
			if (!Actor.IsValid())
			{
				Missing.Add(TEXT("SkeletalCube actor"));
			}
			if (!bOpened)
			{
				Missing.Add(TEXT("OpenLevelSequence returned false"));
			}
			if (!Sequencer)
			{
				Missing.Add(TEXT("no current Sequencer"));
			}
			else if (Sequencer->GetRootMovieSceneSequence() != Sequence.Get())
			{
				Missing.Add(FString::Printf(TEXT("Sequencer root is '%s'"), *GetNameSafe(Sequencer->GetRootMovieSceneSequence())));
			}
			if (!Track)
			{
				Missing.Add(TEXT("Control Rig track"));
			}
			if (!Section)
			{
				Missing.Add(TEXT("Control Rig section"));
			}
			if (!ControlRig)
			{
				Missing.Add(TEXT("Control Rig"));
			}
			else if (ControlName == NAME_None)
			{
				Missing.Add(FString::Printf(TEXT("control (rig has %d available controls)"), ControlRig->GetAvailableControls().Num()));
			}
			if (!Missing.IsEmpty())
			{
				UE_LOGF(LogTemp, Display, "FControlRigSequenceFixture is invalid: %ls", *FString::Join(Missing, TEXT("; ")));
			}
			return Missing.IsEmpty();
		}

		/** Declared first so it captures editor state before the fixture changes it and restores it after the fixture cleans up. */
		FRestoreOpenSequence RestoreOpenSequence;
		UWorld* World = nullptr;
		bool bWorldWasDirty = false;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TWeakObjectPtr<ASkeletalMeshActor> Actor;
		FMovieSceneBindingProxy Binding;
		bool bOpened = false;
		UMovieSceneControlRigParameterTrack* Track = nullptr;
		UMovieSceneControlRigParameterSection* Section = nullptr;
		UControlRig* ControlRig = nullptr;
		FName ControlName = NAME_None;
		/** An EulerTransform control with a parent; NAME_None when the rig has none. */
		FName ParentedControlName = NAME_None;
	};

	/** A SkeletalCube actor spawned at a transform and added to the fixture's open sequence, destroyed with this. Check IsValid() before use. */
	struct FBoundSkeletalCube
	{
		FBoundSkeletalCube(const FControlRigSequenceFixture& InFixture, const FTransform& InTransform)
			: World(InFixture.World)
		{
			USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
			const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
			if (!World || !Mesh || !Sequencer)
			{
				return;
			}
			Actor = World->SpawnActor<ASkeletalMeshActor>(InTransform.GetLocation(), InTransform.Rotator());
			if (!Actor.IsValid())
			{
				return;
			}
			Actor->GetSkeletalMeshComponent()->SetSkeletalMeshAsset(Mesh);
			Actor->GetRootComponent()->SetMobility(EComponentMobility::Movable);
			Actor->SetActorScale3D(InTransform.GetScale3D());
			TArray<TWeakObjectPtr<AActor>> Actors;
			Actors.Add(Actor.Get());
			const TArray<FGuid> Guids = Sequencer->AddActors(Actors, false);
			if (Guids.Num() == 1)
			{
				Binding = FMovieSceneBindingProxy(Guids[0], InFixture.Sequence.Get());
			}
		}

		~FBoundSkeletalCube()
		{
			if (World && Actor.IsValid())
			{
				World->DestroyActor(Actor.Get());
			}
		}

		FBoundSkeletalCube(const FBoundSkeletalCube&) = delete;
		FBoundSkeletalCube& operator=(const FBoundSkeletalCube&) = delete;

		/** True when the actor spawned and is bound in the sequence. */
		bool IsValid() const
		{
			return Actor.IsValid() && Binding.BindingID.IsValid();
		}

		UWorld* World = nullptr;
		TWeakObjectPtr<ASkeletalMeshActor> Actor;
		FMovieSceneBindingProxy Binding;
	};

	/** Returns the binding's Transform section, adding the track and an infinite section when missing. */
	inline UMovieScene3DTransformSection* AddTransformSection(const FControlRigSequenceFixture& InFixture, const FGuid& InBinding)
	{
		UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		UMovieScene3DTransformTrack* Track = MovieScene->FindTrack<UMovieScene3DTransformTrack>(InBinding);
		if (!Track)
		{
			Track = MovieScene->AddTrack<UMovieScene3DTransformTrack>(InBinding);
		}
		if (!Track)
		{
			return nullptr;
		}
		if (Track->GetAllSections().IsEmpty())
		{
			UMovieSceneSection* NewSection = Track->CreateNewSection();
			Track->AddSection(*NewSection);
		}
		UMovieScene3DTransformSection* Section = Cast<UMovieScene3DTransformSection>(Track->GetAllSections()[0]);
		if (Section)
		{
			Section->SetRange(TRange<FFrameNumber>::All());
		}
		return Section;
	}

	/** Keys every translation, rotation and scale channel of a Transform section to InTransform at a display-rate frame. */
	inline void KeyTransform(const FControlRigSequenceFixture& InFixture, UMovieScene3DTransformSection* InSection, int32 InDisplayFrame, const FTransform& InTransform)
	{
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		const FFrameNumber Tick = FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		const FVector Location = InTransform.GetLocation();
		const FRotator Rotation = InTransform.Rotator();
		const FVector Scale = InTransform.GetScale3D();
		const double Values[9] = { Location.X, Location.Y, Location.Z, Rotation.Roll, Rotation.Pitch, Rotation.Yaw, Scale.X, Scale.Y, Scale.Z };
		TArrayView<FMovieSceneDoubleChannel*> Channels = InSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
		InSection->Modify();
		for (int32 Index = 0; Index < 9 && Channels.IsValidIndex(Index); ++Index)
		{
			FMovieSceneDoubleValue Value(Values[Index]);
			Value.InterpMode = RCIM_Linear;
			Channels[Index]->GetData().UpdateOrAddKey(Tick, Value);
		}
	}

	/** Adds an FK Control Rig track to a binding of the fixture's sequence and returns its rig. */
	inline UControlRig* AddFKControlRigTrack(const FControlRigSequenceFixture& InFixture, const FMovieSceneBindingProxy& InBinding)
	{
		const UMovieSceneControlRigParameterTrack* Track = Cast<UMovieSceneControlRigParameterTrack>(UControlRigSequencerEditorLibrary::FindOrCreateControlRigTrackFromReference(
			InFixture.World, InFixture.Sequence.Get(), FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass())), InBinding));
		return Track ? Track->GetControlRig() : nullptr;
	}

	/** Sets the current Sequencer's (or InSettings') key interpolation in memory only while alive and restores those Sequencer settings after. */
	struct FScopedKeyInterpolation
	{
		explicit FScopedKeyInterpolation(EMovieSceneKeyInterpolation InInterpolation)
		{
			if (const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
			{
				RestoreSettings.Emplace(Sequencer->GetSequencerSettings());
				RestoreSettings->SetTransient(TEXT("KeyInterpolation"), InInterpolation);
			}
		}

		/** Sets InSettings' key interpolation; no Sequencer needs to be open. */
		FScopedKeyInterpolation(USequencerSettings* InSettings, EMovieSceneKeyInterpolation InInterpolation)
		{
			if (InSettings)
			{
				RestoreSettings.Emplace(InSettings);
				RestoreSettings->SetTransient(TEXT("KeyInterpolation"), InInterpolation);
			}
		}

		/** The Sequencer settings every Level Sequence Editor's Sequencer uses. */
		static USequencerSettings* GetLevelSequenceEditorSettings()
		{
			return USequencerSettingsContainer::GetOrCreate<USequencerSettings>(TEXT("LevelSequenceEditor"));
		}

		TOptional<FScopedConfigRestore> RestoreSettings;
	};

	/**
	 * Loads the first Mannequin mesh and Control Rig pair on the same skeleton that exists and whose rig a level sequence under
	 * /Game/Automation may reference, as FControlRigSequenceFixture's does. Both are null when there is no such pair.
	 */
	inline TPair<USkeletalMesh*, UObject*> LoadMannequinMeshAndRig()
	{
		static const TCHAR* const MeshAndRigPaths[][2] = {
			{ TEXT("/Game/Animation/ControlRig/Metahuman/SK_Mannequin_MH"), TEXT("/Game/Animation/ControlRig/Metahuman/CR_Mannequin_Body") },
			{ TEXT("/Game/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin"), TEXT("/InternalDev/Characters/Common/CR_UEFN_Mannequin_Biped") },
			{ TEXT("/MoverExamples/Characters/Mannequins/Meshes/SK_Mannequin"), TEXT("/MoverExamples/Characters/Mannequins/Rigs/CR_Mannequin_Body") },
		};
		const auto LoadAsset = [](const TCHAR* InPackagePath) -> UObject*
		{
			const FString ObjectPath = FString::Printf(TEXT("%s.%s"), InPackagePath, *FPaths::GetBaseFilename(InPackagePath));
			return LoadObject<UObject>(nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		};
		// Stands in for the fixture's sequence when asking whether a rig may be referenced.
		UPackage* ProbePackage = CreatePackage(*FString::Printf(TEXT("/Game/Automation/ControlRigEditorSequencer/%s/ReferenceProbe"), *FGuid::NewGuid().ToString()));
		ULevelSequence* ProbeSequence = NewObject<ULevelSequence>(ProbePackage, TEXT("ReferenceProbe"), RF_Public | RF_Standalone);

		TPair<USkeletalMesh*, UObject*> Found(nullptr, nullptr);
		for (const TCHAR* const* Pair : MeshAndRigPaths)
		{
			USkeletalMesh* Mesh = Cast<USkeletalMesh>(LoadAsset(Pair[0]));
			UObject* Rig = LoadAsset(Pair[1]);
			FString ReferenceError;
			if (Mesh && Rig && UControlRigSequencerEditorLibrary::IsControlRigReferenceAllowed(ProbeSequence, FControlRigAssetStrongReference(Rig), ReferenceError))
			{
				Found = { Mesh, Rig };
				break;
			}
		}

		ProbeSequence->ClearFlags(RF_Public | RF_Standalone);
		ProbePackage->SetDirtyFlag(false);
		return Found;
	}

	/** Loads the BasicIKChain mesh and BasicControls_CtrlRig (MainSRT moves every other control; Box drives the two-bone IK end effector), or nulls if either is missing. */
	inline TPair<USkeletalMesh*, UObject*> LoadBasicControlsMeshAndRig()
	{
		USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Tests/Animation/ControlRig/BasicIKChain.BasicIKChain"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UObject* Rig = LoadObject<UObject>(nullptr, TEXT("/Game/Animation/ControlRig/BasicControls_CtrlRig.BasicControls_CtrlRig"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (Mesh && Rig)
		{
			return { Mesh, Rig };
		}
		return { nullptr, nullptr };
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
