// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"
#include "Animation/AnimSequence.h"
#include "Animation/PoseAsset.h"
#include "ClassViewerFilter.h"
#include "ClassViewerModule.h"
#include "AnimSequenceLevelSequenceLink.h"
#include "LevelSequence.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "Editor/UnrealEdEngine.h"
#include "Engine/SkeletalMesh.h"
#include "Framework/Application/SlateApplication.h"
#include "UnrealEdGlobals.h"
#include "ISequencer.h"
#include "ControlRigEditorModule.h"
#include "Channels/FloatChannelCurveModel.h"
#include "TransformNoScale.h"
#include "ControlRigComponent.h"
#include "MovieSceneToolHelpers.h"
#include "Features/IModularFeatures.h"
#include "IMovieSceneAnimSequenceBakeScope.h"
#include "Rigs/FKControlRig.h"
#include "Units/Execution/RigUnit_InverseExecution.h"
#include "ControlRig.h"
#include "ControlRigRuntimeAsset.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "Engine/Selection.h"
#include "ControlRigObjectBinding.h"
#include "Engine/SCS_Node.h"
#include "ILevelSequenceEditorToolkit.h"
#include "ISequencer.h"
#include "LevelSequencePlayer.h"
#include "LevelSequenceActor.h"
#include "Logging/LogMacros.h"
#include "Units/Execution/RigUnit_InverseExecution.h"
#include "Tracks/MovieSceneSkeletalAnimationTrack.h"
#include "Exporters/AnimSeqExportOption.h"
#include "Sequencer/ControlRigSequencerHelpers.h"
#include "MovieSceneCommonHelpers.h"
#include "MovieSceneTimeHelpers.h"
#include "ScopedTransaction.h"
#include "Misc/ScopedSlowTask.h"
#include "Sequencer/ControlRigParameterTrackEditor.h"
#include "ControlRigSpaceChannelEditors.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Tools/ConstraintBaker.h"
#include "ConstraintsManager.h"
#include "Transform/TransformConstraint.h"
#include "Transform/TransformableHandle.h"
#include "Transform/TransformConstraintUtil.h"
#include "Transform/TransformableRegistry.h"
#include "GameFramework/Actor.h"
#include "Rigs/FKControlRig.h"
#include "Subsystems/UnrealEditorSubsystem.h"
#include "EditorScriptingHelpers.h"
#include "ConstraintsScripting.h"
#include "Constraints/ControlRigTransformableHandle.h"
#include "Constraints/MovieSceneConstraintChannelHelper.h"
#include "Sections/MovieSceneConstrainedSection.h"
#include "BakingAnimationKeySettings.h"
#include "EditMode/ControlRigEditMode.h"
#include "SequencerTools.h"
#include "EditMode/Tween/ControlRigTweenModel.h"
#include "EditMode/Tween/ControlRigTweenModels.h"
#include "EditMode/Tween/ControlRigMirrorTweenModel.h"
#include "Math/Models/CurveBufferTweenModel.h"
#include "Math/Models/CurveKeyOffsetTweenModel.h"
#include "Math/Models/CurveTimeOffsetTweenModel.h"
#include "CurveEditor.h"
#include "Math/Models/TweenModel.h"
#include "Misc/SequencerUtils.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Math/Abstraction/KeyBlendingAbstraction.h"
#include "Math/Abstraction/KeyBlendingAbstraction.h"
#include "Tools/EvaluateSequencerTools.h"
#include "Sequencer/AnimLayers/AnimLayers.h"
#include "Sequencer/SelectionSets/SelectionSets.h"
#include "Sequencer/Scripting/MovieSceneScriptingSpace.h"
#include "Sequencer/Scripting/MovieSceneScriptingConstraint.h"
#include "ExtensionLibraries/MovieSceneSectionExtensions.h"
#include "TrackEditors/CommonAnimationTrackEditor.h"
#include "IMovieSceneLinkedAnimTrackProvider.h"
#include "Factories/AnimSequenceFactory.h"
#include "IAssetTools.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Baker/SequencerBaker.h"
#include "Baker/SequencerBakerSubsystem.h"
#include "Sequencer/Scripting/ControlRigScriptingAccess.h"
#include "SequencerScriptingAccess.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopeLock.h"
#include "Misc/Change.h"
#include "Misc/ITransaction.h"
#include "HAL/FileManager.h"
#include "UObject/Stack.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "EditMode/ControlRigEditModeSettings.h"
#include "TransformGizmoEditorSettings.h"
#include "Sequencer/AnimationAuthoringSettings.h"
#include "TweenSettings.h"
#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Algo/Sort.h"
#include "Tools/ControlRigPose.h"
#include "Tools/ControlRigPoseController.h"
#include "Tools/ControlRigToolAsset.h"
#include "ModularRig.h"
#include "Channels/MovieSceneBoolChannel.h"
#include "Channels/MovieSceneByteChannel.h"
#include "Channels/MovieSceneIntegerChannel.h"
#include "ControlRigOverride.h"
#include "HAL/IConsoleManager.h"
#include "EditMode/ControlRigEditModeToolkit.h"
#include "AnimationDataSource.h"
#include "AsyncFunctionResult/AsyncFunctionResultInt.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "SequencerAsyncEvaluation.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ControlRigSequencerEditorLibrary)

#define LOCTEXT_NAMESPACE "ControlrigSequencerEditorLibrary"

static TSharedPtr<ISequencer> GetSequencerFromAsset()
{
	//if getting sequencer from level sequence need to use the current(leader), not the focused
	ULevelSequence* LevelSequence = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence();
	if (!LevelSequence)
	{
		return nullptr;
	}
	IAssetEditorInstance* AssetEditor = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(LevelSequence, false);
	ILevelSequenceEditorToolkit* LevelSequenceEditor = static_cast<ILevelSequenceEditorToolkit*>(AssetEditor);
	TSharedPtr<ISequencer> Sequencer = LevelSequenceEditor ? LevelSequenceEditor->GetSequencer() : nullptr;
	if (Sequencer.IsValid() == false)
	{
		UE_LOGF(LogControlRig, Error, "Can not open Sequencer for the LevelSequence %ls", *(LevelSequence->GetPathName()));
	}
	return Sequencer;
}

namespace UE::ControlRigEditor::SequencerLibraryScripting
{
	using namespace UE::ControlRigEditor::Scripting;

	/** Rebuilds the channel proxies of the track's Control Rig sections. */
	static void CacheTrackChannelProxies(const UMovieSceneTrack* Track)
	{
		if (!Track)
		{
			return;
		}
		for (UMovieSceneSection* Section : Track->GetAllSections())
		{
			if (Cast<UMovieSceneControlRigParameterSection>(Section))
			{
				Section->GetChannelProxy();
			}
		}
	}

	/** Rebuilds the channel proxies of every Control Rig section in the sequence. */
	static void CacheSequenceChannelProxies(const UMovieSceneSequence* Sequence)
	{
		const UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!MovieScene)
		{
			return;
		}
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			for (const UMovieSceneTrack* Track : Binding.GetTracks())
			{
				if (Track && Track->IsA<UMovieSceneControlRigParameterTrack>())
				{
					CacheTrackChannelProxies(Track);
				}
			}
		}
	}

	/** Returns the open Sequencer, or raises and returns null when no level sequence is open. */
	static TSharedPtr<ISequencer> RequireSequencer(const TCHAR* FunctionName)
	{
		TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() ? GetSequencerFromAsset() : nullptr;
		if (!Sequencer.IsValid())
		{
			RaiseError(FString::Printf(TEXT("%s: No level sequence is open in Sequencer"), FunctionName));
		}
		return Sequencer;
	}

	/** Returns the open Sequencer when LevelSequence is valid and is its focused sequence; raises and returns null otherwise. */
	static TSharedPtr<ISequencer> RequireFocusedSequencer(const ULevelSequence* LevelSequence, const TCHAR* FunctionName)
	{
		if (!CheckMovieScene(LevelSequence, false, FunctionName))
		{
			return nullptr;
		}
		TSharedPtr<ISequencer> Sequencer = RequireSequencer(FunctionName);
		if (Sequencer.IsValid() && Sequencer->GetFocusedMovieSceneSequence() != LevelSequence)
		{
			RaiseError(FString::Printf(TEXT("%s: Level sequence '%s' is not the sequence focused in Sequencer"), FunctionName, *LevelSequence->GetName()));
			return nullptr;
		}
		return Sequencer;
	}

	/** Returns the active Control Rig Animation Mode, or raises and returns null when it is not active. */
	static FControlRigEditMode* RequireAnimationMode(const TCHAR* FunctionName)
	{
		FControlRigEditMode* ControlRigEditMode = IsRunningCommandlet() ? nullptr
			: static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
		if (!ControlRigEditMode)
		{
			RaiseError(FString::Printf(TEXT("%s: Animation Mode is not active"), FunctionName));
		}
		return ControlRigEditMode;
	}

	/** Returns the named control, or raises and returns null when the rig is null or has no such control. */
	static FRigControlElement* RequireControl(UControlRig* ControlRig, FName ControlName, const TCHAR* FunctionName)
	{
		if (!CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null")))
		{
			return nullptr;
		}
		FRigControlElement* ControlElement = ControlRig->FindControl(ControlName);
		if (!ControlElement)
		{
			RaiseError(FString::Printf(TEXT("%s: Control '%s' does not exist on Control Rig '%s'"), FunctionName, *ControlName.ToString(), *ControlRig->GetName()));
		}
		return ControlElement;
	}

	/** Returns the section as a Control Rig section, or raises and returns null when it is null, not a Control Rig section, or inaccessible. */
	static UMovieSceneControlRigParameterSection* RequireControlRigSection(UMovieSceneSection* Section, bool bRequireWritable, const TCHAR* FunctionName)
	{
		if (!CheckAccess(Section, bRequireWritable, FunctionName, TEXT("The section is null")))
		{
			return nullptr;
		}
		UMovieSceneControlRigParameterSection* ControlRigSection = Cast<UMovieSceneControlRigParameterSection>(Section);
		if (!ControlRigSection)
		{
			RaiseError(FString::Printf(TEXT("%s: Section '%s' is not a Control Rig section"), FunctionName, *Section->GetName()));
		}
		return ControlRigSection;
	}

	/** Returns the track as a Control Rig track, or raises and returns null when it is null, not a Control Rig track, or inaccessible. */
	static UMovieSceneControlRigParameterTrack* RequireControlRigTrack(UMovieSceneTrack* Track, bool bRequireWritable, const TCHAR* FunctionName)
	{
		if (!CheckAccess(Track, bRequireWritable, FunctionName, TEXT("The track is null")))
		{
			return nullptr;
		}
		UMovieSceneControlRigParameterTrack* ControlRigTrack = Cast<UMovieSceneControlRigParameterTrack>(Track);
		if (!ControlRigTrack)
		{
			RaiseError(FString::Printf(TEXT("%s: Track '%s' is not a Control Rig track"), FunctionName, *Track->GetName()));
		}
		return ControlRigTrack;
	}
}

TArray<FName> UControlRigSequencerEditorLibrary::GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	if (Provider.GetInterface() && Provider->IsRestricted())
	{
		// Hide FBX export from restricted hosts.
		return {
			GET_FUNCTION_NAME_CHECKED(UControlRigSequencerEditorLibrary, ExportFBXFromControlRigSection),
			GET_FUNCTION_NAME_CHECKED(UControlRigSequencerEditorLibrary, ExportFBXFromControlRigSectionAsync)
		};
	}
	return {};
}

TArray<UControlRig*> UControlRigSequencerEditorLibrary::GetVisibleControlRigs()
{
	TArray<UControlRig*> ControlRigs;
	if (FControlRigEditMode* ControlRigEditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("GetVisibleControlRigs")))
	{
		ControlRigs = ControlRigEditMode->GetControlRigsArray(true /*bIsVisible*/);
	}
	return ControlRigs;
}

TArray<FControlRigSequencerBindingProxy> UControlRigSequencerEditorLibrary::GetControlRigs(ULevelSequence* LevelSequence)
{
	TArray<FControlRigSequencerBindingProxy> ControlRigBindingProxies;
	// Asset permission checks apply to script callers only; editor callers keep a plain null check.
	const bool bIsScriptCall = UE::ControlRigEditor::Scripting::IsScriptCall();
	const bool bValidSequence = bIsScriptCall ? UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, false, TEXT("GetControlRigs")) != nullptr
		: (LevelSequence && LevelSequence->GetMovieScene());
	if (bValidSequence)
	{
		const UMovieScene* MovieScene = LevelSequence->GetMovieScene();
		if (MovieScene)
		{
			const TArray<FMovieSceneBinding>& Bindings = MovieScene->GetBindings();
			for (const FMovieSceneBinding& Binding : Bindings)
			{
				TArray<UMovieSceneTrack*> Tracks = MovieScene->FindTracks(UMovieSceneControlRigParameterTrack::StaticClass(), Binding.GetObjectGuid(), NAME_None);
				for (UMovieSceneTrack* AnyOleTrack : Tracks)
				{
					UMovieSceneControlRigParameterTrack* Track = Cast<UMovieSceneControlRigParameterTrack>(AnyOleTrack);
					if (Track && Track->GetControlRig())
					{
						FControlRigSequencerBindingProxy BindingProxy;
						BindingProxy.Track = Track;
						
						BindingProxy.ControlRig = Cast<UControlRig>(Track->GetControlRig());
						BindingProxy.Proxy.BindingID = Binding.GetObjectGuid();
						BindingProxy.Proxy.Sequence = LevelSequence;
						ControlRigBindingProxies.Add(BindingProxy);
					}
				}
			}
		}
	}
	return ControlRigBindingProxies;
}

static TArray<UObject*> GetBoundObjects(UWorld* World, ULevelSequence* LevelSequence, const FMovieSceneBindingProxy& Binding, ULevelSequencePlayer** OutPlayer, ALevelSequenceActor** OutActor)
{
	FMovieSceneSequencePlaybackSettings Settings;

	ULevelSequencePlayer* Player = ULevelSequencePlayer::CreateLevelSequencePlayer(World, LevelSequence, Settings, *OutActor);
	*OutPlayer = Player;
	if (!Player || !Player->GetEvaluationState())
	{
		return {};
	}

	// Evaluation needs to occur in order to obtain spawnables
	Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(LevelSequence->GetMovieScene()->GetPlaybackRange().GetLowerBoundValue().Value, EUpdatePositionMethod::Play));

	FMovieSceneSequenceID SequenceId = Player->GetEvaluationState()->FindSequenceId(LevelSequence);

	FMovieSceneObjectBindingID ObjectBinding = UE::MovieScene::FFixedObjectBindingID(Binding.BindingID, SequenceId);
	TArray<UObject*> BoundObjects = Player->GetBoundObjects(ObjectBinding);
	
	return BoundObjects;
}

static void AcquireSkeletonAndSkelMeshCompFromObject(UObject* BoundObject, USkeleton** OutSkeleton, USkeletalMeshComponent** OutSkeletalMeshComponent)
{
	*OutSkeletalMeshComponent = nullptr;
	*OutSkeleton = nullptr;
	if (AActor* Actor = Cast<AActor>(BoundObject))
	{
		for (UActorComponent* Component : Actor->GetComponents())
		{
			USkeletalMeshComponent* SkeletalMeshComp = Cast<USkeletalMeshComponent>(Component);
			if (SkeletalMeshComp)
			{
				*OutSkeletalMeshComponent = SkeletalMeshComp;
				if (SkeletalMeshComp->GetSkeletalMeshAsset() && SkeletalMeshComp->GetSkeletalMeshAsset()->GetSkeleton())
				{
					*OutSkeleton = SkeletalMeshComp->GetSkeletalMeshAsset()->GetSkeleton();
				}
				return;
			}
		}

		AActor* ActorCDO = Cast<AActor>(Actor->GetClass()->GetDefaultObject());
		if (ActorCDO)
		{
			for (UActorComponent* Component : ActorCDO->GetComponents())
			{
				USkeletalMeshComponent* SkeletalMeshComp = Cast<USkeletalMeshComponent>(Component);
				if (SkeletalMeshComp)
				{
					*OutSkeletalMeshComponent = SkeletalMeshComp;
					if (SkeletalMeshComp->GetSkeletalMeshAsset() && SkeletalMeshComp->GetSkeletalMeshAsset()->GetSkeleton())
					{
						*OutSkeleton = SkeletalMeshComp->GetSkeletalMeshAsset()->GetSkeleton();
					}
					return;
				}
			}
		}

		UBlueprintGeneratedClass* ActorBlueprintGeneratedClass = Cast<UBlueprintGeneratedClass>(Actor->GetClass());
		if (ActorBlueprintGeneratedClass)
		{
			const TArray<USCS_Node*>& ActorBlueprintNodes = ActorBlueprintGeneratedClass->SimpleConstructionScript->GetAllNodes();

			for (USCS_Node* Node : ActorBlueprintNodes)
			{
				if (Node->ComponentClass && Node->ComponentClass->IsChildOf(USkeletalMeshComponent::StaticClass()))
				{
					USkeletalMeshComponent* SkeletalMeshComp = Cast<USkeletalMeshComponent>(Node->GetActualComponentTemplate(ActorBlueprintGeneratedClass));
					if (SkeletalMeshComp)
					{
						*OutSkeletalMeshComponent = SkeletalMeshComp;
						if (SkeletalMeshComp->GetSkeletalMeshAsset() && SkeletalMeshComp->GetSkeletalMeshAsset()->GetSkeleton())
						{
							*OutSkeleton = SkeletalMeshComp->GetSkeletalMeshAsset()->GetSkeleton();
						}
					}
				}
			}
		}
	}
	else if (USkeletalMeshComponent* SkeletalMeshComponent = Cast<USkeletalMeshComponent>(BoundObject))
	{
		*OutSkeletalMeshComponent = SkeletalMeshComponent;
		if (SkeletalMeshComponent->GetSkeletalMeshAsset() && SkeletalMeshComponent->GetSkeletalMeshAsset()->GetSkeleton())
		{
			*OutSkeleton = SkeletalMeshComponent->GetSkeletalMeshAsset()->GetSkeleton();
		}
	}
}


bool UControlRigSequencerEditorLibrary::IsControlRigReferenceAllowed(const ULevelSequence* LevelSequence, const FControlRigAssetStrongReference& InRef, FString& OutError)
{
	return UE::SequencerScripting::IsAssetReferenceAllowedForScripting(LevelSequence, UE::ControlRigEditor::Scripting::GetRigReferenceAsset(InRef), OutError);
}

UMovieSceneControlRigParameterTrack* UControlRigSequencerEditorLibrary::AddControlRigToBinding(ULevelSequence* LevelSequence, const FControlRigAssetStrongReference& InRef, FGuid ObjectBinding, UControlRig* InExistingControlRig, bool bIsAdditiveControlRig, TFunction<UMovieSceneControlRigParameterTrack*(FGuid)> InTrackCreationCallback)
{
	// Guarded because Get() asserts (check(CurrentApplication.IsValid())) when Slate
	// isn't up. This is now a public entry point reachable from Python, so it can be
	// called from a commandlet or during startup/shutdown - and the assert would fire
	// here, ahead of any argument validation. Dismissing menus is purely cosmetic
	// cleanup for the interactive case, so skipping it headless costs nothing.
	if (FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().DismissAllMenus();
	}
	FControlRigAssetStrongReference RigSource = InExistingControlRig ? InExistingControlRig->GetAssetReference() : InRef;
	const UClass* ResolvedRigClass = RigSource.GetRigClass();
	if (!RigSource.IsValid() || !ResolvedRigClass || !ResolvedRigClass->IsChildOf(UControlRig::StaticClass()) ||
		!LevelSequence || !LevelSequence->GetMovieScene())
	{
		return nullptr;
	}
	FString ReferenceError;
	if (!IsControlRigReferenceAllowed(LevelSequence, RigSource, ReferenceError))
	{
		const FString Message = FString::Printf(TEXT("AddControlRigToBinding: %s"), *ReferenceError);
		if (UE::ControlRigEditor::Scripting::IsScriptCall())
		{
			UE::ControlRigEditor::Scripting::RaiseError(Message);
		}
		else
		{
			UE_LOGF(LogControlRigEditor, Error, "%ls", *Message);
		}
		return nullptr;
	}
	
	UMovieScene* OwnerMovieScene = LevelSequence->GetMovieScene();
	TSharedPtr<ISequencer> SharedSequencer = GetSequencerFromAsset();
	ISequencer* Sequencer = nullptr; // will be valid  if we have a ISequencer AND it's focused.
	if (SharedSequencer.IsValid() && SharedSequencer->GetFocusedMovieSceneSequence() == LevelSequence)
	{
		Sequencer = SharedSequencer.Get();
	}
	LevelSequence->Modify();
	OwnerMovieScene->Modify();

	// Additive check evaluates against the rig class — for the asset branch this is the host
	// class (UControlRig/UModularRig), whose CDO does not reflect the asset's actual event
	// support. 
	if (bIsAdditiveControlRig && RigSource.GetBlueprintClass() != UFKControlRig::StaticClass() && !RigSource.GetSupportedEvents().Contains(FRigUnit_InverseExecution::EventName))
	{
		UE_LOGF(LogControlRigEditor, Error, "Cannot add an additive control rig which does not contain a backwards solve event.");
		return nullptr;
	}
	
	FScopedTransaction AddControlRigTrackTransaction(LOCTEXT("AddControlRigTrack", "Add Control Rig Track"));

	// Optional callback lets callers (e.g. the mixer-layer entry point) plug in alternate
	// track creation while reusing all of the CR instantiation / section setup below.
	UMovieSceneControlRigParameterTrack* Track = InTrackCreationCallback
		? InTrackCreationCallback(ObjectBinding)
		: Cast<UMovieSceneControlRigParameterTrack>(OwnerMovieScene->AddTrack(UMovieSceneControlRigParameterTrack::StaticClass(), ObjectBinding));
	if (Track)
	{
		FString ObjectName = InRef.GetName();
		ObjectName.RemoveFromEnd(TEXT("_C"));

		bool bSequencerOwnsControlRig = false;
		UControlRig* ControlRig = InExistingControlRig;
		if (ControlRig == nullptr)
		{
			ControlRig = InRef.CreateInstance(Track, FName(*ObjectName), RF_Transactional);
			bSequencerOwnsControlRig = true;
		}
		if (ControlRig == nullptr)
		{
			UE_LOGF(LogControlRigEditor, Error, "Failed to create a Control Rig instance for %ls.", *ObjectName);
			if (!InTrackCreationCallback)
			{
				OwnerMovieScene->RemoveTrack(*Track);
			}
			return nullptr;
		}

		ControlRig->Modify();
		if (UFKControlRig* FKControlRig = Cast<UFKControlRig>(Cast<UControlRig>(ControlRig)))
		{
			if (bIsAdditiveControlRig)
			{
				FKControlRig->SetApplyMode(EControlRigFKRigExecuteMode::Additive);
			}
		}
		else
		{
			ControlRig->SetIsAdditive(bIsAdditiveControlRig);
		}
		// Binds the binding's skeletal mesh component before Initialize, as the track editor does.
		USkeletalMeshComponent* SkeletalMeshComponent = nullptr;
		if (Sequencer)
		{
			for (const TWeakObjectPtr<>& BoundObject : Sequencer->FindBoundObjects(ObjectBinding, Sequencer->GetFocusedTemplateID()))
			{
				USkeleton* Skeleton = nullptr;
				AcquireSkeletonAndSkelMeshCompFromObject(BoundObject.Get(), &Skeleton, &SkeletalMeshComponent);
				if (SkeletalMeshComponent)
				{
					break;
				}
			}
		}
		ControlRig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());
		if (SkeletalMeshComponent)
		{
			ControlRig->GetObjectBinding()->BindToObject(SkeletalMeshComponent);
			ControlRig->GetDataSourceRegistry()->RegisterDataSource(UControlRig::OwnerComponent, SkeletalMeshComponent);
		}
		// Do not re-initialize an existing rig. The asset branch's CreateInstance already ran
		// InitializeInstance, so it re-initializes only when a skeletal mesh component was bound,
		// re-running construction with the binding as the track editor does.
		if (!InExistingControlRig && (InRef.GetBlueprintClass() || SkeletalMeshComponent))
		{
			ControlRig->Initialize();
		}
		ControlRig->Evaluate_AnyThread();

		if (SharedSequencer.IsValid())
		{
			SharedSequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
		}

		Track->Modify();
		UMovieSceneSection* NewSection = Track->CreateControlRigSection(0, ControlRig, bSequencerOwnsControlRig);
		NewSection->Modify();

		Track->SetTrackName(FName(*ObjectName));
		if (bIsAdditiveControlRig)
		{
			const FString AdditiveObjectName = ObjectName + TEXT(" (Layered)");
			Track->SetDisplayName(FText::FromString(AdditiveObjectName));
		}
		else
		{
			Track->SetDisplayName(FText::FromString(ObjectName));
		}
		UControlRigSequencerEditorLibrary::MarkLayeredModeOnTrackDisplay(Track);

		if (SharedSequencer.IsValid())
		{
			SharedSequencer->EmptySelection();
			SharedSequencer->SelectSection(NewSection);
			SharedSequencer->ThrobSectionSelection();
			SharedSequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
			SharedSequencer->ObjectImplicitlyAdded(ControlRig);
		}

		// GLevelEditorModeTools() hard-asserts in a commandlet
		// (checkf(!IsRunningCommandlet()) in UnrealEdGlobals.cpp), and this sits after
		// the track is created but before it is returned - so an unguarded call would
		// crash a script/commandlet caller instead of handing back the finished track.
		// Activating the Control Rig edit mode is interactive-only polish, so skipping
		// it headless leaves the created track fully valid.
		if (!IsRunningCommandlet())
		{
			FControlRigEditMode* ControlRigEditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
			if (!ControlRigEditMode)
			{
				GLevelEditorModeTools().ActivateMode(FControlRigEditMode::ModeName);
				ControlRigEditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));

			}
			if (ControlRigEditMode)
			{
				ControlRigEditMode->AddControlRigObject(ControlRig, SharedSequencer);
			}
		}
		// Caches the new section's channel proxy, which builds its control channel map for keying.
		NewSection->GetChannelProxy();
		return Track;
	}
	return nullptr;
}

UMovieSceneTrack* UControlRigSequencerEditorLibrary::FindOrCreateControlRigTrack(UWorld* World, ULevelSequence* LevelSequence, const UClass* ControlRigClass, const FMovieSceneBindingProxy& InBinding, bool bIsLayeredControlRig)
{
	if (!ControlRigClass)
	{
		return nullptr;
	}

	FControlRigAssetStrongReference Ref(const_cast<UClass*>(ControlRigClass));
	return FindOrCreateControlRigTrackFromReference(World, LevelSequence, Ref, InBinding, bIsLayeredControlRig);
}

UMovieSceneTrack* UControlRigSequencerEditorLibrary::FindOrCreateControlRigTrackFromReference(UWorld* World, ULevelSequence* LevelSequence, const FControlRigAssetStrongReference& InRef, const FMovieSceneBindingProxy& InBinding, bool bIsLayeredControlRig)
{
	using namespace UE::ControlRigEditor::Scripting;
	static const TCHAR* FunctionName = TEXT("FindOrCreateControlRigTrackFromReference");

	if (!InRef.IsValid() || !InRef.GetRigClass() || !InRef.GetRigClass()->IsChildOf(UControlRig::StaticClass()))
	{
		RaiseError(FString::Printf(TEXT("%s: The Control Rig reference is not a valid Control Rig class or asset"), FunctionName));
		return nullptr;
	}
	UMovieScene* MovieScene = CheckMovieScene(LevelSequence, true, FunctionName);
	if (!MovieScene)
	{
		return nullptr;
	}
	if (InBinding.Sequence != LevelSequence)
	{
		RaiseError(FString::Printf(TEXT("%s: The binding does not belong to level sequence '%s'"), FunctionName, *LevelSequence->GetName()));
		return nullptr;
	}
	const FMovieSceneBinding* Binding = InBinding.BindingID.IsValid() ? MovieScene->FindBinding(InBinding.BindingID) : nullptr;
	if (!Binding)
	{
		RaiseError(FString::Printf(TEXT("%s: The binding does not exist in level sequence '%s'"), FunctionName, *LevelSequence->GetName()));
		return nullptr;
	}

	TArray<UMovieSceneTrack*> Tracks = MovieScene->FindTracks(UMovieSceneControlRigParameterTrack::StaticClass(), Binding->GetObjectGuid(), NAME_None);
	for (UMovieSceneTrack* AnyOleTrack : Tracks)
	{
		UMovieSceneControlRigParameterTrack* Track = Cast<UMovieSceneControlRigParameterTrack>(AnyOleTrack);
		if (Track && Track->GetControlRig() && InRef.IsSourceOf(Track->GetControlRig()))
		{
			return Track;
		}
	}

	if (bIsLayeredControlRig && InRef.GetBlueprintClass() != UFKControlRig::StaticClass() && !InRef.GetSupportedEvents().Contains(FRigUnit_InverseExecution::EventName))
	{
		RaiseError(FString::Printf(TEXT("%s: A layered Control Rig requires a backwards solve event, which '%s' does not have"), FunctionName, *InRef.GetName()));
		return nullptr;
	}
	if (!CheckAssetReference(LevelSequence, GetRigReferenceAsset(InRef), FunctionName))
	{
		return nullptr;
	}

	UMovieSceneControlRigParameterTrack* NewTrack = UControlRigSequencerEditorLibrary::AddControlRigToBinding(LevelSequence, InRef, InBinding.BindingID, nullptr, bIsLayeredControlRig, nullptr);
	if (!NewTrack)
	{
		RaiseError(FString::Printf(TEXT("%s: Failed to create a Control Rig track for '%s'"), FunctionName, *InRef.GetName()));
	}
	return NewTrack;
}

FControlRigAssetStrongReference UControlRigSequencerEditorLibrary::MakeControlRigReference(const FString& AssetOrClassPath)
{
	using namespace UE::ControlRigEditor::Scripting;
	static const TCHAR* FunctionName = TEXT("MakeControlRigReference");

	// A package path such as /Game/Rigs/CR_Body names the asset of the same name inside the package.
	FString ObjectPath = AssetOrClassPath;
	if (FPackageName::IsValidLongPackageName(ObjectPath))
	{
		ObjectPath = FString::Printf(TEXT("%s.%s"), *ObjectPath, *FPackageName::GetShortName(ObjectPath));
	}
	UObject* LoadedObject = ObjectPath.IsEmpty() ? nullptr : StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath, nullptr, LOAD_NoWarn);

	FControlRigAssetStrongReference Reference;
	if (UClass* LoadedClass = Cast<UClass>(LoadedObject))
	{
		// Checks the class itself when it has no ClassGeneratedBy (a cooked Blueprint class).
		const UObject* ClassAsset = LoadedClass->ClassGeneratedBy ? LoadedClass->ClassGeneratedBy.Get() : (LoadedClass->IsNative() ? nullptr : LoadedClass);
		if (ClassAsset && !CheckAccess(ClassAsset, false, FunctionName, TEXT("The asset is null")))
		{
			return Reference;
		}
		if (LoadedClass->IsChildOf(UControlRig::StaticClass()))
		{
			Reference = FControlRigAssetStrongReference(TSubclassOf<UControlRig>(LoadedClass));
		}
	}
	else if (LoadedObject)
	{
		if (!CheckAccess(LoadedObject, false, FunctionName, TEXT("The asset is null")))
		{
			return Reference;
		}
		Reference = FControlRigAssetStrongReference(LoadedObject);
	}

	if (!Reference.IsValid() || !Reference.GetRigClass())
	{
		RaiseError(FString::Printf(TEXT("%s: '%s' is not a Control Rig asset or Control Rig class"), FunctionName, *AssetOrClassPath));
		return FControlRigAssetStrongReference();
	}
	return Reference;
}

TArray<FControlRigSequencerBindingProxy> UControlRigSequencerEditorLibrary::FindControlRigTracks(ULevelSequence* LevelSequence, const FControlRigAssetStrongReference& InRef)
{
	TArray<FControlRigSequencerBindingProxy> Matches;
	if (!InRef.IsValid())
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("FindControlRigTracks: The Control Rig reference is not a valid Control Rig class or asset"));
		return Matches;
	}
	for (const FControlRigSequencerBindingProxy& Proxy : GetControlRigs(LevelSequence))
	{
		if (Proxy.ControlRig && InRef.IsSourceOf(Proxy.ControlRig))
		{
			Matches.Add(Proxy);
		}
	}
	return Matches;
}

TArray<FControlRigSequencerControlInfo> UControlRigSequencerEditorLibrary::GetControlRigControls(UControlRig* ControlRig)
{
	TArray<FControlRigSequencerControlInfo> Controls;
	if (!UE::ControlRigEditor::Scripting::CheckAccess(ControlRig, false, TEXT("GetControlRigControls"), TEXT("The Control Rig is null")) || !ControlRig->GetHierarchy())
	{
		return Controls;
	}
	for (const FName& ControlName : ControlRig->GetSortedControls())
	{
		if (FRigControlElement* ControlElement = ControlRig->FindControl(ControlName))
		{
			FControlRigSequencerControlInfo& Info = Controls.AddDefaulted_GetRef();
			Info.ControlName = ControlName;
			Info.ControlType = ControlRig->GetHierarchy()->GetControlSettingsTopology(ControlElement).ControlType;
		}
	}
	return Controls;
}

TArray<FName> UControlRigSequencerEditorLibrary::GetSelectedControlRigControls(UControlRig* ControlRig)
{
	if (!UE::ControlRigEditor::Scripting::CheckAccess(ControlRig, false, TEXT("GetSelectedControlRigControls"), TEXT("The Control Rig is null")))
	{
		return {};
	}
	return ControlRig->CurrentControlSelection();
}

void UControlRigSequencerEditorLibrary::SelectControlRigControls(UControlRig* ControlRig, const TArray<FName>& ControlNames, bool bSelect, bool bClearSelection)
{
	using namespace UE::ControlRigEditor::Scripting;
	static const TCHAR* FunctionName = TEXT("SelectControlRigControls");
	if (!CheckAccess(ControlRig, false, FunctionName, TEXT("The Control Rig is null")))
	{
		return;
	}
	TArray<FString> MissingControls;
	for (const FName& ControlName : ControlNames)
	{
		if (!ControlRig->FindControl(ControlName))
		{
			MissingControls.Add(ControlName.ToString());
		}
	}
	if (MissingControls.Num() > 0)
	{
		RaiseError(FString::Printf(TEXT("%s: Controls do not exist on Control Rig '%s': %s"), FunctionName, *ControlRig->GetName(), *FString::Join(MissingControls, TEXT(", "))));
		return;
	}

	constexpr bool bSetupUndo = true;
	const FScopedTransaction Transaction(LOCTEXT("SelectControlRigControls_Transaction", "Select Control Rig Controls"));
	if (bSelect && bClearSelection)
	{
		ControlRig->ClearControlSelection(bSetupUndo);
	}
	for (const FName& ControlName : ControlNames)
	{
		ControlRig->SelectControl(ControlName, bSelect, bSetupUndo);
	}
}

FControlRigAnimationModeSettings UControlRigSequencerEditorLibrary::GetAnimationModeSettings()
{
	const UControlRigEditModeSettings* EditModeSettings = GetDefault<UControlRigEditModeSettings>();
	FControlRigAnimationModeSettings Settings;
	Settings.TransformGizmoSize = GetDefault<UTransformGizmoEditorSettings>()->TransformGizmoSize;
	Settings.bDisplayHierarchy = EditModeSettings->bDisplayHierarchy;
	Settings.bDisplayNulls = EditModeSettings->bDisplayNulls;
	Settings.bHideControlShapes = EditModeSettings->bHideControlShapes;
	Settings.bOnlySelectRigControls = EditModeSettings->bOnlySelectRigControls;
	Settings.bLocalTransformsInEachLocalSpace = EditModeSettings->bLocalTransformsInEachLocalSpace;
	Settings.bDisplaySockets = EditModeSettings->bDisplaySockets;
	Settings.bShowAllProxyControls = EditModeSettings->bShowAllProxyControls;
	Settings.bShowControlsAsOverlay = EditModeSettings->bShowControlsAsOverlay;
	Settings.bDisplayAxesOnSelection = EditModeSettings->bDisplayAxesOnSelection;
	Settings.AxisScale = EditModeSettings->AxisScale;
	Settings.AxisThickness = EditModeSettings->AxisThickness;
	Settings.bCoordSystemPerWidgetMode = EditModeSettings->bCoordSystemPerWidgetMode;
	Settings.bMirrorControlsOnKeys = EditModeSettings->bMirrorControlsOnKeys;
	Settings.bMirrorControlsAtCurrentTime = EditModeSettings->bMirrorControlsAtCurrentTime;
	Settings.bMirrorControlsCopyTangents = EditModeSettings->bMirrorControlsCopyTangents;
	Settings.bMirrorControlsFlipTangents = EditModeSettings->bMirrorControlsFlipTangents;
	Settings.bShowConstraints = EditModeSettings->GetConstraintVisualizationConfig().bShouldVisualize;
	Settings.bShowInactiveConstraints = EditModeSettings->GetConstraintVisualizationConfig().bShouldVisualizeInactive;
	Settings.bAutoKeyOnRelease = GetDefault<UAnimationAuthoringSettings>()->bAutoKeyOnRelease;
	const UTweenSettings* TweenSettings = GetDefault<UTweenSettings>();
	Settings.TweenNoiseAmplitude = TweenSettings->NoiseAmplitude;
	Settings.TweenNoiseFrequency = TweenSettings->NoiseFrequency;
	Settings.TweenWaveAmplitude = TweenSettings->WaveAmplitude;
	Settings.TweenWavePeriodSeconds = TweenSettings->WavePeriodSeconds;
	Settings.TweenWavePhaseOffset = TweenSettings->WaveFrequencyOffset;
	return Settings;
}

void UControlRigSequencerEditorLibrary::SetAnimationModeSettings(const FControlRigAnimationModeSettings& Settings)
{
	if (!FMath::IsFinite(Settings.TransformGizmoSize) || Settings.TransformGizmoSize < -10.0f || Settings.TransformGizmoSize > 150.0f)
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetAnimationModeSettings: TransformGizmoSize %f is outside -10 to 150"), Settings.TransformGizmoSize));
		return;
	}
	if (!FMath::IsFinite(Settings.AxisScale) || Settings.AxisScale < 0.0f || !FMath::IsFinite(Settings.AxisThickness) || Settings.AxisThickness < 0.0f)
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetAnimationModeSettings: AxisScale %f and AxisThickness %f must be 0 or more"), Settings.AxisScale, Settings.AxisThickness));
		return;
	}
	const TPair<const TCHAR*, double> TweenValues[] = {
		{ TEXT("TweenNoiseAmplitude"), Settings.TweenNoiseAmplitude }, { TEXT("TweenNoiseFrequency"), Settings.TweenNoiseFrequency },
		{ TEXT("TweenWaveAmplitude"), Settings.TweenWaveAmplitude }, { TEXT("TweenWavePeriodSeconds"), Settings.TweenWavePeriodSeconds },
		{ TEXT("TweenWavePhaseOffset"), Settings.TweenWavePhaseOffset } };
	for (const TPair<const TCHAR*, double>& TweenValue : TweenValues)
	{
		if (!FMath::IsFinite(TweenValue.Value))
		{
			UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetAnimationModeSettings: %s %f is not finite"), TweenValue.Key, TweenValue.Value));
			return;
		}
	}

	UControlRigEditModeSettings* EditModeSettings = GetMutableDefault<UControlRigEditModeSettings>();
	EditModeSettings->bDisplayHierarchy = Settings.bDisplayHierarchy;
	EditModeSettings->bDisplayNulls = Settings.bDisplayNulls;
	EditModeSettings->bHideControlShapes = Settings.bHideControlShapes;
	EditModeSettings->bOnlySelectRigControls = Settings.bOnlySelectRigControls;
	EditModeSettings->bLocalTransformsInEachLocalSpace = Settings.bLocalTransformsInEachLocalSpace;
	EditModeSettings->bDisplaySockets = Settings.bDisplaySockets;
	EditModeSettings->bShowAllProxyControls = Settings.bShowAllProxyControls;
	EditModeSettings->bShowControlsAsOverlay = Settings.bShowControlsAsOverlay;
	EditModeSettings->bDisplayAxesOnSelection = Settings.bDisplayAxesOnSelection;
	EditModeSettings->AxisScale = Settings.AxisScale;
	EditModeSettings->AxisThickness = Settings.AxisThickness;
	EditModeSettings->bCoordSystemPerWidgetMode = Settings.bCoordSystemPerWidgetMode;
	EditModeSettings->bMirrorControlsOnKeys = Settings.bMirrorControlsOnKeys;
	EditModeSettings->bMirrorControlsAtCurrentTime = Settings.bMirrorControlsAtCurrentTime;
	EditModeSettings->bMirrorControlsCopyTangents = Settings.bMirrorControlsCopyTangents;
	EditModeSettings->bMirrorControlsFlipTangents = Settings.bMirrorControlsFlipTangents;
	EditModeSettings->ConstraintVisualizationConfig.bShouldVisualize = Settings.bShowConstraints;
	EditModeSettings->ConstraintVisualizationConfig.bShouldVisualizeInactive = Settings.bShowInactiveConstraints;
	// Saves the config and broadcasts OnSettingsChange to open Animation Mode sessions.
	EditModeSettings->PostEditChange();

	GetMutableDefault<UTransformGizmoEditorSettings>()->SetTransformGizmoSize(Settings.TransformGizmoSize);

	UAnimationAuthoringSettings* AuthoringSettings = GetMutableDefault<UAnimationAuthoringSettings>();
	AuthoringSettings->bAutoKeyOnRelease = Settings.bAutoKeyOnRelease;
	AuthoringSettings->SaveConfig();
	// Broadcasts OnSettingsChange to the Control Rig track editors.
	AuthoringSettings->PostEditChange();

	UTweenSettings* TweenSettings = GetMutableDefault<UTweenSettings>();
	TweenSettings->NoiseAmplitude = Settings.TweenNoiseAmplitude;
	TweenSettings->NoiseFrequency = Settings.TweenNoiseFrequency;
	TweenSettings->WaveAmplitude = Settings.TweenWaveAmplitude;
	TweenSettings->WavePeriodSeconds = Settings.TweenWavePeriodSeconds;
	TweenSettings->WaveFrequencyOffset = Settings.TweenWavePhaseOffset;
	TweenSettings->SaveConfig();
}


TArray<UMovieSceneTrack*> UControlRigSequencerEditorLibrary::FindOrCreateControlRigComponentTrack(UWorld* World, ULevelSequence* LevelSequence, const FMovieSceneBindingProxy& InBinding)
{
	using namespace UE::ControlRigEditor::Scripting;
	static const TCHAR* FunctionName = TEXT("FindOrCreateControlRigComponentTrack");

	TArray< UMovieSceneTrack*> Tracks;
	TArray<UObject*, TInlineAllocator<1>> Result;
	UMovieScene* MovieScene = CheckMovieScene(LevelSequence, true, FunctionName);
	if (!MovieScene || !CheckNotNull(World, FunctionName, TEXT("The world is null")))
	{
		return Tracks;
	}
	if (InBinding.Sequence != LevelSequence || !MovieScene->FindBinding(InBinding.BindingID))
	{
		RaiseError(FString::Printf(TEXT("%s: The binding does not exist in level sequence '%s'"), FunctionName, *LevelSequence->GetName()));
		return Tracks;
	}
	ALevelSequenceActor* OutActor = nullptr;
	ULevelSequencePlayer* OutPlayer = nullptr;
	Result = GetBoundObjects(World, LevelSequence, InBinding, &OutPlayer, &OutActor);
	if (Result.Num() == 0 || !Result[0])
	{
		RaiseError(FString::Printf(TEXT("%s: The binding has no bound object"), FunctionName));
	}
	else
	{
		UObject* BoundObject = Result[0];
		if (AActor* BoundActor = Cast<AActor>(BoundObject))
		{
			TArray<UControlRigComponent*> ControlRigComponents;
			BoundActor->GetComponents<UControlRigComponent>(ControlRigComponents);
			TArray<TPair<UControlRig*, UMovieSceneControlRigParameterTrack*>> RigsAndTracks;
			TArray<const UObject*> NewRigAssets;
			for (UControlRigComponent* ControlRigComponent : ControlRigComponents)
			{
				if (UControlRig* CR = Cast<UControlRig>(ControlRigComponent->GetControlRig()))
				{
					UMovieSceneControlRigParameterTrack* GoodTrack = nullptr;
					if (FMovieSceneBinding* Binding = MovieScene->FindBinding(InBinding.BindingID))
					{
						for (UMovieSceneTrack* Track : Binding->GetTracks())
						{
							if (UMovieSceneControlRigParameterTrack* ControlRigParameterTrack = Cast<UMovieSceneControlRigParameterTrack>(Track))
							{
								if (ControlRigParameterTrack->GetControlRig() == CR)
								{
									GoodTrack = ControlRigParameterTrack;
									break;
								}
							}
						}
					}
					if (GoodTrack == nullptr)
					{
						NewRigAssets.Add(GetRigReferenceAsset(CR->GetAssetReference()));
					}
					RigsAndTracks.Emplace(CR, GoodTrack);
				}
			}

			// Checks every rig that needs a new track before adding any.
			if (CheckAssetReferences(LevelSequence, NewRigAssets, FunctionName))
			{
				for (const TPair<UControlRig*, UMovieSceneControlRigParameterTrack*>& RigAndTrack : RigsAndTracks)
				{
					UMovieSceneControlRigParameterTrack* GoodTrack = RigAndTrack.Value;
					if (GoodTrack == nullptr)
					{
						GoodTrack = UControlRigSequencerEditorLibrary::AddControlRigToBinding(LevelSequence, RigAndTrack.Key->GetAssetReference(), InBinding.BindingID, RigAndTrack.Key, false, nullptr);
					}
					// AddControlRigToBinding has several nullptr-returning paths; adding
					// unconditionally would hand a BlueprintCallable caller an array with
					// null entries in it.
					if (GoodTrack)
					{
						Tracks.Add(GoodTrack);
					}
				}
			}
		}
	}

	if (OutActor)
	{
		World->DestroyActor(OutActor);
	}

	return Tracks;
}

bool UControlRigSequencerEditorLibrary::TweenControlRig(ULevelSequence* LevelSequence, UControlRig* ControlRig, float TweenValue)
{
	using namespace UE::TweeningUtilsEditor;
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("TweenControlRig");

	TWeakPtr<ISequencer> WeakSequencer = SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, FunctionName);
	if (WeakSequencer.IsValid() && Scripting::CheckAccess(ControlRig, true, FunctionName, TEXT("The Control Rig is null"))
		&& Scripting::CheckMovieScene(LevelSequence, true, FunctionName))
	{
		LevelSequence->GetMovieScene()->Modify();
		
		TControlRigTweenModel<EBlendFunction::ControlsToTween> BlendTool(WeakSequencer); 
		BlendTool.StartBlendOperationWithControlRigs({ ControlRig });
		BlendTool.BlendValues(TweenValue);
		BlendTool.StopBlendOperation();
		return true;
	}
	return false;
}

/**
 * Runs a construction requested since the rig last evaluated and returns whether it ran. Called before evaluating the sequence,
 * because Evaluate_AnyThread would otherwise run it after the sequence has set the controls and reset them to their initial values.
 * A construction can rebuild the hierarchy, so cached control elements must be found again when it ran.
 */
static bool RunPendingConstruction(UControlRig* ControlRig)
{
	UE::TScopeLock EvaluateLock(ControlRig->GetEvaluateMutex());
	if (ControlRig->IsConstructionRequired())
	{
		ControlRig->ExecuteConstructionEvents();
		return true;
	}
	return false;
}

/**
 * Runs a construction requested since the rig last evaluated, then evaluates the focused Sequencer at its current time and the rig,
 * so the rig holds its sequenced pose. Returns whether a construction ran. Call it before looking up any control element.
 */
static bool FlushPendingConstruction(UControlRig* ControlRig)
{
	if (!ControlRig || !ControlRig->IsConstructionRequired() || !RunPendingConstruction(ControlRig))
	{
		return false;
	}
	if (const TSharedPtr<ISequencer> Sequencer = GetSequencerFromAsset())
	{
		const FQualifiedFrameTime GlobalTime = Sequencer->GetGlobalTime();
		const FMovieSceneContext Context = FMovieSceneContext(FMovieSceneEvaluationRange(GlobalTime.Time, GlobalTime.Rate), Sequencer->GetPlaybackStatus()).SetHasJumped(true);
		Sequencer->GetEvaluationTemplate().EvaluateSynchronousBlocking(Context);
		FConstraintsManagerController::Get(ControlRig->GetWorld()).EvaluateAllConstraints();
	}
	UE::TScopeLock EvaluateLock(ControlRig->GetEvaluateMutex());
	ControlRig->Evaluate_AnyThread();
	return true;
}

namespace UE::Private
{
	/** Set by SetInteraction while a tool drags controls through the setters. */
	static bool bIsInteracting = false;
}

namespace UE::ControlRigEditor::SequencerLibraryDetail
{
/** Converts a frame in TimeUnit to the movie scene's tick resolution. */
static FFrameNumber ToTickFrame(const UMovieScene& InMovieScene, FFrameNumber InFrame, EMovieSceneTimeUnit InTimeUnit)
{
	return InTimeUnit == EMovieSceneTimeUnit::DisplayRate
		? FFrameRate::TransformTime(FFrameTime(InFrame), InMovieScene.GetDisplayRate(), InMovieScene.GetTickResolution()).RoundToFrame()
		: InFrame;
}

/**
 * Values set unkeyed on controls, verified with one evaluation per rig.
 * Add sets each value without keying; Verify evaluates every rig once and, when a rig overrides any of the values, restores every control and raises.
 */
class FRigValueCheck
{
public:
	/**
	 * Sets InValue on the control without keying. Layered rigs and constrained controls are not checked.
	 * The caller runs FlushPendingConstruction before looking up the control.
	 */
	void Add(UControlRig* ControlRig, FRigControlElement* Control, const FRigControlValue& InValue, const FVector* InSpecifiedEulerAngle)
	{
		if (!ControlRig || !Control || ControlRig->IsAdditive())
		{
			return;
		}
		if (!ensureMsgf(!ControlRig->IsConstructionRequired(), TEXT("FRigValueCheck: call FlushPendingConstruction before looking up control '%s'"), *Control->GetFName().ToString()))
		{
			return;
		}
		// Constrained controls take their value from the constraint, which SetConstrainedTransform compensates.
		const FConstraintsManagerController& Controller = FConstraintsManagerController::Get(ControlRig->GetWorld());
		if (!Controller.GetParentConstraints(UTransformableControlHandle::ComputeHash(ControlRig, Control->GetFName()), true).IsEmpty())
		{
			return;
		}

		URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
		const FControlSettingsTopology& Settings = Hierarchy->GetControlSettingsTopology(Control);
		UE::TScopeLock EvaluateLock(ControlRig->GetEvaluateMutex());
		FEntry& Entry = Entries.AddDefaulted_GetRef();
		Entry.ControlRig = ControlRig;
		Entry.ControlName = Control->GetFName();
		Entry.PreviousValue = ControlRig->GetControlValue(Control, ERigControlValueType::Current);
		Entry.PreviousEulerAngle = Hierarchy->GetControlSpecifiedEulerAngle(Control);
		if (InSpecifiedEulerAngle)
		{
			Hierarchy->SetControlSpecifiedEulerAngle(Control, *InSpecifiedEulerAngle);
		}
		ControlRig->SetControlValueImpl(Entry.ControlName, InValue, bNotify, FRigControlModifiedContext(EControlRigSetKey::Never), bSetupUndo);
		Entry.SetValue = ControlRig->GetControlValue(Control, ERigControlValueType::Current).GetAsTransform(Settings.ControlType, Settings.PrimaryAxis);
	}

	/** Evaluates each rig once and returns whether every control kept its value; otherwise restores every control, raises, and returns false. */
	bool Verify(const TCHAR* FunctionName)
	{
		TArray<FString> DrivenControls;
		EvaluateRigs();
		for (const FEntry& Entry : Entries)
		{
			UControlRig* ControlRig = Entry.ControlRig.Get();
			FRigControlElement* Control = ControlRig ? ControlRig->FindControl(Entry.ControlName) : nullptr;
			if (Control)
			{
				const FControlSettingsTopology& Settings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Control);
				const FTransform EvaluatedValue = ControlRig->GetControlValue(Control, ERigControlValueType::Current).GetAsTransform(Settings.ControlType, Settings.PrimaryAxis);
				if (!EvaluatedValue.Equals(Entry.SetValue, 1.e-3))
				{
					DrivenControls.Add(Entry.ControlName.ToString());
				}
			}
		}
		if (DrivenControls.IsEmpty())
		{
			return true;
		}

		for (int32 Index = Entries.Num() - 1; Index >= 0; --Index)
		{
			const FEntry& Entry = Entries[Index];
			UControlRig* ControlRig = Entry.ControlRig.Get();
			FRigControlElement* Control = ControlRig ? ControlRig->FindControl(Entry.ControlName) : nullptr;
			if (Control)
			{
				UE::TScopeLock EvaluateLock(ControlRig->GetEvaluateMutex());
				ControlRig->GetHierarchy()->SetControlSpecifiedEulerAngle(Control, Entry.PreviousEulerAngle);
				ControlRig->SetControlValueImpl(Entry.ControlName, Entry.PreviousValue, bNotify, FRigControlModifiedContext(EControlRigSetKey::Never), bSetupUndo);
			}
		}
		EvaluateRigs();
		Scripting::RaiseError(DrivenControls.Num() == 1
			? FString::Printf(TEXT("%s: Control '%s' is driven by the rig; evaluating the rig overrides the value (for example FK/IK matching), so nothing was set or keyed"),
				FunctionName, *DrivenControls[0])
			: FString::Printf(TEXT("%s: Controls '%s' are driven by the rig; evaluating the rig overrides their values (for example FK/IK matching), so nothing was set or keyed"),
				FunctionName, *FString::Join(DrivenControls, TEXT("', '"))));
		return false;
	}

private:
	static constexpr bool bNotify = true;
	static constexpr bool bSetupUndo = false;

	struct FEntry
	{
		TWeakObjectPtr<UControlRig> ControlRig;
		FName ControlName;
		FRigControlValue PreviousValue;
		FVector PreviousEulerAngle = FVector::ZeroVector;
		FTransform SetValue;
	};

	/** Evaluates each rig with an entry once. */
	void EvaluateRigs() const
	{
		TArray<UControlRig*, TInlineAllocator<2>> ControlRigs;
		for (const FEntry& Entry : Entries)
		{
			if (UControlRig* ControlRig = Entry.ControlRig.Get())
			{
				ControlRigs.AddUnique(ControlRig);
			}
		}
		for (UControlRig* ControlRig : ControlRigs)
		{
			UE::TScopeLock EvaluateLock(ControlRig->GetEvaluateMutex());
			ControlRig->Evaluate_AnyThread();
		}
	}

	TArray<FEntry> Entries;
};

/** True while setters run without checks, after their values were already verified. */
static bool bSkipRigValueChecks = false;

/**
 * Sets InValue on the control without keying and verifies the rig keeps it with one rig evaluation, in the rig's current pose.
 * Raises and returns false, after restoring the control, when the rig overrides the value.
 */
static bool CheckRigKeepsValue(UControlRig* ControlRig, FRigControlElement* Control, const FRigControlValue& InValue, const FVector* InSpecifiedEulerAngle,
	const TCHAR* FunctionName)
{
	if (bSkipRigValueChecks)
	{
		return true;
	}
	FRigValueCheck Check;
	Check.Add(ControlRig, Control, InValue, InSpecifiedEulerAngle);
	return Check.Verify(FunctionName);
}
}

namespace UE::ControlRigEditor::SequencerLibraryDetail
{
static bool BlendSingle(
	const TWeakPtr<ISequencer>& InWeakSequencer,
	const TWeakPtr<FControlRigEditMode> InWeakMode,
	EAnimToolBlendOperation InOperation,
	double InBlendValue
	)
{
	using namespace TweeningUtilsEditor;
	
	switch (InOperation)
	{
	case EAnimToolBlendOperation::Tween:
		return TControlRigTweenModel<EBlendFunction::ControlsToTween>(InWeakSequencer, InWeakMode).BlendSingle(InBlendValue);
	case EAnimToolBlendOperation::BlendToNeighbor:
		return TControlRigTweenModel<EBlendFunction::BlendNeighbor>(InWeakSequencer, InWeakMode).BlendSingle(InBlendValue);
	case EAnimToolBlendOperation::PushPull:
		return TControlRigTweenModel<EBlendFunction::PushPull>(InWeakSequencer, InWeakMode).BlendSingle(InBlendValue);
	case EAnimToolBlendOperation::BlendRelative:
		return TControlRigTweenModel<EBlendFunction::BlendRelative>(InWeakSequencer, InWeakMode).BlendSingle(InBlendValue);
	case EAnimToolBlendOperation::BlendToEase:
		return TControlRigTweenModel<EBlendFunction::BlendEase>(InWeakSequencer, InWeakMode).BlendSingle(InBlendValue);
	case EAnimToolBlendOperation::SmoothRough:
		return TControlRigTweenModel<EBlendFunction::SmoothRough>(InWeakSequencer, InWeakMode).BlendSingle(InBlendValue);
	case EAnimToolBlendOperation::ScaleFromNeighborLeft:
		return TControlRigTweenModel<EBlendFunction::ScaleFromNeighborLeft>(InWeakSequencer, InWeakMode).BlendSingle(InBlendValue);
	case EAnimToolBlendOperation::ScaleFromNeighborRight:
		return TControlRigTweenModel<EBlendFunction::ScaleFromNeighborRight>(InWeakSequencer, InWeakMode).BlendSingle(InBlendValue);
	case EAnimToolBlendOperation::EasyEase:
		return TControlRigTweenModel<EBlendFunction::EasyEase>(InWeakSequencer, InWeakMode).BlendSingle(InBlendValue);
	case EAnimToolBlendOperation::BlendToTrajectory:
		return TControlRigTweenModel<EBlendFunction::BlendToTrajectory>(InWeakSequencer, InWeakMode).BlendSingle(InBlendValue);
	default: ensure(false); return false;
	}
}


/** The tween function for operations blended through the edit mode's tween models rather than TControlRigTweenModel. */
static TOptional<TweeningUtilsEditor::EBlendFunction> GetEditorTweenModelFunction(EAnimToolBlendOperation InOperation)
{
	using TweeningUtilsEditor::EBlendFunction;
	switch (InOperation)
	{
	case EAnimToolBlendOperation::TimeOffset: return EBlendFunction::TimeOffset;
	case EAnimToolBlendOperation::BlendToNoise: return EBlendFunction::BlendToNoise;
	case EAnimToolBlendOperation::BlendToWave: return EBlendFunction::BlendToWave;
	case EAnimToolBlendOperation::BlendToBuffer: return EBlendFunction::BlendToBuffer;
	case EAnimToolBlendOperation::BlendToMirror: return EBlendFunction::BlendToMirror;
	default: return {};
	}
}

/** Blends with the edit mode's tween model for InFunction, as the tween toolbar does; raises and returns false when there is nothing to blend. */
static bool BlendWithEditorTweenModel(const TSharedPtr<ISequencer>& InSequencer, FControlRigEditMode& InEditMode,
	TweeningUtilsEditor::EBlendFunction InFunction, float InBlendValue, const TCHAR* InFunctionName)
{
	using TweeningUtilsEditor::EBlendFunction;
	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorFromSequencer(InSequencer);
	const bool bHasSelectedKeys = CurveEditor && CurveEditor->GetSelection().Count() > 0;
	if (InFunction == EBlendFunction::BlendToBuffer)
	{
		if (!CurveEditor || CurveEditor->GetNumBufferedCurves() == 0)
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: No curves are buffered; buffer curves in the Curve Editor first"), InFunctionName));
			return false;
		}
	}
	else if (InFunction != EBlendFunction::BlendToMirror && !bHasSelectedKeys)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Nothing was blended; this blend operation needs keys selected in the Curve Editor"), InFunctionName));
		return false;
	}

	FControlRigTweenModels TweenModels(TAttribute<TWeakPtr<ISequencer>>(InSequencer.ToWeakPtr()),
		StaticCastSharedRef<FControlRigEditMode, FEdMode>(InEditMode.AsShared()));
	TweeningUtilsEditor::FTweenModel* TweenModel = TweenModels.FindModelByIdentifier(TweeningUtilsEditor::BlendFunctionToString(InFunction));
	if (!TweenModel)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The %s blend operation is not available"), InFunctionName, *TweeningUtilsEditor::BlendFunctionToString(InFunction)));
		return false;
	}
	// The edit mode wraps each model in TTransactionalTweenModelProxy, which derives from the model type for InFunction.
	TweenModel->StartBlendOperation();
	bool bHasBlendTarget = true;
	switch (InFunction)
	{
	case EBlendFunction::TimeOffset:
		bHasBlendTarget = static_cast<const TweeningUtilsEditor::FCurveTimeOffsetTweenModel*>(TweenModel)->HasBlendTarget();
		break;
	case EBlendFunction::BlendToNoise:
	case EBlendFunction::BlendToWave:
		bHasBlendTarget = static_cast<const TweeningUtilsEditor::FCurveKeyOffsetTweenModel*>(TweenModel)->HasBlendTarget();
		break;
	case EBlendFunction::BlendToBuffer:
		bHasBlendTarget = static_cast<const TweeningUtilsEditor::FCurveBufferTweenModel*>(TweenModel)->HasBlendTarget();
		break;
	case EBlendFunction::BlendToMirror:
		bHasBlendTarget = static_cast<const FControlRigMirrorTweenModel*>(TweenModel)->HasBlendTarget();
		break;
	default:
		break;
	}
	bool bBlended = bHasBlendTarget;
	if (bHasBlendTarget)
	{
		TweenModel->BlendValues(InBlendValue);
		if (InFunction == EBlendFunction::BlendToBuffer)
		{
			bBlended = static_cast<const TweeningUtilsEditor::FCurveBufferTweenModel*>(TweenModel)->DidBlend();
		}
	}
	TweenModel->StopBlendOperation();
	if (!bBlended)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Nothing was blended; the selection has no keys the %s blend operation can change"),
			InFunctionName, *TweeningUtilsEditor::BlendFunctionToString(InFunction)));
		return false;
	}
	return true;
}
}

bool UControlRigSequencerEditorLibrary::BlendValuesOnSelected(ULevelSequence* LevelSequence, EAnimToolBlendOperation BlendOperation, float BlendValue)
{
	using namespace UE::TweeningUtilsEditor;
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("BlendValuesOnSelected");

	TWeakPtr<ISequencer> WeakSequencer = SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, FunctionName);
	if (!WeakSequencer.IsValid() || !Scripting::CheckMovieScene(LevelSequence, true, FunctionName))
	{
		return false;
	}
	FControlRigEditMode* EditMode = SequencerLibraryScripting::RequireAnimationMode(FunctionName);
	if (!EditMode)
	{
		return false;
	}
	TWeakPtr<FControlRigEditMode> WeakMode = StaticCastSharedRef<FControlRigEditMode, FEdMode>(EditMode->AsShared()).ToWeakPtr();
	LevelSequence->GetMovieScene()->Modify();
	if (const TOptional<EBlendFunction> EditorModelFunction = SequencerLibraryDetail::GetEditorTweenModelFunction(BlendOperation))
	{
		return SequencerLibraryDetail::BlendWithEditorTweenModel(WeakSequencer.Pin(), *EditMode, *EditorModelFunction, BlendValue, FunctionName);
	}
	if (!SequencerLibraryDetail::BlendSingle(WeakSequencer, WeakMode, BlendOperation, BlendValue))
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Nothing was blended; select Control Rig controls or keys first"), FunctionName));
		return false;
	}
	return true;
}

static TArray<FTransform> GetComponentWorldTransforms(ISequencer* Sequencer, USceneComponent* Component, FName SocketName, const TArray<FFrameNumber>& Frames);
static TArray<FTransform> SampleControlRigWorldTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& InFrames,
	EMovieSceneTimeUnit TimeUnit, bool bRestoreCurrentTime);

void UControlRigSequencerEditorLibrary::TransformControlsAboutPivot(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames,
	const TArray<FFrameNumber>& Frames, const FTransform& Delta, const FControlRigSnapperSelection& PivotObject, const FTransform& PivotTransform,
	EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("TransformControlsAboutPivot");
	const TSharedPtr<ISequencer> Sequencer = SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, FunctionName);
	if (!Sequencer || !Scripting::CheckMovieScene(LevelSequence, true, FunctionName)
		|| !Scripting::CheckAccess(ControlRig, true, FunctionName, TEXT("The Control Rig is null")))
	{
		return;
	}
	if (!ControlRig->GetHierarchy())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' has no hierarchy"), FunctionName, *ControlRig->GetName()));
		return;
	}
	FlushPendingConstruction(ControlRig);
	if (ControlNames.IsEmpty() || Frames.IsEmpty())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: ControlNames and Frames must not be empty"), FunctionName));
		return;
	}
	TArray<FString> MissingControls;
	for (const FName& ControlName : ControlNames)
	{
		if (!ControlRig->FindControl(ControlName))
		{
			MissingControls.Add(ControlName.ToString());
		}
	}
	if (!MissingControls.IsEmpty())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Controls do not exist on Control Rig '%s': %s"), FunctionName, *ControlRig->GetName(), *FString::Join(MissingControls, TEXT(", "))));
		return;
	}
	const int32 NumPivotObjects = PivotObject.NumSelected();
	if (NumPivotObjects > 1 || (NumPivotObjects == 0 && (!PivotObject.Actors.IsEmpty() || !PivotObject.ControlRigs.IsEmpty())))
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: PivotObject must name exactly one valid actor or Control Rig control, or be empty"), FunctionName));
		return;
	}
	for (const FControlRigForWorldTransforms& PivotRig : PivotObject.ControlRigs)
	{
		const UControlRig* PivotControlRig = PivotRig.ControlRig.Get();
		for (const FName& PivotControlName : PivotRig.ControlNames)
		{
			if (PivotControlRig && !PivotControlRig->FindControl(PivotControlName))
			{
				Scripting::RaiseError(FString::Printf(TEXT("%s: Pivot control '%s' does not exist on Control Rig '%s'"), FunctionName, *PivotControlName.ToString(), *PivotControlRig->GetName()));
				return;
			}
		}
	}

	// The pivot at each frame: PivotTransform in world space, or as an offset in the pivot object's space.
	TArray<FTransform> PivotWorldTransforms;
	PivotWorldTransforms.Init(PivotTransform, Frames.Num());
	if (NumPivotObjects == 1)
	{
		const UMovieScene* MovieScene = LevelSequence->GetMovieScene();
		TArray<FFrameNumber> TickFrames;
		TickFrames.Reserve(Frames.Num());
		for (const FFrameNumber& Frame : Frames)
		{
			TickFrames.Add(SequencerLibraryDetail::ToTickFrame(*MovieScene, Frame, TimeUnit));
		}
		TArray<FTransform> ObjectWorldTransforms;
		if (!FControlRigSnapper::GetWorldTransforms(Sequencer.Get(), PivotObject, TickFrames, ObjectWorldTransforms) || ObjectWorldTransforms.Num() != Frames.Num())
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: The pivot object could not be evaluated"), FunctionName));
			return;
		}
		for (int32 Index = 0; Index < Frames.Num(); ++Index)
		{
			PivotWorldTransforms[Index] = PivotTransform * ObjectWorldTransforms[Index];
		}
	}

	// Orders the controls parents first.
	const URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
	TArray<TPair<int32, FName>> DepthAndControls;
	for (const FName& ControlName : ControlNames)
	{
		int32 Depth = 0;
		for (FRigElementKey Key = Hierarchy->GetFirstParent(FRigElementKey(ControlName, ERigElementType::Control)); Key.IsValid(); Key = Hierarchy->GetFirstParent(Key))
		{
			++Depth;
		}
		DepthAndControls.AddUnique(TPair<int32, FName>(Depth, ControlName));
	}
	DepthAndControls.StableSort([](const TPair<int32, FName>& A, const TPair<int32, FName>& B) { return A.Key < B.Key; });

	// Computes every target world transform from the pose before any control moves.
	TArray<TArray<FTransform>> TargetWorldTransforms;
	FString Errors;
	{
		Scripting::FScopedErrorCapture Capture;
		for (const TPair<int32, FName>& DepthAndControl : DepthAndControls)
		{
			TArray<FTransform> WorldTransforms = SampleControlRigWorldTransforms(LevelSequence, ControlRig, DepthAndControl.Value, Frames, TimeUnit, false);
			if (Capture.HasErrors() || WorldTransforms.Num() != Frames.Num())
			{
				break;
			}
			for (int32 Index = 0; Index < Frames.Num(); ++Index)
			{
				WorldTransforms[Index] = WorldTransforms[Index] * PivotWorldTransforms[Index].Inverse() * Delta * PivotWorldTransforms[Index];
			}
			TargetWorldTransforms.Add(MoveTemp(WorldTransforms));
		}
		Errors = Capture.GetErrors();
	}
	if (!Errors.IsEmpty() || TargetWorldTransforms.Num() != DepthAndControls.Num())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Reading the controls' world transforms failed: %s"), FunctionName, *Errors));
		return;
	}

	// Evaluates the first frame once, sets every control's first-frame target unkeyed, parents first, and verifies them with one rig evaluation, before any control is keyed.
	{
		const FFrameNumber FirstTick = SequencerLibraryDetail::ToTickFrame(*LevelSequence->GetMovieScene(), Frames[0], TimeUnit);
		const TSharedPtr<IControlRigObjectBinding> ObjectBinding = ControlRig->GetObjectBinding();
		USceneComponent* Component = ObjectBinding ? Cast<USceneComponent>(ObjectBinding->GetBoundObject()) : nullptr;
		bool bKeepsValues = true;
		if (Component)
		{
			const FTransform ComponentWorldTransform = GetComponentWorldTransforms(Sequencer.Get(), Component, NAME_None, { FirstTick })[0];
			SequencerLibraryDetail::FRigValueCheck Check;
			for (int32 Index = 0; Index < DepthAndControls.Num(); ++Index)
			{
				const FName ControlName = DepthAndControls[Index].Value;
				const FTransform GlobalTransform = TargetWorldTransforms[Index][0].GetRelativeTransform(ComponentWorldTransform);
				Check.Add(ControlRig, ControlRig->FindControl(ControlName), ControlRig->GetControlValueFromGlobalTransform(ControlName, GlobalTransform, ERigTransformType::CurrentGlobal), nullptr);
			}
			bKeepsValues = Check.Verify(FunctionName);
		}
		Sequencer->RequestEvaluate();
		if (!bKeepsValues)
		{
			return;
		}
	}

	const FScopedTransaction Transaction(LOCTEXT("TransformControlsAboutPivot_Transaction", "Transform Controls About Pivot"));
	{
		TGuardValue<bool> VerifiedGuard(SequencerLibraryDetail::bSkipRigValueChecks, true);
		Scripting::FScopedErrorCapture Capture;
		for (int32 Index = 0; Index < DepthAndControls.Num() && !Capture.HasErrors(); ++Index)
		{
			SetControlRigWorldTransforms(LevelSequence, ControlRig, DepthAndControls[Index].Value, Frames, TargetWorldTransforms[Index], TimeUnit);
		}
		Errors = Capture.GetErrors();
	}
	if (!Errors.IsEmpty())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Keying the controls failed: %s"), FunctionName, *Errors));
	}
}

namespace UE::ControlRigEditor::SequencerLibraryDetail
{
/** Returns whether the handle with InHash is constrained, directly or through a chain of constraints, to the handle with InAncestorHash. */
static bool HasConstraintDependency(UWorld* World, const uint32 InHash, const uint32 InAncestorHash, TSet<uint32>& InOutVisitedHashes)
{
	bool bAlreadyVisited = false;
	InOutVisitedHashes.Add(InHash, &bAlreadyVisited);
	if (bAlreadyVisited)
	{
		return false;
	}
	const FConstraintsManagerController& Controller = FConstraintsManagerController::Get(World);
	for (const TWeakObjectPtr<UTickableConstraint>& Constraint : Controller.GetParentConstraints(InHash))
	{
		const UTickableTransformConstraint* TransformConstraint = Cast<UTickableTransformConstraint>(Constraint.Get());
		if (TransformConstraint && IsValid(TransformConstraint->ParentTRSHandle))
		{
			const uint32 ParentHash = TransformConstraint->ParentTRSHandle->GetHash();
			if (ParentHash == InAncestorHash || HasConstraintDependency(World, ParentHash, InAncestorHash, InOutVisitedHashes))
			{
				return true;
			}
		}
	}
	return false;
}

/** Creates the constraint between two handles and keys it, raising under FunctionName on failure. */
static UTickableConstraint* AddConstraintBetweenHandles(UWorld* World, ETransformConstraintType InType, UTransformableHandle* InChildHandle, UTransformableHandle* InParentHandle,
	const bool bMaintainOffset, const TCHAR* FunctionName, ECreationTime CreationTime = ECreationTime::CurrentFrame)
{
	if (!World)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The world is null"), FunctionName));
		return nullptr;
	}
	if (!InChildHandle || !InChildHandle->IsValid())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The child handle is null or invalid"), FunctionName));
		return nullptr;
	}
	if (!InParentHandle || !InParentHandle->IsValid())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The parent handle is null or invalid"), FunctionName));
		return nullptr;
	}

	if (InChildHandle->GetHash() == InParentHandle->GetHash())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: '%s' cannot be constrained to itself"), FunctionName, *InChildHandle->GetLabel()));
		return nullptr;
	}
	TSet<uint32> VisitedHashes;
	if (HasConstraintDependency(World, InParentHandle->GetHash(), InChildHandle->GetHash(), VisitedHashes))
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The parent '%s' is constrained to the child '%s', so the constraint would create a cycle"),
			FunctionName, *InParentHandle->GetLabel(), *InChildHandle->GetLabel()));
		return nullptr;
	}

	UTickableTransformConstraint* Constraint = UE::TransformConstraintUtil::CreateFromType(World, InType);
	if (!Constraint)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Could not create a constraint of that type"), FunctionName));
		return nullptr;
	}
	if (!UE::TransformConstraintUtil::AddConstraint(World, InParentHandle, InChildHandle, Constraint, bMaintainOffset))
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The constraint could not be added"), FunctionName));
		Constraint->MarkAsGarbage();
		return nullptr;
	}

	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() ? GetSequencerFromAsset() : nullptr;
	if (Sequencer.IsValid())
	{
		if (CreationTime == ECreationTime::CurrentFrame)
		{
			FMovieSceneConstraintChannelHelper::SmartConstraintKey(Sequencer, Constraint, TOptional<bool>(), TOptional<FFrameNumber>());
		}
		else
		{
			FSequencerCreationOptions Options;
			Options.CreationTime = CreationTime;
			const bool bDynamicOffset = Constraint->bDynamicOffset;
			FControlRigParameterTrackEditor::AddConstraintToSequencer(Sequencer, Constraint, Options);
			Constraint->bDynamicOffset = bDynamicOffset;
		}
	}
	else
	{
		FConstraintsManagerController& Controller = FConstraintsManagerController::Get(World);
		Controller.StaticConstraintCreated(Constraint);
	}
	return Constraint;
}

/** Raises and returns false when InObject with InAttachment cannot have a transformable handle: null, unsupported, or a missing control or socket. */
static bool CheckTransformable(const UObject* InObject, const FName InAttachment, const TCHAR* InRole, const TCHAR* FunctionName)
{
	if (!InObject)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The %s object is null"), FunctionName, InRole));
		return false;
	}
	if (const UControlRig* ControlRig = Cast<UControlRig>(InObject))
	{
		if (!ControlRig->FindControl(InAttachment))
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Control '%s' does not exist on Control Rig '%s'"), FunctionName, *InAttachment.ToString(), *ControlRig->GetName()));
			return false;
		}
		return true;
	}
	const AActor* Actor = Cast<AActor>(InObject);
	const USceneComponent* Component = Actor ? Actor->GetRootComponent() : Cast<USceneComponent>(InObject);
	if (Component)
	{
		if (!InAttachment.IsNone() && !Component->DoesSocketExist(InAttachment))
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Socket '%s' does not exist on '%s'"), FunctionName, *InAttachment.ToString(), *InObject->GetName()));
			return false;
		}
		return true;
	}
	Scripting::RaiseError(FString::Printf(TEXT("%s: The %s object '%s' is not a Control Rig, a scene component or an actor with a root component"), FunctionName, InRole, *InObject->GetName()));
	return false;
}

/** The constraints in World whose child handle hashes to InChildHash and, for a component child, uses InSocketName. */
static TArray<UTickableConstraint*> GetConstraintsWithChildHash(UWorld* World, const uint32 InChildHash, const FName InSocketName)
{
	TArray<UTickableConstraint*> Constraints;
	if (InChildHash == 0)
	{
		return Constraints;
	}
	const FConstraintsManagerController& Controller = FConstraintsManagerController::Get(World);
	for (const TWeakObjectPtr<UTickableConstraint>& TickableConstraint : Controller.GetAllConstraints(false))
	{
		UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(TickableConstraint.Get());
		if (Constraint && Constraint->ChildTRSHandle && Constraint->ChildTRSHandle->GetHash() == InChildHash)
		{
			const UTransformableComponentHandle* ComponentHandle = Cast<UTransformableComponentHandle>(Constraint->ChildTRSHandle);
			if (!ComponentHandle || ComponentHandle->SocketName == InSocketName)
			{
				Constraints.Add(Constraint);
			}
		}
	}
	return Constraints;
}
}

UTickableConstraint* UControlRigSequencerEditorLibrary::AddConstraint(UWorld* World, ETransformConstraintType InType, UTransformableHandle* InChildHandle, UTransformableHandle* InParentHandle, const bool bMaintainOffset)
{
	return UE::ControlRigEditor::SequencerLibraryDetail::AddConstraintBetweenHandles(World, InType, InChildHandle, InParentHandle, bMaintainOffset, TEXT("AddConstraint"));
}

UTickableConstraint* UControlRigSequencerEditorLibrary::AddConstraintBetween(UWorld* World, ETransformConstraintType Type, UObject* ChildObject, FName ChildAttachment,
	UObject* ParentObject, FName ParentAttachment, bool bMaintainOffset, EControlRigConstraintCreationTime CreationTime)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("AddConstraintBetween");
	if (!Scripting::CheckNotNull(World, FunctionName, TEXT("The world is null"))
		|| !SequencerLibraryDetail::CheckTransformable(ChildObject, ChildAttachment, TEXT("child"), FunctionName)
		|| !SequencerLibraryDetail::CheckTransformable(ParentObject, ParentAttachment, TEXT("parent"), FunctionName))
	{
		return nullptr;
	}
	UTransformableHandle* ChildHandle = UConstraintsScriptingLibrary::CreateTransformableHandle(World, ChildObject, ChildAttachment);
	UTransformableHandle* ParentHandle = UConstraintsScriptingLibrary::CreateTransformableHandle(World, ParentObject, ParentAttachment);
	if (!ChildHandle || !ParentHandle)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Could not create a transformable handle for the %s; Bool, Float, ScaleFloat and Integer controls cannot be constrained"),
			FunctionName, ChildHandle ? TEXT("parent") : TEXT("child")));
		return nullptr;
	}
	const ECreationTime ConstraintCreationTime = CreationTime == EControlRigConstraintCreationTime::FromStart ? ECreationTime::FromStart
		: CreationTime == EControlRigConstraintCreationTime::Infinite ? ECreationTime::Infinite : ECreationTime::CurrentFrame;
	return SequencerLibraryDetail::AddConstraintBetweenHandles(World, Type, ChildHandle, ParentHandle, bMaintainOffset, FunctionName, ConstraintCreationTime);
}

TArray<UTickableConstraint*> UControlRigSequencerEditorLibrary::GetConstraintsForObject(UWorld* World, UObject* Object, FName Attachment)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("GetConstraintsForObject");
	if (!Scripting::CheckNotNull(World, FunctionName, TEXT("The world is null"))
		|| !SequencerLibraryDetail::CheckTransformable(Object, Attachment, TEXT("constrained"), FunctionName))
	{
		return {};
	}
	const FTransformableRegistry::GetHashFuncT HashFunction = FTransformableRegistry::Get().GetHashFunction(Object->GetClass());
	return SequencerLibraryDetail::GetConstraintsWithChildHash(World, HashFunction ? HashFunction(Object, Attachment) : 0, Attachment);
}

TArray<UTickableConstraint*> UControlRigSequencerEditorLibrary::GetConstraintEvaluationOrder(UWorld* World)
{
	TArray<UTickableConstraint*> Constraints;
	if (!UE::ControlRigEditor::Scripting::CheckNotNull(World, TEXT("GetConstraintEvaluationOrder"), TEXT("The world is null")))
	{
		return Constraints;
	}
	constexpr bool bSorted = true;
	for (const TWeakObjectPtr<UTickableConstraint>& Constraint : FConstraintsManagerController::Get(World).GetAllConstraints(bSorted))
	{
		if (UTickableConstraint* ValidConstraint = Constraint.Get())
		{
			Constraints.Add(ValidConstraint);
		}
	}
	return Constraints;
}

void UControlRigSequencerEditorLibrary::MoveConstraintToIndex(UWorld* World, UTickableConstraint* Constraint, int32 Index)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("MoveConstraintToIndex");
	if (!Scripting::CheckNotNull(World, FunctionName, TEXT("The world is null")) || !Scripting::CheckNotNull(Constraint, FunctionName, TEXT("The constraint is null")))
	{
		return;
	}
	TArray<UTickableConstraint*> Order = GetConstraintEvaluationOrder(World);
	const int32 CurrentIndex = Order.IndexOfByKey(Constraint);
	if (CurrentIndex == INDEX_NONE)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Constraint '%s' is not in the world"), FunctionName, *Constraint->GetName()));
		return;
	}
	if (!Order.IsValidIndex(Index))
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Index %d is outside the evaluation order of %d constraints"), FunctionName, Index, Order.Num()));
		return;
	}

	// Records which other constraints each constraint ticks after.
	auto GetPrerequisiteConstraints = [World, &Order](UTickableConstraint* InConstraint)
	{
		TArray<UTickableConstraint*> Prerequisites;
		for (const FTickPrerequisite& Prerequisite : InConstraint->GetTickFunction(World).GetPrerequisites())
		{
			for (UTickableConstraint* Other : Order)
			{
				if (Other != InConstraint && Prerequisite.PrerequisiteTickFunction == &Other->GetTickFunction(World))
				{
					Prerequisites.AddUnique(Other);
				}
			}
		}
		return Prerequisites;
	};
	TMap<UTickableConstraint*, TArray<UTickableConstraint*>> PrerequisitesBefore;
	for (UTickableConstraint* Each : Order)
	{
		PrerequisitesBefore.Add(Each, GetPrerequisiteConstraints(Each));
	}

	// Swaps one adjacent pair at a time, as the Constraints panel does.
	const FConstraintsManagerController& Controller = FConstraintsManagerController::Get(World);
	for (int32 Step = CurrentIndex; Step > Index; --Step)
	{
		Controller.SetConstraintsDependencies(Order[Step]->ConstraintID, Order[Step - 1]->ConstraintID);
		Order.Swap(Step, Step - 1);
	}
	for (int32 Step = CurrentIndex; Step < Index; ++Step)
	{
		Controller.SetConstraintsDependencies(Order[Step + 1]->ConstraintID, Order[Step]->ConstraintID);
		Order.Swap(Step, Step + 1);
	}
	if (GetConstraintEvaluationOrder(World).IndexOfByKey(Constraint) == Index)
	{
		return;
	}

	// Restores every constraint's prerequisites on the others.
	for (const TPair<UTickableConstraint*, TArray<UTickableConstraint*>>& Pair : PrerequisitesBefore)
	{
		FConstraintTickFunction& TickFunction = Pair.Key->GetTickFunction(World);
		const TArray<UTickableConstraint*> PrerequisitesNow = GetPrerequisiteConstraints(Pair.Key);
		for (UTickableConstraint* Added : PrerequisitesNow)
		{
			if (!Pair.Value.Contains(Added))
			{
				TickFunction.RemovePrerequisite(Added, Added->GetTickFunction(World));
			}
		}
		for (UTickableConstraint* Removed : Pair.Value)
		{
			if (!PrerequisitesNow.Contains(Removed))
			{
				TickFunction.AddPrerequisite(Removed, Removed->GetTickFunction(World));
			}
		}
	}
	Controller.InvalidateEvaluationGraph();
	Scripting::RaiseError(FString::Printf(TEXT("%s: The evaluation order cannot put constraint '%s' at index %d; the order is unchanged"), FunctionName, *Constraint->GetName(), Index));
}

TArray <UTickableConstraint*> UControlRigSequencerEditorLibrary::GetConstraintsForHandle(UWorld* InWorld, const UTransformableHandle* InChild)
{
	if (!UE::ControlRigEditor::Scripting::CheckNotNull(InWorld, TEXT("GetConstraintsForHandle"), TEXT("The world is null"))
		|| !UE::ControlRigEditor::Scripting::CheckNotNull(InChild, TEXT("GetConstraintsForHandle"), TEXT("The child handle is null")))
	{
		return {};
	}
	const UTransformableComponentHandle* ComponentHandle = Cast<UTransformableComponentHandle>(InChild);
	return UE::ControlRigEditor::SequencerLibraryDetail::GetConstraintsWithChildHash(InWorld, InChild->GetHash(), ComponentHandle ? ComponentHandle->SocketName : NAME_None);
}

bool UControlRigSequencerEditorLibrary::Compensate(UTickableConstraint* InConstraint, FFrameNumber InTime, EMovieSceneTimeUnit TimeUnit)
{
	TWeakPtr<ISequencer> WeakSequencer = GetSequencerFromAsset();
	if (WeakSequencer.IsValid() == false)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("Compensate: No level sequence is open in Sequencer"));
		return false;
	}
	if (UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(InConstraint))
	{
		TSharedPtr<ISequencer>  Sequencer = WeakSequencer.Pin();
		FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();
		FFrameRate DisplayRate = Sequencer->GetFocusedDisplayRate();
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			InTime = FFrameRate::TransformTime(FFrameTime(InTime, 0), DisplayRate, TickResolution).RoundToFrame();
		}
		TOptional<FFrameNumber> OptTime(InTime);
		FMovieSceneConstraintChannelHelper::Compensate(Sequencer, Constraint, OptTime, true /*bCompPreviousTick*/);
		return true;
	}
	else
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("Compensate: The constraint is null or not a transform constraint"));
	}
	return false;
}

bool UControlRigSequencerEditorLibrary::CompensateAll(UTickableConstraint* InConstraint)
{
	TWeakPtr<ISequencer> WeakSequencer = GetSequencerFromAsset();
	if (WeakSequencer.IsValid() == false)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("CompensateAll: No level sequence is open in Sequencer"));
		return false;
	}
	if (UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(InConstraint))
	{
		FMovieSceneConstraintChannelHelper::Compensate(WeakSequencer.Pin(), Constraint, TOptional<FFrameNumber>(), true /*bCompPreviousTick*/);
		return true;
	}
	else
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("CompensateAll: The constraint is null or not a transform constraint"));
	}
	return false;
}

bool UControlRigSequencerEditorLibrary::SetConstraintActiveKey(UTickableConstraint* InConstraint, bool bActive, FFrameNumber InTime, EMovieSceneTimeUnit TimeUnit)
{
	TWeakPtr<ISequencer> WeakSequencer = GetSequencerFromAsset();
	if (WeakSequencer.IsValid() == false)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("SetConstraintActiveKey: No level sequence is open in Sequencer"));
		return false;
	}

	if (UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(InConstraint))
	{
		TSharedPtr<ISequencer>  Sequencer = WeakSequencer.Pin();
		FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();
		FFrameRate DisplayRate = Sequencer->GetFocusedDisplayRate();

		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			InTime = FFrameRate::TransformTime(FFrameTime(InTime, 0), DisplayRate, TickResolution).RoundToFrame();
		}
		return FMovieSceneConstraintChannelHelper::SmartConstraintKey(Sequencer, Constraint, TOptional<bool>(bActive), TOptional<FFrameNumber>(InTime));
	}
	else
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("SetConstraintActiveKey: The constraint is null or not a transform constraint"));
	}
	return false;
}

namespace UE::ControlRigEditor::SequencerLibraryScripting
{
	/** InSection, or when it is null the section holding the constraint's active channel: the section keyed for its child. */
	static UMovieSceneSection* ResolveConstraintSection(UTickableConstraint* InConstraint, UMovieSceneSection* InSection, const TSharedPtr<ISequencer>& InSequencer)
	{
		if (InSection)
		{
			return InSection;
		}
		const UTickableTransformConstraint* TransformConstraint = Cast<UTickableTransformConstraint>(InConstraint);
		if (!TransformConstraint || !TransformConstraint->ChildTRSHandle)
		{
			return nullptr;
		}
		return FMovieSceneConstraintChannelHelper::GetConstraintSectionAndChannel(TransformConstraint, InSequencer).ConstraintSection;
	}
}

bool UControlRigSequencerEditorLibrary::GetConstraintKeys(UTickableConstraint* InConstraint, UMovieSceneSection* ConstraintSection, TArray<bool>& OutBools, TArray<FFrameNumber>& OutFrames, EMovieSceneTimeUnit TimeUnit)
{
	if (InConstraint == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("GetConstraintKeys: The constraint is null"));
		return false;
	}
	TWeakPtr<ISequencer> WeakSequencer = GetSequencerFromAsset();
	if (WeakSequencer.IsValid() == false)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("GetConstraintKeys: No level sequence is open in Sequencer"));
		return false;
	}
	ConstraintSection = UE::ControlRigEditor::SequencerLibraryScripting::ResolveConstraintSection(InConstraint, ConstraintSection, WeakSequencer.Pin());

	IMovieSceneConstrainedSection* ConstrainedSection = Cast<IMovieSceneConstrainedSection>(ConstraintSection);
	if (ConstrainedSection == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("GetConstraintKeys: The section is null or does not support constraints"));
		return false;
	}
	FConstraintAndActiveChannel* ConstraintAndChannel = ConstrainedSection->GetConstraintChannel(InConstraint->ConstraintID);
	if (ConstraintAndChannel == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("GetConstraintKeys: The constraint has no channel in the section"));
		return false;
	}

	if (UTickableTransformConstraint* Constraint = Cast<UTickableTransformConstraint>(InConstraint))
	{
		TSharedPtr<ISequencer>  Sequencer = WeakSequencer.Pin();
		FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();
		FFrameRate DisplayRate = Sequencer->GetFocusedDisplayRate();


		TArray<FFrameNumber> OurKeyTimes;
		TArray<FKeyHandle> OurKeyHandles;
		TRange<FFrameNumber> CurrentFrameRange;
		CurrentFrameRange.SetLowerBound(TRangeBound<FFrameNumber>());
		CurrentFrameRange.SetUpperBound(TRangeBound<FFrameNumber>());

		TMovieSceneChannelData<bool> ChannelInterface = ConstraintAndChannel->ActiveChannel.GetData();
		ChannelInterface.GetKeys(CurrentFrameRange, &OurKeyTimes, &OurKeyHandles);
		
		if (OurKeyTimes.Num() > 0)
		{
			OutBools.SetNum(OurKeyTimes.Num());
			OutFrames.SetNum(OurKeyTimes.Num());
			int32 Index = 0;
			for (FFrameNumber Frame : OurKeyTimes)
			{
				ConstraintAndChannel->ActiveChannel.Evaluate(FFrameTime(Frame, 0.0f), OutBools[Index]);
				if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
				{
					Frame = FFrameRate::TransformTime(FFrameTime(Frame, 0), TickResolution,DisplayRate).RoundToFrame();
				}
				OutFrames[Index] = Frame;
				++Index;
			}
		}
		else
		{
			OutBools.SetNum(0);
			OutFrames.SetNum(0);
		}
	}
	else
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("GetConstraintKeys: The constraint is null or not a transform constraint"));
		return false;
	}
	return true;
}


bool UControlRigSequencerEditorLibrary::MoveConstraintKey(UTickableConstraint* Constraint, UMovieSceneSection* ConstraintSection, FFrameNumber InTime, FFrameNumber InNewTime, EMovieSceneTimeUnit TimeUnit)
{
	TWeakPtr<ISequencer> WeakSequencer = GetSequencerFromAsset();
	if (WeakSequencer.IsValid() == false)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("MoveConstraintKey: No level sequence is open in Sequencer"));
		return false;
	}
	ConstraintSection = UE::ControlRigEditor::SequencerLibraryScripting::ResolveConstraintSection(Constraint, ConstraintSection, WeakSequencer.Pin());
	IMovieSceneConstrainedSection* ConstrainedSection = Cast<IMovieSceneConstrainedSection>(ConstraintSection);
	if (ConstrainedSection == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("MoveConstraintKey: The section is null or does not support constraints"));
		return false;
	}
	if (Constraint == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("MoveConstraintKey: The constraint is null"));
		return false;
	}
	FConstraintAndActiveChannel* ConstraintAndChannel = ConstrainedSection->GetConstraintChannel(Constraint->ConstraintID);
	if (ConstraintAndChannel == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("MoveConstraintKey: The constraint has no channel in the section"));
		return false;
	}
	TSharedPtr<ISequencer>  Sequencer = WeakSequencer.Pin();
	FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();
	FFrameRate DisplayRate = Sequencer->GetFocusedDisplayRate();

	if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
	{
		InTime = FFrameRate::TransformTime(FFrameTime(InTime, 0), DisplayRate, TickResolution).RoundToFrame();
		InNewTime = FFrameRate::TransformTime(FFrameTime(InNewTime, 0), DisplayRate, TickResolution).RoundToFrame();
	}

	TArray<FFrameNumber> OurKeyTimes;
	TArray<FKeyHandle> OurKeyHandles;
	TRange<FFrameNumber> CurrentFrameRange;
	CurrentFrameRange.SetLowerBound(TRangeBound<FFrameNumber>(InTime));
	CurrentFrameRange.SetUpperBound(TRangeBound<FFrameNumber>(InTime));
	TMovieSceneChannelData<bool> ChannelInterface = ConstraintAndChannel->ActiveChannel.GetData();
	ChannelInterface.GetKeys(CurrentFrameRange, &OurKeyTimes, &OurKeyHandles);
	if (OurKeyHandles.Num() > 0)
	{
		ConstraintSection->TryModify();
		TArray<FFrameNumber> NewKeyTimes;
		NewKeyTimes.Add(InNewTime);
		ConstraintAndChannel->ActiveChannel.SetKeyTimes(OurKeyHandles, NewKeyTimes);
		WeakSequencer.Pin()->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}
	else
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("MoveConstraintKey: No constraint key exists at that time"));
		return false;
	}
	return true;
}

bool UControlRigSequencerEditorLibrary::DeleteConstraintKey(UTickableConstraint* Constraint, UMovieSceneSection* ConstraintSection, FFrameNumber InTime, EMovieSceneTimeUnit TimeUnit)
{
	TWeakPtr<ISequencer> WeakSequencer = GetSequencerFromAsset();
	if (WeakSequencer.IsValid() == false)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("DeleteConstraintKey: No level sequence is open in Sequencer"));
		return false;
	}
	ConstraintSection = UE::ControlRigEditor::SequencerLibraryScripting::ResolveConstraintSection(Constraint, ConstraintSection, WeakSequencer.Pin());
	IMovieSceneConstrainedSection* ConstrainedSection = Cast<IMovieSceneConstrainedSection>(ConstraintSection);
	if (ConstrainedSection == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("DeleteConstraintKey: The section is null or does not support constraints"));
		return false;
	}
	if (Constraint == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("DeleteConstraintKey: The constraint is null"));
		return false;
	}
	FConstraintAndActiveChannel* ConstraintAndChannel = ConstrainedSection->GetConstraintChannel(Constraint->ConstraintID);
	if (ConstraintAndChannel == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("DeleteConstraintKey: The constraint has no channel in the section"));
		return false;
	}
	TSharedPtr<ISequencer>  Sequencer = WeakSequencer.Pin();
	FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();
	FFrameRate DisplayRate = Sequencer->GetFocusedDisplayRate();

	if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
	{
		InTime = FFrameRate::TransformTime(FFrameTime(InTime, 0), DisplayRate, TickResolution).RoundToFrame();
	}

	TArray<FFrameNumber> OurKeyTimes;
	TArray<FKeyHandle> OurKeyHandles;
	TRange<FFrameNumber> CurrentFrameRange;
	CurrentFrameRange.SetLowerBound(TRangeBound<FFrameNumber>(InTime));
	CurrentFrameRange.SetUpperBound(TRangeBound<FFrameNumber>(InTime));
	TMovieSceneChannelData<bool> ChannelInterface = ConstraintAndChannel->ActiveChannel.GetData();
	ChannelInterface.GetKeys(CurrentFrameRange, &OurKeyTimes, &OurKeyHandles);
	if (OurKeyHandles.Num() > 0)
	{
		ConstraintSection->TryModify();
		ConstraintAndChannel->ActiveChannel.DeleteKeys(OurKeyHandles);
		WeakSequencer.Pin()->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}
	else
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("DeleteConstraintKey: No constraint key exists at that time"));
		return false;
	}
	return true;
}

bool UControlRigSequencerEditorLibrary::RemoveConstraint(UWorld* World, UTickableConstraint* Constraint, bool bCompensate)
{
	static const TCHAR* FunctionName = TEXT("RemoveConstraint");
	if (World == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("%s: The world is null"), FunctionName));
		return false;
	}
	if (Constraint == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("%s: The constraint is null"), FunctionName));
		return false;
	}
	FConstraintsManagerController& Controller = FConstraintsManagerController::Get(World);
	if (!Controller.GetConstraintsArray().ContainsByPredicate([Constraint](const TWeakObjectPtr<UTickableConstraint>& InConstraint) { return InConstraint.Get() == Constraint; }))
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("%s: Constraint '%s' is not in the world"), FunctionName, *Constraint->GetName()));
		return false;
	}
	const FScopedTransaction Transaction(LOCTEXT("RemoveConstraint_Transaction", "Remove Constraint"), !GIsTransacting);
	if (!Controller.RemoveConstraint(Constraint, /*bDoNotCompensate*/ !bCompensate))
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("%s: Removing constraint '%s' failed"), FunctionName, *Constraint->GetName()));
		return false;
	}
	return true;
}

bool UControlRigSequencerEditorLibrary::BakeConstraint(UWorld* World, UTickableConstraint* Constraint, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	if (!World)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("BakeConstraint: The world is null"));
		return false;
	}
	TOptional< FBakingAnimationKeySettings> Settings;

	if (UTickableTransformConstraint* TransformConstraint = Cast<UTickableTransformConstraint>(Constraint))
	{
		TSharedPtr<ISequencer> Sequencer = GetSequencerFromAsset();
		if (!Sequencer || !Sequencer->GetFocusedMovieSceneSequence())
		{
			UE::ControlRigEditor::Scripting::RaiseError(TEXT("BakeConstraint: No level sequence is open in Sequencer"));
			return false;
		}
		const UMovieScene* MovieScene = Sequencer->GetFocusedMovieSceneSequence()->GetMovieScene();
		if (!MovieScene)
		{
			UE::ControlRigEditor::Scripting::RaiseError(TEXT("BakeConstraint: The focused sequence has no movie scene"));
			return false;
		}
		
		TOptional<TArray<FFrameNumber>> FramesToBake;
		TArray<FFrameNumber> RealFramesToBake;
		RealFramesToBake.SetNum(Frames.Num());

		int32 Index = 0;
		for (FFrameNumber Frame : Frames) 
		{
			if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
			{
				Frame = FFrameRate::TransformTime(FFrameTime(Frame, 0), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
			}
			RealFramesToBake[Index++] = Frame;
		} 
		if (RealFramesToBake.Num() > 0)
		{
			FramesToBake = RealFramesToBake;
		}
		FConstraintBaker::Bake(World, TransformConstraint, Sequencer, Settings, FramesToBake);
	}
	else
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("BakeConstraint: The constraint is not a valid transform constraint"));
		return false;
	}
	return true;
}

static bool LocalBakeConstraints(UWorld* World, const TArray<UTickableConstraint*>& InConstraints, const FBakingAnimationKeySettings& InSettings, const TCHAR* FunctionName)
{
	if (!World)
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("%s: The world is null"), FunctionName));
		return false;
	}

	TSharedPtr<ISequencer> Sequencer = GetSequencerFromAsset();
	if (!Sequencer || !Sequencer->GetFocusedMovieSceneSequence())
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("%s: No level sequence is open in Sequencer"), FunctionName));
		return false;
	}
	const UMovieScene* MovieScene = Sequencer->GetFocusedMovieSceneSequence()->GetMovieScene();
	if (!MovieScene)
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("%s: The focused sequence has no movie scene"), FunctionName));
		return false;
	}
	TArray<UTickableTransformConstraint*> TransformConstraints;
	for (UTickableConstraint* Constraint : InConstraints)
	{
		if (UTickableTransformConstraint* TransformConstraint = Cast<UTickableTransformConstraint>(Constraint))
		{
			TransformConstraints.Add(TransformConstraint);
		}
		else
		{
			UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("%s: Every constraint must be a valid transform constraint"), FunctionName));
			return false;
		}
	}

	if(FConstraintBaker::BakeMultiple(World, TransformConstraints, Sequencer, InSettings) == false)
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("%s: Baking the constraints failed"), FunctionName));
		return false;
	}
	return true;
}

bool UControlRigSequencerEditorLibrary::BakeConstraints(UWorld* World, TArray<UTickableConstraint*>& InConstraints, const FBakingAnimationKeySettings& InSettings)
{
	return LocalBakeConstraints(World, InConstraints, InSettings, TEXT("BakeConstraints"));
}

bool UControlRigSequencerEditorLibrary::BakeConstraintsWithSettings(UWorld* World, const TArray<UTickableConstraint*>& Constraints, const FBakingAnimationKeySettings& Settings)
{
	return LocalBakeConstraints(World, Constraints, Settings, TEXT("BakeConstraintsWithSettings"));
}


bool UControlRigSequencerEditorLibrary::SnapControlRig(ULevelSequence* LevelSequence, FFrameNumber StartFrame, FFrameNumber EndFrame, const FControlRigSnapperSelection& ChildrenToSnap,
	const FControlRigSnapperSelection& ParentToSnap, const UControlRigSnapSettings* SnapSettings, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("SnapControlRig");
	if (!Scripting::CheckMovieScene(LevelSequence, true, FunctionName)
		|| !SequencerLibraryScripting::RequireSequencer(FunctionName).IsValid()
		|| !Scripting::CheckNotNull(SnapSettings, FunctionName, TEXT("The snap settings are null")))
	{
		return false;
	}
	FControlRigSnapper Snapper;
	if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
	{
		StartFrame = FFrameRate::TransformTime(FFrameTime(StartFrame, 0), LevelSequence->GetMovieScene()->GetDisplayRate(), LevelSequence->GetMovieScene()->GetTickResolution()).RoundToFrame();
		EndFrame = FFrameRate::TransformTime(FFrameTime(EndFrame, 0), LevelSequence->GetMovieScene()->GetDisplayRate(), LevelSequence->GetMovieScene()->GetTickResolution()).RoundToFrame();

	}
	if (EndFrame < StartFrame)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: EndFrame must not be before StartFrame"), FunctionName));
		return false;
	}
	if (!Snapper.SnapIt(StartFrame, EndFrame, ChildrenToSnap, ParentToSnap, SnapSettings))
	{
		const TCHAR* KeysOnlyHint = SnapSettings->BakingKeySettings == EBakingKeySettings::KeysOnly
			? TEXT(". With BakingKeySettings KeysOnly only frames keyed on the children or parent between StartFrame and EndFrame are snapped; key them or use AllFrames")
			: TEXT("");
		Scripting::RaiseError(FString::Printf(TEXT("%s: Snapping failed; check that the children and parent are valid and bound in the open sequence%s"), FunctionName, KeysOnlyHint));
		return false;
	}
	return true;
}

FTransform UControlRigSequencerEditorLibrary::GetActorWorldTransform(ULevelSequence* LevelSequence, AActor* Actor, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit)
{
	TArray<FFrameNumber> Frames;
	Frames.Add(Frame);
	TArray<FTransform> Transforms = GetActorWorldTransforms(LevelSequence, Actor, Frames, TimeUnit);
	if (Transforms.Num() == 1)
	{
		return Transforms[0];
	}
	return FTransform::Identity;
}
static void ConvertFramesToTickResolution(UMovieScene* MovieScene, const TArray<FFrameNumber>& InFrames, EMovieSceneTimeUnit TimeUnit, TArray<FFrameNumber>& OutFrames)
{
	OutFrames.Reset(InFrames.Num());
	for (const FFrameNumber& Frame : InFrames)
	{
		OutFrames.Add(UE::ControlRigEditor::SequencerLibraryDetail::ToTickFrame(*MovieScene, Frame, TimeUnit));
	}
}

/** Time step for ticking skeletal mesh animation, one display rate frame. */
static float GetSampleDeltaTime(const UMovieScene* MovieScene)
{
	const float DisplayRate = static_cast<float>(MovieScene->GetDisplayRate().AsDecimal());
	return DisplayRate > 0.f ? 1.f / DisplayRate : 1.f / 30.f;
}

/** Updates the skeletal meshes of Actor and its attach parents to the evaluated scene. */
static void UpdateSkeletalMeshes(AActor* Actor, float DeltaTime)
{
	for (AActor* Parent = Actor; Parent; Parent = Parent->GetAttachParentActor())
	{
		TArray<USkeletalMeshComponent*> MeshComponents;
		Parent->GetComponents(MeshComponents, true);
		for (USkeletalMeshComponent* MeshComponent : MeshComponents)
		{
			MeshComponent->TickAnimation(DeltaTime, false);
			MeshComponent->RefreshBoneTransforms();
			MeshComponent->RefreshFollowerComponents();
			MeshComponent->UpdateComponentToWorld();
			MeshComponent->FinalizeBoneTransform();
		}
	}
}

/** Evaluates Sequencer at each tick-resolution frame, updates the skeletal meshes of Actor and its attach parents, and returns Sample's transform per frame. */
static TArray<FTransform> SampleWorldTransforms(ISequencer* Sequencer, AActor* Actor, const TArray<FFrameNumber>& Frames, TFunctionRef<FTransform()> Sample)
{
	TArray<FTransform> WorldTransforms;
	WorldTransforms.Init(FTransform::Identity, Frames.Num());
	const UMovieSceneSequence* FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
	const UMovieScene* MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!Actor || !MovieScene)
	{
		return WorldTransforms;
	}
	const float DeltaTime = GetSampleDeltaTime(MovieScene);
	MovieSceneToolHelpers::RunSequencerTask(Sequencer, Actor->GetWorld(), Frames,
	[&WorldTransforms, Actor, &Sample, DeltaTime](int32 Index)
	{
		UpdateSkeletalMeshes(Actor, DeltaTime);
		WorldTransforms[Index] = Sample();
	});
	return WorldTransforms;
}

/**
 * Evaluates Sequencer and the constraints at its current time again after sampling Frames, and updates the skeletal meshes of Actor and its
 * attach parents to it. Does nothing when no frame or only the current frame was sampled.
 */
static void RestoreCurrentTime(ISequencer* Sequencer, AActor* Actor, const TArray<FFrameNumber>& Frames)
{
	if (Frames.IsEmpty() || (Frames.Num() == 1 && Frames[0] == Sequencer->GetLocalTime().Time.RoundToFrame()))
	{
		return;
	}
	Sequencer->ForceEvaluate();
	const UMovieSceneSequence* FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
	const UMovieScene* MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!Actor || !MovieScene)
	{
		return;
	}
	FConstraintsManagerController::Get(Actor->GetWorld()).EvaluateAllConstraints();
	UpdateSkeletalMeshes(Actor, GetSampleDeltaTime(MovieScene));
}

/** World transforms of a component, or of a socket or bone on it, evaluating Sequencer at each tick-resolution frame. */
static TArray<FTransform> GetComponentWorldTransforms(ISequencer* Sequencer, USceneComponent* Component, FName SocketName, const TArray<FFrameNumber>& Frames)
{
	return SampleWorldTransforms(Sequencer, Component->GetTypedOuter<AActor>(), Frames, [Component, SocketName]()
	{
		return Component->GetSocketTransform(SocketName);
	});
}

TArray<FTransform> UControlRigSequencerEditorLibrary::GetActorWorldTransforms(ULevelSequence* LevelSequence,AActor* Actor, const TArray<FFrameNumber>& InFrames, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("GetActorWorldTransforms");
	TArray<FTransform> OutWorldTransforms;
	if (!Scripting::CheckMovieScene(LevelSequence, false, FunctionName) || !Scripting::CheckNotNull(Actor, FunctionName, TEXT("The actor is null")))
	{
		return OutWorldTransforms;
	}
	TWeakPtr<ISequencer> WeakSequencer = SequencerLibraryScripting::RequireSequencer(FunctionName);
	if (WeakSequencer.IsValid())
	{
		FActorForWorldTransforms Actors;
		Actors.Actor = Actor;
		TArray<FFrameNumber> Frames;
		ConvertFramesToTickResolution(LevelSequence->GetMovieScene(), InFrames, TimeUnit, Frames);
		MovieSceneToolHelpers::GetActorWorldTransforms(WeakSequencer.Pin().Get(), Actors, Frames, OutWorldTransforms); 
	}
	return OutWorldTransforms;

}

FTransform UControlRigSequencerEditorLibrary::GetSkeletalMeshComponentWorldTransform(ULevelSequence* LevelSequence,USkeletalMeshComponent* SkeletalMeshComponent, FFrameNumber Frame, 
	EMovieSceneTimeUnit TimeUnit, FName SocketName)
{
	TArray<FFrameNumber> Frames;
	Frames.Add(Frame);
	TArray<FTransform> Transforms = GetSkeletalMeshComponentWorldTransforms(LevelSequence, SkeletalMeshComponent, Frames, TimeUnit,SocketName);
	if (Transforms.Num() == 1)
	{
		return Transforms[0];
	}
	return FTransform::Identity;
}

TArray<FTransform> UControlRigSequencerEditorLibrary::GetSkeletalMeshComponentWorldTransforms(ULevelSequence* LevelSequence,USkeletalMeshComponent* SkeletalMeshComponent, const TArray<FFrameNumber>& InFrames,
	EMovieSceneTimeUnit TimeUnit, FName SocketName)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("GetSkeletalMeshComponentWorldTransforms");
	TArray<FTransform> OutWorldTransforms;
	if (!Scripting::CheckMovieScene(LevelSequence, false, FunctionName)
		|| !Scripting::CheckNotNull(SkeletalMeshComponent, FunctionName, TEXT("The skeletal mesh component is null")))
	{
		return OutWorldTransforms;
	}
	TWeakPtr<ISequencer> WeakSequencer = SequencerLibraryScripting::RequireSequencer(FunctionName);
	if (WeakSequencer.IsValid())
	{
		AActor* Actor = SkeletalMeshComponent->GetTypedOuter<AActor>();
		if (!Actor)
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: The skeletal mesh component is not owned by an actor"), FunctionName));
		}
		else
		{
			TArray<FFrameNumber> Frames;
			ConvertFramesToTickResolution(LevelSequence->GetMovieScene(), InFrames, TimeUnit, Frames);
			OutWorldTransforms = GetComponentWorldTransforms(WeakSequencer.Pin().Get(), SkeletalMeshComponent, SocketName, Frames);
			RestoreCurrentTime(WeakSequencer.Pin().Get(), Actor, Frames);
		}
	}
	return OutWorldTransforms;
}

FTransform UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(
	ULevelSequence* LevelSequence,
	UControlRig* ControlRig,
	FName ControlName,
	FFrameNumber Frame,
	EMovieSceneTimeUnit TimeUnit)
{
	TArray<FFrameNumber> Frames;
	Frames.Add(Frame);
	TArray<FTransform> Transforms = GetControlRigWorldTransforms(LevelSequence, ControlRig, ControlName, Frames, TimeUnit);
	if (Transforms.Num() == 1)
	{
		return Transforms[0];
	}
	return FTransform::Identity;
}

/** GetControlRigWorldTransforms, evaluating Sequencer at its current time again afterwards only with bRestoreCurrentTime. */
static TArray<FTransform> SampleControlRigWorldTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& InFrames,
	EMovieSceneTimeUnit TimeUnit, bool bRestoreCurrentTime)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("GetControlRigWorldTransforms");
	TArray<FTransform> OutWorldTransforms;

	if (!Scripting::CheckMovieScene(LevelSequence, false, FunctionName) || !SequencerLibraryScripting::RequireControl(ControlRig, ControlName, FunctionName))
	{
		return OutWorldTransforms;
	}
	TSharedPtr<ISequencer> Sequencer = SequencerLibraryScripting::RequireSequencer(FunctionName);
	if (!Sequencer.IsValid())
	{
		return OutWorldTransforms;
	}

	const TSharedPtr<IControlRigObjectBinding> ObjectBinding = ControlRig->GetObjectBinding();
	USceneComponent* Component = ObjectBinding ? Cast<USceneComponent>(ObjectBinding->GetBoundObject()) : nullptr;
	AActor* Actor = Component ? Component->GetTypedOuter< AActor >() : nullptr;
	if (!Actor)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' is not bound to a scene component in an actor"), FunctionName, *ControlRig->GetName()));
		return OutWorldTransforms;
	}

	UMovieScene* MovieScene = LevelSequence->GetMovieScene();
				
	TArray<FFrameNumber> Frames;
	ConvertFramesToTickResolution(MovieScene, InFrames, TimeUnit, Frames);
	OutWorldTransforms.Init(FTransform::Identity, Frames.Num());

	const UE::AIE::FControlRigWorldTransformProvider Provider(Actor, Component, ControlRig, GetSampleDeltaTime(MovieScene));
	
	MovieSceneToolHelpers::RunSequencerTask(Sequencer.Get(), Actor->GetWorld(), Frames, 
	[&OutWorldTransforms, &Provider, ControlName](int32 Index)
	{
		if (OutWorldTransforms.IsValidIndex(Index))
		{
			constexpr bool bUpdateAnimation = true;
			OutWorldTransforms[Index] = Provider.GetTransform(ControlName, bUpdateAnimation);
		}
	});
	if (bRestoreCurrentTime)
	{
		RestoreCurrentTime(Sequencer.Get(), Actor, Frames);
	}
	return OutWorldTransforms;
}

TArray<FTransform> UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(
	ULevelSequence* LevelSequence,
	UControlRig* ControlRig,
	FName ControlName,
	const TArray<FFrameNumber>& InFrames,
	EMovieSceneTimeUnit TimeUnit)
{
	return SampleControlRigWorldTransforms(LevelSequence, ControlRig, ControlName, InFrames, TimeUnit, true);
}


static void LocalSetControlRigWorldTransforms(ULevelSequence* LevelSequence,UControlRig* ControlRig, FName ControlName, EControlRigSetKey SetKey, const TArray<FFrameNumber>& InFrames,
	const TArray<FTransform>& WorldTransforms, EMovieSceneTimeUnit TimeUnit, const TCHAR* FunctionName)
{
	using namespace UE::ControlRigEditor;
	if (!Scripting::CheckMovieScene(LevelSequence, true, FunctionName) || !SequencerLibraryScripting::RequireControl(ControlRig, ControlName, FunctionName))
	{
		return;
	}
	if (InFrames.Num() != WorldTransforms.Num())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: %d frames and %d world transforms were given; the counts must match"), FunctionName, InFrames.Num(), WorldTransforms.Num()));
		return;
	}
	TSharedPtr<ISequencer> SequencerPtr = SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, FunctionName);
	if (SequencerPtr)
	{
		const TSharedPtr<IControlRigObjectBinding> ObjectBinding = ControlRig->GetObjectBinding();
		USceneComponent* Component = ObjectBinding ? Cast<USceneComponent>(ObjectBinding->GetBoundObject()) : nullptr;
		AActor* Actor = Component ? Component->GetTypedOuter<AActor>() : nullptr;
		if (!Actor)
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' is not bound to a scene component in an actor"), FunctionName, *ControlRig->GetName()));
			return;
		}
		FlushPendingConstruction(ControlRig);
		FRigControlElement* ControlElement = ControlRig->GetHierarchy()->Find<FRigControlElement>((FRigElementKey(ControlName, ERigElementType::Control)));
		UMovieSceneSequence* FocusedSequence = SequencerPtr->GetFocusedMovieSceneSequence();
		UMovieScene* MovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
		if (!ControlElement || !MovieScene)
		{
			return;
		}
		TArray<FFrameNumber> Frames;
		ConvertFramesToTickResolution(LevelSequence->GetMovieScene(), InFrames, TimeUnit, Frames);

		FFrameRate TickResolution = MovieScene->GetTickResolution();
		FRigControlModifiedContext Context;
		Context.SetKey = SetKey;

		ControlRig->Modify();
		const TArray<FTransform> ControlRigParentWorldTransforms = GetComponentWorldTransforms(SequencerPtr.Get(), Component, NAME_None, Frames);
		FControlRigSnapper Snapper;

		TArray<FFrameNumber> OneFrame;
		OneFrame.SetNum(1);
		TArray<FTransform> CurrentControlRigTransform, CurrentParentWorldTransform;
		CurrentControlRigTransform.SetNum(1);
		CurrentParentWorldTransform.SetNum(1);

		for (int32 Index = 0; Index < WorldTransforms.Num(); ++Index)
		{
			OneFrame[0] = Frames[Index];
			CurrentParentWorldTransform[0] = ControlRigParentWorldTransforms[Index];
			// Runs a construction requested while setting before the evaluation below can run it, finding the control again.
			if (ControlRig->IsConstructionRequired() && RunPendingConstruction(ControlRig))
			{
				ControlElement = ControlRig->FindControl(ControlName);
				if (!ControlElement)
				{
					return;
				}
			}
			//this will evaluate at the current frame which we want
			Snapper.GetControlRigControlTransforms(SequencerPtr.Get(), ControlRig, ControlName, OneFrame, CurrentParentWorldTransform, CurrentControlRigTransform);

			const FFrameNumber& FrameNumber = Frames[Index];
			Context.LocalTime = TickResolution.AsSeconds(FFrameTime(FrameNumber));
			FTransform GlobalTransform = WorldTransforms[Index].GetRelativeTransform(ControlRigParentWorldTransforms[Index]);

			constexpr ERigTransformType::Type TransformType = ERigTransformType::CurrentGlobal;
			FRigControlValue Value = ControlRig->GetControlValueFromGlobalTransform(ControlName, GlobalTransform, TransformType);
			// Checks the first frame in the state GetControlRigControlTransforms evaluated it to.
			if (Index == 0 && !UE::Private::bIsInteracting && !SequencerLibraryDetail::CheckRigKeepsValue(ControlRig, ControlElement, Value, nullptr, FunctionName))
			{
				return;
			}
			const FControlSettingsTopology& ControlElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(ControlElement);
			GlobalTransform = Value.GetAsTransform(ControlElementSettings.ControlType, ControlElementSettings.PrimaryAxis);
			FEulerTransform EulerTransform(GlobalTransform);
			UE::AIE::FSetTransformHelpers::SetControlTransform(EulerTransform, ControlRig, ControlElement, Context);
		}
	}
}

void UControlRigSequencerEditorLibrary::SetControlRigWorldTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, const FTransform& WorldTransform,
	EMovieSceneTimeUnit TimeUnit, bool bSetKey)
{
	EControlRigSetKey SetKey = bSetKey ? EControlRigSetKey::Always : EControlRigSetKey::DoNotCare;
	TArray<FFrameNumber> Frames;
	Frames.Add(Frame);
	TArray<FTransform> WorldTransforms;
	WorldTransforms.Add(WorldTransform);

	LocalSetControlRigWorldTransforms(LevelSequence, ControlRig, ControlName, SetKey, Frames, WorldTransforms, TimeUnit, TEXT("SetControlRigWorldTransform"));

}

void UControlRigSequencerEditorLibrary::SetControlRigWorldTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, const TArray<FTransform>& WorldTransforms,
	EMovieSceneTimeUnit TimeUnit)
{
	LocalSetControlRigWorldTransforms(LevelSequence, ControlRig, ControlName, EControlRigSetKey::Always, Frames, WorldTransforms, TimeUnit, TEXT("SetControlRigWorldTransforms"));
}

static bool LocalSmartReduce(FSmartReduceParams& ReduceParams, UMovieSceneSection* MovieSceneSection, const TCHAR* FunctionName)
{
	using namespace UE::ControlRigEditor;
	TSharedPtr<ISequencer> Sequencer = SequencerLibraryScripting::RequireSequencer(FunctionName);
	if (!Sequencer.IsValid())
	{
		return false;
	}
	UMovieSceneControlRigParameterSection* Section = SequencerLibraryScripting::RequireControlRigSection(MovieSceneSection, true, FunctionName);
	if (!Section)
	{
		return false;
	}
	FControlRigParameterTrackEditor::SmartReduce(Sequencer, ReduceParams, Section);
	return true;
}

bool UControlRigSequencerEditorLibrary::SmartReduce(FSmartReduceParams& ReduceParams, UMovieSceneSection* MovieSceneSection)
{
	return LocalSmartReduce(ReduceParams, MovieSceneSection, TEXT("SmartReduce"));
}

bool UControlRigSequencerEditorLibrary::SmartReduceSection(UMovieSceneSection* MovieSceneSection, const FSmartReduceParams& ReduceParams)
{
	FSmartReduceParams Params = ReduceParams;
	return LocalSmartReduce(Params, MovieSceneSection, TEXT("SmartReduceSection"));
}

bool UControlRigSequencerEditorLibrary::BakeKeys(FFrameNumber BakeInterval, UMovieSceneSection* MovieSceneSection)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("BakeKeys");
	TSharedPtr<ISequencer> Sequencer = SequencerLibraryScripting::RequireSequencer(FunctionName);
	if (!Sequencer.IsValid())
	{
		return false;
	}
	UMovieSceneControlRigParameterSection* Section = SequencerLibraryScripting::RequireControlRigSection(MovieSceneSection, true, FunctionName);
	if (!Section)
	{
		return false;
	}
	if (BakeInterval.Value <= 0)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: BakeInterval must be at least one frame"), FunctionName));
		return false;
	}
	FControlRigParameterTrackEditor::BakeKeys(Sequencer, BakeInterval, Section);
	return true;
}

namespace UE::ControlRigEditor::LinkedAnimScripting
{
	/** Raises "<FunctionName>: <error>" and returns false unless USequencerToolsFunctionLibrary::CanLinkAnimSequence allows the link. */
	static bool CheckCanLinkAnimSequence(ULevelSequence* Sequence, UAnimSequence* AnimSequence, const UAnimSeqExportOption* ExportOptions,
		const FMovieSceneBindingProxy& Binding, const TCHAR* FunctionName)
	{
		FString Error;
		if (!USequencerToolsFunctionLibrary::CanLinkAnimSequence(Sequence, AnimSequence, ExportOptions, Binding, Error))
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: %s"), FunctionName, *Error));
			return false;
		}
		return true;
	}

	/** The AnimSequence of the binding's last link with no custom time range, the link the linked anim track providers use, or null. */
	static UAnimSequence* FindAutoBakeAnimSequence(const TSharedPtr<ISequencer>& Sequencer, const FGuid& BindingID)
	{
		const TArray<FLevelSequenceAnimSequenceLinkItem*> Items = UE::Sequencer::FCommonAnimationTrackEditor::GetLinkedAnimSequences(Sequencer, BindingID);
		for (int32 Index = Items.Num() - 1; Index >= 0; --Index)
		{
			if (Items[Index] && !Items[Index]->bUseCustomTimeRange)
			{
				return Items[Index]->ResolveAnimSequence();
			}
		}
		return nullptr;
	}

	/** Raises and returns false unless every binding is in the level sequence and none is repeated. */
	static bool CheckBindings(ULevelSequence* LevelSequence, TConstArrayView<FMovieSceneBindingProxy> Bindings, const TCHAR* FunctionName)
	{
		for (int32 Index = 0; Index < Bindings.Num(); ++Index)
		{
			const FMovieSceneBindingProxy& Binding = Bindings[Index];
			if (Binding.Sequence != LevelSequence || !LevelSequence->GetMovieScene()->FindBinding(Binding.BindingID))
			{
				Scripting::RaiseError(FString::Printf(TEXT("%s: The binding at index %d does not belong to the sequence focused in Sequencer"), FunctionName, Index));
				return false;
			}
			for (int32 EarlierIndex = 0; EarlierIndex < Index; ++EarlierIndex)
			{
				if (Bindings[EarlierIndex].BindingID == Binding.BindingID)
				{
					Scripting::RaiseError(FString::Printf(TEXT("%s: The binding at index %d is repeated"), FunctionName, Index));
					return false;
				}
			}
		}
		return true;
	}

	/** Where and from what skeleton a new animation asset is created. */
	struct FNewAnimAsset
	{
		USkeleton* Skeleton = nullptr;
		USkeletalMesh* SkeletalMesh = nullptr;
		FString PackagePath;
		FString AssetName;
	};

	/**
	 * Resolves InPackagePath and InAssetName, or when empty the name base's folder and a "<NameBase><Suffix>" name unique in the folder, as the
	 * editor's create dialogs offer, and checks the asset can be created there. The name base is the skeleton with bNameFromSkeleton, else the
	 * skeletal mesh when the binding has one. Raises and returns false otherwise.
	 */
	static bool ResolveNewAnimAsset(const TSharedPtr<ISequencer>& Sequencer, const FGuid& BindingID, const FString& InPackagePath,
		const FString& InAssetName, const TCHAR* Suffix, bool bNameFromSkeleton, FNewAnimAsset& OutNew, const TCHAR* FunctionName)
	{
		const USkeletalMeshComponent* Component = UE::Sequencer::FCommonAnimationTrackEditor::AcquireSkeletalMeshFromObjectGuid(BindingID, Sequencer);
		OutNew.SkeletalMesh = Component ? Component->GetSkeletalMeshAsset() : nullptr;
		OutNew.Skeleton = UE::Sequencer::FCommonAnimationTrackEditor::AcquireSkeletonFromObjectGuid(BindingID, Sequencer);
		if (!OutNew.Skeleton)
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: The binding has no skeleton to create an animation asset for"), FunctionName));
			return false;
		}
		const UObject* NameBase = OutNew.SkeletalMesh && !bNameFromSkeleton ? static_cast<const UObject*>(OutNew.SkeletalMesh) : OutNew.Skeleton;
		const FString BasePackageName = NameBase->GetOutermost()->GetName();
		OutNew.PackagePath = InPackagePath.IsEmpty() ? FPackageName::GetLongPackagePath(BasePackageName) : InPackagePath;
		if (!FPackageName::IsValidPath(OutNew.PackagePath))
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: '%s' is not a valid package path"), FunctionName, *OutNew.PackagePath));
			return false;
		}
		OutNew.AssetName = InAssetName;
		if (OutNew.AssetName.IsEmpty())
		{
			FString UniquePackageName;
			IAssetTools::Get().CreateUniqueAssetName(OutNew.PackagePath / FPackageName::GetShortName(BasePackageName), Suffix, UniquePackageName, OutNew.AssetName);
		}
		FText InvalidReason;
		if (!FName::IsValidXName(OutNew.AssetName, INVALID_OBJECTNAME_CHARACTERS, &InvalidReason))
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: '%s' is not a valid asset name: %s"), FunctionName, *OutNew.AssetName, *InvalidReason.ToString()));
			return false;
		}
		const FString PackageName = OutNew.PackagePath / OutNew.AssetName;
		if (!FPackageName::IsValidLongPackageName(PackageName, false, &InvalidReason))
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: '%s' is not a valid package name: %s"), FunctionName, *PackageName, *InvalidReason.ToString()));
			return false;
		}
		// Counts a package in memory that holds any object as an existing asset.
		bool bPackageHoldsObjects = false;
		if (const UPackage* ExistingPackage = FindPackage(nullptr, *PackageName))
		{
			ForEachObjectWithPackage(ExistingPackage, [&bPackageHoldsObjects](UObject*)
			{
				bPackageHoldsObjects = true;
				return false;
			}, EGetObjectsFlags::None, RF_NoFlags, EInternalObjectFlags::Garbage);
		}
		if (bPackageHoldsObjects || FPackageName::DoesPackageExist(PackageName))
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: An asset already exists at '%s'"), FunctionName, *PackageName));
			return false;
		}
		return Scripting::CheckNewAsset(PackageName + TEXT(".") + OutNew.AssetName, FunctionName);
	}

	/** Creates the AnimSequence with the factory the editor's Create Linked Animation Sequence dialog uses. Raises and returns null on failure. */
	static UAnimSequence* CreateNewLinkedAnimSequence(const FNewAnimAsset& New, const TCHAR* FunctionName)
	{
		UAnimSequenceFactory* Factory = NewObject<UAnimSequenceFactory>();
		Factory->TargetSkeleton = New.Skeleton;
		Factory->PreviewSkeletalMesh = New.SkeletalMesh;
		UAnimSequence* AnimSequence = Cast<UAnimSequence>(IAssetTools::Get().CreateAsset(New.AssetName, New.PackagePath, UAnimSequence::StaticClass(), Factory));
		if (!AnimSequence)
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Failed to create AnimSequence '%s'"), FunctionName, *(New.PackagePath / New.AssetName)));
		}
		return AnimSequence;
	}

	/** Removes a newly created asset from the asset registry and moves it out of its package. */
	static void DiscardNewAsset(UObject* Asset)
	{
		UPackage* Package = Asset->GetPackage();
		FAssetRegistryModule::AssetDeleted(Asset);
		Asset->ClearFlags(RF_Standalone | RF_Public);
		Asset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
		Asset->MarkAsGarbage();
		Package->SetDirtyFlag(false);
	}

	/** Removes the AnimSequence's links to the binding, then discards it. */
	static void DiscardLinkedAnimSequence(const FMovieSceneBindingProxy& Binding, UAnimSequence* AnimSequence)
	{
		UControlRigSequencerEditorLibrary::UnlinkAnimSequence(Binding, AnimSequence);
		DiscardNewAsset(AnimSequence);
	}

	/** Discards the AnimSequences created for the bindings at their indices and empties Created. */
	static void DiscardCreatedAnimSequences(TConstArrayView<FMovieSceneBindingProxy> Bindings, TArray<TPair<int32, UAnimSequence*>>& Created)
	{
		for (const TPair<int32, UAnimSequence*>& Pair : Created)
		{
			DiscardLinkedAnimSequence(Bindings[Pair.Key], Pair.Value);
		}
		Created.Reset();
	}

	/** The tracks on the binding. */
	static TArray<UMovieSceneTrack*> GetBindingTracks(const ULevelSequence* LevelSequence, const FGuid& BindingID)
	{
		TArray<UMovieSceneTrack*> Tracks;
		if (const FMovieSceneBinding* Binding = LevelSequence->GetMovieScene()->FindBinding(BindingID))
		{
			for (UMovieSceneTrack* Track : Binding->GetTracks())
			{
				Tracks.Add(Track);
			}
		}
		return Tracks;
	}

	/** Raises and returns false unless every AnimSequence the binding's auto bake links bake into is writable. */
	static bool CheckAutoBakeLinksWritable(const TSharedPtr<ISequencer>& Sequencer, const FGuid& BindingID, const TCHAR* FunctionName)
	{
		for (FLevelSequenceAnimSequenceLinkItem* Item : UE::Sequencer::FCommonAnimationTrackEditor::GetLinkedAnimSequences(Sequencer, BindingID))
		{
			UAnimSequence* AnimSequence = Item && Item->bAutoBake ? Item->ResolveAnimSequence() : nullptr;
			if (AnimSequence && !Scripting::CheckAccess(AnimSequence, true, FunctionName, TEXT("The linked AnimSequence is null")))
			{
				return false;
			}
		}
		return true;
	}

	/** Removes the tracks on the binding that are not in TracksBefore. */
	static void RemoveAddedTracks(ULevelSequence* LevelSequence, const FGuid& BindingID, const TArray<UMovieSceneTrack*>& TracksBefore)
	{
		UMovieScene* MovieScene = LevelSequence->GetMovieScene();
		for (UMovieSceneTrack* Track : GetBindingTracks(LevelSequence, BindingID))
		{
			if (!TracksBefore.Contains(Track))
			{
				MovieScene->RemoveTrack(*Track);
			}
		}
	}

	/**
	 * Gives each binding, already checked with CheckBindings, an auto bake linked AnimSequence, creating a missing one with
	 * CreateLinkedAnimSequence's defaults. Checks that every AnimSequence the linked track plays or an auto bake link bakes into is writable,
	 * and that the level sequence may reference the AnimSequences the linked tracks play.
	 * Creates no AnimSequence until every binding passes, and bakes the created ones only after their references pass.
	 * Leaves the created ones unlinked and bakes them outside any transaction: call this before opening the transaction and
	 * LinkCreatedAnimSequences inside it, as creating an asset is not undoable and Undo of a recorded bake would revert the AnimSequence's
	 * data model to its empty state.
	 * Bakes with ExportOptions, which the caller passes to LinkCreatedAnimSequences too, so the links record the settings of the bake.
	 * OutCreated gets the created AnimSequences with their binding index. Raises and returns false on failure, discarding any it created.
	 */
	static bool PrepareAutoBake(const TSharedPtr<ISequencer>& Sequencer, ULevelSequence* LevelSequence, TConstArrayView<FMovieSceneBindingProxy> Bindings,
		UAnimSeqExportOption* ExportOptions, TArray<TPair<int32, UAnimSequence*>>& OutCreated, const TCHAR* FunctionName)
	{
		OutCreated.Reset();
		TArray<int32> MissingLinks;
		TArray<const UObject*> LinkedAnimSequences;
		for (int32 Index = 0; Index < Bindings.Num(); ++Index)
		{
			const FGuid& BindingID = Bindings[Index].BindingID;
			if (!CheckAutoBakeLinksWritable(Sequencer, BindingID, FunctionName))
			{
				return false;
			}
			if (UAnimSequence* Linked = FindAutoBakeAnimSequence(Sequencer, BindingID))
			{
				if (!Scripting::CheckAccess(Linked, true, FunctionName, TEXT("The linked AnimSequence is null")))
				{
					return false;
				}
				LinkedAnimSequences.Add(Linked);
				continue;
			}
			FNewAnimAsset New;
			if (!ResolveNewAnimAsset(Sequencer, BindingID, FString(), FString(), TEXT("_Sequence"), false, New, FunctionName))
			{
				return false;
			}
			MissingLinks.Add(Index);
		}
		// The linked tracks auto bake creates make the level sequence reference every linked AnimSequence.
		if (!Scripting::CheckAssetReferences(LevelSequence, LinkedAnimSequences, FunctionName))
		{
			return false;
		}

		// A transaction the caller already has open would otherwise record the create and bake.
		TGuardValue<ITransaction*> TransactionGuard(GUndo, nullptr);
		TArray<const UObject*> CreatedAnimSequences;
		for (const int32 Index : MissingLinks)
		{
			// Resolved again so each default name is unique among the AnimSequences created here.
			FNewAnimAsset New;
			UAnimSequence* AnimSequence = ResolveNewAnimAsset(Sequencer, Bindings[Index].BindingID, FString(), FString(), TEXT("_Sequence"), false, New, FunctionName)
				? CreateNewLinkedAnimSequence(New, FunctionName)
				: nullptr;
			if (!AnimSequence)
			{
				DiscardCreatedAnimSequences(Bindings, OutCreated);
				return false;
			}
			OutCreated.Emplace(Index, AnimSequence);
			CreatedAnimSequences.Add(AnimSequence);
		}
		bool bCreatedBaked = Scripting::CheckAssetReferences(LevelSequence, CreatedAnimSequences, FunctionName);
		for (int32 CreatedIndex = 0; bCreatedBaked && CreatedIndex < OutCreated.Num(); ++CreatedIndex)
		{
			const TPair<int32, UAnimSequence*>& Pair = OutCreated[CreatedIndex];
			// The bake skips the link check without bCreateLink, and an AnimSequence that can't be linked must not be baked before it fails.
			bCreatedBaked = CheckCanLinkAnimSequence(LevelSequence, Pair.Value, ExportOptions, Bindings[Pair.Key], FunctionName)
				&& UControlRigSequencerEditorLibrary::ExportAnimSequenceFromSequencer(Pair.Value, ExportOptions, Bindings[Pair.Key], false);
		}
		if (!bCreatedBaked)
		{
			DiscardCreatedAnimSequences(Bindings, OutCreated);
			return false;
		}
		return true;
	}

	/**
	 * Links the AnimSequences PrepareAutoBake created to their bindings, with the ExportOptions PrepareAutoBake baked them with.
	 * Raises and returns false on failure, discarding them.
	 */
	static bool LinkCreatedAnimSequences(ULevelSequence* LevelSequence, TConstArrayView<FMovieSceneBindingProxy> Bindings,
		const UAnimSeqExportOption* ExportOptions, TArray<TPair<int32, UAnimSequence*>>& Created, const TCHAR* FunctionName)
	{
		for (int32 CreatedIndex = 0; CreatedIndex < Created.Num(); ++CreatedIndex)
		{
			if (!USequencerToolsFunctionLibrary::LinkAnimSequence(LevelSequence, Created[CreatedIndex].Value, ExportOptions, Bindings[Created[CreatedIndex].Key]))
			{
				Scripting::RaiseError(FString::Printf(TEXT("%s: The animation was baked but linking it to the level sequence failed"), FunctionName));
				DiscardCreatedAnimSequences(Bindings, Created);
				return false;
			}
		}
		return true;
	}
}

bool UControlRigSequencerEditorLibrary::ExportAnimSequenceFromSequencer(UAnimSequence* AnimSequence, UAnimSeqExportOption* ExportOptions, const FMovieSceneBindingProxy& Binding, bool bCreateLink)
{
	//get level sequence if one exists...
	TWeakPtr<ISequencer> WeakSequencer = GetSequencerFromAsset();
	if (WeakSequencer.IsValid() == false)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("ExportAnimSequenceFromSequencer: No level sequence is open in Sequencer"));
		return false;
	}
	const TSharedPtr<ISequencer> ParentSequencer = WeakSequencer.Pin();

	UMovieSceneSequence* MovieSceneSequence = ParentSequencer->GetFocusedMovieSceneSequence();
	if (MovieSceneSequence == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("ExportAnimSequenceFromSequencer: Sequencer has no focused sequence"));
		return false;
	}
	ULevelSequence* Sequence = Cast<ULevelSequence>(MovieSceneSequence);
	if (Sequence == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("ExportAnimSequenceFromSequencer: The focused sequence is not a level sequence"));
		return false;
	}
	if (Binding.Sequence != Sequence)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("ExportAnimSequenceFromSequencer: The binding does not belong to the sequence focused in Sequencer"));
		return false;
	}
	if (!UE::ControlRigEditor::Scripting::CheckAccess(AnimSequence, true, TEXT("ExportAnimSequenceFromSequencer"), TEXT("The animation sequence is null")))
	{
		return false;
	}
	// Checks the link before the export writes the AnimSequence.
	if (bCreateLink && !UE::ControlRigEditor::LinkedAnimScripting::CheckCanLinkAnimSequence(Sequence, AnimSequence, ExportOptions, Binding, TEXT("ExportAnimSequenceFromSequencer")))
	{
		return false;
	}

	bool bResult = false;
	UAnimSeqExportOption* Options = ExportOptions ? ExportOptions : NewObject<UAnimSeqExportOption>(GetTransientPackage());

	// Evaluates the sequence before finding the bound object, as the editor's export does.
	ParentSequencer->ForceEvaluate();
	IMovieScenePlayer* Player = ParentSequencer.Get();
	FMovieSceneSequenceIDRef Template = ParentSequencer->GetFocusedTemplateID();
	TArrayView<TWeakObjectPtr<>>  Result = Player->FindBoundObjects(Binding.BindingID, Template);

	if (Result.Num() > 0 && Result[0].IsValid())
	{
		UObject* BoundObject = Result[0].Get();
		USkeleton* Skeleton = nullptr;
		USkeletalMeshComponent* SkeletalMeshComp = nullptr;
		AcquireSkeletonAndSkelMeshCompFromObject(BoundObject, &Skeleton, &SkeletalMeshComp);

		if (SkeletalMeshComp && SkeletalMeshComp->GetSkeletalMeshAsset() && SkeletalMeshComp->GetSkeletalMeshAsset()->GetSkeleton())
		{
			AnimSequence->SetSkeleton(SkeletalMeshComp->GetSkeletalMeshAsset()->GetSkeleton());

			UMovieSceneSequence* RootMovieSceneSequence = ParentSequencer->GetRootMovieSceneSequence();
			FMovieSceneSequenceTransform RootToLocalTransform = ParentSequencer->GetFocusedMovieSceneSequenceTransformUnwarped();
			FAnimExportSequenceParameters AESQ;
			AESQ.Player = Player;
			AESQ.RootToLocalTransform = RootToLocalTransform;
			AESQ.MovieSceneSequence = Sequence;
			AESQ.RootMovieSceneSequence = RootMovieSceneSequence;
			AESQ.bForceUseOfMovieScenePlaybackRange = ParentSequencer.Get()->GetSequencerSettings()->ShouldEvaluateSubSequencesInIsolation();
			// Brackets the export with the bake scopes, as the editor's export and rebake do.
			TArray<IMovieSceneAnimSequenceBakeScope*> BakeScopes =
				IModularFeatures::Get().GetModularFeatureImplementations<IMovieSceneAnimSequenceBakeScope>(IMovieSceneAnimSequenceBakeScope::GetModularFeatureName());
			for (IMovieSceneAnimSequenceBakeScope* Scope : BakeScopes)
			{
				if (Scope)
				{
					Scope->BeginBakeScope();
				}
			}
			bResult = MovieSceneToolHelpers::ExportToAnimSequence(AnimSequence, Options, AESQ, SkeletalMeshComp);
			for (IMovieSceneAnimSequenceBakeScope* Scope : BakeScopes)
			{
				if (Scope)
				{
					Scope->EndBakeScope();
				}
			}
			if (!bResult)
			{
				UE::ControlRigEditor::Scripting::RaiseError(TEXT("ExportAnimSequenceFromSequencer: Exporting to the animation sequence failed"));
			}
		}
		else
		{
			UE::ControlRigEditor::Scripting::RaiseError(TEXT("ExportAnimSequenceFromSequencer: The bound skeletal mesh component has no skeletal mesh or skeleton"));
		}
	}
	else
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("ExportAnimSequenceFromSequencer: The binding has no bound object in Sequencer"));
	}

	//the recording will have sequencer evaluating the last frame, force an evaluation so it re-evaluates at the current frame.
	WeakSequencer.Pin()->ForceEvaluate();

	//create the link to the anim sequence
	if (bResult && bCreateLink)
	{
		if (!USequencerToolsFunctionLibrary::LinkAnimSequence(Sequence, AnimSequence, Options, Binding))
		{
			UE::ControlRigEditor::Scripting::RaiseError(TEXT("ExportAnimSequenceFromSequencer: The animation was exported but linking it to the level sequence failed"));
			return false;
		}
	}
	return bResult;
}

namespace UE::ControlRigEditor::SequencerLibraryScripting
{
	/** The level sequence's links, or null when it has none. */
	static ULevelSequenceAnimSequenceLink* GetLevelSequenceLinks(ULevelSequence* LevelSequence)
	{
		IInterface_AssetUserData* AssetUserData = Cast<IInterface_AssetUserData>(LevelSequence);
		return AssetUserData ? AssetUserData->GetAssetUserData<ULevelSequenceAnimSequenceLink>() : nullptr;
	}

	/** The binding's link to an Anim Sequence, or null. */
	static FLevelSequenceAnimSequenceLinkItem* FindLinkItem(ULevelSequenceAnimSequenceLink* Links, const FGuid& BindingID, const UAnimSequence* AnimSequence)
	{
		if (!Links || !AnimSequence)
		{
			return nullptr;
		}
		const FSoftObjectPath AnimPath(AnimSequence);
		return Links->AnimSequenceLinks.FindByPredicate([&BindingID, &AnimPath](const FLevelSequenceAnimSequenceLinkItem& Item)
		{
			return Item.SkelTrackGuid == BindingID && Item.PathToAnimSequence == AnimPath;
		});
	}

	/** Removes the level sequence's link data once it holds no links, as unlinking from Edit in Sequencer does. */
	static void RemoveEmptyLinks(ULevelSequence* LevelSequence)
	{
		const ULevelSequenceAnimSequenceLink* Links = GetLevelSequenceLinks(LevelSequence);
		if (Links && Links->AnimSequenceLinks.IsEmpty())
		{
			LevelSequence->Modify();
			LevelSequence->RemoveUserDataOfClass(ULevelSequenceAnimSequenceLink::StaticClass());
		}
	}
}

bool UControlRigSequencerEditorLibrary::DeleteLinkedAnimSequence(const FMovieSceneBindingProxy& Binding)
{
	ULevelSequence* LevelSequence = Cast<ULevelSequence>(Binding.Sequence);
	if (!UE::ControlRigEditor::Scripting::CheckAccess(LevelSequence, true, TEXT("DeleteLinkedAnimSequence"), TEXT("The binding has no level sequence")))
	{
		return false;
	}
	TArray<UAnimSequence*> AnimSequences;
	for (FLevelSequenceAnimSequenceLinkItem& Item : GetLinkedAnimSequences(Binding))
	{
		if (UAnimSequence* AnimSequence = Item.ResolveAnimSequence())
		{
			AnimSequences.Add(AnimSequence);
		}
	}
	if (AnimSequences.IsEmpty())
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("DeleteLinkedAnimSequence: The binding has no linked animation sequence"));
		return false;
	}
	const FScopedTransaction Transaction(LOCTEXT("DeleteLinkedAnimSequence_Transaction", "Delete Linked Anim Sequence"), !GIsTransacting);
	for (UAnimSequence* AnimSequence : AnimSequences)
	{
		UE::Sequencer::FCommonAnimationTrackEditor::UnlinkLinkedAnimSequence(AnimSequence);
	}
	UE::ControlRigEditor::SequencerLibraryScripting::RemoveEmptyLinks(LevelSequence);
	return true;
}


TArray<FLevelSequenceAnimSequenceLinkItem> UControlRigSequencerEditorLibrary::GetLinkedAnimSequences(const FMovieSceneBindingProxy& Binding)
{
	TArray<FLevelSequenceAnimSequenceLinkItem> Items;
	ULevelSequence* LevelSequence = Cast<ULevelSequence>(Binding.Sequence);
	if (!UE::ControlRigEditor::Scripting::CheckAccess(LevelSequence, false, TEXT("GetLinkedAnimSequences"), TEXT("The binding has no level sequence")))
	{
		return Items;
	}
	if (const ULevelSequenceAnimSequenceLink* Links = UE::ControlRigEditor::SequencerLibraryScripting::GetLevelSequenceLinks(LevelSequence))
	{
		for (const FLevelSequenceAnimSequenceLinkItem& Item : Links->AnimSequenceLinks)
		{
			if (Item.SkelTrackGuid == Binding.BindingID)
			{
				Items.Add(Item);
			}
		}
	}
	return Items;
}

void UControlRigSequencerEditorLibrary::SetLinkedAnimSequenceSettings(const FMovieSceneBindingProxy& Binding, UAnimSequence* AnimSequence, const FLevelSequenceAnimSequenceLinkItem& Settings)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetLinkedAnimSequenceSettings");
	ULevelSequence* LevelSequence = Cast<ULevelSequence>(Binding.Sequence);
	if (!UE::ControlRigEditor::Scripting::CheckAccess(LevelSequence, true, FunctionName, TEXT("The binding has no level sequence"))
		|| !CheckNotNull(AnimSequence, FunctionName, TEXT("The Anim Sequence is null")))
	{
		return;
	}
	ULevelSequenceAnimSequenceLink* Links = GetLevelSequenceLinks(LevelSequence);
	FLevelSequenceAnimSequenceLinkItem* Item = FindLinkItem(Links, Binding.BindingID, AnimSequence);
	if (!Item)
	{
		RaiseError(FString::Printf(TEXT("%s: Anim Sequence '%s' is not linked to the binding"), FunctionName, *AnimSequence->GetName()));
		return;
	}
	const bool bAutoBakeChanged = Item->bAutoBake != Settings.bAutoBake;
	TSharedPtr<ISequencer> Sequencer;
	if (bAutoBakeChanged)
	{
		Sequencer = RequireFocusedSequencer(LevelSequence, FunctionName);
		if (!Sequencer)
		{
			return;
		}
	}
	if (bAutoBakeChanged && Settings.bAutoBake && (!UE::ControlRigEditor::Scripting::CheckAccess(AnimSequence, true, FunctionName, TEXT("The Anim Sequence is null"))
		|| !UE::ControlRigEditor::Scripting::CheckAssetReference(LevelSequence, AnimSequence, FunctionName)))
	{
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("ModifyLinkSettings_Transaction", "Modify Level Sequence Link Settings"), !GIsTransacting);
	LevelSequence->Modify();
	Links->Modify();
	const FGuid SkelTrackGuid = Item->SkelTrackGuid;
	const FSoftObjectPath PathToAnimSequence = Item->PathToAnimSequence;
	*Item = Settings;
	Item->SkelTrackGuid = SkelTrackGuid;
	Item->PathToAnimSequence = PathToAnimSequence;
	LevelSequence->MarkPackageDirty();
	if (bAutoBakeChanged)
	{
		if (Settings.bAutoBake)
		{
			UE::Sequencer::FCommonAnimationTrackEditor::ConfigureAutoBake(Sequencer, { SkelTrackGuid });
		}
		else
		{
			// Removes the auto-bake recorder and linked track, keeping the link.
			USequencerBakeSubsystem* BakeSubsystem = GEditor ? GEditor->GetEditorSubsystem<USequencerBakeSubsystem>() : nullptr;
			if (const TSharedPtr<UE::Sequencer::FSequencerBaker> Baker = BakeSubsystem ? BakeSubsystem->GetSequencerBaker(Sequencer) : nullptr)
			{
				if (TSharedPtr<ISequencerBakeRecorder>* Recorder = Baker->FindRecorder(SkelTrackGuid, TWeakObjectPtr<UAnimSequence>(AnimSequence)))
				{
					Baker->RemoveRecorder(*Recorder);
				}
			}
			if (IMovieSceneLinkedAnimTrackProvider* Provider = UE::Sequencer::FCommonAnimationTrackEditor::FindProviderForBinding(Sequencer, SkelTrackGuid))
			{
				Provider->DeleteLinkedAnimTrack(Sequencer, SkelTrackGuid);
			}
		}
	}
}

bool UControlRigSequencerEditorLibrary::UnlinkAnimSequence(const FMovieSceneBindingProxy& Binding, UAnimSequence* AnimSequence)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("UnlinkAnimSequence");
	ULevelSequence* LevelSequence = Cast<ULevelSequence>(Binding.Sequence);
	if (!UE::ControlRigEditor::Scripting::CheckAccess(LevelSequence, true, FunctionName, TEXT("The binding has no level sequence"))
		|| !CheckNotNull(AnimSequence, FunctionName, TEXT("The Anim Sequence is null")))
	{
		return false;
	}
	if (!FindLinkItem(GetLevelSequenceLinks(LevelSequence), Binding.BindingID, AnimSequence))
	{
		return false;
	}
	const FScopedTransaction Transaction(LOCTEXT("UnlinkAnimSequence_Transaction", "Unlink Anim Sequence"), !GIsTransacting);
	const bool bUnlinked = UE::Sequencer::FCommonAnimationTrackEditor::UnlinkLinkedAnimSequence(AnimSequence);
	RemoveEmptyLinks(LevelSequence);
	return bUnlinked;
}

int32 UControlRigSequencerEditorLibrary::RebakeLinkedAnimSequences(const FMovieSceneBindingProxy& Binding)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("RebakeLinkedAnimSequences");
	ULevelSequence* LevelSequence = Cast<ULevelSequence>(Binding.Sequence);
	if (!UE::ControlRigEditor::Scripting::CheckAccess(LevelSequence, false, FunctionName, TEXT("The binding has no level sequence"))
		|| !RequireFocusedSequencer(LevelSequence, FunctionName))
	{
		return 0;
	}
	int32 NumBaked = 0;
	for (FLevelSequenceAnimSequenceLinkItem& Item : GetLinkedAnimSequences(Binding))
	{
		UAnimSequence* AnimSequence = Item.ResolveAnimSequence();
		if (!AnimSequence)
		{
			continue;
		}
		UAnimSeqExportOption* Options = NewObject<UAnimSeqExportOption>(GetTransientPackage());
		Options->bSetRetargetSourceAsset = Item.bSetRetargetSourceAsset && !AnimSequence->GetRetargetSourceAsset().IsNull();
		Options->bExportMorphTargets = Item.bExportMorphTargets;
		Options->bExportAttributeCurves = Item.bExportAttributeCurves;
		Options->bExportMaterialCurves = Item.bExportMaterialCurves;
		Options->bSkipCurvesWithZeroValue = Item.bSkipCurvesWithZeroValue;
		Options->bExportTransforms = Item.bExportTransforms;
		Options->bRecordInWorldSpace = Item.bRecordInWorldSpace;
		Options->bEvaluateAllSkeletalMeshComponents = Item.bEvaluateAllSkeletalMeshComponents;
		Options->Interpolation = Item.Interpolation;
		Options->CurveInterpolation = Item.CurveInterpolation;
		Options->IncludeAnimationNames = Item.IncludeAnimationNames;
		Options->ExcludeAnimationNames = Item.ExcludeAnimationNames;
		Options->bRemoveExcludedCurves = Item.bRemoveExcludedCurves;
		Options->WarmUpFrames = Item.WarmUpFrames;
		Options->DelayBeforeStart = Item.DelayBeforeStart;
		Options->bUseCustomTimeRange = Item.bUseCustomTimeRange;
		Options->CustomStartFrame = Item.CustomStartFrame;
		Options->CustomEndFrame = Item.CustomEndFrame;
		Options->CustomDisplayRate = Item.CustomDisplayRate;
		Options->bUseCustomFrameRate = Item.bUseCustomFrameRate;
		Options->CustomFrameRate = Item.CustomFrameRate;
		Options->bTransactRecording = false;
		if (ExportAnimSequenceFromSequencer(AnimSequence, Options, Binding, false))
		{
			++NumBaked;
		}
	}
	return NumBaked;
}

bool UControlRigSequencerEditorLibrary::DeleteLinkedAnimTrack(const FMovieSceneBindingProxy& Binding)
{
	TSharedPtr<ISequencer> Sequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireSequencer(TEXT("DeleteLinkedAnimTrack"));
	if (!Sequencer.IsValid())
	{
		return false;
	}
	if (!UE::Sequencer::FCommonAnimationTrackEditor::DeleteLinkedAnimTrackForBinding(Sequencer, Binding.BindingID, /*bOnlyAutoBaked=*/false))
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("DeleteLinkedAnimTrack: The binding has no linked animation track"));
		return false;
	}
	return true;
}

UMovieSceneTrack* UControlRigSequencerEditorLibrary::GetLinkedAnimTrack(const FMovieSceneBindingProxy& InBinding)
{
	TSharedPtr<ISequencer> Sequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireSequencer(TEXT("GetLinkedAnimTrack"));
	if (!Sequencer.IsValid())
	{
		return nullptr;
	}
	if (IMovieSceneLinkedAnimTrackProvider* Provider =
		UE::Sequencer::FCommonAnimationTrackEditor::FindProviderForBinding(Sequencer, InBinding.BindingID))
	{
		return Provider->GetLinkedAnimTrack(Sequencer, InBinding.BindingID);
	}
	return nullptr;
}

UMovieSceneTrack* UControlRigSequencerEditorLibrary::GetOrCreateLinkedAnimTrack(const FMovieSceneBindingProxy& InBinding)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("GetOrCreateLinkedAnimTrack");
	TSharedPtr<ISequencer> Sequencer = SequencerLibraryScripting::RequireSequencer(FunctionName);
	if (!Sequencer.IsValid())
	{
		return nullptr;
	}
	ULevelSequence* LevelSequence = Cast<ULevelSequence>(Sequencer->GetFocusedMovieSceneSequence());
	const TConstArrayView<FMovieSceneBindingProxy> Bindings = MakeArrayView(&InBinding, 1);
	if (!Scripting::CheckMovieScene(LevelSequence, false, FunctionName) || !LinkedAnimScripting::CheckBindings(LevelSequence, Bindings, FunctionName))
	{
		return nullptr;
	}
	const IMovieSceneLinkedAnimTrackProvider* Provider = UE::Sequencer::FCommonAnimationTrackEditor::FindProviderForBinding(Sequencer, InBinding.BindingID);
	if (UMovieSceneTrack* ExistingTrack = Provider ? Provider->GetLinkedAnimTrack(Sequencer, InBinding.BindingID) : nullptr)
	{
		return ExistingTrack;
	}
	if (!Scripting::CheckMovieScene(LevelSequence, true, FunctionName))
	{
		return nullptr;
	}
	// Each fresh export options object reads the export CVars, which the class default object read only once.
	const TStrongObjectPtr<UAnimSeqExportOption> ExportOptions(NewObject<UAnimSeqExportOption>(GetTransientPackage()));
	TArray<TPair<int32, UAnimSequence*>> Created;
	if (!LinkedAnimScripting::PrepareAutoBake(Sequencer, LevelSequence, Bindings, ExportOptions.Get(), Created, FunctionName))
	{
		return nullptr;
	}
	FScopedTransaction Transaction(LOCTEXT("GetOrCreateLinkedAnimTrack_Transaction", "Create Linked Anim Track"), !GIsTransacting);
	if (!LinkedAnimScripting::LinkCreatedAnimSequences(LevelSequence, Bindings, ExportOptions.Get(), Created, FunctionName))
	{
		Transaction.Cancel();
		return nullptr;
	}
	const TArray<UMovieSceneTrack*> TracksBefore = LinkedAnimScripting::GetBindingTracks(LevelSequence, InBinding.BindingID);
	UMovieSceneTrack* Track = UE::Sequencer::FCommonAnimationTrackEditor::GetOrCreateLinkedAnimTrack(Sequencer, InBinding.BindingID);
	if (!Track)
	{
		LinkedAnimScripting::RemoveAddedTracks(LevelSequence, InBinding.BindingID, TracksBefore);
		LinkedAnimScripting::DiscardCreatedAnimSequences(Bindings, Created);
		Transaction.Cancel();
		Scripting::RaiseError(FString::Printf(TEXT("%s: Failed to find or create a linked animation track for the binding"), FunctionName));
	}
	return Track;
}

UAnimSequence* UControlRigSequencerEditorLibrary::CreateLinkedAnimSequence(const FMovieSceneBindingProxy& Binding, const FString& PackagePath, const FString& AssetName)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("CreateLinkedAnimSequence");
	ULevelSequence* LevelSequence = Cast<ULevelSequence>(Binding.Sequence);
	const TSharedPtr<ISequencer> Sequencer = SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, FunctionName);
	if (!Sequencer || !Scripting::CheckMovieScene(LevelSequence, true, FunctionName))
	{
		return nullptr;
	}
	if (!LevelSequence->GetMovieScene()->FindBinding(Binding.BindingID))
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The binding does not belong to the level sequence"), FunctionName));
		return nullptr;
	}
	if (!UE::Sequencer::FCommonAnimationTrackEditor::GetLinkedAnimSequences(Sequencer, Binding.BindingID).IsEmpty())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The binding already has a linked anim sequence, remove it first with UnlinkAnimSequence or DeleteLinkedAnimTrack"), FunctionName));
		return nullptr;
	}
	LinkedAnimScripting::FNewAnimAsset New;
	if (!LinkedAnimScripting::ResolveNewAnimAsset(Sequencer, Binding.BindingID, PackagePath, AssetName, TEXT("_Sequence"), false, New, FunctionName))
	{
		return nullptr;
	}
	FScopedTransaction Transaction(LOCTEXT("CreateLinkedAnimSequence_Transaction", "Create Linked Anim Sequence"), !GIsTransacting);
	UAnimSequence* AnimSequence = LinkedAnimScripting::CreateNewLinkedAnimSequence(New, FunctionName);
	if (AnimSequence && !ExportAnimSequenceFromSequencer(AnimSequence, nullptr, Binding, true))
	{
		LinkedAnimScripting::DiscardLinkedAnimSequence(Binding, AnimSequence);
		AnimSequence = nullptr;
	}
	if (!AnimSequence)
	{
		Transaction.Cancel();
	}
	return AnimSequence;
}

UPoseAsset* UControlRigSequencerEditorLibrary::BakePoseAsset(const FMovieSceneBindingProxy& Binding, FFrameNumber Frame, const FString& PackagePath, const FString& AssetName,
	EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("BakePoseAsset");
	ULevelSequence* LevelSequence = Cast<ULevelSequence>(Binding.Sequence);
	const TSharedPtr<ISequencer> Sequencer = SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, FunctionName);
	if (!Sequencer || !Scripting::CheckMovieScene(LevelSequence, false, FunctionName))
	{
		return nullptr;
	}
	if (!LevelSequence->GetMovieScene()->FindBinding(Binding.BindingID))
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The binding does not belong to the level sequence"), FunctionName));
		return nullptr;
	}
	USkeletalMeshComponent* SkeletalMeshComponent = UE::Sequencer::FCommonAnimationTrackEditor::AcquireSkeletalMeshFromObjectGuid(Binding.BindingID, Sequencer);
	AActor* Actor = SkeletalMeshComponent ? SkeletalMeshComponent->GetOwner() : nullptr;
	if (!Actor)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The binding has no skeletal mesh component to bake a pose from"), FunctionName));
		return nullptr;
	}
	FClassViewerModule& ClassViewerModule = FModuleManager::LoadModuleChecked<FClassViewerModule>("ClassViewer");
	const TSharedPtr<IClassViewerFilter>& GlobalClassFilter = ClassViewerModule.GetGlobalClassViewerFilter();
	if (GlobalClassFilter.IsValid() && !GlobalClassFilter->IsClassAllowed(FClassViewerInitializationOptions(), UPoseAsset::StaticClass(), ClassViewerModule.CreateFilterFuncs()))
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Pose Assets can't be created in this editor"), FunctionName));
		return nullptr;
	}
	LinkedAnimScripting::FNewAnimAsset New;
	if (!LinkedAnimScripting::ResolveNewAnimAsset(Sequencer, Binding.BindingID, PackagePath, AssetName, TEXT("_PoseAsset"), true, New, FunctionName))
	{
		return nullptr;
	}

	UPoseAsset* PoseAsset = Cast<UPoseAsset>(IAssetTools::Get().CreateAsset(New.AssetName, New.PackagePath, UPoseAsset::StaticClass(), nullptr));
	if (!PoseAsset)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Failed to create Pose Asset '%s'"), FunctionName, *(New.PackagePath / New.AssetName)));
		return nullptr;
	}
	PoseAsset->SetSkeleton(New.Skeleton);
	if (New.SkeletalMesh)
	{
		PoseAsset->SetPreviewMesh(New.SkeletalMesh);
	}
	// Adds the pose of the binding's skeletal mesh found at the frame.
	const FFrameNumber Tick = SequencerLibraryDetail::ToTickFrame(*LevelSequence->GetMovieScene(), Frame, TimeUnit);
	const TArray<FFrameNumber> Ticks = { Tick };
	const float DeltaTime = GetSampleDeltaTime(LevelSequence->GetMovieScene());
	const FGuid BindingID = Binding.BindingID;
	const TWeakObjectPtr<AActor> CurrentActor = Actor;
	MovieSceneToolHelpers::RunSequencerTask(Sequencer.Get(), Actor->GetWorld(), Ticks, [&Sequencer, BindingID, PoseAsset, DeltaTime](int32)
	{
		if (USkeletalMeshComponent* SampledComponent = UE::Sequencer::FCommonAnimationTrackEditor::AcquireSkeletalMeshFromObjectGuid(BindingID, Sequencer))
		{
			FSkelMeshRecorderState RecorderState;
			RecorderState.Init(SampledComponent);
			UpdateSkeletalMeshes(SampledComponent->GetOwner(), DeltaTime);
			PoseAsset->AddPoseWithUniqueName(SampledComponent);
			RecorderState.FinishRecording();
		}
	});
	RestoreCurrentTime(Sequencer.Get(), CurrentActor.Get(), Ticks);
	if (PoseAsset->GetNumPoses() != 1)
	{
		LinkedAnimScripting::DiscardNewAsset(PoseAsset);
		Scripting::RaiseError(FString::Printf(TEXT("%s: The binding has no skeletal mesh component at frame %d to bake a pose from"), FunctionName, Frame.Value));
		return nullptr;
	}
	PoseAsset->MarkPackageDirty();
	return PoseAsset;
}

void UControlRigSequencerEditorLibrary::AddAutoBake(const TArray<FMovieSceneBindingProxy>& InBindings)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("AddAutoBake");
	TSharedPtr<ISequencer> Sequencer = SequencerLibraryScripting::RequireSequencer(FunctionName);
	if (!Sequencer.IsValid())
	{
		return;
	}
	ULevelSequence* LevelSequence = Cast<ULevelSequence>(Sequencer->GetFocusedMovieSceneSequence());
	if (!Scripting::CheckMovieScene(LevelSequence, true, FunctionName) || !LinkedAnimScripting::CheckBindings(LevelSequence, InBindings, FunctionName))
	{
		return;
	}
	// Each fresh export options object reads the export CVars, which the class default object read only once.
	const TStrongObjectPtr<UAnimSeqExportOption> ExportOptions(NewObject<UAnimSeqExportOption>(GetTransientPackage()));
	TArray<TPair<int32, UAnimSequence*>> Created;
	if (!LinkedAnimScripting::PrepareAutoBake(Sequencer, LevelSequence, InBindings, ExportOptions.Get(), Created, FunctionName))
	{
		return;
	}
	FScopedTransaction Transaction(LOCTEXT("AddAutoBake_Transaction", "Add Auto Bake"), !GIsTransacting);
	if (!LinkedAnimScripting::LinkCreatedAnimSequences(LevelSequence, InBindings, ExportOptions.Get(), Created, FunctionName))
	{
		Transaction.Cancel();
		return;
	}
	TArray<FGuid> Guids;
	TArray<TArray<UMovieSceneTrack*>> TracksBefore;
	Guids.Reserve(InBindings.Num());
	TracksBefore.Reserve(InBindings.Num());
	for (const FMovieSceneBindingProxy& Binding : InBindings)
	{
		Guids.Add(Binding.BindingID);
		TracksBefore.Add(LinkedAnimScripting::GetBindingTracks(LevelSequence, Binding.BindingID));
	}
	UE::Sequencer::FCommonAnimationTrackEditor::ConfigureAutoBake(Sequencer, Guids);

	// Removes the tracks and created AnimSequence of a binding that got no linked track.
	TArray<FString> FailedIndices;
	for (int32 Index = 0; Index < Guids.Num(); ++Index)
	{
		const IMovieSceneLinkedAnimTrackProvider* Provider = UE::Sequencer::FCommonAnimationTrackEditor::FindProviderForBinding(Sequencer, Guids[Index]);
		if (!Provider || !Provider->GetLinkedAnimTrack(Sequencer, Guids[Index]))
		{
			LinkedAnimScripting::RemoveAddedTracks(LevelSequence, Guids[Index], TracksBefore[Index]);
			if (const TPair<int32, UAnimSequence*>* CreatedForBinding = Created.FindByPredicate([Index](const TPair<int32, UAnimSequence*>& Pair) { return Pair.Key == Index; }))
			{
				LinkedAnimScripting::DiscardLinkedAnimSequence(InBindings[Index], CreatedForBinding->Value);
			}
			FailedIndices.Add(FString::FromInt(Index));
		}
	}
	if (!FailedIndices.IsEmpty())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Auto bake could not be set up for the bindings at indices %s"), FunctionName, *FString::Join(FailedIndices, TEXT(", "))));
	}
}

void UControlRigSequencerEditorLibrary::AddAutoBakeWithAnimSequences(const TArray<FMovieSceneBindingProxy>& InBindings, const TArray<UAnimSequence*>& InAnimSequences)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("AddAutoBakeWithAnimSequences");
	TSharedPtr<ISequencer> Sequencer = SequencerLibraryScripting::RequireSequencer(FunctionName);
	if (!Sequencer.IsValid())
	{
		return;
	}
	ULevelSequence* LevelSequence = Cast<ULevelSequence>(Sequencer->GetFocusedMovieSceneSequence());
	if (!LevelSequence)
	{
		// Links are stored on a level sequence, and rejecting here stops the providers leaving an empty track behind.
		Scripting::RaiseError(FString::Printf(TEXT("%s: The sequence focused in Sequencer is not a level sequence"), FunctionName));
		return;
	}
	if (!Scripting::CheckAccess(LevelSequence, true, FunctionName, TEXT("The sequence focused in Sequencer is null")))
	{
		return;
	}
	if (InBindings.Num() != InAnimSequences.Num())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: There are %d anim sequences for %d bindings, which must match"), FunctionName, InAnimSequences.Num(), InBindings.Num()));
		return;
	}

	// Validate every binding before changing anything, so a raised error never leaves partial changes.
	TArray<FGuid> Guids;
	Guids.Reserve(InBindings.Num());
	for (int32 BindingIndex = 0; BindingIndex < InBindings.Num(); ++BindingIndex)
	{
		const FGuid& BindingID = InBindings[BindingIndex].BindingID;
		UAnimSequence* AnimSequence = InAnimSequences[BindingIndex];
		if (Guids.Contains(BindingID))
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: The binding at index %d is repeated"), FunctionName, BindingIndex));
			return;
		}
		if (InBindings[BindingIndex].Sequence != LevelSequence)
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: The binding at index %d does not belong to the sequence focused in Sequencer"), FunctionName, BindingIndex));
			return;
		}
		if (!Scripting::CheckAccess(AnimSequence, true, FunctionName, *FString::Printf(TEXT("The anim sequence at index %d is null"), BindingIndex)))
		{
			return;
		}
		if (!AnimSequence->GetSkeleton())
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Anim sequence '%s' at index %d has no skeleton"), FunctionName, *AnimSequence->GetName(), BindingIndex));
			return;
		}
		if (!UE::Sequencer::FCommonAnimationTrackEditor::AcquireSkeletalMeshFromObjectGuid(BindingID, Sequencer))
		{
			// Without a skeletal mesh component ConfigureAutoBake can't create the recorder, so the link would never be baked.
			Scripting::RaiseError(FString::Printf(TEXT("%s: The binding at index %d has no skeletal mesh component to auto bake"), FunctionName, BindingIndex));
			return;
		}
		const USkeleton* BindingSkeleton = UE::Sequencer::FCommonAnimationTrackEditor::AcquireSkeletonFromObjectGuid(BindingID, Sequencer);
		if (BindingSkeleton && !BindingSkeleton->IsCompatibleForEditor(AnimSequence->GetSkeleton()))
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Anim sequence '%s' at index %d is not compatible with the skeleton of its binding"), FunctionName, *AnimSequence->GetName(), BindingIndex));
			return;
		}
		if (!Scripting::CheckLinkReferences(LevelSequence, AnimSequence, FunctionName))
		{
			return;
		}
		if (IInterface_AssetUserData* AnimAssetUserData = Cast<IInterface_AssetUserData>(AnimSequence))
		{
			UAnimSequenceLevelSequenceLink* ExistingLink = AnimAssetUserData->GetAssetUserData<UAnimSequenceLevelSequenceLink>();
			const ULevelSequence* LinkedLevelSequence = ExistingLink ? ExistingLink->ResolveLevelSequence() : nullptr;
			if (LinkedLevelSequence && (LinkedLevelSequence != LevelSequence || ExistingLink->SkelTrackGuid != BindingID))
			{
				Scripting::RaiseError(FString::Printf(TEXT("%s: Anim sequence '%s' at index %d is already linked to another binding or level sequence ('%s')"), FunctionName, *AnimSequence->GetName(), BindingIndex, *LinkedLevelSequence->GetName()));
				return;
			}
		}
		if (InAnimSequences.IndexOfByKey(AnimSequence) != BindingIndex)
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Anim sequence '%s' at index %d is also used by an earlier binding"), FunctionName, *AnimSequence->GetName(), BindingIndex));
			return;
		}
		if (!UE::Sequencer::FCommonAnimationTrackEditor::GetLinkedAnimSequences(Sequencer, BindingID).IsEmpty())
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: The binding at index %d already has a linked anim sequence, remove it first with DeleteLinkedAnimTrack"), FunctionName, BindingIndex));
			return;
		}
		Guids.Add(BindingID);
	}
	// An empty anim sequence array makes ConfigureAutoBake prompt for them, which a scripted call must never do.
	if (Guids.IsEmpty())
	{
		return;
	}
	// The linked anim tracks auto bake creates make the level sequence reference every anim sequence.
	if (!Scripting::CheckAssetReferences(LevelSequence, TArray<const UObject*>(InAnimSequences), FunctionName))
	{
		return;
	}
	UE::Sequencer::FCommonAnimationTrackEditor::ConfigureAutoBake(Sequencer, Guids, InAnimSequences);

	for (int32 Index = 0; Index < Guids.Num(); ++Index)
	{
		UAnimSequence* ExpectedAnimSequence = InAnimSequences[Index];
		const bool bIsLinked = UE::Sequencer::FCommonAnimationTrackEditor::GetLinkedAnimSequences(Sequencer, Guids[Index]).ContainsByPredicate(
			[ExpectedAnimSequence](FLevelSequenceAnimSequenceLinkItem* Item)
			{
				return Item && Item->ResolveAnimSequence() == ExpectedAnimSequence;
			});
		if (!bIsLinked)
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Failed to link anim sequence '%s'"), FunctionName, *ExpectedAnimSequence->GetName()));
		}
	}
}

bool UControlRigSequencerEditorLibrary::IsolateLinkedAnimTrack(const FMovieSceneBindingProxy& InBinding, bool bIsolate)
{
	TSharedPtr<ISequencer> Sequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireSequencer(TEXT("IsolateLinkedAnimTrack"));
	if (!Sequencer.IsValid())
	{
		return false;
	}
	return UE::Sequencer::FCommonAnimationTrackEditor::IsolateLinkedAnimTrack(Sequencer, InBinding.BindingID, bIsolate);
}

bool UControlRigSequencerEditorLibrary::IsolateLinkedAnimTracksForAllBindings(bool bIsolate)
{
	TSharedPtr<ISequencer> Sequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireSequencer(TEXT("IsolateLinkedAnimTracksForAllBindings"));
	if (!Sequencer.IsValid())
	{
		return false;
	}
	UMovieSceneSequence* Sequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!Sequence)
	{
		return false;
	}
	const UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return false;
	}
	const TArray<FMovieSceneBinding>& Bindings = MovieScene->GetBindings();
	TArray<FGuid> Guids;
	Guids.SetNum(Bindings.Num());
	for (int32 Index = 0; Index < Bindings.Num(); ++Index)
	{
		Guids[Index] = Bindings[Index].GetObjectGuid();
	}
	return UE::Sequencer::FCommonAnimationTrackEditor::IsolateLinkedAnimTracks(Sequencer, Guids, bIsolate);
}

bool UControlRigSequencerEditorLibrary::BakeToControlRig(UWorld* World, ULevelSequence* LevelSequence, UClass* InClass, UAnimSeqExportOption* ExportOptions, bool bReduceKeys, float Tolerance,
	const FMovieSceneBindingProxy& Binding, bool bResetControls)
{
	if (!InClass)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("BakeToControlRig: The Control Rig class is null"));
		return false;
	}
	return BakeToControlRigFromReference(World, LevelSequence, FControlRigAssetStrongReference(InClass), ExportOptions, bReduceKeys, Tolerance, Binding, bResetControls);
}

bool UControlRigSequencerEditorLibrary::BakeToControlRigFromReference(UWorld* World, ULevelSequence* LevelSequence, const FControlRigAssetStrongReference& InRef, UAnimSeqExportOption* ExportOptions, bool bReduceKeys, float Tolerance,
	const FMovieSceneBindingProxy& Binding, bool bResetControls)
{
	using namespace UE::ControlRigEditor::Scripting;
	static const TCHAR* FunctionName = TEXT("BakeToControlRigFromReference");
	if (!CheckNotNull(World, FunctionName, TEXT("The world is null"))
		|| !CheckNotNull(ExportOptions, FunctionName, TEXT("The export options are null")))
	{
		return false;
	}
	if (!InRef.IsValid())
	{
		RaiseError(FString::Printf(TEXT("%s: The Control Rig reference is not a valid Control Rig class or asset"), FunctionName));
		return false;
	}
	UMovieScene* MovieScene = CheckMovieScene(LevelSequence, true, FunctionName);
	if (!MovieScene)
	{
		return false;
	}
	if (Binding.Sequence != LevelSequence)
	{
		RaiseError(FString::Printf(TEXT("%s: The binding does not belong to level sequence '%s'"), FunctionName, *LevelSequence->GetName()));
		return false;
	}
	if (!CheckAssetReference(LevelSequence, GetRigReferenceAsset(InRef), FunctionName))
	{
		return false;
	}
	//get level sequence if one exists...
	TWeakPtr<ISequencer> WeakSequencer = GetSequencerFromAsset();

	ALevelSequenceActor* OutActor = nullptr;
	FMovieSceneSequencePlaybackSettings Settings;
	FMovieSceneSequenceID Template = MovieSceneSequenceID::Root;
	if (const TSharedPtr<ISequencer> ParentSequencer = WeakSequencer.Pin())
	{
		Template = ParentSequencer->GetFocusedTemplateID();
	}
	FMovieSceneSequenceTransform RootToLocalTransform;
	IMovieScenePlayer* Player = nullptr;
	ULevelSequencePlayer* LevelPlayer = nullptr;
	UMovieScene* MovieSceneForSpawnableRestore = nullptr;
	if (WeakSequencer.IsValid())
	{
		Player = WeakSequencer.Pin().Get();
	}
	else
	{
		Player = LevelPlayer = ULevelSequencePlayer::CreateLevelSequencePlayer(World, LevelSequence, Settings, OutActor);
		MovieSceneForSpawnableRestore = MovieScene;
	}
	// Destroys the player actor after the transaction closes
	ON_SCOPE_EXIT
	{
		if (OutActor)
		{
			World->DestroyActor(OutActor);
		}
	};
	if (Player == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("BakeToControlRigFromReference: Failed to set up a player to evaluate the sequence"));
		return false;
	}
	bool bResult = false;
	const FScopedTransaction Transaction(LOCTEXT("BakeToControlRig_Transaction", "Bake To Control Rig"));
	// Stops the player before the transaction closes
	ON_SCOPE_EXIT
	{
		if (LevelPlayer)
		{
			LevelPlayer->Stop();
		}
	};
	{
		FAllSpawnableRestoreState SpawnableRestoreState(Player->GetSharedPlaybackState().ToSharedPtr(), MovieSceneForSpawnableRestore);

		if (LevelPlayer && SpawnableRestoreState.bWasChanged)
		{
			// Evaluate at the beginning of the subscene time to ensure that spawnables are created before export
			FFrameTime StartTime = FFrameRate::TransformTime(UE::MovieScene::DiscreteInclusiveLower(MovieScene->GetPlaybackRange()).Value, MovieScene->GetTickResolution(), MovieScene->GetDisplayRate());
			LevelPlayer->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(StartTime, EUpdatePositionMethod::Play));
		}
		TArrayView<TWeakObjectPtr<>>  Result = Player->FindBoundObjects(Binding.BindingID, static_cast<FMovieSceneSequenceIDRef>(Template));
		
		if (Result.Num() > 0 && Result[0].IsValid())
		{
			UObject* BoundObject = Result[0].Get();
			USkeleton* Skeleton = nullptr;
			USkeletalMeshComponent* SkeletalMeshComp = nullptr;
			AcquireSkeletonAndSkelMeshCompFromObject(BoundObject, &Skeleton, &SkeletalMeshComp);
			if (SkeletalMeshComp && SkeletalMeshComp->GetSkeletalMeshAsset() && SkeletalMeshComp->GetSkeletalMeshAsset()->GetSkeleton())
			{
				UAnimSequence* TempAnimSequence = NewObject<UAnimSequence>(GetTransientPackage(), NAME_None);
				TempAnimSequence->SetSkeleton(Skeleton);
				FAnimExportSequenceParameters AESP;
				AESP.Player = Player;
				AESP.RootToLocalTransform = RootToLocalTransform;
				AESP.MovieSceneSequence = LevelSequence;
				AESP.RootMovieSceneSequence = LevelSequence;
				AESP.bForceUseOfMovieScenePlaybackRange = false;
				bResult = MovieSceneToolHelpers::ExportToAnimSequence(TempAnimSequence, ExportOptions, AESP, SkeletalMeshComp);
				if (bResult == false)
				{
					TempAnimSequence->MarkAsGarbage();
					RaiseError(FString::Printf(TEXT("%s: Exporting the bound skeletal mesh animation failed"), FunctionName));
					return false;
				}

				MovieScene->Modify();

				// Existing tracks are removed only once the new rig is known to be usable.
				const TArray<UMovieSceneTrack*> ExistingTracks = MovieScene->FindTracks(UMovieSceneControlRigParameterTrack::StaticClass(), Binding.BindingID, NAME_None);

				UMovieSceneControlRigParameterTrack* Track = Cast<UMovieSceneControlRigParameterTrack>(MovieScene->AddTrack(UMovieSceneControlRigParameterTrack::StaticClass(), Binding.BindingID));
				if (Track)
				{
					Track->Modify();
					FString ObjectName = InRef.GetName();
					ObjectName.RemoveFromEnd(TEXT("_C"));
					UControlRig* ControlRig = InRef.CreateInstance(Track, FName(*ObjectName), RF_Transactional);
					if (!ControlRig)
					{
						TempAnimSequence->MarkAsGarbage();
						MovieScene->RemoveTrack(*Track);
						RaiseError(FString::Printf(TEXT("%s: Failed to create a Control Rig instance for '%s'"), FunctionName, *ObjectName));
						return false;
					}
					FName OldEventString = FName(FString(TEXT("Inverse")));

					if (InRef.GetBlueprintClass() != UFKControlRig::StaticClass() && !(ControlRig->SupportsEvent(FRigUnit_InverseExecution::EventName) || ControlRig->SupportsEvent(OldEventString)))
					{
						TempAnimSequence->MarkAsGarbage();
						MovieScene->RemoveTrack(*Track);
						RaiseError(FString::Printf(TEXT("%s: Baking requires a backwards solve event, which '%s' does not have"), FunctionName, *ObjectName));
						return false;
					}
					for (UMovieSceneTrack* Existing : ExistingTracks)
					{
						MovieScene->RemoveTrack(*Existing);
					}
					FControlRigEditMode* ControlRigEditMode = nullptr;
					if (WeakSequencer.IsValid())
					{
						ControlRigEditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
						if (!ControlRigEditMode)
						{
							GLevelEditorModeTools().ActivateMode(FControlRigEditMode::ModeName);
							ControlRigEditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));

						}
						else
						{
							/* mz todo we don't unbind  will test more
							UControlRig* OldControlRig = ControlRigEditMode->GetControlRig(false);
							if (OldControlRig)
							{
								WeakSequencer.Pin()->ObjectImplicitlyRemoved(OldControlRig);
							}
							*/
						}
					}

					ControlRig->Modify();
					ControlRig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());
					ControlRig->GetObjectBinding()->BindToObject(SkeletalMeshComp);
					ControlRig->GetDataSourceRegistry()->RegisterDataSource(UControlRig::OwnerComponent, ControlRig->GetObjectBinding()->GetBoundObject());
					// Skip Initialize() for the BPI branch — CreateInstance -> InstantiateObject already ran InitializeInstance.
					if (InRef.GetBlueprintClass())
					{
						ControlRig->Initialize();
					}
					ControlRig->RequestInit();
					ControlRig->SetBoneInitialTransformsFromSkeletalMeshComponent(SkeletalMeshComp, true);
					ControlRig->Evaluate_AnyThread();

					bool bSequencerOwnsControlRig = true;
					UMovieSceneSection* NewSection = Track->CreateControlRigSection(0, ControlRig, bSequencerOwnsControlRig);
					UMovieSceneControlRigParameterSection* ParamSection = Cast<UMovieSceneControlRigParameterSection>(NewSection);

					//mz todo need to have multiple rigs with same class
					Track->SetTrackName(FName(*ObjectName));
					Track->SetDisplayName(FText::FromString(ObjectName));

					EMovieSceneKeyInterpolation DefaultInterpolation = EMovieSceneKeyInterpolation::SmartAuto;
					if (WeakSequencer.IsValid())
					{
						WeakSequencer.Pin()->EmptySelection();
						WeakSequencer.Pin()->SelectSection(NewSection);
						WeakSequencer.Pin()->ThrobSectionSelection();
						WeakSequencer.Pin()->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
						DefaultInterpolation = WeakSequencer.Pin()->GetKeyInterpolation();
					}
					FFrameNumber StartFrame = MovieScene->GetPlaybackRange().GetLowerBoundValue();
					UMovieSceneControlRigParameterSection::FLoadAnimSequenceData Data;
					Data.bKeyReduce = bReduceKeys;
					Data.Tolerance = Tolerance;
					Data.bResetControls = bResetControls;
					Data.StartFrame = FFrameNumber(0);
					FControlRigParameterTrackEditor::LoadAnimSequenceIntoSection(ParamSection, TempAnimSequence, StartFrame, MovieScene, SkeletalMeshComp,
						Data, DefaultInterpolation, WeakSequencer.Pin());

					//Turn Off Any Skeletal Animation Tracks
					UMovieSceneSkeletalAnimationTrack* SkelTrack = Cast<UMovieSceneSkeletalAnimationTrack>(MovieScene->FindTrack(UMovieSceneSkeletalAnimationTrack::StaticClass(), Binding.BindingID, NAME_None));
					if (SkelTrack)
					{
						SkelTrack->Modify();

						MovieSceneHelpers::DisableTrack(SkelTrack);
					}
					//Finish Setup
					if (ControlRigEditMode)
					{
						ControlRigEditMode->AddControlRigObject(ControlRig, WeakSequencer.Pin());
					}

					TempAnimSequence->MarkAsGarbage();
					if (WeakSequencer.IsValid())
					{
						WeakSequencer.Pin()->ObjectImplicitlyAdded(ControlRig);
						WeakSequencer.Pin()->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
					}
					bResult = true;
				}
				else
				{
					RaiseError(FString::Printf(TEXT("%s: Failed to add a Control Rig track to the binding"), FunctionName));
				}
			}
			else
			{
				RaiseError(FString::Printf(TEXT("%s: The bound object has no skeletal mesh component with a skeleton"), FunctionName));
			}
		}
		else
		{
			RaiseError(FString::Printf(TEXT("%s: The binding has no bound object"), FunctionName));
		}
	}
	return bResult;
}

//deprecreated 5.6
bool UControlRigSequencerEditorLibrary::LoadAnimSequenceIntoControlRigSection(UMovieSceneSection* MovieSceneSection, UAnimSequence* AnimSequence, USkeletalMeshComponent* SkelMeshComp,
	FFrameNumber InStartFrame, EMovieSceneTimeUnit TimeUnit, bool bKeyReduce, float Tolerance, EMovieSceneKeyInterpolation Interpolation, bool bResetControls)
{
	return  UControlRigSequencerEditorLibrary::LoadAnimSequenceIntoControlRigSectionWithRange(MovieSceneSection, AnimSequence, SkelMeshComp, InStartFrame,
		false, FFrameNumber(0), FFrameNumber(0),
		TimeUnit, bKeyReduce, Tolerance, Interpolation, bResetControls, false);
}

bool UControlRigSequencerEditorLibrary::LoadAnimSequenceIntoControlRigSectionWithRange(UMovieSceneSection* MovieSceneSection, UAnimSequence* AnimSequence, USkeletalMeshComponent* SkelMeshComp,
	FFrameNumber InStartFrame, bool bUseCustomAnimRange, FFrameNumber AnimStartRange, FFrameNumber AnimEndRange,
	EMovieSceneTimeUnit TimeUnit,bool bKeyReduce, float Tolerance, EMovieSceneKeyInterpolation Interpolation, bool bResetControls, bool bOntoSelectedControls)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("LoadAnimSequenceIntoControlRigSectionWithRange");
	UMovieSceneControlRigParameterSection* Section = SequencerLibraryScripting::RequireControlRigSection(MovieSceneSection, true, FunctionName);
	if (!Section || !Scripting::CheckAccess(AnimSequence, false, FunctionName, TEXT("The animation sequence is null")))
	{
		return false;
	}
	UMovieScene* MovieScene = MovieSceneSection->GetTypedOuter<UMovieScene>();
	if (MovieScene == nullptr)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The section is not in a movie scene"), FunctionName));
		return false;
	}
	if (!SkelMeshComp)
	{
		// Resolve the skeletal mesh component bound to the binding that owns the section's track.
		TSharedPtr<ISequencer> Sequencer = SequencerLibraryScripting::RequireSequencer(FunctionName);
		if (!Sequencer.IsValid())
		{
			return false;
		}
		if (Section->GetTypedOuter<UMovieSceneSequence>() != Sequencer->GetFocusedMovieSceneSequence())
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Finding the skeletal mesh component requires the section's sequence to be focused in Sequencer; focus it or pass SkelMeshComp"), FunctionName));
			return false;
		}
		const UMovieSceneTrack* OwningTrack = Section->GetTypedOuter<UMovieSceneTrack>();
		FGuid BindingID;
		if (!OwningTrack || !MovieScene->FindTrackBinding(*OwningTrack, BindingID))
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: The section's track is not on a binding, so pass SkelMeshComp explicitly"), FunctionName));
			return false;
		}
		for (const TWeakObjectPtr<>& BoundObject : Sequencer->FindBoundObjects(BindingID, Sequencer->GetFocusedTemplateID()))
		{
			USkeleton* Skeleton = nullptr;
			AcquireSkeletonAndSkelMeshCompFromObject(BoundObject.Get(), &Skeleton, &SkelMeshComp);
			if (SkelMeshComp)
			{
				break;
			}
		}
		if (!SkelMeshComp)
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: The section's binding has no skeletal mesh component in the open Sequencer"), FunctionName));
			return false;
		}
	}
	if (bUseCustomAnimRange && AnimEndRange < AnimStartRange)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: AnimEndRange must not be before AnimStartRange"), FunctionName));
		return false;
	}
	{
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			InStartFrame = FFrameRate::TransformTime(FFrameTime(InStartFrame, 0), MovieScene->GetDisplayRate(),MovieScene->GetTickResolution()).RoundToFrame();
		}
		FFrameNumber StartFrame  = MovieScene->GetPlaybackRange().GetLowerBoundValue();
		UMovieSceneControlRigParameterSection::FLoadAnimSequenceData Data;
		Data.bKeyReduce = bKeyReduce;
		Data.Tolerance = Tolerance;
		Data.bResetControls = bResetControls;
		Data.StartFrame = InStartFrame;
		Data.bOntoSelectedControls = bOntoSelectedControls;
		if (bUseCustomAnimRange)
		{
			TRange<FFrameNumber> Range{ 0 };
			Range.SetLowerBoundValue(AnimStartRange);
			Range.SetUpperBoundValue(AnimEndRange);
			Data.AnimFrameRange = Range;
		}
		if (!FControlRigParameterTrackEditor::LoadAnimSequenceIntoSection(Section, AnimSequence, StartFrame, MovieScene, SkelMeshComp, Data, Interpolation))
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Loading the animation sequence into the section failed"), FunctionName));
			return false;
		}
		return true;
	}
}

/** Resolves the sequence for the batch control functions; raises and returns false when the inputs cannot be evaluated. */
static bool ResolveBatchControlInputs(ULevelSequence*& InOutLevelSequence, TSharedPtr<ISequencer>& InOutSequencer, UControlRig* ControlRig,
	const TArray<FName>& ControlNames, int32 NumFrames, const TCHAR* FunctionName)
{
	using namespace UE::ControlRigEditor::Scripting;
	if (!InOutLevelSequence)
	{
		if (InOutSequencer.IsValid())
		{
			InOutLevelSequence = Cast<ULevelSequence>(InOutSequencer->GetFocusedMovieSceneSequence());
		}
		if (!InOutLevelSequence)
		{
			RaiseError(FString::Printf(TEXT("%s: No level sequence was given and none is open in Sequencer"), FunctionName));
			return false;
		}
	}
	else if (InOutSequencer.IsValid() && InOutLevelSequence != InOutSequencer->GetFocusedMovieSceneSequence())
	{
		InOutSequencer.Reset();
	}
	if (!CheckMovieScene(InOutLevelSequence, false, FunctionName) || !CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null")))
	{
		return false;
	}
	if (!ControlRig->GetWorld() || !ControlRig->GetHierarchy())
	{
		RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' is not bound to a world"), FunctionName, *ControlRig->GetName()));
		return false;
	}
	if (NumFrames <= 0)
	{
		RaiseError(FString::Printf(TEXT("%s: Frames is empty"), FunctionName));
		return false;
	}
	TArray<FString> MissingNames;
	for (const FName& ControlName : ControlNames)
	{
		if (!ControlRig->FindControl(ControlName))
		{
			MissingNames.Add(ControlName.ToString());
		}
	}
	if (MissingNames.Num() > 0)
	{
		RaiseError(FString::Printf(TEXT("%s: Controls do not exist on Control Rig '%s': %s"), FunctionName, *ControlRig->GetName(), *FString::Join(MissingNames, TEXT(", "))));
		return false;
	}
	return true;
}

static bool SetUpArrayOfControlRigValues(UControlRig* ControlRig, const TArray<FName>& ControlNames, int32 NumFrames, TArray<FArrayOfRigControlValues>& OutValues)
{
	if (ControlRig && NumFrames > 0)
	{
		for (const FName& ControlName : ControlNames)
		{
			if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
			{
				FArrayOfRigControlValues ControlValues;
				ControlValues.ControlName = ControlName;
				ControlValues.CachedElement = Element;
				ControlValues.Values.SetNum(NumFrames);
				OutValues.Add(ControlValues);
			}
		}
		return true;
	}
	return false;
}

/** Finds each control's element again in the rig's current hierarchy, which a construction rebuilds. */
template<typename ControlArrayType>
static void RefindCachedElements(UControlRig* ControlRig, TArray<ControlArrayType>& Values)
{
	for (ControlArrayType& Value : Values)
	{
		Value.CachedElement = ControlRig->FindControl(Value.ControlName);
	}
}

/** Clears each control's element pointer before the values are returned, as a later construction can free it. */
template<typename ControlArrayType>
static void ClearCachedElements(TArray<ControlArrayType>& Values)
{
	for (ControlArrayType& Value : Values)
	{
		Value.CachedElement = nullptr;
	}
}

static void StoreControlRigValues(UControlRig* ControlRig, int32 CurrentFrame, TArray<FArrayOfRigControlValues>& Values)
{
	if (ControlRig)
	{
		RefindCachedElements(ControlRig, Values);
		for (FArrayOfRigControlValues& Value : Values)
		{
			if (Value.CachedElement && CurrentFrame >= 0 && CurrentFrame < Value.Values.Num())
			{
				FRigControlValue RigValue = ControlRig->GetControlValue(Value.CachedElement, ERigControlValueType::Current);
				Value.Values[CurrentFrame] = RigValue;
			}
		}
	}
}

static bool LocalGetControlRigControlArrayOfValues(IMovieScenePlayer* Player, UMovieSceneSequence* MovieSceneSequence, FMovieSceneSequenceIDRef Template, FMovieSceneSequenceTransform& RootToLocalTransform,
	UControlRig* ControlRig, const TArray<FName>& ControlNames, EMovieSceneTimeUnit TimeUnit,
	const TArray<FFrameNumber>& InFrames, TArray<FArrayOfRigControlValues>& OutValues)

{
	if (Player == nullptr || MovieSceneSequence == nullptr || ControlRig == nullptr)
	{
		return false;
	}
	
	if (UMovieScene* MovieScene = MovieSceneSequence->GetMovieScene())
	{

		FFrameRate TickResolution = MovieScene->GetTickResolution();
		RunPendingConstruction(ControlRig);
		for (int32 Index = 0; Index < InFrames.Num(); ++Index)
		{
			const FFrameNumber& FrameNumber = InFrames[Index];
			FFrameTime GlobalTime(FrameNumber);
			if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
			{
				GlobalTime = FFrameRate::TransformTime(GlobalTime, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution());
			}
			GlobalTime = RootToLocalTransform.Inverse().TryTransformTime(GlobalTime).Get(GlobalTime);
			FMovieSceneContext Context = FMovieSceneContext(FMovieSceneEvaluationRange(GlobalTime, TickResolution), Player->GetPlaybackStatus()).SetHasJumped(true);

			Player->GetEvaluationTemplate().EvaluateSynchronousBlocking(Context);
			ControlRig->Evaluate_AnyThread();
			StoreControlRigValues(ControlRig, Index, OutValues);
		}
	}
	else
	{
		return false;
	}
	return true;
}
TArray<FArrayOfRigControlValues> UControlRigSequencerEditorLibrary::GetControlValues(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames,
	const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	TArray<FArrayOfRigControlValues> ControlValues;

	TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() ? GetSequencerFromAsset() : nullptr;
	if (!ResolveBatchControlInputs(LevelSequence, Sequencer, ControlRig, ControlNames, Frames.Num(), TEXT("GetControlValues")))
	{
		return ControlValues;
	}

	UWorld* World = ControlRig->GetWorld();

	UMovieScene* MovieScene = LevelSequence->GetMovieScene();

	ALevelSequenceActor* OutActor = nullptr;
	FMovieSceneSequencePlaybackSettings Settings;
	FMovieSceneSequenceID Template = MovieSceneSequenceID::Root;
	if (Sequencer.IsValid())
	{
		Template = Sequencer->GetFocusedTemplateID();
	}
	FMovieSceneSequenceTransform RootToLocalTransform;
	IMovieScenePlayer* Player = nullptr;
	ULevelSequencePlayer* LevelPlayer = nullptr;
	UMovieScene* MovieSceneForSpawnableRestore = nullptr;
	if (Sequencer.IsValid())
	{
		Player = Sequencer.Get();
		Template = Sequencer->GetFocusedTemplateID();
		RootToLocalTransform = Sequencer->GetFocusedMovieSceneSequenceTransformUnwarped();
	}
	else
	{
		Player = LevelPlayer = ULevelSequencePlayer::CreateLevelSequencePlayer(World, LevelSequence, Settings, OutActor);
	}
	if (Player == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("GetControlValues: Failed to set up a player to evaluate the sequence"));
		return ControlValues;
	}

	if (SetUpArrayOfControlRigValues(ControlRig, ControlNames,Frames.Num(), ControlValues) == false)
	{
		return ControlValues;
	}

	bool bJustGetCurrent = false; // if we are at current sequencer time and just getting one frame don't evaluate
	if (Frames.Num() == 1 && Sequencer.IsValid())
	{
		FFrameTime GlobalTime(Frames[0]);
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			GlobalTime = FFrameRate::TransformTime(GlobalTime, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution());
		}
		GlobalTime = RootToLocalTransform.Inverse().TryTransformTime(GlobalTime).Get(GlobalTime);
		if (Sequencer->GetLocalTime().Time == GlobalTime.GetFrame())
		{
			bJustGetCurrent = true;
		}
	}
	if (bJustGetCurrent)
	{
		constexpr int32 StartIndex = 0;
		StoreControlRigValues(ControlRig, StartIndex, ControlValues);
	}
	else
	{
		LocalGetControlRigControlArrayOfValues(Player, LevelSequence, Template, RootToLocalTransform,
			ControlRig, ControlNames, TimeUnit, Frames, ControlValues);
	}

	if (LevelPlayer)
	{
		LevelPlayer->Stop();
	}
	if (OutActor)
	{
		World->DestroyActor(OutActor);
	}
	if (Sequencer.IsValid())
	{
		Sequencer->ForceEvaluate();
	}
	ClearCachedElements(ControlValues);
	return ControlValues;
}


static bool SetUpArrayOfControlRigTransforms(UControlRig* ControlRig, const TArray<FName>& ControlNames, int32 NumFrames, TArray<FArrayOfRigControlTransforms>& OutValues)
{
	if (ControlRig && NumFrames > 0)
	{
		for (const FName& ControlName : ControlNames)
		{
			if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
			{
				FArrayOfRigControlTransforms ControlValues;
				ControlValues.ControlName = ControlName;
				ControlValues.CachedElement = Element;
				ControlValues.Transforms.SetNum(NumFrames);
				OutValues.Add(ControlValues);
			}
		}
		return true;
	}
	return false;
}

static void StoreControlRigTransforms(UControlRig* ControlRig, int32 CurrentFrame, EControlRigTransformSpace Space, TArray<FArrayOfRigControlTransforms>& Values)
{
	constexpr bool bInitial = false;
	if (ControlRig && ControlRig->GetHierarchy())
	{
		RefindCachedElements(ControlRig, Values);
		for (FArrayOfRigControlTransforms& Value : Values)
		{
			if (Value.CachedElement && CurrentFrame >= 0 && CurrentFrame < Value.Transforms.Num())
			{
				if (Space == EControlRigTransformSpace::Local)
				{
					if (ControlRig->IsAdditive())
					{
						const FControlSettingsTopology& CachedElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Value.CachedElement);
						FTransform Transform = ControlRig->GetControlValue(Value.CachedElement, ERigControlValueType::Current).GetAsTransform(CachedElementSettings.ControlType, CachedElementSettings.PrimaryAxis);
						Value.Transforms[CurrentFrame] = Transform;
					}
					else
					{
						FTransform Transform  = ControlRig->GetHierarchy()->GetLocalTransformByIndex(Value.CachedElement->GetIndex(), bInitial);
						Value.Transforms[CurrentFrame] = Transform;
					}
				} 
				else //global
				{
					FTransform Transform = ControlRig->GetHierarchy()->GetGlobalTransformByIndex(Value.CachedElement->GetIndex(), bInitial);
					Value.Transforms[CurrentFrame] = Transform;

				}
			}
		}
	}
}

static bool LocalGetControlRigControlTransformOfValues(IMovieScenePlayer* Player, UMovieSceneSequence* MovieSceneSequence, FMovieSceneSequenceIDRef Template, FMovieSceneSequenceTransform& RootToLocalTransform,
	UControlRig* ControlRig, const TArray<FName>& ControlNames, EControlRigTransformSpace Space, EMovieSceneTimeUnit TimeUnit,
	const TArray<FFrameNumber>& InFrames, TArray<FArrayOfRigControlTransforms>& OutValues)

{
	if (Player == nullptr || MovieSceneSequence == nullptr || ControlRig == nullptr)
	{
		return false;
	}
	FAllSpawnableRestoreState SpawnableRestoreState(Player->GetSharedPlaybackState().ToSharedPtr());
	UWorld* World = ControlRig->GetWorld();

	if (UMovieScene* MovieScene = MovieSceneSequence->GetMovieScene())
	{

		FFrameRate TickResolution = MovieScene->GetTickResolution();
		RunPendingConstruction(ControlRig);
		for (int32 Index = 0; Index < InFrames.Num(); ++Index)
		{
			const FFrameNumber& FrameNumber = InFrames[Index];
			FFrameTime GlobalTime(FrameNumber);
			if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
			{
				GlobalTime = FFrameRate::TransformTime(GlobalTime, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution());
			}
			GlobalTime = RootToLocalTransform.Inverse().TryTransformTime(GlobalTime).Get(GlobalTime);
			FMovieSceneContext Context = FMovieSceneContext(FMovieSceneEvaluationRange(GlobalTime, TickResolution), Player->GetPlaybackStatus()).SetHasJumped(true);

			Player->GetEvaluationTemplate().EvaluateSynchronousBlocking(Context);
			const FConstraintsManagerController& Controller = FConstraintsManagerController::Get(World);
			Controller.EvaluateAllConstraints();
			ControlRig->Evaluate_AnyThread();
			StoreControlRigTransforms(ControlRig, Index, Space, OutValues);
		}
	}
	else
	{
		return false;
	}
	return true;
}

TArray<FArrayOfRigControlTransforms> UControlRigSequencerEditorLibrary::BatchGetControlTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames, const TArray<FFrameNumber>& Frames,
	EControlRigTransformSpace Space, EMovieSceneTimeUnit TimeUnit)
{
	TArray<FArrayOfRigControlTransforms> ControlValues;

	TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() ? GetSequencerFromAsset() : nullptr;
	if (!ResolveBatchControlInputs(LevelSequence, Sequencer, ControlRig, ControlNames, Frames.Num(), TEXT("BatchGetControlTransforms")))
	{
		return ControlValues;
	}

	UWorld* World = ControlRig->GetWorld();

	UMovieScene* MovieScene = LevelSequence->GetMovieScene();

	ALevelSequenceActor* OutActor = nullptr;
	FMovieSceneSequencePlaybackSettings Settings;
	FMovieSceneSequenceID Template = MovieSceneSequenceID::Root;
	if (Sequencer.IsValid())
	{
		Template = Sequencer->GetFocusedTemplateID();
	}
	FMovieSceneSequenceTransform RootToLocalTransform;
	IMovieScenePlayer* Player = nullptr;
	ULevelSequencePlayer* LevelPlayer = nullptr;
	UMovieScene* MovieSceneForSpawnableRestore = nullptr;
	if (Sequencer.IsValid())
	{
		Player = Sequencer.Get();
		Template = Sequencer->GetFocusedTemplateID();
		RootToLocalTransform = Sequencer->GetFocusedMovieSceneSequenceTransformUnwarped();
	}
	else
	{
		Player = LevelPlayer = ULevelSequencePlayer::CreateLevelSequencePlayer(World, LevelSequence, Settings, OutActor);
	}
	if (Player == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("BatchGetControlTransforms: Failed to set up a player to evaluate the sequence"));
		return ControlValues;
	}

	if (SetUpArrayOfControlRigTransforms(ControlRig, ControlNames, Frames.Num(), ControlValues) == false)
	{
		return ControlValues;
	}

	bool bJustGetCurrent = false; // if we are at current sequencer time and just getting one frame don't evaluate
	if (Frames.Num() == 1 && Sequencer.IsValid())
	{
		FFrameTime GlobalTime(Frames[0]);
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			GlobalTime = FFrameRate::TransformTime(GlobalTime, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution());
		}
		GlobalTime = RootToLocalTransform.Inverse().TryTransformTime(GlobalTime).Get(GlobalTime);
		if (Sequencer->GetLocalTime().Time == GlobalTime.GetFrame())
		{
			bJustGetCurrent = true;
		}
	}
	if (bJustGetCurrent)
	{
		constexpr int32 StartIndex = 0;
		StoreControlRigTransforms(ControlRig, StartIndex, Space, ControlValues);
	}
	else
	{
		LocalGetControlRigControlTransformOfValues(Player, LevelSequence, Template, RootToLocalTransform,
			ControlRig, ControlNames, Space, TimeUnit, Frames, ControlValues);
	}

	if (LevelPlayer)
	{
		LevelPlayer->Stop();
	}
	if (OutActor)
	{
		World->DestroyActor(OutActor);
	}
	if (Sequencer.IsValid())
	{
		Sequencer->ForceEvaluate();
	}
	ClearCachedElements(ControlValues);
	return ControlValues;
}

bool UControlRigSequencerEditorLibrary::BatchSetControlTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FArrayOfRigControlTransforms>& InControls, const TArray<FFrameNumber>& Frames,
	EControlRigTransformSpace Space, UMovieSceneControlRigParameterSection* OptionalSectionToSet, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor::Scripting;
	static const TCHAR* FunctionName = TEXT("BatchSetControlTransforms");
	TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() ? GetSequencerFromAsset() : nullptr;
	TArray<FName> ControlNames;
	for (const FArrayOfRigControlTransforms& ArrayOfCRTransforms : InControls)
	{
		if (ArrayOfCRTransforms.Transforms.Num() != Frames.Num())
		{
			RaiseError(FString::Printf(TEXT("%s: Control '%s' has %d transforms but %d frames were given"), FunctionName,
				*ArrayOfCRTransforms.ControlName.ToString(), ArrayOfCRTransforms.Transforms.Num(), Frames.Num()));
			return false;
		}
		ControlNames.Add(ArrayOfCRTransforms.ControlName);
	}
	if (!ResolveBatchControlInputs(LevelSequence, Sequencer, ControlRig, ControlNames, Frames.Num(), FunctionName))
	{
		return false;
	}
	if (!Sequencer.IsValid())
	{
		RaiseError(FString::Printf(TEXT("%s: Keying requires level sequence '%s' to be open and focused in Sequencer"), FunctionName, *LevelSequence->GetName()));
		return false;
	}
	if (!CheckMovieScene(LevelSequence, true, FunctionName))
	{
		return false;
	}

	UWorld* World = ControlRig->GetWorld();

	ALevelSequenceActor* OutActor = nullptr;
	FMovieSceneSequencePlaybackSettings Settings;
	FMovieSceneSequenceID Template = MovieSceneSequenceID::Root;
	if (Sequencer.IsValid())
	{
		Template = Sequencer->GetFocusedTemplateID();
	}
	FMovieSceneSequenceTransform RootToLocalTransform;
	IMovieScenePlayer* Player = nullptr;
	ULevelSequencePlayer* LevelPlayer = nullptr;
	UMovieScene* MovieSceneForSpawnableRestore = nullptr;
	if (Sequencer.IsValid())
	{
		Player = Sequencer.Get();
		Template = Sequencer->GetFocusedTemplateID();
		RootToLocalTransform = Sequencer->GetFocusedMovieSceneSequenceTransformUnwarped();
	}
	else
	{
		Player = LevelPlayer = ULevelSequencePlayer::CreateLevelSequencePlayer(World, LevelSequence, Settings, OutActor);
	}
	if (Player == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("BatchSetControlTransforms: Failed to set up a player to evaluate the sequence"));
		return false;
	}

	//remove controls that don't have transforms set up or have wrong name/type
	TArray<FArrayOfRigControlTransforms> Controls = InControls;
	for (int32 ControlIndex = Controls.Num() - 1; ControlIndex >= 0; --ControlIndex)
	{
		FArrayOfRigControlTransforms& ArrayOfCRTransforms = Controls[ControlIndex];
		if (ArrayOfCRTransforms.Transforms.Num() != Frames.Num())
		{
			Controls.RemoveAt(ControlIndex);
			continue;
		}
		ArrayOfCRTransforms.CachedElement = ControlRig->FindControl(ArrayOfCRTransforms.ControlName);
		if(ArrayOfCRTransforms.CachedElement == nullptr)
		{
			Controls.RemoveAt(ControlIndex);
			continue;
		}
	}
	UMovieSceneControlRigParameterTrack* Track = OptionalSectionToSet ? OptionalSectionToSet->GetTypedOuter<UMovieSceneControlRigParameterTrack>()
		: nullptr;
	TMap<FName, TWeakObjectPtr<UMovieSceneSection>> Empty;
	//if Track,Section null is fine, will just do nothing, otherwise if set it will make sure we set the keys on that section
	FControlRigParameterTrackSectionToKeyRestore Restore(Track, OptionalSectionToSet, Empty);
	FScopedLegacyEvaluationTrack RetoreEval(Track);
	FRigControlModifiedContext CRContext;
	CRContext.SetKey = EControlRigSetKey::Always;
	constexpr ERigTransformType::Type TransformType = ERigTransformType::CurrentGlobal;
	FScopedTransaction AddControlRigTrackTransaction(LOCTEXT("BatchSetControlRigTransforms", "Batch Set Control Rig Transforms"));
	FScopedSlowTask Progress(Frames.Num(), LOCTEXT("BatchSetControlTransforms_SlowTask", "Batch Set Control Rig Transforms..."));
	Progress.MakeDialog(true);


	UMovieScene* MovieScene = LevelSequence->GetMovieScene();
	FFrameRate TickResolution = MovieScene->GetTickResolution();
	// Runs a requested construction before any evaluation can run it, finding the controls again when it ran.
	const auto RunPendingConstructionAndRefind = [ControlRig, &Controls]()
	{
		if (ControlRig->IsConstructionRequired() && RunPendingConstruction(ControlRig))
		{
			RefindCachedElements(ControlRig, Controls);
		}
	};
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		Progress.EnterProgressFrame(1);
		const FFrameNumber& FrameNumber = Frames[Index];
		FFrameTime GlobalTime(FrameNumber);
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			GlobalTime = FFrameRate::TransformTime(GlobalTime, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution());
		}
		GlobalTime = RootToLocalTransform.Inverse().TryTransformTime(GlobalTime).Get(GlobalTime);
		FMovieSceneContext Context = FMovieSceneContext(FMovieSceneEvaluationRange(GlobalTime, TickResolution), Player->GetPlaybackStatus()).SetHasJumped(true);

		RunPendingConstructionAndRefind();
		Player->GetEvaluationTemplate().EvaluateSynchronousBlocking(Context);
		const FConstraintsManagerController& Controller = FConstraintsManagerController::Get(World);
		Controller.EvaluateAllConstraints();
		RunPendingConstructionAndRefind();
		ControlRig->Evaluate_AnyThread();
		CRContext.LocalTime = TickResolution.AsSeconds(GlobalTime);
		constexpr bool bFixEulerFlips = true;
		constexpr bool bNotify = true;
		constexpr bool bSetupUndo = false;
		for (FArrayOfRigControlTransforms& ArrayOfCRTransforms : Controls)
		{
			RunPendingConstructionAndRefind();
			FTransform Transform = ArrayOfCRTransforms.Transforms[Index];
			
			if (ArrayOfCRTransforms.CachedElement)
			{
				const FControlSettingsTopology& CachedElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(ArrayOfCRTransforms.CachedElement);
				if (Space == EControlRigTransformSpace::Global)
				{
					//todo create function that uses index or element directly

					FRigControlValue Value = ControlRig->GetControlValueFromGlobalTransform(ArrayOfCRTransforms.ControlName, Transform, TransformType);
					Transform = Value.GetAsTransform(CachedElementSettings.ControlType, CachedElementSettings.PrimaryAxis);
					FEulerTransform EulerTransform(Transform);
					UE::AIE::FSetTransformHelpers::SetControlTransform(EulerTransform, ControlRig, ArrayOfCRTransforms.CachedElement, CRContext);
				}
				else
				{
					FRigControlValue Value;
					Value.SetFromTransform(Transform, CachedElementSettings.ControlType, CachedElementSettings.PrimaryAxis);

					ControlRig->SetControlValue(ArrayOfCRTransforms.ControlName, Value, bNotify, CRContext, bSetupUndo, false /*bPrintPython not defined!*/, bFixEulerFlips);
				}
			}
		}
	}

	if (LevelPlayer)
	{
		LevelPlayer->Stop();
	}
	if (OutActor)
	{
		World->DestroyActor(OutActor);
	}
	if (Sequencer.IsValid())
	{
		Sequencer->ForceEvaluate();
	}

	return true;
}

static bool LocalGetControlRigControlValues(IMovieScenePlayer* Player, UMovieSceneSequence* MovieSceneSequence, FMovieSceneSequenceIDRef Template, FMovieSceneSequenceTransform& RootToLocalTransform,
	UControlRig* ControlRig, const FName& ControlName, EMovieSceneTimeUnit TimeUnit,
	const TArray<FFrameNumber>& InFrames, TArray<FRigControlValue>& OutValues)
{
	if (Player == nullptr || MovieSceneSequence == nullptr || ControlRig == nullptr)
	{
		return false;
	}
	if (ControlRig->FindControl(ControlName) == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("LocalGetControlRigControlValues: Can not find Control %s"), *(ControlName.ToString())));
		return false;
	}
	if (UMovieScene* MovieScene = MovieSceneSequence->GetMovieScene())
	{

		FFrameRate TickResolution = MovieScene->GetTickResolution();
		OutValues.SetNum(InFrames.Num());
		RunPendingConstruction(ControlRig);
		for (int32 Index = 0; Index < InFrames.Num(); ++Index)
		{
			const FFrameNumber& FrameNumber = InFrames[Index];
			FFrameTime GlobalTime(FrameNumber);
			if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
			{
				GlobalTime = FFrameRate::TransformTime(GlobalTime, MovieScene->GetDisplayRate(), MovieScene->GetTickResolution());
			}
			GlobalTime = RootToLocalTransform.Inverse().TryTransformTime(GlobalTime).Get(GlobalTime);
			FMovieSceneContext Context = FMovieSceneContext(FMovieSceneEvaluationRange(GlobalTime, TickResolution), Player->GetPlaybackStatus()).SetHasJumped(true);

			Player->GetEvaluationTemplate().EvaluateSynchronousBlocking(Context);
			ControlRig->Evaluate_AnyThread();
			OutValues[Index] = ControlRig->GetControlValue(ControlName);
		}
	}
	return true;
}

static bool GetControlRigValues(ISequencer* Sequencer, UControlRig* ControlRig, const FName& ControlName, EMovieSceneTimeUnit TimeUnit,
	const TArray<FFrameNumber>& Frames,  TArray<FRigControlValue>& OutValues)
{
	if (Sequencer->GetFocusedMovieSceneSequence())
	{
		FMovieSceneSequenceIDRef Template = Sequencer->GetFocusedTemplateID();
		FMovieSceneSequenceTransform RootToLocalTransform = Sequencer->GetFocusedMovieSceneSequenceTransformUnwarped();
		bool bGood = LocalGetControlRigControlValues(Sequencer, Sequencer->GetFocusedMovieSceneSequence(), Template, RootToLocalTransform,
			ControlRig, ControlName,TimeUnit, Frames, OutValues);
		Sequencer->RequestEvaluate();
		return bGood;
	}
	return false;
}

static bool GetControlRigValue(ISequencer* Sequencer, UControlRig* ControlRig, const FName& ControlName, EMovieSceneTimeUnit TimeUnit,
	const FFrameNumber Frame, FRigControlValue& OutValue)
{
	if (Sequencer->GetFocusedMovieSceneSequence())
	{
		TArray<FFrameNumber> Frames;
		Frames.Add(Frame);
		TArray<FRigControlValue> OutValues;
		FMovieSceneSequenceIDRef Template = Sequencer->GetFocusedTemplateID();
		FMovieSceneSequenceTransform RootToLocalTransform = Sequencer->GetFocusedMovieSceneSequenceTransformUnwarped();
		bool bVal = LocalGetControlRigControlValues(Sequencer, Sequencer->GetFocusedMovieSceneSequence(), Template, RootToLocalTransform,
			ControlRig, ControlName,TimeUnit, Frames, OutValues);
		Sequencer->RequestEvaluate();
		if (bVal)
		{
			OutValue = OutValues[0];
		}
		return bVal;
	}
	return false;
}

static bool GetControlRigValues(UWorld* World, ULevelSequence* LevelSequence, UControlRig* ControlRig, const FName& ControlName, EMovieSceneTimeUnit TimeUnit,
	const TArray<FFrameNumber>& Frames, TArray<FRigControlValue>& OutValues)
{
	if (LevelSequence)
	{
		ALevelSequenceActor* OutActor = nullptr;
		FMovieSceneSequencePlaybackSettings Settings;
		FMovieSceneSequenceIDRef Template = MovieSceneSequenceID::Root;
		FMovieSceneSequenceTransform RootToLocalTransform;
		ULevelSequencePlayer* Player = ULevelSequencePlayer::CreateLevelSequencePlayer(World, LevelSequence, Settings, OutActor);
		return LocalGetControlRigControlValues(Player, LevelSequence, Template, RootToLocalTransform,
			ControlRig, ControlName,TimeUnit, Frames, OutValues);

	}
	return false;
}

float UControlRigSequencerEditorLibrary::GetLocalControlRigFloat(ULevelSequence* LevelSequence,UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit)
{
	float Value = 0.0f;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigFloat"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigFloat")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Float && ElementSettings.ControlType != ERigControlType::ScaleFloat)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigFloat: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Value;
			}
		}
		FRigControlValue RigValue;
		if (GetControlRigValue(WeakSequencer.Pin().Get(), ControlRig, ControlName, TimeUnit, Frame, RigValue))
		{
			Value = RigValue.Get<float>();
		}
	}
	return Value;
}

TArray<float> UControlRigSequencerEditorLibrary::GetLocalControlRigFloats(ULevelSequence* LevelSequence,UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	TArray<float> Values;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigFloats"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigFloats")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Float && ElementSettings.ControlType != ERigControlType::ScaleFloat)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigFloats: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Values;
			}
		}

		TArray<FRigControlValue> RigValues;
		if (GetControlRigValues(WeakSequencer.Pin().Get(), ControlRig, ControlName,TimeUnit, Frames, RigValues))
		{
			Values.Reserve(RigValues.Num());
			for (const FRigControlValue& RigValue : RigValues)
			{
				float Value = RigValue.Get<float>();
				Values.Add(Value);
			}
		}
	}
	return Values;
}

namespace UE::Private
{
	FRigControlModifiedContext GetContext(FFrameNumber InFrame, const UMovieScene* InMovieScene, const EMovieSceneTimeUnit InTimeUnit, const bool bInSetKey)
	{
		FRigControlModifiedContext Context;
		Context.SetKey = bInSetKey ? EControlRigSetKey::Always : EControlRigSetKey::DoNotCare;
		Context.LocalTime = InMovieScene->GetTickResolution().AsSeconds(FFrameTime(UE::ControlRigEditor::SequencerLibraryDetail::ToTickFrame(*InMovieScene, InFrame, InTimeUnit)));
		return MoveTemp(Context);
	}
	
	struct FRigSetterContext
	{
	public:
		FRigSetterContext(UControlRig* InControlRig, const FName InControlName, const TCHAR* InFunctionName)
			: ControlRig(InControlRig)
			, ControlName(InControlName)
			, FunctionName(InFunctionName)
		{
			FlushPendingConstruction(InControlRig);
		}

		FRigControlElement* GetControl(const TFunctionRef<bool(const ERigControlType ControlType)>& InTypeFilter) const
		{
			FRigControlElement* Control = UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, FunctionName);
			if (!Control)
			{
				return nullptr;
			}

			const FControlSettingsTopology& ControlSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Control);
			if (!InTypeFilter(ControlSettings.ControlType))
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("%s: Control '%s' has the wrong type for this function"), FunctionName, *ControlName.ToString()));
				return nullptr;
			}

			return Control;
		}

		FRigControlElement* GetControl(const ERigControlType InControlType) const
		{
			return GetControl([InControlType](const ERigControlType ControlType)
			{
				return ControlType == InControlType;
			});
		}
		
	private:
		UControlRig* ControlRig = nullptr;
		FName ControlName = NAME_None;
		const TCHAR* FunctionName = nullptr;
	};

	/** True when InFrame, in InTimeUnit, is the focused Sequencer's current time. */
	bool IsCurrentTime(FFrameNumber InFrame, const UMovieScene* InMovieScene, EMovieSceneTimeUnit InTimeUnit)
	{
		const TSharedPtr<ISequencer> Sequencer = GetSequencerFromAsset();
		return Sequencer && InMovieScene
			&& UE::ControlRigEditor::SequencerLibraryDetail::ToTickFrame(*InMovieScene, InFrame, InTimeUnit) == Sequencer->GetLocalTime().Time.RoundToFrame();
	}

	/**
	 * Runs CheckRigKeepsValue for a typed set keyed at InFrame. The rig is evaluated in its current pose, so the check only runs
	 * when InFrame is the current time, and not during an interactive drag.
	 */
	template<typename T>
	bool CheckSet(UControlRig* ControlRig, FRigControlElement* Control, T InValue, const FVector* InSpecifiedEulerAngle,
		FFrameNumber InFrame, const UMovieScene* InMovieScene, EMovieSceneTimeUnit InTimeUnit, const TCHAR* FunctionName)
	{
		return bIsInteracting || !IsCurrentTime(InFrame, InMovieScene, InTimeUnit)
			|| UE::ControlRigEditor::SequencerLibraryDetail::CheckRigKeepsValue(ControlRig, Control, FRigControlValue::Make<T>(InValue), InSpecifiedEulerAngle, FunctionName);
	}
}

void UControlRigSequencerEditorLibrary::SetInteraction(bool bIsInteracting)
{
	UE::Private::bIsInteracting = bIsInteracting;
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigFloat(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName,
	FFrameNumber Frame, float Value, EMovieSceneTimeUnit TimeUnit, bool bSetKey)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigFloat"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigFloat"), TEXT("The Control Rig is null")) || !(!bSetKey || UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigFloat")).IsValid()))
	{
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigFloat"));
	FRigControlElement* Control = Setter.GetControl([](const ERigControlType ControlType)
	{
		return ControlType == ERigControlType::Float || ControlType == ERigControlType::ScaleFloat;
	});

	if (!Control)
	{
		return;
	}
	
	if (!UE::Private::CheckSet<float>(ControlRig, Control, Value, nullptr, Frame, MovieScene, TimeUnit, TEXT("SetLocalControlRigFloat")))
	{
		return;
	}

	const FRigControlModifiedContext Context = UE::Private::GetContext(Frame, MovieScene, TimeUnit, bSetKey);
	if (UE::Private::bIsInteracting)
	{
		FControlRigInteractionScope InteractionScope(ControlRig, Control->GetKey());
		ControlRig->SetControlValue<float>(ControlName, Value, true, Context);
		ControlRig->Evaluate_AnyThread();
	}
	else
	{
		ControlRig->SetControlValue<float>(ControlName, Value, true, Context);
	}
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigFloats(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, const TArray<float> Values,
	EMovieSceneTimeUnit TimeUnit)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigFloats"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigFloats"), TEXT("The Control Rig is null")) || !UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigFloats")).IsValid())
	{
		return;
	}
	if (Frames.Num() != Values.Num())
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetLocalControlRigFloats: %d frames and %d values were given; the counts must match"), Frames.Num(), Values.Num()));
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigFloats"));
	FRigControlElement* Control = Setter.GetControl([](const ERigControlType ControlType)
	{
		return ControlType == ERigControlType::Float || ControlType == ERigControlType::ScaleFloat;
	});

	if (!Control)
	{
		return;
	}

	if (!Frames.IsEmpty() && !UE::Private::CheckSet<float>(ControlRig, Control, Values[0], nullptr, Frames[0], MovieScene, TimeUnit, TEXT("SetLocalControlRigFloats")))
	{
		return;
	}

	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	
	FRigControlModifiedContext Context;
	Context.SetKey = EControlRigSetKey::Always;
	
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		FFrameNumber Frame = Frames[Index];
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			Frame = FFrameRate::TransformTime(FFrameTime(Frame, 0), DisplayRate, TickResolution).RoundToFrame();
		}
		float  Value = Values[Index];
		Context.LocalTime = TickResolution.AsSeconds(FFrameTime(Frame));
		ControlRig->SetControlValue<float>(ControlName, Value, true, Context);
	}
}


bool UControlRigSequencerEditorLibrary::GetLocalControlRigBool(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit)
{
	bool Value = false;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigBool"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigBool")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Bool)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigBool: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Value;
			}
		}
		FRigControlValue RigValue;
		if (GetControlRigValue(WeakSequencer.Pin().Get(), ControlRig, ControlName,TimeUnit, Frame, RigValue))
		{
			Value = RigValue.Get<bool>();
		}
	}
	return Value;
}

TArray<bool> UControlRigSequencerEditorLibrary::GetLocalControlRigBools(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	TArray<bool> Values;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigBools"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigBools")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Bool)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigBools: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Values;
			}
		}
		TArray<FRigControlValue> RigValues;
		if (GetControlRigValues(WeakSequencer.Pin().Get(), ControlRig, ControlName,TimeUnit, Frames, RigValues))
		{
			Values.Reserve(RigValues.Num());
			for (const FRigControlValue& RigValue : RigValues)
			{
				bool Value = RigValue.Get<bool>();
				Values.Add(Value);
			}
		}
	}
	return Values;
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigBool(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName,
	FFrameNumber Frame, bool Value, EMovieSceneTimeUnit TimeUnit, bool bSetKey)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigBool"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigBool"), TEXT("The Control Rig is null")) || !(!bSetKey || UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigBool")).IsValid()))
	{
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigBool"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Bool);
	if (!Control)
	{
		return;
	}

	if (!UE::Private::CheckSet<bool>(ControlRig, Control, Value, nullptr, Frame, MovieScene, TimeUnit, TEXT("SetLocalControlRigBool")))
	{
		return;
	}

	const FRigControlModifiedContext Context = UE::Private::GetContext(Frame, MovieScene, TimeUnit, bSetKey);
	
	if (UE::Private::bIsInteracting)
	{
		FControlRigInteractionScope InteractionScope(ControlRig, Control->GetKey());
		ControlRig->SetControlValue<bool>(ControlName, Value, true, Context);
		ControlRig->Evaluate_AnyThread();
	}
	else
	{
		ControlRig->SetControlValue<bool>(ControlName, Value, true, Context);
	}
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigBools(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
	const TArray<bool> Values, EMovieSceneTimeUnit TimeUnit)
{	
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigBools"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigBools"), TEXT("The Control Rig is null")) || !UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigBools")).IsValid())
	{
		return;
	}
	if (Frames.Num() != Values.Num())
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetLocalControlRigBools: %d frames and %d values were given; the counts must match"), Frames.Num(), Values.Num()));
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigBools"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Bool);
	if (!Control)
	{
		return;
	}

	if (!Frames.IsEmpty() && !UE::Private::CheckSet<bool>(ControlRig, Control, Values[0], nullptr, Frames[0], MovieScene, TimeUnit, TEXT("SetLocalControlRigBools")))
	{
		return;
	}

	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	
	FRigControlModifiedContext Context;
	Context.SetKey = EControlRigSetKey::Always;

	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		FFrameNumber Frame = Frames[Index];
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			Frame = FFrameRate::TransformTime(FFrameTime(Frame, 0), DisplayRate, TickResolution).RoundToFrame();
		}
		
		bool Value = Values[Index];
		Context.LocalTime = TickResolution.AsSeconds(FFrameTime(Frame));
		ControlRig->SetControlValue<bool>(ControlName, Value, true, Context);
	}
}

int32 UControlRigSequencerEditorLibrary::GetLocalControlRigInt(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit)
{
	int32 Value = 0;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigInt"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigInt")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Integer)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigInt: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Value;
			}
		}
		FRigControlValue RigValue;
		if (GetControlRigValue(WeakSequencer.Pin().Get(), ControlRig, ControlName,TimeUnit, Frame, RigValue))
		{
			Value = RigValue.Get<int32>();
		}
	}
	return Value;
}

TArray<int32> UControlRigSequencerEditorLibrary::GetLocalControlRigInts(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	TArray<int32> Values;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigInts"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigInts")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Integer)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigInts: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Values;
			}
		}
		TArray<FRigControlValue> RigValues;
		if (GetControlRigValues(WeakSequencer.Pin().Get(), ControlRig, ControlName, TimeUnit,Frames, RigValues))
		{
			Values.Reserve(RigValues.Num());
			for (const FRigControlValue& RigValue : RigValues)
			{
				int32 Value = RigValue.Get<int32>();
				Values.Add(Value);
			}
		}
	}
	return Values;
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigInt(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName,
	FFrameNumber Frame, int32 Value, EMovieSceneTimeUnit TimeUnit,bool bSetKey)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigInt"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigInt"), TEXT("The Control Rig is null")) || !(!bSetKey || UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigInt")).IsValid()))
	{
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigInt"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Integer);
	if (!Control)
	{
		return;
	}

	if (!UE::Private::CheckSet<int32>(ControlRig, Control, Value, nullptr, Frame, MovieScene, TimeUnit, TEXT("SetLocalControlRigInt")))
	{
		return;
	}

	const FRigControlModifiedContext Context = UE::Private::GetContext(Frame, MovieScene, TimeUnit, bSetKey);

	if (UE::Private::bIsInteracting)
	{
		FControlRigInteractionScope InteractionScope(ControlRig, Control->GetKey());
		ControlRig->SetControlValue<int32>(ControlName, Value, true, Context);
		ControlRig->Evaluate_AnyThread();
	}
	else
	{
		ControlRig->SetControlValue<int32>(ControlName, Value, true, Context);
	}
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigInts(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
	const TArray<int32> Values , EMovieSceneTimeUnit TimeUnit)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigInts"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigInts"), TEXT("The Control Rig is null")) || !UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigInts")).IsValid())
	{
		return;
	}
	if (Frames.Num() != Values.Num())
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetLocalControlRigInts: %d frames and %d values were given; the counts must match"), Frames.Num(), Values.Num()));
		return;
	}
	
	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigInts"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Integer);
	if (!Control)
	{
		return;
	}
	
	if (!Frames.IsEmpty() && !UE::Private::CheckSet<int32>(ControlRig, Control, Values[0], nullptr, Frames[0], MovieScene, TimeUnit, TEXT("SetLocalControlRigInts")))
	{
		return;
	}

	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	
	FRigControlModifiedContext Context;
	Context.SetKey = EControlRigSetKey::Always;
	
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		FFrameNumber Frame = Frames[Index];
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			Frame = FFrameRate::TransformTime(FFrameTime(Frame, 0), DisplayRate, TickResolution).RoundToFrame();
		}
		int32 Value = Values[Index];
		Context.LocalTime = TickResolution.AsSeconds(FFrameTime(Frame));
		ControlRig->SetControlValue<int32>(ControlName, Value, true, Context);
	}
}


FVector2D UControlRigSequencerEditorLibrary::GetLocalControlRigVector2D(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit)
{
	FVector2D Value = FVector2D::ZeroVector;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigVector2D"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigVector2D")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Vector2D)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigVector2D: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Value;
			}
		}
		FRigControlValue RigValue;
		if (GetControlRigValue(WeakSequencer.Pin().Get(), ControlRig, ControlName, TimeUnit, Frame, RigValue))
		{
			const FVector3f TempValue = RigValue.Get<FVector3f>(); 
			Value = FVector2D(TempValue.X, TempValue.Y);
		}
	}
	return Value;
}

TArray<FVector2D> UControlRigSequencerEditorLibrary::GetLocalControlRigVector2Ds(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	TArray<FVector2D> Values;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigVector2Ds"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigVector2Ds")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Vector2D)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigVector2Ds: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Values;
			}
		}
		TArray<FRigControlValue> RigValues;
		if (GetControlRigValues(WeakSequencer.Pin().Get(), ControlRig, ControlName, TimeUnit, Frames, RigValues))
		{
			Values.Reserve(RigValues.Num());
			for (const FRigControlValue& RigValue : RigValues)
			{
				const FVector3f TempValue = RigValue.Get<FVector3f>(); 
				Values.Add(FVector2D(TempValue.X, TempValue.Y));
			}
		}
	}
	return Values;

}

void UControlRigSequencerEditorLibrary::SetLocalControlRigVector2D(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName,
	FFrameNumber Frame, FVector2D Value, EMovieSceneTimeUnit TimeUnit,bool bSetKey)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigVector2D"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigVector2D"), TEXT("The Control Rig is null")) || !(!bSetKey || UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigVector2D")).IsValid()))
	{
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigVector2D"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Vector2D);
	if (!Control)
	{
		return;
	}

	if (!UE::Private::CheckSet<FVector3f>(ControlRig, Control, FVector3f(Value.X, Value.Y, 0.f), nullptr, Frame, MovieScene, TimeUnit, TEXT("SetLocalControlRigVector2D")))
	{
		return;
	}

	const FRigControlModifiedContext Context = UE::Private::GetContext(Frame, MovieScene, TimeUnit, bSetKey);
	if (UE::Private::bIsInteracting)
	{
		FControlRigInteractionScope InteractionScope(ControlRig, Control->GetKey());
		ControlRig->SetControlValue<FVector3f>(ControlName, FVector3f(Value.X, Value.Y, 0.f), true, Context);
		ControlRig->Evaluate_AnyThread();
	}
	else
	{
		ControlRig->SetControlValue<FVector3f>(ControlName, FVector3f(Value.X, Value.Y, 0.f), true, Context);
	}
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigVector2Ds(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, 
	const TArray<FVector2D> Values, EMovieSceneTimeUnit TimeUnit)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigVector2Ds"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigVector2Ds"), TEXT("The Control Rig is null")) || !UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigVector2Ds")).IsValid())
	{
		return;
	}
	if (Frames.Num() != Values.Num())
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetLocalControlRigVector2Ds: %d frames and %d values were given; the counts must match"), Frames.Num(), Values.Num()));
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigVector2Ds"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Vector2D);
	if (!Control)
	{
		return;
	}
	
	if (!Frames.IsEmpty() && !UE::Private::CheckSet<FVector3f>(ControlRig, Control, FVector3f(Values[0].X, Values[0].Y, 0.f), nullptr, Frames[0], MovieScene, TimeUnit, TEXT("SetLocalControlRigVector2Ds")))
	{
		return;
	}

	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	
	FRigControlModifiedContext Context;
	Context.SetKey = EControlRigSetKey::Always;
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		FFrameNumber Frame = Frames[Index];
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			Frame = FFrameRate::TransformTime(FFrameTime(Frame, 0), DisplayRate, TickResolution).RoundToFrame();
		}
		FVector2D Value = Values[Index];
		Context.LocalTime = TickResolution.AsSeconds(FFrameTime(Frame));
		ControlRig->SetControlValue<FVector3f>(ControlName, FVector3f(Value.X, Value.Y, 0.f), true, Context);
	}
}


FVector UControlRigSequencerEditorLibrary::GetLocalControlRigPosition(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit)
{
	FVector Value = FVector::ZeroVector;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigPosition"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigPosition")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Position)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigPosition: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Value;
			}
		}
		FRigControlValue RigValue;
		if (GetControlRigValue(WeakSequencer.Pin().Get(), ControlRig, ControlName, TimeUnit, Frame, RigValue))
		{
			Value = (FVector)RigValue.Get<FVector3f>();
		}
	}
	return Value;
}

TArray<FVector> UControlRigSequencerEditorLibrary::GetLocalControlRigPositions(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	TArray<FVector> Values;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigPositions"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigPositions")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Position)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigPositions: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Values;
			}
		}
		TArray<FRigControlValue> RigValues;
		if (GetControlRigValues(WeakSequencer.Pin().Get(), ControlRig, ControlName, TimeUnit, Frames, RigValues))
		{
			Values.Reserve(RigValues.Num());
			for (const FRigControlValue& RigValue : RigValues)
			{
				FVector Value = (FVector)RigValue.Get<FVector3f>();
				Values.Add(Value);
			}
		}
	}
	return Values;
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigPosition(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName,
	FFrameNumber Frame, FVector Value, EMovieSceneTimeUnit TimeUnit,bool bSetKey)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigPosition"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigPosition"), TEXT("The Control Rig is null")) || !(!bSetKey || UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigPosition")).IsValid()))
	{
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigPosition"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Position);
	if (!Control)
	{
		return;
	}
	
	if (!UE::Private::CheckSet<FVector3f>(ControlRig, Control, (FVector3f)Value, nullptr, Frame, MovieScene, TimeUnit, TEXT("SetLocalControlRigPosition")))
	{
		return;
	}

	const FRigControlModifiedContext Context = UE::Private::GetContext(Frame, MovieScene, TimeUnit, bSetKey);

	if (UE::Private::bIsInteracting)
	{
		FControlRigInteractionScope InteractionScope(ControlRig, Control->GetKey());
		ControlRig->SetControlValue<FVector3f>(ControlName, (FVector3f)Value, true, Context);
		ControlRig->Evaluate_AnyThread();
	}
	else
	{
		ControlRig->SetControlValue<FVector3f>(ControlName, (FVector3f)Value, true, Context);
	}
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigPositions(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, 
	const TArray<FVector> Values, EMovieSceneTimeUnit TimeUnit)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigPositions"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigPositions"), TEXT("The Control Rig is null")) || !UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigPositions")).IsValid())
	{
		return;
	}
	if (Frames.Num() != Values.Num())
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetLocalControlRigPositions: %d frames and %d values were given; the counts must match"), Frames.Num(), Values.Num()));
		return;
	}
	
	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigPositions"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Position);
	if (!Control)
	{
		return;
	}

	if (!Frames.IsEmpty() && !UE::Private::CheckSet<FVector3f>(ControlRig, Control, (FVector3f)Values[0], nullptr, Frames[0], MovieScene, TimeUnit, TEXT("SetLocalControlRigPositions")))
	{
		return;
	}

	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	
	FRigControlModifiedContext Context;
	Context.SetKey = EControlRigSetKey::Always;
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		FFrameNumber Frame = Frames[Index];
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			Frame = FFrameRate::TransformTime(FFrameTime(Frame, 0), DisplayRate, TickResolution).RoundToFrame();
		}
		FVector Value = Values[Index];
		Context.LocalTime = TickResolution.AsSeconds(FFrameTime(Frame));
		ControlRig->SetControlValue<FVector3f>(ControlName, (FVector3f)Value, true, Context);
	}
}


FRotator UControlRigSequencerEditorLibrary::GetLocalControlRigRotator(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit)
{
	FRotator Value = FRotator::ZeroRotator;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigRotator"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigRotator")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Rotator)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigRotator: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Value;
			}
		}
		FRigControlValue RigValue;
		if (GetControlRigValue(WeakSequencer.Pin().Get(), ControlRig, ControlName,TimeUnit, Frame, RigValue))
		{
			Value = FRotator::MakeFromEuler((FVector)RigValue.Get<FVector3f>());
		}
	}
	return Value;
}

TArray<FRotator> UControlRigSequencerEditorLibrary::GetLocalControlRigRotators(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	TArray<FRotator> Values;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigRotators"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigRotators")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Rotator)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigRotators: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Values;
			}
		}
		TArray<FRigControlValue> RigValues;
		if (GetControlRigValues(WeakSequencer.Pin().Get(), ControlRig, ControlName, TimeUnit, Frames, RigValues))
		{
			Values.Reserve(RigValues.Num());
			for (const FRigControlValue& RigValue : RigValues)
			{
				FRotator Value = FRotator::MakeFromEuler((FVector)RigValue.Get<FVector3f>());
				Values.Add(Value);
			}
		}
	}
	return Values;
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigRotator(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName,
	FFrameNumber Frame, FRotator Value, EMovieSceneTimeUnit TimeUnit, bool bSetKey)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigRotator"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigRotator"), TEXT("The Control Rig is null")) || !(!bSetKey || UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigRotator")).IsValid()))
	{
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigRotator"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Rotator);
	if (!Control)
	{
		return;
	}

	const FVector EulerAngle(Value.Roll, Value.Pitch, Value.Yaw);
	if (!UE::Private::CheckSet<FVector3f>(ControlRig, Control, (FVector3f)Value.Euler(), &EulerAngle, Frame, MovieScene, TimeUnit, TEXT("SetLocalControlRigRotator")))
	{
		return;
	}
	ControlRig->GetHierarchy()->SetControlSpecifiedEulerAngle(Control, EulerAngle);

	const FRigControlModifiedContext Context = UE::Private::GetContext(Frame, MovieScene, TimeUnit, bSetKey);

	if (UE::Private::bIsInteracting)
	{
		FControlRigInteractionScope InteractionScope(ControlRig, Control->GetKey());
		ControlRig->SetControlValue<FVector3f>(ControlName, (FVector3f)Value.Euler(), true, Context);
		ControlRig->Evaluate_AnyThread();
	}
	else
	{
		ControlRig->SetControlValue<FVector3f>(ControlName, (FVector3f)Value.Euler(), true, Context);
	}
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigRotators(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
	const TArray<FRotator> Values, EMovieSceneTimeUnit TimeUnit)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigRotators"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigRotators"), TEXT("The Control Rig is null")) || !UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigRotators")).IsValid())
	{
		return;
	}
	if (Frames.Num() != Values.Num())
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetLocalControlRigRotators: %d frames and %d values were given; the counts must match"), Frames.Num(), Values.Num()));
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigRotators"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Rotator);
	if (!Control)
	{
		return;
	}

	const FVector FirstEulerAngle = Values.IsEmpty() ? FVector::ZeroVector : FVector(Values[0].Roll, Values[0].Pitch, Values[0].Yaw);
	if (!Frames.IsEmpty() && !UE::Private::CheckSet<FVector3f>(ControlRig, Control, (FVector3f)Values[0].Euler(), &FirstEulerAngle, Frames[0], MovieScene, TimeUnit, TEXT("SetLocalControlRigRotators")))
	{
		return;
	}

	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	
	FRigControlModifiedContext Context;
	Context.SetKey = EControlRigSetKey::Always;
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		FFrameNumber Frame = Frames[Index];
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			Frame = FFrameRate::TransformTime(FFrameTime(Frame, 0), DisplayRate, TickResolution).RoundToFrame();
		}
		Context.LocalTime = TickResolution.AsSeconds(FFrameTime(Frame));

		const FRotator Value = Values[Index];
		const FVector EulerAngle(Value.Roll, Value.Pitch, Value.Yaw);
		ControlRig->GetHierarchy()->SetControlSpecifiedEulerAngle(Control, EulerAngle);
		ControlRig->SetControlValue<FVector3f>(ControlName, (FVector3f)Value.Euler(), true, Context);
	}
}


FVector UControlRigSequencerEditorLibrary::GetLocalControlRigScale(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame,  EMovieSceneTimeUnit TimeUnit)
{
	FVector Value = FVector::ZeroVector;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigScale"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigScale")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Scale)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigScale: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Value;
			}
		}
		FRigControlValue RigValue;
		if (GetControlRigValue(WeakSequencer.Pin().Get(), ControlRig, ControlName,TimeUnit, Frame, RigValue))
		{
			Value = (FVector)RigValue.Get<FVector3f>();
		}
	}
	return Value;
}

TArray<FVector>UControlRigSequencerEditorLibrary::GetLocalControlRigScales(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	TArray<FVector> Values;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigScales"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigScales")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Scale)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigScales: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Values;
			}
		}
		TArray<FRigControlValue> RigValues;
		if (GetControlRigValues(WeakSequencer.Pin().Get(), ControlRig, ControlName,TimeUnit, Frames, RigValues))
		{
			Values.Reserve(RigValues.Num());
			for (const FRigControlValue& RigValue : RigValues)
			{
				FVector Value = (FVector)RigValue.Get<FVector3f>();
				Values.Add(Value);
			}
		}
	}
	return Values;
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigScale(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName,
	FFrameNumber Frame, FVector Value, EMovieSceneTimeUnit TimeUnit, bool bSetKey)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigScale"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigScale"), TEXT("The Control Rig is null")) || !(!bSetKey || UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigScale")).IsValid()))
	{
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigScale"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Scale);
	if (!Control)
	{
		return;
	}
	
	if (!UE::Private::CheckSet<FVector3f>(ControlRig, Control, (FVector3f)Value, nullptr, Frame, MovieScene, TimeUnit, TEXT("SetLocalControlRigScale")))
	{
		return;
	}

	const FRigControlModifiedContext Context = UE::Private::GetContext(Frame, MovieScene, TimeUnit, bSetKey);
	
	if (UE::Private::bIsInteracting)
	{
		FControlRigInteractionScope InteractionScope(ControlRig, Control->GetKey());
		ControlRig->SetControlValue<FVector3f>(ControlName, (FVector3f)Value, true, Context);
		ControlRig->Evaluate_AnyThread();
	}
	else
	{
		ControlRig->SetControlValue<FVector3f>(ControlName, (FVector3f)Value, true, Context);
	}
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigScales(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, 
	const TArray<FVector> Values, EMovieSceneTimeUnit TimeUnit)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigScales"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigScales"), TEXT("The Control Rig is null")) || !UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigScales")).IsValid())
	{
		return;
	}
	if (Frames.Num() != Values.Num())
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetLocalControlRigScales: %d frames and %d values were given; the counts must match"), Frames.Num(), Values.Num()));
		return;
	}
	
	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigScales"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Scale);
	if (!Control)
	{
		return;
	}

	if (!Frames.IsEmpty() && !UE::Private::CheckSet<FVector3f>(ControlRig, Control, (FVector3f)Values[0], nullptr, Frames[0], MovieScene, TimeUnit, TEXT("SetLocalControlRigScales")))
	{
		return;
	}

	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	
	FRigControlModifiedContext Context;
	Context.SetKey = EControlRigSetKey::Always;
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		FFrameNumber Frame = Frames[Index];
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			Frame = FFrameRate::TransformTime(FFrameTime(Frame, 0), DisplayRate, TickResolution).RoundToFrame();
		}
		FVector Value = Values[Index];
		Context.LocalTime = TickResolution.AsSeconds(FFrameTime(Frame));
		ControlRig->SetControlValue<FVector3f>(ControlName, (FVector3f)Value, true, Context);
	}
}


FEulerTransform UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit)
{
	FEulerTransform Value = FEulerTransform::Identity;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigEulerTransform"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigEulerTransform")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::EulerTransform)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigEulerTransform: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Value;
			}
		}
		FRigControlValue RigValue;
		if (GetControlRigValue(WeakSequencer.Pin().Get(), ControlRig, ControlName, TimeUnit, Frame, RigValue))
		{
			Value = RigValue.Get<FRigControlValue::FEulerTransform_Float>().ToTransform();
		}
	}
	return Value;
}

TArray<FEulerTransform> UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	TArray<FEulerTransform> Values;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigEulerTransforms"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigEulerTransforms")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::EulerTransform)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigEulerTransforms: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Values;
			}
		}
		TArray<FRigControlValue> RigValues;
		if (GetControlRigValues(WeakSequencer.Pin().Get(), ControlRig, ControlName, TimeUnit, Frames, RigValues))
		{
			Values.Reserve(RigValues.Num());
			for (const FRigControlValue& RigValue : RigValues)
			{
				FEulerTransform Value = RigValue.Get<FRigControlValue::FEulerTransform_Float>().ToTransform();
				Values.Add(Value);
			}
		}
	}
	return Values;
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, FEulerTransform Value,
	EMovieSceneTimeUnit TimeUnit, bool bSetKey)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigEulerTransform"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigEulerTransform"), TEXT("The Control Rig is null")) || !(!bSetKey || UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigEulerTransform")).IsValid()))
	{
		return;
	}
	
	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigEulerTransform"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::EulerTransform);
	if (!Control)
	{
		return;
	}

	const FVector EulerAngle(Value.Rotation.Roll, Value.Rotation.Pitch, Value.Rotation.Yaw);
	if (!UE::Private::CheckSet<FRigControlValue::FEulerTransform_Float>(ControlRig, Control, Value, &EulerAngle, Frame, MovieScene, TimeUnit, TEXT("SetLocalControlRigEulerTransform")))
	{
		return;
	}
	ControlRig->GetHierarchy()->SetControlSpecifiedEulerAngle(Control, EulerAngle);

	const FRigControlModifiedContext Context = UE::Private::GetContext(Frame, MovieScene, TimeUnit, bSetKey);
	if (UE::Private::bIsInteracting)
	{
		FControlRigInteractionScope InteractionScope(ControlRig, Control->GetKey());
		ControlRig->SetControlValue<FRigControlValue::FEulerTransform_Float>(ControlName, Value, true, Context);
		ControlRig->Evaluate_AnyThread();
	}
	else
	{
		ControlRig->SetControlValue<FRigControlValue::FEulerTransform_Float>(ControlName, Value, true, Context);
	}
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
	const TArray<FEulerTransform> Values, EMovieSceneTimeUnit TimeUnit)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigEulerTransforms"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigEulerTransforms"), TEXT("The Control Rig is null")) || !UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigEulerTransforms")).IsValid())
	{
		return;
	}
	if (Frames.Num() != Values.Num())
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetLocalControlRigEulerTransforms: %d frames and %d values were given; the counts must match"), Frames.Num(), Values.Num()));
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigEulerTransforms"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::EulerTransform);
	if (!Control)
	{
		return;
	}
	
	const FVector FirstEulerAngle = Values.IsEmpty() ? FVector::ZeroVector : FVector(Values[0].Rotation.Roll, Values[0].Rotation.Pitch, Values[0].Rotation.Yaw);
	if (!Frames.IsEmpty() && !UE::Private::CheckSet<FRigControlValue::FEulerTransform_Float>(ControlRig, Control, Values[0], &FirstEulerAngle, Frames[0], MovieScene, TimeUnit, TEXT("SetLocalControlRigEulerTransforms")))
	{
		return;
	}

	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	
	FRigControlModifiedContext Context;
	Context.SetKey = EControlRigSetKey::Always;
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		FFrameNumber Frame = Frames[Index];
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			Frame = FFrameRate::TransformTime(FFrameTime(Frame, 0), DisplayRate, TickResolution).RoundToFrame();
		}
		FEulerTransform Value = Values[Index];
		Context.LocalTime = TickResolution.AsSeconds(FFrameTime(Frame));

		const FVector EulerAngle(Value.Rotation.Roll, Value.Rotation.Pitch, Value.Rotation.Yaw);
		Hierarchy->SetControlSpecifiedEulerAngle(Control, EulerAngle);
		ControlRig->SetControlValue<FRigControlValue::FEulerTransform_Float>(ControlName, Value, true, Context);
	}
}


FTransformNoScale UControlRigSequencerEditorLibrary::GetLocalControlRigTransformNoScale(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit)
{
	FTransformNoScale Value = FTransformNoScale::Identity;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigTransformNoScale"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigTransformNoScale")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::TransformNoScale)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigTransformNoScale: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Value;
			}
		}
		FRigControlValue RigValue;
		if (GetControlRigValue(WeakSequencer.Pin().Get(), ControlRig, ControlName,TimeUnit, Frame, RigValue))
		{
			Value = RigValue.Get<FRigControlValue::FTransformNoScale_Float>().ToTransform();
		}
	}
	return Value;
}

TArray<FTransformNoScale> UControlRigSequencerEditorLibrary::GetLocalControlRigTransformNoScales(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	TArray<FTransformNoScale> Values;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigTransformNoScales"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigTransformNoScales")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::TransformNoScale)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigTransformNoScales: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Values;
			}
		}
		TArray<FRigControlValue> RigValues;
		if (GetControlRigValues(WeakSequencer.Pin().Get(), ControlRig, ControlName,TimeUnit, Frames, RigValues))
		{
			Values.Reserve(RigValues.Num());
			for (const FRigControlValue& RigValue : RigValues)
			{
				FTransformNoScale Value = RigValue.Get<FRigControlValue::FTransformNoScale_Float>().ToTransform();
				Values.Add(Value);
			}
		}
	}
	return Values;
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigTransformNoScale(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName,
	FFrameNumber Frame, FTransformNoScale Value, EMovieSceneTimeUnit TimeUnit,bool bSetKey)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigTransformNoScale"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigTransformNoScale"), TEXT("The Control Rig is null")) || !(!bSetKey || UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigTransformNoScale")).IsValid()))
	{
		return;
	}
	
	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigTransformNoScale"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::TransformNoScale);
	if (!Control)
	{
		return;
	}

	if (!UE::Private::CheckSet<FRigControlValue::FTransformNoScale_Float>(ControlRig, Control, Value, nullptr, Frame, MovieScene, TimeUnit, TEXT("SetLocalControlRigTransformNoScale")))
	{
		return;
	}

	const FRigControlModifiedContext Context = UE::Private::GetContext(Frame, MovieScene, TimeUnit, bSetKey);
	if (UE::Private::bIsInteracting)
	{
		FControlRigInteractionScope InteractionScope(ControlRig, Control->GetKey());
		ControlRig->SetControlValue<FRigControlValue::FTransformNoScale_Float>(ControlName, Value, true, Context);
		ControlRig->Evaluate_AnyThread();
	}
	else
	{
		ControlRig->SetControlValue<FRigControlValue::FTransformNoScale_Float>(ControlName, Value, true, Context);
	}
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigTransformNoScales(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, 
	const TArray<FTransformNoScale> Values, EMovieSceneTimeUnit TimeUnit)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigTransformNoScales"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigTransformNoScales"), TEXT("The Control Rig is null")) || !UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigTransformNoScales")).IsValid())
	{
		return;
	}
	if (Frames.Num() != Values.Num())
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetLocalControlRigTransformNoScales: %d frames and %d values were given; the counts must match"), Frames.Num(), Values.Num()));
		return;
	}

	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigTransformNoScales"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::TransformNoScale);
	if (!Control)
	{
		return;
	}

	if (!Frames.IsEmpty() && !UE::Private::CheckSet<FRigControlValue::FTransformNoScale_Float>(ControlRig, Control, Values[0], nullptr, Frames[0], MovieScene, TimeUnit, TEXT("SetLocalControlRigTransformNoScales")))
	{
		return;
	}

	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	
	FRigControlModifiedContext Context;
	Context.SetKey = EControlRigSetKey::Always;
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		FFrameNumber Frame = Frames[Index];
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			Frame = FFrameRate::TransformTime(FFrameTime(Frame, 0), DisplayRate, TickResolution).RoundToFrame();
		}
		FTransformNoScale Value = Values[Index];
		Context.LocalTime = TickResolution.AsSeconds(FFrameTime(Frame));
		ControlRig->SetControlValue<FRigControlValue::FTransformNoScale_Float>(ControlName, Value, true, Context);
	}
}


FTransform UControlRigSequencerEditorLibrary::GetLocalControlRigTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit)
{
	FTransform Value = FTransform::Identity;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigTransform"));
	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigTransform")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Transform)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigTransform: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Value;
			}
		}
		
		FRigControlValue RigValue;
		if (GetControlRigValue(WeakSequencer.Pin().Get(), ControlRig, ControlName, TimeUnit, Frame, RigValue))
		{
			Value = RigValue.Get<FRigControlValue::FTransform_Float>().ToTransform();
		}
	}
	return Value;
}

TArray<FTransform> UControlRigSequencerEditorLibrary::GetLocalControlRigTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	TArray<FTransform> Values;
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("GetLocalControlRigTransforms"));

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("GetLocalControlRigTransforms")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			const FControlSettingsTopology& ElementSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element);
			if (ElementSettings.ControlType != ERigControlType::Transform)
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetLocalControlRigTransforms: Control '%s' has the wrong type for this function"), *ControlName.ToString()));
				return Values;
			}
		}
		TArray<FRigControlValue> RigValues;
		if (GetControlRigValues(WeakSequencer.Pin().Get(), ControlRig, ControlName, TimeUnit, Frames, RigValues))
		{
			Values.Reserve(RigValues.Num());
			for (const FRigControlValue& RigValue : RigValues)
			{
				FTransform Value = RigValue.Get<FRigControlValue::FTransform_Float>().ToTransform();
				Values.Add(Value);
			}
		}
	}
	return Values;
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName,
	FFrameNumber Frame, FTransform Value, EMovieSceneTimeUnit TimeUnit, bool bSetKey)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigTransform"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigTransform"), TEXT("The Control Rig is null")) || !(!bSetKey || UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigTransform")).IsValid()))
	{
		return;
	}


	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigTransform"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Transform);
	if (!Control)
	{
		return;
	}

	if (!UE::Private::CheckSet<FRigControlValue::FTransform_Float>(ControlRig, Control, Value, nullptr, Frame, MovieScene, TimeUnit, TEXT("SetLocalControlRigTransform")))
	{
		return;
	}

	const FRigControlModifiedContext Context = UE::Private::GetContext(Frame, MovieScene, TimeUnit, bSetKey);
	if (UE::Private::bIsInteracting)
	{
		FControlRigInteractionScope InteractionScope(ControlRig, Control->GetKey());
		ControlRig->SetControlValue<FRigControlValue::FTransform_Float>(ControlName, Value, true, Context);
		ControlRig->Evaluate_AnyThread();
	}
	else
	{
		ControlRig->SetControlValue<FRigControlValue::FTransform_Float>(ControlName, Value, true, Context);
	}
}

void UControlRigSequencerEditorLibrary::SetLocalControlRigTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, 
	const TArray<FTransform> Values, EMovieSceneTimeUnit TimeUnit)
{
	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetLocalControlRigTransforms"));
	if (MovieScene == nullptr || !UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("SetLocalControlRigTransforms"), TEXT("The Control Rig is null")) || !UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetLocalControlRigTransforms")).IsValid())
	{
		return;
	}
	if (Frames.Num() != Values.Num())
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetLocalControlRigTransforms: %d frames and %d values were given; the counts must match"), Frames.Num(), Values.Num()));
		return;
	}
	
	const UE::Private::FRigSetterContext Setter(ControlRig, ControlName, TEXT("SetLocalControlRigTransforms"));
	FRigControlElement* Control = Setter.GetControl(ERigControlType::Transform);
	if (!Control)
	{
		return;
	}
	
	if (!Frames.IsEmpty() && !UE::Private::CheckSet<FRigControlValue::FTransform_Float>(ControlRig, Control, Values[0], nullptr, Frames[0], MovieScene, TimeUnit, TEXT("SetLocalControlRigTransforms")))
	{
		return;
	}

	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();
	
	FRigControlModifiedContext Context;
	Context.SetKey = EControlRigSetKey::Always;
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		FFrameNumber Frame = Frames[Index];
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			Frame = FFrameRate::TransformTime(FFrameTime(Frame, 0), DisplayRate, TickResolution).RoundToFrame();
		}
		FTransform Value = Values[Index];
		Context.LocalTime = TickResolution.AsSeconds(FFrameTime(Frame));
		ControlRig->SetControlValue<FRigControlValue::FTransform_Float>(ControlName, Value, true, Context);
	}
}

bool UControlRigSequencerEditorLibrary::ImportFBXToControlRigTrack(UWorld* World, ULevelSequence* Sequence, UMovieSceneControlRigParameterTrack* InTrack, UMovieSceneControlRigParameterSection* InSection,
	const TArray<FString>& ControlRigNames,
	UMovieSceneUserImportFBXControlRigSettings* ImportFBXControlRigSettings,
	const FString& ImportFilename)
{
	using namespace UE::ControlRigEditor::Scripting;
	static const TCHAR* FunctionName = TEXT("ImportFBXToControlRigTrack");
	UMovieScene* MovieScene = CheckMovieScene(Sequence, true, FunctionName);
	if (!MovieScene
		|| !CheckAccess(InTrack, true, FunctionName, TEXT("The track is null"))
		|| !CheckNotNull(ImportFBXControlRigSettings, FunctionName, TEXT("The import settings are null")))
	{
		return false;
	}
	if (InTrack->GetTypedOuter<UMovieScene>() != MovieScene || (InSection && InSection->GetTypedOuter<UMovieSceneControlRigParameterTrack>() != InTrack))
	{
		RaiseError(FString::Printf(TEXT("%s: The track and section must belong to level sequence '%s'"), FunctionName, *Sequence->GetName()));
		return false;
	}
	if (!IFileManager::Get().FileExists(*ImportFilename))
	{
		RaiseError(FString::Printf(TEXT("%s: The file '%s' does not exist"), FunctionName, *ImportFilename));
		return false;
	}

	bool bValid = false;
	INodeAndChannelMappings* ChannelMapping = Cast<INodeAndChannelMappings>(InTrack);
	if (ChannelMapping)
	{
		TArray<FRigControlFBXNodeAndChannels>* NodeAndChannels = ChannelMapping->GetNodeAndChannelMappings(InSection);
		TArray<FName> SelectedControls;
		for (const FString& StringName : ControlRigNames)
		{
			FName Name(*StringName);
			SelectedControls.Add(Name);
		}

		bValid = MovieSceneToolHelpers::ImportFBXIntoControlRigChannels(MovieScene, ImportFilename, ImportFBXControlRigSettings,
			NodeAndChannels, SelectedControls, MovieScene->GetTickResolution());
		if (NodeAndChannels)
		{
			delete NodeAndChannels;
		}
	}
	if (!bValid)
	{
		RaiseError(FString::Printf(TEXT("%s: Importing '%s' failed; check that the file is a valid FBX with nodes matching the Control Rig's controls"), FunctionName, *ImportFilename));
	}
	return bValid;
}

bool UControlRigSequencerEditorLibrary::ControlRigCopyVectorParameterCurvesToTransform(UMovieSceneControlRigParameterTrack* InTrack,
	const FName& InControlName, ERigControlType InType)
{
	if (InTrack == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("ControlRigCopyVectorParameterCurvesToTransform: The track is null"));
		return false;
	}
	bool bPassed = false;
	for (UMovieSceneSection* Section : InTrack->GetAllSections())
	{
		if (Section)
		{
			UMovieSceneControlRigParameterSection* CRSection = Cast<UMovieSceneControlRigParameterSection>(Section);
			if (CRSection)
			{
				if (CRSection->CopyVectorParameterCurvesToTransform(InControlName, InType))
				{
					bPassed = true;
				}
			}
		}
	}
	if (bPassed == false)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("ControlRigCopyVectorParameterCurvesToTransform: No section had vector parameter curves to convert for that control"));
	}
	return bPassed;
}

bool UControlRigSequencerEditorLibrary::ExportFBXFromControlRigSection(ULevelSequence* Sequence, const UMovieSceneControlRigParameterSection* Section, const UMovieSceneUserExportFBXControlRigSettings* ExportFBXControlRigSettings)
{
	using namespace UE::ControlRigEditor::Scripting;
	static const TCHAR* FunctionName = TEXT("ExportFBXFromControlRigSection");
	if (!CheckMovieScene(Sequence, false, FunctionName)
		|| !CheckAccess(Section, false, FunctionName, TEXT("The section is null"))
		|| !CheckNotNull(ExportFBXControlRigSettings, FunctionName, TEXT("The export settings are null")))
	{
		return false;
	}
	if (!Section->GetControlRig())
	{
		RaiseError(FString::Printf(TEXT("%s: The section has no Control Rig"), FunctionName));
		return false;
	}

	TArray<FName> SelectedControls;
	if (UMovieSceneControlRigParameterTrack* Track = Section->GetTypedOuter<UMovieSceneControlRigParameterTrack>())
	{
		Track->GetSelectedNodes(SelectedControls);
	}

	FMovieSceneSequenceTransform RootToLocalTransform;
	if (IAssetEditorInstance* AssetEditor = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(Sequence, false))
	{
		if (const ILevelSequenceEditorToolkit* LevelSequenceEditor = static_cast<ILevelSequenceEditorToolkit*>(AssetEditor))
		{
			if (const TSharedPtr<ISequencer> Sequencer = LevelSequenceEditor->GetSequencer())
			{
				RootToLocalTransform = Sequencer->GetFocusedMovieSceneSequenceTransformUnwarped();
			}
		}
	}
	
	if (!MovieSceneToolHelpers::ExportFBXFromControlRigChannels(Section, ExportFBXControlRigSettings, SelectedControls, RootToLocalTransform))
	{
		RaiseError(FString::Printf(TEXT("%s: Exporting the section to FBX failed; check the export file name in the settings"), FunctionName));
		return false;
	}
	return true;
}

static bool LocalCollapseControlRigAnimLayers(UMovieSceneControlRigParameterTrack* InTrack, const FBakingAnimationKeySettings* InSettings, bool bKeyReduce, float Tolerance, const TCHAR* FunctionName)
{
	using namespace UE::ControlRigEditor;
	TSharedPtr<ISequencer> SequencerPtr = SequencerLibraryScripting::RequireSequencer(FunctionName);
	if (!SequencerPtr.IsValid() || !SequencerLibraryScripting::RequireControlRigTrack(InTrack, true, FunctionName))
	{
		return false;
	}
	FBakingAnimationKeySettings CollapseControlsSettings;
	if (InSettings)
	{
		CollapseControlsSettings = *InSettings;
	}
	else
	{
		UMovieSceneSequence* FocusedSequence = SequencerPtr->GetFocusedMovieSceneSequence();
		UMovieScene* FocusedMovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
		if (!FocusedMovieScene)
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Sequencer has no focused sequence"), FunctionName));
			return false;
		}
		const TRange<FFrameNumber> Range = FocusedMovieScene->GetPlaybackRange();
		CollapseControlsSettings.StartFrame = Range.GetLowerBoundValue();
		CollapseControlsSettings.EndFrame = Range.GetUpperBoundValue();
		CollapseControlsSettings.bReduceKeys = bKeyReduce;
		CollapseControlsSettings.Tolerance = Tolerance;
	}
	SequencerLibraryScripting::CacheTrackChannelProxies(InTrack);
	if (!FControlRigParameterTrackEditor::CollapseAllLayers(SequencerPtr, InTrack, CollapseControlsSettings))
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Collapsing the track's sections failed"), FunctionName));
		return false;
	}
	SequencerLibraryScripting::CacheTrackChannelProxies(InTrack);
	return true;
}

bool UControlRigSequencerEditorLibrary::CollapseControlRigAnimLayersWithSettings(ULevelSequence* InSequence, UMovieSceneControlRigParameterTrack* InTrack, const FBakingAnimationKeySettings& InSettings)
{
	return LocalCollapseControlRigAnimLayers(InTrack, &InSettings, false, 0.0f, TEXT("CollapseControlRigAnimLayersWithSettings"));
}

bool UControlRigSequencerEditorLibrary::CollapseControlRigAnimLayers(ULevelSequence* LevelSequence, UMovieSceneControlRigParameterTrack* InTrack, bool bKeyReduce, float Tolerance)
{
	return LocalCollapseControlRigAnimLayers(InTrack, nullptr, bKeyReduce, Tolerance, TEXT("CollapseControlRigAnimLayers"));
}

bool UControlRigSequencerEditorLibrary::DeleteTimeWarp(UMovieSceneControlRigParameterSection* InSection)
{
	using namespace UE::ControlRigEditor::Scripting;
	if (!CheckAccess(InSection, true, TEXT("DeleteTimeWarp"), TEXT("The section is null")))
	{
		return false;
	}
	if (!InSection->HasTimeWarp())
	{
		RaiseError(TEXT("DeleteTimeWarp: The section has no time warp"));
		return false;
	}
	FScopedTransaction Transaction(LOCTEXT("DeleteTimeWarp", "Delete Time Warp"));
	InSection->DeleteTimeWarp();
	InSection->GetChannelProxy();
	return true;
}

bool UControlRigSequencerEditorLibrary::BakeTimeWarp(UMovieSceneControlRigParameterSection* InSection)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("BakeTimeWarp");
	TSharedPtr<ISequencer> SequencerPtr = SequencerLibraryScripting::RequireSequencer(FunctionName);
	if (!SequencerPtr.IsValid() || !Scripting::CheckAccess(InSection, true, FunctionName, TEXT("The section is null")))
	{
		return false;
	}
	if (!InSection->HasTimeWarp())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The section has no time warp"), FunctionName));
		return false;
	}
	FScopedTransaction Transaction(LOCTEXT("BakeTimeWarp", "Bake Time Warp"));
	if (!FControlRigParameterTrackEditor::BakeTimeWarp(SequencerPtr, InSection))
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Baking the time warp failed"), FunctionName));
		return false;
	}
	InSection->GetChannelProxy();
	return true;
}

UMovieSceneScriptingChannel* UControlRigSequencerEditorLibrary::GetSpaceChannel(UMovieSceneSequence* InSequence, UControlRig* ControlRig, FName ControlName, bool bCreateIfNeeded)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("GetSpaceChannel");
	UMovieSceneScriptingChannel* ScriptingChannel = nullptr;
	UMovieScene* MovieScene = Scripting::CheckMovieScene(InSequence, bCreateIfNeeded, FunctionName);
	if (!MovieScene || !SequencerLibraryScripting::RequireControl(ControlRig, ControlName, FunctionName))
	{
		return ScriptingChannel;
	}

	bool bFoundTrack = false;

	const TArray<FMovieSceneBinding>& Bindings = ((const UMovieScene*)MovieScene)->GetBindings();
	bool bRecreateCurves = false;
	TArray<TPair<UControlRig*, FName>> ControlRigPairsToReselect;
	for (const FMovieSceneBinding& Binding : Bindings)
	{
		TArray<UMovieSceneTrack*> Tracks = MovieScene->FindTracks(UMovieSceneControlRigParameterTrack::StaticClass(), Binding.GetObjectGuid(), NAME_None);
		for (UMovieSceneTrack* Track : Tracks)
		{
			UMovieSceneControlRigParameterTrack* ControlRigParameterTrack = Cast<UMovieSceneControlRigParameterTrack>(Track);
			if (ControlRigParameterTrack && ControlRigParameterTrack->GetControlRig() == ControlRig)
			{
				bFoundTrack = true;
				TArray<UMovieSceneSection*> AllSections = ControlRigParameterTrack->GetAllSections();
				if (UMovieSceneControlRigParameterSection* ActiveSection = Cast<UMovieSceneControlRigParameterSection>(AllSections.Num() > 0 ? AllSections[0] : nullptr))
				{
					FSpaceControlNameAndChannel* NameAndChannel = ActiveSection->GetSpaceChannel(ControlName);
					if (NameAndChannel == nullptr && bCreateIfNeeded)
					{
						ControlRig->Modify();
						ActiveSection->AddSpaceChannel(ControlName, true /*ReconstructChannelProxy*/);
						NameAndChannel = ActiveSection->GetSpaceChannel(ControlName);
						//important we don't want the adding of the space channel to be in the undo since we want the channel to stick around if we get undone
						ActiveSection->Modify();
					}

					if (NameAndChannel)
					{
						FMovieSceneChannelProxy& ChannelProxy = ActiveSection->GetChannelProxy();
						TArray<UMovieSceneScriptingChannel*> Channels;
						GetScriptingChannelsForChannel<FMovieSceneControlRigSpaceChannel, UMovieSceneScriptingSpaceChannel>(ChannelProxy, InSequence, ActiveSection, Channels);
						if (Channels.Num() > 0)
						{
							for (UMovieSceneScriptingChannel* Channel : Channels)
							{
								if (Channel)
								{
									FString ChannelName = Channel->ChannelName.ToString();
									FString CName, SpaceName;
									ChannelName.Split(".", &CName, &SpaceName);
									if (NameAndChannel->ControlName == FName(*CName))
									{
										ScriptingChannel = Channel;
										break;
									}
								}
							}
						}
					}
				}
				break;
			}
		}
	}
	if (!bFoundTrack)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' has no track in sequence '%s'"), FunctionName, *ControlRig->GetName(), *InSequence->GetName()));
	}
	return ScriptingChannel;
}

bool UControlRigSequencerEditorLibrary::SetControlRigSpace(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const FRigElementKey& InSpaceKey, FFrameNumber InTime, EMovieSceneTimeUnit TimeUnit)
{
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("SetControlRigSpace"));
	bool bValid = false;

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("SetControlRigSpace")) && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("SetControlRigSpace")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			TSharedPtr<ISequencer>  Sequencer = WeakSequencer.Pin();
			
			constexpr bool bDoNotCreate = false;
			FSpaceChannelAndSection SpaceChannelAndSection = FControlRigSpaceChannelHelpers::FindSpaceChannelAndSectionForControl(ControlRig, ControlName, Sequencer.Get(), bDoNotCreate);
			if (!SpaceChannelAndSection.SpaceChannel)
			{
				// no need to create a space channel if InSpaceKey is the current parent
				const FRigElementKey ControlKey(ControlName, ERigElementType::Control);
				if (ControlRig->GetHierarchy()->GetActiveParent(ControlKey) == InSpaceKey)
				{
					return true;
				}
			}
			
			FScopedTransaction Transaction(LOCTEXT("KeyControlRigSpace", "Key Control Rig Space"));
			SpaceChannelAndSection = FControlRigSpaceChannelHelpers::FindSpaceChannelAndSectionForControl(ControlRig, ControlName, Sequencer.Get(), true /*bCreateIfNeeded*/);
			if (SpaceChannelAndSection.SpaceChannel)
			{
				if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
				{
					InTime = FFrameRate::TransformTime(FFrameTime(InTime, 0), LevelSequence->GetMovieScene()->GetDisplayRate(), LevelSequence->GetMovieScene()->GetTickResolution()).RoundToFrame();
				}
				FKeyHandle Handle = FControlRigSpaceChannelHelpers::SequencerKeyControlRigSpaceChannel(ControlRig, Sequencer.Get(), SpaceChannelAndSection.SpaceChannel, SpaceChannelAndSection.SectionToKey, InTime, ControlRig->GetHierarchy(), Element->GetKey(), InSpaceKey);
				bValid = Handle != FKeyHandle::Invalid();
				if (!bValid)
				{
					UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetControlRigSpace: Keying space '%s' on control '%s' failed; the space must be a valid parent that does not create a cycle"),
						*InSpaceKey.ToString(), *ControlName.ToString()));
				}
			}
			else
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetControlRigSpace: Failed to create a space channel for control '%s'"), *ControlName.ToString()));
				return false;
			}
		}
		else
		{
			UE::ControlRigEditor::Scripting::RaiseError(TEXT("SetControlRigSpace: Can not find Control with that Name"));
			return false;
		}
	}
	return bValid;
}


bool UControlRigSequencerEditorLibrary::SpaceCompensate(UControlRig* InControlRig, FFrameNumber InTime, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	TWeakPtr<ISequencer> WeakSequencer = SequencerLibraryScripting::RequireSequencer(TEXT("SpaceCompensate"));
	if (WeakSequencer.IsValid() && Scripting::CheckAccess(InControlRig, true, TEXT("SpaceCompensate"), TEXT("The Control Rig is null")))
	{
		if (!FControlRigSpaceChannelHelpers::GetControlRigSection(WeakSequencer.Pin().Get(), InControlRig))
		{
			Scripting::RaiseError(FString::Printf(TEXT("SpaceCompensate: Control Rig '%s' has no section in the open sequence"), *InControlRig->GetName()));
			return false;
		}
		TSharedPtr<ISequencer>  Sequencer = WeakSequencer.Pin();
		TOptional<FFrameNumber> OptionalTime;
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			const FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();
			const FFrameRate& FrameRate = Sequencer->GetFocusedDisplayRate();
			OptionalTime = FFrameRate::TransformTime(FFrameTime(InTime, 0), FrameRate, TickResolution).RoundToFrame();
		}
		else
		{
			OptionalTime = InTime;
		}
		FScopedTransaction Transaction(LOCTEXT("SpacecCompensate", "Space Compensate"));
		// compensate spaces
		if (UMovieSceneControlRigParameterSection* CRSection = FControlRigSpaceChannelHelpers::GetControlRigSection(Sequencer.Get(), InControlRig))
		{
			// compensate spaces
			FControlRigSpaceChannelHelpers::CompensateIfNeeded(
				InControlRig, Sequencer.Get(), CRSection,
				OptionalTime, true /*comp previous*/);
		}
		return true;
	}
	return false;
}

bool UControlRigSequencerEditorLibrary::SpaceCompensateAll(UControlRig* InControlRig)
{
	using namespace UE::ControlRigEditor;
	TWeakPtr<ISequencer> WeakSequencer = SequencerLibraryScripting::RequireSequencer(TEXT("SpaceCompensateAll"));
	TSharedPtr<ISequencer>  Sequencer = WeakSequencer.Pin();
	if (WeakSequencer.IsValid() && Scripting::CheckAccess(InControlRig, true, TEXT("SpaceCompensateAll"), TEXT("The Control Rig is null")))
	{
		TOptional<FFrameNumber> OptionalTime;
		FScopedTransaction Transaction(LOCTEXT("SpacecCompensateAll", "Space Compensate All"));
		// compensate spaces
		if (UMovieSceneControlRigParameterSection* CRSection = FControlRigSpaceChannelHelpers::GetControlRigSection(Sequencer.Get(), InControlRig))
		{
			// compensate spaces
			FControlRigSpaceChannelHelpers::CompensateIfNeeded(
				InControlRig, Sequencer.Get(), CRSection,
				OptionalTime, true /*comp previous*/);
		}
		return true;
	}
	return false;
}

bool UControlRigSequencerEditorLibrary::BakeControlRigSpace(ULevelSequence* InSequence, UControlRig* InControlRig, const TArray<FName>& InControlNames, FRigSpacePickerBakeSettings InSettings, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("BakeControlRigSpace");
	TWeakPtr<ISequencer> WeakSequencer = SequencerLibraryScripting::RequireSequencer(FunctionName);
	bool bValid = false;
	if (!WeakSequencer.IsValid() || !Scripting::CheckAccess(InControlRig, true, FunctionName, TEXT("The Control Rig is null")))
	{
		return false;
	}
	if (InControlNames.Num() == 0)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: InControlNames is empty"), FunctionName));
		return false;
	}
	{
		TArray<FString> MissingControls;
		TArray<FString> ControlsWithoutSpaceChannel;
		for (const FName& ControlName : InControlNames)
		{
			if (!InControlRig->FindControl(ControlName))
			{
				MissingControls.Add(ControlName.ToString());
			}
			else if (!FControlRigSpaceChannelHelpers::FindSpaceChannelAndSectionForControl(InControlRig, ControlName, WeakSequencer.Pin().Get(), false /*bCreateIfNeeded*/).SpaceChannel)
			{
				ControlsWithoutSpaceChannel.Add(ControlName.ToString());
			}
		}
		if (MissingControls.Num() > 0)
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Controls do not exist on Control Rig '%s': %s"), FunctionName, *InControlRig->GetName(), *FString::Join(MissingControls, TEXT(", "))));
			return false;
		}
		if (ControlsWithoutSpaceChannel.Num() > 0)
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: Controls have no space channel; key a space with SetControlRigSpace first: %s"), FunctionName, *FString::Join(ControlsWithoutSpaceChannel, TEXT(", "))));
			return false;
		}
	}
	{
		TSharedPtr<ISequencer>  Sequencer = WeakSequencer.Pin();
		const FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();
		const FFrameRate& FrameRate = Sequencer->GetFocusedDisplayRate();
		FFrameNumber FrameRateInFrameNumber = TickResolution.AsFrameNumber(FrameRate.AsInterval());
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			InSettings.Settings.StartFrame = FFrameRate::TransformTime(FFrameTime(InSettings.Settings.StartFrame, 0), FrameRate, TickResolution).RoundToFrame();
			InSettings.Settings.EndFrame = FFrameRate::TransformTime(FFrameTime(InSettings.Settings.EndFrame, 0), FrameRate, TickResolution).RoundToFrame();
		}

		FScopedTransaction Transaction(LOCTEXT("BakeControlToSpace", "Bake Control In Space"));
		for (const FName& ControlName : InControlNames)
		{
			if (FRigControlElement* Element = InControlRig->FindControl(ControlName))
			{
				FSpaceChannelAndSection SpaceChannelAndSection = FControlRigSpaceChannelHelpers::FindSpaceChannelAndSectionForControl(InControlRig, ControlName, Sequencer.Get(), false /*bCreateIfNeeded*/);
				if (SpaceChannelAndSection.SpaceChannel)
				{
					FControlRigSpaceChannelHelpers::SequencerBakeControlInSpace(InControlRig, Sequencer.Get(), SpaceChannelAndSection.SpaceChannel, SpaceChannelAndSection.SectionToKey,
						InControlRig->GetHierarchy(), Element->GetKey(), InSettings);
				}
			}
		}
		bValid = true;
	}
	return bValid;
}

bool UControlRigSequencerEditorLibrary::DeleteControlRigSpace(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber InTime, EMovieSceneTimeUnit TimeUnit)
{
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("DeleteControlRigSpace"));
	bool bValid = false;

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("DeleteControlRigSpace")) && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("DeleteControlRigSpace")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			TSharedPtr<ISequencer>  Sequencer = WeakSequencer.Pin();
			FSpaceChannelAndSection SpaceChannelAndSection = FControlRigSpaceChannelHelpers::FindSpaceChannelAndSectionForControl(ControlRig, ControlName, Sequencer.Get(), false /*bCreateIfNeeded*/);
			if (SpaceChannelAndSection.SpaceChannel)
			{

				if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
				{
					InTime = FFrameRate::TransformTime(FFrameTime(InTime, 0), LevelSequence->GetMovieScene()->GetDisplayRate(), LevelSequence->GetMovieScene()->GetTickResolution()).RoundToFrame();
				}
				UMovieSceneControlRigParameterSection* ParamSection = Cast<UMovieSceneControlRigParameterSection>(SpaceChannelAndSection.SectionToKey);


				TArray<FFrameNumber> OurKeyTimes;
				TArray<FKeyHandle> OurKeyHandles;
				TRange<FFrameNumber> CurrentFrameRange;
				CurrentFrameRange.SetLowerBound(TRangeBound<FFrameNumber>(InTime));
				CurrentFrameRange.SetUpperBound(TRangeBound<FFrameNumber>(InTime));
				TMovieSceneChannelData<FMovieSceneControlRigSpaceBaseKey> ChannelInterface = SpaceChannelAndSection.SpaceChannel->GetData();
				ChannelInterface.GetKeys(CurrentFrameRange, &OurKeyTimes, &OurKeyHandles);
				if (OurKeyHandles.Num() > 0)
				{
					FScopedTransaction DeleteKeysTransaction(LOCTEXT("DeleteSpaceChannelKeys_Transaction", "Delete Space Channel Keys"));
					ParamSection->TryModify();
					SpaceChannelAndSection.SpaceChannel->DeleteKeys(OurKeyHandles);
					WeakSequencer.Pin()->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
					bValid = true;
				}
				else
				{
					UE::ControlRigEditor::Scripting::RaiseError(TEXT("DeleteControlRigSpace: No space key exists at that time"));
					return false;
				}
			}
			else
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("DeleteControlRigSpace: Control '%s' has no space channel; key a space with SetControlRigSpace first"), *ControlName.ToString()));
				return false;
			}
		}
		else
		{
			UE::ControlRigEditor::Scripting::RaiseError(TEXT("DeleteControlRigSpace: Can not find Control with that Name"));
			return false;
		}
	}
	return bValid;
}

bool UControlRigSequencerEditorLibrary::MoveControlRigSpace(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber InTime, FFrameNumber InNewTime, EMovieSceneTimeUnit TimeUnit)
{
	TWeakPtr<ISequencer> WeakSequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, TEXT("MoveControlRigSpace"));
	bool bValid = false;

	if (WeakSequencer.IsValid() && UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("MoveControlRigSpace")) && UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, TEXT("MoveControlRigSpace")))
	{
		if (FRigControlElement* Element = ControlRig->FindControl(ControlName))
		{
			TSharedPtr<ISequencer>  Sequencer = WeakSequencer.Pin();
			FSpaceChannelAndSection SpaceChannelAndSection = FControlRigSpaceChannelHelpers::FindSpaceChannelAndSectionForControl(ControlRig, ControlName, Sequencer.Get(), false /*bCreateIfNeeded*/);
			if (SpaceChannelAndSection.SpaceChannel)
			{

				if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
				{
					InTime = FFrameRate::TransformTime(FFrameTime(InTime, 0), LevelSequence->GetMovieScene()->GetDisplayRate(), LevelSequence->GetMovieScene()->GetTickResolution()).RoundToFrame();
					InNewTime = FFrameRate::TransformTime(FFrameTime(InNewTime, 0), LevelSequence->GetMovieScene()->GetDisplayRate(), LevelSequence->GetMovieScene()->GetTickResolution()).RoundToFrame();
				}
				UMovieSceneControlRigParameterSection* ParamSection = Cast<UMovieSceneControlRigParameterSection>(SpaceChannelAndSection.SectionToKey);

				TArray<FFrameNumber> OurKeyTimes;
				TArray<FKeyHandle> OurKeyHandles;
				TRange<FFrameNumber> CurrentFrameRange;
				CurrentFrameRange.SetLowerBound(TRangeBound<FFrameNumber>(InTime));
				CurrentFrameRange.SetUpperBound(TRangeBound<FFrameNumber>(InTime));
				TMovieSceneChannelData<FMovieSceneControlRigSpaceBaseKey> ChannelInterface = SpaceChannelAndSection.SpaceChannel->GetData();
				ChannelInterface.GetKeys(CurrentFrameRange, &OurKeyTimes, &OurKeyHandles);
				if (OurKeyHandles.Num() > 0)
				{
					FScopedTransaction MoveKeys(LOCTEXT("MoveSpaceChannelKeys_Transaction", "Move Space Channel Keys"));
					ParamSection->TryModify();
					TArray<FFrameNumber> NewKeyTimes;
					NewKeyTimes.Add(InNewTime);
					SpaceChannelAndSection.SpaceChannel->SetKeyTimes(OurKeyHandles, NewKeyTimes);
					WeakSequencer.Pin()->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
					bValid = true;
				}
				else
				{
					UE::ControlRigEditor::Scripting::RaiseError(TEXT("MoveControlRigSpace: No space key exists at that time"));
					return false;
				}
			}
			else
			{
				UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("MoveControlRigSpace: Control '%s' has no space channel; key a space with SetControlRigSpace first"), *ControlName.ToString()));
				return false;
			}
		}
		else
		{
			UE::ControlRigEditor::Scripting::RaiseError(TEXT("MoveControlRigSpace: Can not find Control with that Name"));
			return false;
		}
	}
	return bValid;
}

TArray<FControlRigSpaceKey> UControlRigSequencerEditorLibrary::GetControlRigSpaceKeys(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, EMovieSceneTimeUnit TimeUnit)
{
	static const TCHAR* FunctionName = TEXT("GetControlRigSpaceKeys");
	TArray<FControlRigSpaceKey> SpaceKeys;
	const TSharedPtr<ISequencer> Sequencer = UE::ControlRigEditor::SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, FunctionName);
	if (!Sequencer.IsValid() || !UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, false, FunctionName)
		|| !UE::ControlRigEditor::SequencerLibraryScripting::RequireControl(ControlRig, ControlName, FunctionName))
	{
		return SpaceKeys;
	}
	const FSpaceChannelAndSection SpaceChannelAndSection = FControlRigSpaceChannelHelpers::FindSpaceChannelAndSectionForControl(ControlRig, ControlName, Sequencer.Get(), false /*bCreateIfNeeded*/);
	if (!SpaceChannelAndSection.SpaceChannel)
	{
		return SpaceKeys;
	}
	const UMovieScene* MovieScene = LevelSequence->GetMovieScene();
	const TMovieSceneChannelData<FMovieSceneControlRigSpaceBaseKey> Data = SpaceChannelAndSection.SpaceChannel->GetData();
	const TArrayView<const FFrameNumber> Times = Data.GetTimes();
	const TArrayView<const FMovieSceneControlRigSpaceBaseKey> Values = Data.GetValues();
	for (int32 Index = 0; Index < Times.Num() && Values.IsValidIndex(Index); ++Index)
	{
		FControlRigSpaceKey& SpaceKey = SpaceKeys.AddDefaulted_GetRef();
		SpaceKey.Frame = TimeUnit == EMovieSceneTimeUnit::DisplayRate
			? FFrameRate::TransformTime(FFrameTime(Times[Index]), MovieScene->GetTickResolution(), MovieScene->GetDisplayRate()).RoundToFrame()
			: Times[Index];
		switch (Values[Index].SpaceType)
		{
		case EMovieSceneControlRigSpaceType::Parent:
			SpaceKey.Space = URigHierarchy::GetDefaultParentKey();
			break;
		case EMovieSceneControlRigSpaceType::World:
			SpaceKey.Space = URigHierarchy::GetWorldSpaceReferenceKey();
			break;
		case EMovieSceneControlRigSpaceType::ControlRig:
			SpaceKey.Space = Values[Index].ControlRigElement;
			break;
		}
	}
	return SpaceKeys;
}

namespace UE::ControlRigEditor::SequencerLibraryScripting
{
	/** The spaces the level editor's space picker lists for a control after its default parent and world, with their labels. */
	static TArray<FRigElementKeyWithLabel> GatherAvailableSpaces(const UControlRig* ControlRig, const FRigElementKey& ControlKey)
	{
		TArray<FRigElementKeyWithLabel> Spaces;
		const URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
		const auto AddIfNew = [&Spaces, Hierarchy](const FRigElementKeyWithLabel& Space)
		{
			if (Space.Key.IsValid() && Space.Key != URigHierarchy::GetDefaultParentKey() && Space.Key != URigHierarchy::GetWorldSpaceReferenceKey()
				&& Hierarchy->Contains(Space.Key) && !Spaces.Contains(Space.Key))
			{
				Spaces.Add(Space);
			}
		};
		const FRigControlElementCustomization* Customization = ControlRig->GetControlCustomization(ControlKey);
		if (Customization)
		{
			for (const FRigElementKeyWithLabel& Space : Customization->AvailableSpaces)
			{
				AddIfNew(Space);
			}
		}
		if (const FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(ControlKey))
		{
			for (const FRigElementKeyWithLabel& Space : Hierarchy->MakeControlSettings(ControlElement).Customization.AvailableSpaces)
			{
				if (!Customization || !Customization->RemovedSpaces.Contains(Space.Key))
				{
					AddIfNew(Space);
				}
			}
		}
		return Spaces;
	}

	/** Sets the control's customization on the rig instance and notifies the hierarchy, as the level editor's space picker does. */
	static void SetControlCustomization(UControlRig* ControlRig, const FRigElementKey& ControlKey, const FRigControlElementCustomization& Customization)
	{
		ControlRig->SetControlCustomization(ControlKey, Customization);
		URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
		if (const FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(ControlKey))
		{
			FControlRigEditMode* EditMode = IsRunningCommandlet() ? nullptr : static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
			if (EditMode)
			{
				EditMode->SuspendHierarchyNotifs(true);
			}
			Hierarchy->Notify(ERigHierarchyNotification::ControlSettingChanged, ControlElement);
			if (EditMode)
			{
				EditMode->SuspendHierarchyNotifs(false);
			}
		}
	}

	/** Raises unless Space is a rig element other than world and the control's default parent. */
	static bool CheckListableSpace(const UControlRig* ControlRig, const FRigElementKey& ControlKey, const FRigElementKey& Space, const TCHAR* FunctionName)
	{
		const URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
		if (Space == URigHierarchy::GetDefaultParentKey() || Space == URigHierarchy::GetWorldSpaceReferenceKey() || Space == Hierarchy->GetDefaultParent(ControlKey))
		{
			RaiseError(FString::Printf(TEXT("%s: '%s' is always listed; only other rig elements can be added or removed"), FunctionName, *Space.ToString()));
			return false;
		}
		if (!Hierarchy->Contains(Space))
		{
			RaiseError(FString::Printf(TEXT("%s: Space '%s' does not exist in Control Rig '%s'"), FunctionName, *Space.ToString(), *ControlRig->GetName()));
			return false;
		}
		return true;
	}

	/** The track of a Control Rig in the focused sequence, for a control with rotation; raises and returns null otherwise. */
	static UMovieSceneControlRigParameterTrack* RequireRotationOrderTrack(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, bool bRequireWritable, const TCHAR* FunctionName)
	{
		if (!RequireFocusedSequencer(LevelSequence, FunctionName) || !Scripting::CheckMovieScene(LevelSequence, bRequireWritable, FunctionName))
		{
			return nullptr;
		}
		const FRigControlElement* ControlElement = RequireControl(ControlRig, ControlName, FunctionName);
		if (!ControlElement)
		{
			return nullptr;
		}
		const ERigControlType ControlType = ControlRig->GetHierarchy()->GetControlSettingsTopology(ControlElement).ControlType;
		if (ControlType != ERigControlType::Rotator && ControlType != ERigControlType::EulerTransform && ControlType != ERigControlType::Transform
			&& ControlType != ERigControlType::TransformNoScale)
		{
			RaiseError(FString::Printf(TEXT("%s: Control '%s' has no rotation"), FunctionName, *ControlName.ToString()));
			return nullptr;
		}
		UMovieSceneControlRigParameterTrack* Track = FControlRigSequencerHelpers::FindControlRigTrack(LevelSequence, ControlRig);
		if (!Track)
		{
			RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' has no track in the level sequence"), FunctionName, *ControlRig->GetName()));
		}
		return Track;
	}

	/** Sets or clears a control's rotation order override in its track, as the Anim Details dropdown does. */
	static void SetRotationOrderOverride(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TOptional<EEulerRotationOrder>& RotationOrder, const TCHAR* FunctionName)
	{
		UMovieSceneControlRigParameterTrack* Track = RequireRotationOrderTrack(LevelSequence, ControlRig, ControlName, true, FunctionName);
		if (!Track)
		{
			return;
		}
		if (ControlRig->IsAdditive())
		{
			RaiseError(FString::Printf(TEXT("%s: Layered Control Rig '%s' does not support rotation order overrides"), FunctionName, *ControlRig->GetName()));
			return;
		}
		const FScopedTransaction Transaction(LOCTEXT("SetRotationOrder_Transaction", "Set Control Rotation Order"), !GIsTransacting);
		Track->SetControlExplicitRotationOrder(ControlName, RotationOrder);
		if (const TSharedPtr<ISequencer> Sequencer = GetSequencerFromAsset())
		{
			Sequencer->RequestEvaluate();
		}
	}
}

TArray<FRigElementKey> UControlRigSequencerEditorLibrary::GetControlRigAvailableSpaces(UControlRig* ControlRig, FName ControlName)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	TArray<FRigElementKey> Spaces;
	if (RequireControl(ControlRig, ControlName, TEXT("GetControlRigAvailableSpaces")))
	{
		for (const FRigElementKeyWithLabel& Space : GatherAvailableSpaces(ControlRig, FRigElementKey(ControlName, ERigElementType::Control)))
		{
			Spaces.Add(Space.Key);
		}
	}
	return Spaces;
}

bool UControlRigSequencerEditorLibrary::AddControlRigAvailableSpace(UControlRig* ControlRig, FName ControlName, FRigElementKey Space)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("AddControlRigAvailableSpace");
	const FRigElementKey ControlKey(ControlName, ERigElementType::Control);
	if (!RequireControl(ControlRig, ControlName, FunctionName) || !CheckListableSpace(ControlRig, ControlKey, Space, FunctionName))
	{
		return false;
	}
	if (GatherAvailableSpaces(ControlRig, ControlKey).Contains(Space))
	{
		return false;
	}
	const FScopedTransaction Transaction(LOCTEXT("AddAvailableSpace_Transaction", "Add Space To Controls"), !GIsTransacting);
	ControlRig->Modify();
	const FRigControlElementCustomization* Existing = ControlRig->GetControlCustomization(ControlKey);
	FRigControlElementCustomization Customization = Existing ? *Existing : FRigControlElementCustomization();
	Customization.AvailableSpaces.Add(FRigElementKeyWithLabel(Space));
	Customization.RemovedSpaces.Remove(Space);
	SetControlCustomization(ControlRig, ControlKey, Customization);
	return true;
}

bool UControlRigSequencerEditorLibrary::RemoveControlRigAvailableSpace(UControlRig* ControlRig, FName ControlName, FRigElementKey Space)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("RemoveControlRigAvailableSpace");
	const FRigElementKey ControlKey(ControlName, ERigElementType::Control);
	if (!RequireControl(ControlRig, ControlName, FunctionName) || !CheckListableSpace(ControlRig, ControlKey, Space, FunctionName))
	{
		return false;
	}
	if (!GatherAvailableSpaces(ControlRig, ControlKey).Contains(Space))
	{
		return false;
	}
	const FScopedTransaction Transaction(LOCTEXT("RemoveAvailableSpace_Transaction", "Delete Space"), !GIsTransacting);
	ControlRig->Modify();
	const FRigControlElementCustomization* Existing = ControlRig->GetControlCustomization(ControlKey);
	FRigControlElementCustomization Customization = Existing ? *Existing : FRigControlElementCustomization();
	Customization.AvailableSpaces.RemoveAll([&Space](const FRigElementKeyWithLabel& Listed) { return Listed.Key == Space; });
	Customization.RemovedSpaces.AddUnique(Space);
	SetControlCustomization(ControlRig, ControlKey, Customization);
	return true;
}

void UControlRigSequencerEditorLibrary::SetControlRigAvailableSpacesOrder(UControlRig* ControlRig, FName ControlName, const TArray<FRigElementKey>& Spaces)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetControlRigAvailableSpacesOrder");
	const FRigElementKey ControlKey(ControlName, ERigElementType::Control);
	if (!RequireControl(ControlRig, ControlName, FunctionName))
	{
		return;
	}
	const TArray<FRigElementKeyWithLabel> Listed = GatherAvailableSpaces(ControlRig, ControlKey);
	TArray<FRigElementKeyWithLabel> Ordered;
	for (const FRigElementKey& Space : Spaces)
	{
		const FRigElementKeyWithLabel* ListedSpace = Listed.FindByPredicate([&Space](const FRigElementKeyWithLabel& InListed) { return InListed.Key == Space; });
		if (!ListedSpace || Ordered.Contains(Space))
		{
			break;
		}
		Ordered.Add(*ListedSpace);
	}
	if (Ordered.Num() != Spaces.Num() || Ordered.Num() != Listed.Num())
	{
		RaiseError(FString::Printf(TEXT("%s: Spaces must be the control's listed spaces in some order: %s"), FunctionName,
			*FString::JoinBy(Listed, TEXT(", "), [](const FRigElementKeyWithLabel& InListed) { return InListed.Key.ToString(); })));
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("MoveAvailableSpaces_Transaction", "Move Space"), !GIsTransacting);
	ControlRig->Modify();
	const FRigControlElementCustomization* Existing = ControlRig->GetControlCustomization(ControlKey);
	FRigControlElementCustomization Customization;
	Customization.AvailableSpaces = Ordered;
	if (Existing)
	{
		Customization.RemovedSpaces = Existing->RemovedSpaces;
		for (const FRigElementKeyWithLabel& ExistingSpace : Existing->AvailableSpaces)
		{
			if (!Customization.AvailableSpaces.Contains(ExistingSpace.Key))
			{
				Customization.AvailableSpaces.Add(ExistingSpace);
			}
		}
	}
	SetControlCustomization(ControlRig, ControlKey, Customization);
}

FControlRigRotationOrder UControlRigSequencerEditorLibrary::GetControlRigRotationOrder(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName)
{
	FControlRigRotationOrder RotationOrder;
	if (const UMovieSceneControlRigParameterTrack* Track = UE::ControlRigEditor::SequencerLibraryScripting::RequireRotationOrderTrack(LevelSequence, ControlRig, ControlName, false, TEXT("GetControlRigRotationOrder")))
	{
		const TOptional<EEulerRotationOrder> Override = Track->GetControlRotationOrderOverride(ControlName);
		RotationOrder.bHasOverride = Override.IsSet();
		RotationOrder.Override = Override.Get(EEulerRotationOrder::XYZ);
		const TOptional<EEulerRotationOrder> Authored = Track->GetControlRotationOrderAssetDefault(ControlName);
		RotationOrder.bHasAuthoredOrder = Authored.IsSet();
		RotationOrder.AuthoredOrder = Authored.Get(EEulerRotationOrder::XYZ);
	}
	return RotationOrder;
}

void UControlRigSequencerEditorLibrary::SetControlRigRotationOrderOverride(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, EEulerRotationOrder RotationOrder)
{
	UE::ControlRigEditor::SequencerLibraryScripting::SetRotationOrderOverride(LevelSequence, ControlRig, ControlName, RotationOrder, TEXT("SetControlRigRotationOrderOverride"));
}

void UControlRigSequencerEditorLibrary::ClearControlRigRotationOrderOverride(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName)
{
	UE::ControlRigEditor::SequencerLibraryScripting::SetRotationOrderOverride(LevelSequence, ControlRig, ControlName, TOptional<EEulerRotationOrder>(), TEXT("ClearControlRigRotationOrderOverride"));
}

namespace UE::ControlRigEditor::SequencerLibraryScripting
{
	/** Returns the open Sequencer when the track's sequence is its focused sequence, otherwise null. */
	static TSharedPtr<ISequencer> GetSequencerFocusedOnTrack(const UMovieSceneTrack* Track)
	{
		TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() ? GetSequencerFromAsset() : nullptr;
		if (Sequencer.IsValid() && Sequencer->GetFocusedMovieSceneSequence() != Track->GetTypedOuter<UMovieSceneSequence>())
		{
			Sequencer.Reset();
		}
		return Sequencer;
	}

	/** Returns the skeletal mesh component bound to the track's binding when the track's sequence is focused in Sequencer, otherwise null. */
	static USkeletalMeshComponent* FindTrackSkeletalMeshComponent(const UMovieSceneTrack* Track)
	{
		const TSharedPtr<ISequencer> Sequencer = GetSequencerFocusedOnTrack(Track);
		const UMovieScene* MovieScene = Track->GetTypedOuter<UMovieScene>();
		FGuid BindingID;
		if (!Sequencer.IsValid() || !MovieScene || !MovieScene->FindTrackBinding(*Track, BindingID))
		{
			return nullptr;
		}
		for (const TWeakObjectPtr<>& BoundObject : Sequencer->FindBoundObjects(BindingID, Sequencer->GetFocusedTemplateID()))
		{
			USkeleton* Skeleton = nullptr;
			USkeletalMeshComponent* SkeletalMeshComponent = nullptr;
			AcquireSkeletonAndSkelMeshCompFromObject(BoundObject.Get(), &Skeleton, &SkeletalMeshComponent);
			if (SkeletalMeshComponent)
			{
				return SkeletalMeshComponent;
			}
		}
		return nullptr;
	}

	/** Gives the rig a new object binding, bound to the skeletal mesh component when there is one, as AddControlRigToBinding does. */
	static void SetControlRigObjectBinding(UControlRig* ControlRig, USkeletalMeshComponent* SkeletalMeshComponent)
	{
		ControlRig->SetObjectBinding(MakeShared<FControlRigObjectBinding>());
		if (SkeletalMeshComponent)
		{
			ControlRig->GetObjectBinding()->BindToObject(SkeletalMeshComponent);
			ControlRig->GetDataSourceRegistry()->RegisterDataSource(UControlRig::OwnerComponent, SkeletalMeshComponent);
		}
	}

	/** Moves the track editor binding and Animation Mode of the Sequencer from one rig to the other; either rig may be null. */
	static void MoveControlRigBinding(const TSharedPtr<ISequencer>& Sequencer, UControlRig* FromControlRig, UControlRig* ToControlRig)
	{
		if (!Sequencer.IsValid())
		{
			return;
		}
		if (FromControlRig)
		{
			FromControlRig->ClearControlSelection();
			Sequencer->ObjectImplicitlyRemoved(FromControlRig);
		}
		FControlRigEditMode* ControlRigEditMode = IsRunningCommandlet() ? nullptr
			: static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
		if (ControlRigEditMode)
		{
			if (FromControlRig)
			{
				ControlRigEditMode->ReplaceControlRig(FromControlRig, ToControlRig);
			}
			else
			{
				ControlRigEditMode->AddControlRigObject(ToControlRig, Sequencer);
			}
		}
		if (ToControlRig)
		{
			Sequencer->ObjectImplicitlyAdded(ToControlRig);
		}
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	}

	/** When the track's sequence is focused, moves the track editor binding and Animation Mode from one rig to the other. */
	static void MoveControlRigBinding(UMovieSceneControlRigParameterTrack* Track, UControlRig* FromControlRig, UControlRig* ToControlRig)
	{
		MoveControlRigBinding(Track ? GetSequencerFocusedOnTrack(Track) : nullptr, FromControlRig, ToControlRig);
	}

	/**
	 * Undo record for ReplaceTrackControlRig: once undo or redo has put a rig back on the track, rebinds the track's rig delegates and
	 * runs MoveControlRigBinding to it. The two records of a replace share BoundControlRig so the move runs once.
	 */
	class FReplaceControlRigBindingChange final : public FCommandChange
	{
	public:
		FReplaceControlRigBindingChange(UMovieSceneControlRigParameterTrack* InTrack, UControlRig* InOldControlRig, UControlRig* InNewControlRig,
			const TSharedRef<TWeakObjectPtr<UControlRig>>& InBoundControlRig)
			: WeakTrack(InTrack)
			, WeakOldControlRig(InOldControlRig)
			, WeakNewControlRig(InNewControlRig)
			, BoundControlRig(InBoundControlRig)
		{
		}

		virtual void Apply(UObject* Object) override
		{
			MoveBinding(WeakOldControlRig.Get(), WeakNewControlRig.Get());
		}

		virtual void Revert(UObject* Object) override
		{
			MoveBinding(WeakNewControlRig.Get(), WeakOldControlRig.Get());
		}

		virtual FString ToString() const override
		{
			return TEXT("Replace Control Rig binding");
		}

	private:
		/** Moves the binding to ToControlRig when the track holds it and the binding is not on it yet. */
		void MoveBinding(UControlRig* FromControlRig, UControlRig* ToControlRig)
		{
			UMovieSceneControlRigParameterTrack* Track = WeakTrack.Get();
			if (Track && Track->GetControlRig() == ToControlRig && BoundControlRig->Get() != ToControlRig)
			{
				*BoundControlRig = ToControlRig;
				if (FromControlRig)
				{
					FromControlRig->OnPreConstruction_AnyThread().RemoveAll(Track);
					FromControlRig->OnPostConstruction_AnyThread().RemoveAll(Track);
				}
				Track->BindControlRigDelegates();
				MoveControlRigBinding(Track, FromControlRig, ToControlRig);
			}
		}

		TWeakObjectPtr<UMovieSceneControlRigParameterTrack> WeakTrack;
		TWeakObjectPtr<UControlRig> WeakOldControlRig;
		TWeakObjectPtr<UControlRig> WeakNewControlRig;
		TSharedRef<TWeakObjectPtr<UControlRig>> BoundControlRig;
	};

	/**
	 * Puts NewControlRig on the track and moves the control selection to it; when the track's sequence is focused, also moves the
	 * Sequencer binding and Animation Mode. Inside a transaction it records the track, its sections and the binding move for undo.
	 */
	static void ReplaceTrackControlRig(UMovieSceneControlRigParameterTrack* Track, UControlRig* NewControlRig, bool bRecreateChannels)
	{
		UControlRig* OldControlRig = Track->GetControlRig();
		UMovieScene* MovieScene = GUndo ? Track->GetTypedOuter<UMovieScene>() : nullptr;
		const TSharedRef<TWeakObjectPtr<UControlRig>> BoundControlRig = MakeShared<TWeakObjectPtr<UControlRig>>(NewControlRig);
		if (MovieScene)
		{
			// Snapshots the movie scene, then stores the binding record that undo runs after the track is restored.
			MovieScene->Modify();
			GUndo->StoreUndo(MovieScene, MakeUnique<FReplaceControlRigBindingChange>(Track, OldControlRig, NewControlRig, BoundControlRig));
		}
		const TSharedPtr<ISequencer> Sequencer = GetSequencerFocusedOnTrack(Track);
		TArray<FName> SelectedControls;
		if (OldControlRig)
		{
			SelectedControls = OldControlRig->CurrentControlSelection();
			OldControlRig->ClearControlSelection();
		}
		// Bind a rig with no bound object to the track's skeletal mesh and re-run its construction with it.
		const TSharedPtr<IControlRigObjectBinding> ObjectBinding = NewControlRig->GetObjectBinding();
		if (!ObjectBinding.IsValid() || !ObjectBinding->GetBoundObject())
		{
			if (USkeletalMeshComponent* SkeletalMeshComponent = FindTrackSkeletalMeshComponent(Track))
			{
				SetControlRigObjectBinding(NewControlRig, SkeletalMeshComponent);
				NewControlRig->Initialize();
			}
		}

		Track->Modify();
		for (UMovieSceneSection* Section : Track->GetAllSections())
		{
			Section->Modify();
		}
		Track->ReplaceControlRig(NewControlRig, bRecreateChannels);
		// Re-run construction with the track's construction handlers bound, which apply its settings and rotation order overrides.
		NewControlRig->RequestConstruction();
		NewControlRig->Evaluate_AnyThread();
		CacheTrackChannelProxies(Track);

		// Binds the new rig to the track editor, which keys its control changes, and to Animation Mode.
		MoveControlRigBinding(Sequencer, OldControlRig, NewControlRig);
		for (const FName& ControlName : SelectedControls)
		{
			if (NewControlRig->FindControl(ControlName))
			{
				NewControlRig->SelectControl(ControlName, true);
			}
		}
		if (MovieScene)
		{
			// Stores the binding record that redo runs after the track is restored.
			GUndo->StoreUndo(MovieScene, MakeUnique<FReplaceControlRigBindingChange>(Track, OldControlRig, NewControlRig, BoundControlRig));
		}
	}
}

UControlRig* UControlRigSequencerEditorLibrary::ReplaceControlRigFromReference(UMovieSceneControlRigParameterTrack* InTrack, const FControlRigAssetStrongReference& InRef)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("ReplaceControlRigFromReference");

	UMovieSceneControlRigParameterTrack* Track = RequireControlRigTrack(InTrack, true, FunctionName);
	if (!Track)
	{
		return nullptr;
	}
	if (!InRef.IsValid() || !InRef.GetRigClass() || !InRef.GetRigClass()->IsChildOf(UControlRig::StaticClass()))
	{
		RaiseError(FString::Printf(TEXT("%s: The Control Rig reference is not a valid Control Rig class or asset"), FunctionName));
		return nullptr;
	}
	UControlRig* OldControlRig = Track->GetControlRig();
	const bool bIsLayered = OldControlRig && OldControlRig->IsAdditive();
	if (bIsLayered && InRef.GetBlueprintClass() != UFKControlRig::StaticClass() && !InRef.GetSupportedEvents().Contains(FRigUnit_InverseExecution::EventName))
	{
		RaiseError(FString::Printf(TEXT("%s: Track '%s' is layered and '%s' has no backwards solve event"), FunctionName, *Track->GetName(), *InRef.GetName()));
		return nullptr;
	}
	if (!UE::ControlRigEditor::Scripting::CheckAssetReference(Track, UE::ControlRigEditor::Scripting::GetRigReferenceAsset(InRef), FunctionName))
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("ReplaceControlRig_Transaction", "Replace Control Rig"), !GIsTransacting);
	FString ObjectName = InRef.GetName();
	ObjectName.RemoveFromEnd(TEXT("_C"));
	UControlRig* NewControlRig = InRef.CreateInstance(Track, MakeUniqueObjectName(Track, InRef.GetRigClass(), FName(*ObjectName)), RF_Transactional);
	if (!NewControlRig)
	{
		Transaction.Cancel();
		RaiseError(FString::Printf(TEXT("%s: Failed to create a Control Rig instance for '%s'"), FunctionName, *ObjectName));
		return nullptr;
	}
	if (UFKControlRig* FKControlRig = Cast<UFKControlRig>(NewControlRig))
	{
		if (const UFKControlRig* OldFKControlRig = Cast<UFKControlRig>(OldControlRig))
		{
			FKControlRig->SetApplyMode(OldFKControlRig->GetApplyMode());
		}
		else if (bIsLayered)
		{
			FKControlRig->SetApplyMode(EControlRigFKRigExecuteMode::Additive);
		}
	}
	else
	{
		NewControlRig->SetIsAdditive(bIsLayered);
	}

	// Binds the track binding's skeletal mesh component before Initialize, as AddControlRigToBinding does.
	USkeletalMeshComponent* SkeletalMeshComponent = FindTrackSkeletalMeshComponent(Track);
	SetControlRigObjectBinding(NewControlRig, SkeletalMeshComponent);
	// Initializes class rigs, and asset rigs bound to a component (CreateInstance initialized the others).
	if (InRef.GetBlueprintClass() || SkeletalMeshComponent)
	{
		NewControlRig->Initialize();
	}
	NewControlRig->Evaluate_AnyThread();

	const bool bSourceChanged = !OldControlRig || OldControlRig->GetAssetReference() != NewControlRig->GetAssetReference();
	ReplaceTrackControlRig(Track, NewControlRig, bSourceChanged);
	// Names the track after the new rig, as AddControlRigToBinding does.
	if (bSourceChanged)
	{
		Track->SetTrackName(FName(*ObjectName));
		Track->SetDisplayName(FText::FromString(bIsLayered ? ObjectName + TEXT(" (Layered)") : ObjectName));
		UControlRigSequencerEditorLibrary::MarkLayeredModeOnTrackDisplay(Track);
	}
	return NewControlRig;
}

bool UControlRigSequencerEditorLibrary::ReplaceControlRig(UMovieSceneTrack* InTrack, UControlRig* InControlRig)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("ReplaceControlRig");
	if (InControlRig == nullptr || InTrack == nullptr)
	{
		RaiseError(TEXT("ReplaceControlRig: The Control Rig and the track must not be null"));
		return false;
	}
	UMovieSceneControlRigParameterTrack* CRTrack = RequireControlRigTrack(InTrack, true, FunctionName);
	if (!CRTrack)
	{
		return false;
	}
	const UControlRig* OldControlRig = CRTrack->GetControlRig();
	if (OldControlRig == InControlRig)
	{
		RaiseError(TEXT("ReplaceControlRig: That Control Rig is already on the track"));
		return false;
	}
	const UMovieSceneControlRigParameterTrack* OwnerTrack = InControlRig->GetTypedOuter<UMovieSceneControlRigParameterTrack>();
	if (OwnerTrack && OwnerTrack != CRTrack && OwnerTrack->GetControlRig() == InControlRig)
	{
		RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' is on another track, '%s'"), FunctionName, *InControlRig->GetName(), *OwnerTrack->GetName()));
		return false;
	}
	// Checks that the rig's current outer, which the track renames the rig out of, is writable.
	if (!UE::ControlRigEditor::Scripting::CheckAccess(InControlRig->GetOuter(), true, FunctionName, TEXT("The Control Rig has no outer")))
	{
		return false;
	}
	if (OldControlRig && OldControlRig->IsAdditive() != InControlRig->IsAdditive())
	{
		RaiseError(FString::Printf(TEXT("%s: Track '%s' is %s but Control Rig '%s' is not"), FunctionName, *CRTrack->GetName(),
			OldControlRig->IsAdditive() ? TEXT("layered") : TEXT("absolute"), *InControlRig->GetName()));
		return false;
	}
	if (!UE::ControlRigEditor::Scripting::CheckAssetReference(CRTrack, UE::ControlRigEditor::Scripting::GetRigReferenceAsset(InControlRig->GetAssetReference()), FunctionName))
	{
		return false;
	}
	const FScopedTransaction Transaction(LOCTEXT("ReplaceControlRig_Transaction", "Replace Control Rig"), !GIsTransacting);
	ReplaceTrackControlRig(CRTrack, InControlRig, true /*bRecreateChannels*/);
	return true;
}

bool UControlRigSequencerEditorLibrary::RenameControlRigControlChannels(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& InOldControlNames, const TArray<FName>& InNewControlNames)
{
	if (LevelSequence == nullptr || ControlRig == nullptr)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("RenameControlRigControlChannels: The level sequence and Control Rig must not be null"));
		return false;
	}
	if (InOldControlNames.Num() != InNewControlNames.Num() || InOldControlNames.Num() < 1)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("RenameControlRigControlChannels: InOldControlNames and InNewControlNames must be non-empty and the same length"));
		return false;
	}
	for (const FName& NewName : InNewControlNames)
	{
		if (ControlRig->FindControl(NewName) == nullptr)
		{
			const FString StringName = NewName.ToString();
			UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("RenameControlRigControlChannels: New control name '%s' does not exist on the Control Rig"), *(StringName)));
			return false;
		}
	}
	bool bValid = false;

	const UMovieScene* MovieScene = UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("RenameControlRigControlChannels"));
	if (MovieScene)
	{
		const TArray<FMovieSceneBinding>& Bindings = MovieScene->GetBindings();
		for (const FMovieSceneBinding& Binding : Bindings)
		{
			TArray<UMovieSceneTrack*> Tracks = MovieScene->FindTracks(UMovieSceneControlRigParameterTrack::StaticClass(), Binding.GetObjectGuid(), NAME_None);
			for (UMovieSceneTrack* AnyOleTrack : Tracks)
			{
				UMovieSceneControlRigParameterTrack* Track = Cast<UMovieSceneControlRigParameterTrack>(AnyOleTrack);
				if (Track && Track->GetControlRig() == ControlRig)
				{
					Track->Modify();
					bValid = true;
					for (int32 Index = 0; Index < InOldControlNames.Num(); ++Index)
					{
						Track->RenameParameterName(InOldControlNames[Index], InNewControlNames[Index]);
					}
					UE::ControlRigEditor::SequencerLibraryScripting::CacheTrackChannelProxies(Track);
				}
			}
		}
		if (!bValid)
		{
			UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("RenameControlRigControlChannels: Control Rig '%s' has no track in level sequence '%s'"), *ControlRig->GetName(), *LevelSequence->GetName()));
		}
	}
	return bValid;
}

FRigElementKey UControlRigSequencerEditorLibrary::GetDefaultParentKey()
{
	return URigHierarchy::GetDefaultParentKey();
}

FRigElementKey UControlRigSequencerEditorLibrary::GetWorldSpaceReferenceKey()
{
	return URigHierarchy::GetWorldSpaceReferenceKey();
}

void UControlRigSequencerEditorLibrary::SetControlRigPriorityOrder(UMovieSceneTrack* InTrack, int32 PriorityOrder)
{
	UMovieSceneControlRigParameterTrack* ParameterTrack = UE::ControlRigEditor::SequencerLibraryScripting::RequireControlRigTrack(InTrack, true, TEXT("SetControlRigPriorityOrder"));
	if (!ParameterTrack)
	{
		return;
	}
	if (PriorityOrder < 0)
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetControlRigPriorityOrder: PriorityOrder %d is negative; it must be 0 or greater"), PriorityOrder));
		return;
	}

	ParameterTrack->SetPriorityOrder(PriorityOrder);
}

int32 UControlRigSequencerEditorLibrary::GetControlRigPriorityOrder(UMovieSceneTrack* InTrack)
{
	UMovieSceneControlRigParameterTrack* ParameterTrack = UE::ControlRigEditor::SequencerLibraryScripting::RequireControlRigTrack(InTrack, false, TEXT("GetControlRigPriorityOrder"));
	if (!ParameterTrack)
	{
		return INDEX_NONE;
	}
	return 	ParameterTrack->GetPriorityOrder();

}

bool UControlRigSequencerEditorLibrary::GetControlsMask(UMovieSceneSection* InSection, FName ControlName)
{
	UMovieSceneControlRigParameterSection* ParameterSection = UE::ControlRigEditor::SequencerLibraryScripting::RequireControlRigSection(InSection, false, TEXT("GetControlsMask"));
	if (!ParameterSection)
	{
		return false;
	}
	
	UControlRig* ControlRig = Cast<UControlRig>(ParameterSection->GetControlRig());
	if (!ControlRig)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("GetControlsMask: The section has no Control Rig"));
		return false;
	}
	return ParameterSection->GetControlNameMask(ControlName);
}

void UControlRigSequencerEditorLibrary::SetControlsMask(UMovieSceneSection* InSection, const TArray<FName>& ControlNames, bool bVisible)
{
	UMovieSceneControlRigParameterSection* ParameterSection = UE::ControlRigEditor::SequencerLibraryScripting::RequireControlRigSection(InSection, true, TEXT("SetControlsMask"));
	if (!ParameterSection)
	{
		return;
	}

	UControlRig* ControlRig = Cast<UControlRig>(ParameterSection->GetControlRig());
	if (!ControlRig)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("SetControlsMask: The section has no Control Rig"));
		return;
	}

	ParameterSection->Modify();
	constexpr bool bReconstructChannelProxy = false;
	for (const FName& ControlName : ControlNames)
	{
		ParameterSection->SetControlNameMask(ControlName, bVisible, bReconstructChannelProxy);
	}
	ParameterSection->ReconstructChannelProxy();
	// Caches the reconstructed channel proxy, which rebuilds the control channel map for keying.
	ParameterSection->GetChannelProxy();
	const TSharedPtr<ISequencer> Sequencer = GetSequencerFromAsset();
	if (Sequencer && Sequencer->GetFocusedMovieSceneSequence() == ParameterSection->GetTypedOuter<UMovieSceneSequence>())
	{
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	}
}

void UControlRigSequencerEditorLibrary::ClearSelection()
{
	FControlRigEditMode* ControlRigEditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("ClearSelection"));
	if (ControlRigEditMode)
	{
		ControlRigEditMode->ClearSelection();
	}
}

void UControlRigSequencerEditorLibrary::FrameSelection()
{
	FControlRigEditMode* ControlRigEditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("FrameSelection"));
	if (ControlRigEditMode)
	{
		ControlRigEditMode->FrameSelection();
	}
}

void UControlRigSequencerEditorLibrary::SelectMirroredControls()
{
	FControlRigEditMode* ControlRigEditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("SelectMirroredControls"));
	if (ControlRigEditMode)
	{
		ControlRigEditMode->SelectMirroredControls();
	}
}

void UControlRigSequencerEditorLibrary::AddMirroredControlsToSelection()
{
	FControlRigEditMode* ControlRigEditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("AddMirroredControlsToSelection"));
	if (ControlRigEditMode)
	{
		ControlRigEditMode->AddMirroredControlsToSelection();
	}
}

void UControlRigSequencerEditorLibrary::MirrorSelectedControls()
{
	FControlRigEditMode* ControlRigEditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("MirrorSelectedControls"));
	if (ControlRigEditMode)
	{
		ControlRigEditMode->MirrorSelectedControls();
	}
}

void UControlRigSequencerEditorLibrary::ZeroTransforms(bool bSelectionOnly, bool bIncludeChannels)
{
	FControlRigEditMode* ControlRigEditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("ZeroTransforms"));
	if (ControlRigEditMode)
	{
		ControlRigEditMode->ZeroTransforms(bSelectionOnly, bIncludeChannels);
	}
}

void UControlRigSequencerEditorLibrary::InvertInputPose(bool bSelectionOnly, bool bIncludeChannels)
{
	FControlRigEditMode* ControlRigEditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("InvertInputPose"));
	if (ControlRigEditMode)
	{
		ControlRigEditMode->InvertInputPose(bSelectionOnly, bIncludeChannels);
	}
}

void UControlRigSequencerEditorLibrary::BakeInvertedPose(ULevelSequence* LevelSequence, UControlRig* ControlRig)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("BakeInvertedPose");
	const TSharedPtr<ISequencer> Sequencer = SequencerLibraryScripting::RequireFocusedSequencer(LevelSequence, FunctionName);
	if (!Sequencer || !Scripting::CheckMovieScene(LevelSequence, true, FunctionName) || !Scripting::CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null")))
	{
		return;
	}
	UMovieSceneControlRigParameterTrack* Track = FControlRigSequencerHelpers::FindControlRigTrack(LevelSequence, ControlRig);
	if (!Track)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' has no track in the level sequence"), FunctionName, *ControlRig->GetName()));
		return;
	}
	if (!Scripting::CheckAccess(Track, true, FunctionName, TEXT("The Control Rig track is null")))
	{
		return;
	}
	// Checks every section a control keys into.
	TArray<UMovieSceneSection*> SectionsToKey;
	for (const FRigControlElement* Control : ControlRig->GetAvailableControls())
	{
		if (UMovieSceneSection* Section = Track->GetSectionToKey(Control->GetFName()))
		{
			SectionsToKey.AddUnique(Section);
		}
	}
	if (UMovieSceneSection* Section = Track->GetSectionToKey())
	{
		SectionsToKey.AddUnique(Section);
	}
	if (SectionsToKey.IsEmpty())
	{
		SectionsToKey = Track->GetAllSections();
	}
	for (UMovieSceneSection* Section : SectionsToKey)
	{
		if (!Scripting::CheckAccess(Section, true, FunctionName, TEXT("The Control Rig section is null")))
		{
			return;
		}
	}
	if (!ControlRig->IsAdditive())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' is not layered"), FunctionName, *ControlRig->GetName()));
		return;
	}
	if (ControlRig->IsA<UFKControlRig>())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' is an FK Control Rig, which has no Bake Inverted Pose"), FunctionName, *ControlRig->GetName()));
		return;
	}
	const TSharedPtr<IControlRigObjectBinding> ObjectBinding = ControlRig->GetObjectBinding();
	if (!ObjectBinding || !Cast<USkeletalMeshComponent>(ObjectBinding->GetBoundObject()))
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' is not bound to a skeletal mesh component"), FunctionName, *ControlRig->GetName()));
		return;
	}
	FControlRigParameterTrackEditor* TrackEditor = FControlRigParameterTrackEditor::CurrentEditor;
	if (!TrackEditor || TrackEditor->GetSequencer() != Sequencer)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The focused Sequencer has no Control Rig track editor"), FunctionName));
		return;
	}
	TrackEditor->BakeInvertedPose(ControlRig, Track);
}

void UControlRigSequencerEditorLibrary::MirrorUnselectedControls()
{
	FControlRigEditMode* ControlRigEditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("MirrorUnselectedControls"));
	if (ControlRigEditMode)
	{
		ControlRigEditMode->MirrorUnselectedControls();
	}
}

void UControlRigSequencerEditorLibrary::OpenPoseLibraryTab()
{
	FControlRigEditMode* ControlRigEditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("OpenPoseLibraryTab"));
	if (ControlRigEditMode)
	{
		ControlRigEditMode->OpenPoseLibraryTab();
	}
}

void UControlRigSequencerEditorLibrary::ClosePoseLibraryTab()
{
	FControlRigEditMode* ControlRigEditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("ClosePoseLibraryTab"));
	if (ControlRigEditMode)
	{
		ControlRigEditMode->ClosePoseLibraryTab();
	}
}

void UControlRigSequencerEditorLibrary::KeyControls(UMovieSceneSection* InSection, const TArray<FName>& ControlNames)
{
	TSharedPtr<ISequencer> Sequencer = GetSequencerFromAsset();
	if (Sequencer.IsValid() == false)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("KeyControls: No level sequence is open in Sequencer"));
		return;
	}
	FFrameNumber FrameNumber = Sequencer->GetLocalTime().Time.GetFrame();
	TArray<FFrameNumber> Frames;
	Frames.Add(FrameNumber);
	UControlRigSequencerEditorLibrary::KeyControlsAtFrames(InSection, ControlNames, Frames, EMovieSceneTimeUnit::TickResolution);
}

void UControlRigSequencerEditorLibrary::KeyControlsAtFrames(UMovieSceneSection* InSection, const TArray<FName>& ControlNames, const TArray<FFrameNumber>& InTimes, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::AIE;
	using namespace UE::MovieScene;
	using namespace UE::Sequencer;

	UMovieSceneControlRigParameterSection* ParameterSection = Cast<UMovieSceneControlRigParameterSection>(InSection);
	if (!ParameterSection)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("KeyControlsAtFrames: The section is not a Control Rig section"));
		return;
	}

	UControlRig* ControlRig = Cast<UControlRig>(ParameterSection->GetControlRig());
	if (!ControlRig)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("KeyControlsAtFrames: The section has no Control Rig"));
		return;
	}

	TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() ? GetSequencerFromAsset() : nullptr;
	if (Sequencer.IsValid() == false)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("KeyControlsAtFrames: No level sequence is open in Sequencer"));
		return;
	}
	if (!UE::ControlRigEditor::Scripting::CheckAccess(ParameterSection, true, TEXT("KeyControlsAtFrames"), TEXT("The section is null")))
	{
		return;
	}
	if (InTimes.Num() == 0)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("KeyControlsAtFrames: AtTimes is empty"));
		return;
	}
	{
		TArray<FString> MissingControls;
		for (const FName& ControlName : ControlNames)
		{
			if (!ControlRig->FindControl(ControlName))
			{
				MissingControls.Add(ControlName.ToString());
			}
		}
		if (MissingControls.Num() > 0)
		{
			UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("KeyControlsAtFrames: Controls do not exist on Control Rig '%s': %s"), *ControlRig->GetName(), *FString::Join(MissingControls, TEXT(", "))));
			return;
		}
	}
	const FScopedTransaction Transaction(LOCTEXT("KeyControlFrames_Transaction", "Key Controls"));

	ParameterSection->Modify();
	EMovieSceneKeyInterpolation DefaultInterpolation = Sequencer->GetKeyInterpolation();
	FMovieSceneChannelProxy& ChannelProxy = InSection->GetChannelProxy();

	FFrameRate TickResolution = Sequencer->GetFocusedTickResolution();
	FFrameRate DisplayRate = Sequencer->GetFocusedDisplayRate();

	for (FFrameNumber FrameNumber : InTimes)
	{
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			FrameNumber = FFrameRate::TransformTime(FFrameTime(FrameNumber, 0), DisplayRate, TickResolution).RoundToFrame();
		}

		for (const FName& ControlName : ControlNames)
		{
			if (FRigControlElement* Control = ControlRig->FindControl(ControlName))
			{
				int32 StartIndex = 0, EndIndex = 0;
				if (FControlRigKeys::GetStartEndIndicesForControl(ParameterSection, Control, StartIndex, EndIndex))
				{
					FControlRigInteractionScope InteractionScope(ControlRig, Control->GetKey());

					const FControlSettingsTopology& ControlSettings = ControlRig->GetHierarchy()->GetControlSettingsTopology(Control);
					switch (ControlSettings.ControlType)
					{
						case ERigControlType::Bool:
						{
							if (const FMovieSceneChannelEntry* ChannelEntry = ChannelProxy.FindEntry(FMovieSceneBoolChannel::StaticStruct()->GetFName()))
							{
								TArrayView<FMovieSceneBoolChannel*> Channels = ParameterSection->GetChannelProxy().GetChannels<FMovieSceneBoolChannel>();
								SetCurrentKeys<FMovieSceneBoolChannel, bool>(Channels, StartIndex, EndIndex, DefaultInterpolation, FrameNumber);
							}
							break;
						}
						case ERigControlType::Integer:
						{
							if (ControlSettings.ControlEnum)
							{
								if (const FMovieSceneChannelEntry* ChannelEntry = ChannelProxy.FindEntry(FMovieSceneByteChannel::StaticStruct()->GetFName()))
								{
									TArrayView<FMovieSceneByteChannel*> Channels = ParameterSection->GetChannelProxy().GetChannels<FMovieSceneByteChannel>();
									SetCurrentKeys<FMovieSceneByteChannel, uint8>(Channels, StartIndex, EndIndex, DefaultInterpolation, FrameNumber);
								}
							}
							else
							{
								if (const FMovieSceneChannelEntry* ChannelEntry = ChannelProxy.FindEntry(FMovieSceneIntegerChannel::StaticStruct()->GetFName()))
								{
									TArrayView<FMovieSceneIntegerChannel*> Channels = ParameterSection->GetChannelProxy().GetChannels<FMovieSceneIntegerChannel>();
									SetCurrentKeys<FMovieSceneIntegerChannel, int32>(Channels, StartIndex, EndIndex, DefaultInterpolation, FrameNumber);
								}

							}
							break;
						}
						case ERigControlType::Float:
						case ERigControlType::ScaleFloat:
						case ERigControlType::Vector2D:
						case ERigControlType::Position:
						case ERigControlType::Scale:
						case ERigControlType::Rotator:
						case ERigControlType::Transform:
						case ERigControlType::TransformNoScale:
						case ERigControlType::EulerTransform:
						default:
						{
							if (const FMovieSceneChannelEntry* ChannelEntry = ChannelProxy.FindEntry(FMovieSceneFloatChannel::StaticStruct()->GetFName()))
							{
								TArrayView<FMovieSceneFloatChannel*> Channels = ParameterSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
								SetCurrentKeys<FMovieSceneFloatChannel, float>(Channels, StartIndex, EndIndex, DefaultInterpolation, FrameNumber);
							}
							break;
						}
					}
				}
			}
		}
	}
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
}

void UControlRigSequencerEditorLibrary::ShowAllControls(UMovieSceneSection* InSection)
{
	UMovieSceneControlRigParameterSection* ParameterSection = Cast<UMovieSceneControlRigParameterSection>(InSection);
	if (!ParameterSection)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("ShowAllControls: The section is not a Control Rig section"));
		return;
	}

	ParameterSection->Modify();
	ParameterSection->FillControlNameMask(true);
	ParameterSection->GetChannelProxy();
}

void UControlRigSequencerEditorLibrary::HideAllControls(UMovieSceneSection* InSection)
{
	UMovieSceneControlRigParameterSection* ParameterSection = Cast<UMovieSceneControlRigParameterSection>(InSection);
	if (!ParameterSection)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("HideAllControls: The section is not a Control Rig section"));
		return;
	}

	ParameterSection->Modify();
	ParameterSection->FillControlNameMask(false);
	ParameterSection->GetChannelProxy();
}

namespace UE::ControlRigEditor::SequencerLibraryDetail
{
/** Each script mask field and the transform channel it stands for. */
static const TPair<bool FControlRigSectionTransformMask::*, EMovieSceneTransformChannel> TransformMaskFields[] =
{
	{ &FControlRigSectionTransformMask::bTranslationX, EMovieSceneTransformChannel::TranslationX },
	{ &FControlRigSectionTransformMask::bTranslationY, EMovieSceneTransformChannel::TranslationY },
	{ &FControlRigSectionTransformMask::bTranslationZ, EMovieSceneTransformChannel::TranslationZ },
	{ &FControlRigSectionTransformMask::bRotationX, EMovieSceneTransformChannel::RotationX },
	{ &FControlRigSectionTransformMask::bRotationY, EMovieSceneTransformChannel::RotationY },
	{ &FControlRigSectionTransformMask::bRotationZ, EMovieSceneTransformChannel::RotationZ },
	{ &FControlRigSectionTransformMask::bScaleX, EMovieSceneTransformChannel::ScaleX },
	{ &FControlRigSectionTransformMask::bScaleY, EMovieSceneTransformChannel::ScaleY },
	{ &FControlRigSectionTransformMask::bScaleZ, EMovieSceneTransformChannel::ScaleZ },
	{ &FControlRigSectionTransformMask::bWeight, EMovieSceneTransformChannel::Weight },
};

/** The open Sequencer when it is focused on the sequence that owns InSection, otherwise null. */
static TSharedPtr<ISequencer> GetSequencerFocusedOn(const UMovieSceneSection& InSection)
{
	TSharedPtr<ISequencer> Sequencer = GetSequencerFromAsset();
	return Sequencer && Sequencer->GetFocusedMovieSceneSequence() == InSection.GetTypedOuter<UMovieSceneSequence>() ? Sequencer : nullptr;
}
}

FControlRigSectionTransformMask UControlRigSequencerEditorLibrary::GetControlRigSectionTransformMask(UMovieSceneSection* InSection)
{
	using namespace UE::ControlRigEditor;
	FControlRigSectionTransformMask Mask;
	const UMovieSceneControlRigParameterSection* Section = SequencerLibraryScripting::RequireControlRigSection(InSection, false, TEXT("GetControlRigSectionTransformMask"));
	if (!Section)
	{
		return Mask;
	}
	const EMovieSceneTransformChannel Channels = Section->GetTransformMask().GetChannels();
	for (const TPair<bool FControlRigSectionTransformMask::*, EMovieSceneTransformChannel>& Field : SequencerLibraryDetail::TransformMaskFields)
	{
		Mask.*Field.Key = EnumHasAnyFlags(Channels, Field.Value);
	}
	return Mask;
}

void UControlRigSequencerEditorLibrary::SetControlRigSectionTransformMask(UMovieSceneSection* InSection, const FControlRigSectionTransformMask& Mask)
{
	using namespace UE::ControlRigEditor;
	UMovieSceneControlRigParameterSection* Section = SequencerLibraryScripting::RequireControlRigSection(InSection, true, TEXT("SetControlRigSectionTransformMask"));
	if (!Section)
	{
		return;
	}
	EMovieSceneTransformChannel Channels = EMovieSceneTransformChannel::None;
	for (const TPair<bool FControlRigSectionTransformMask::*, EMovieSceneTransformChannel>& Field : SequencerLibraryDetail::TransformMaskFields)
	{
		if (Mask.*Field.Key)
		{
			Channels |= Field.Value;
		}
	}

	const FScopedTransaction Transaction(LOCTEXT("SetControlRigSectionTransformMask_Transaction", "Set Active Channels"));
	Section->Modify();
	Section->SetTransformMask(FMovieSceneTransformMask(Channels));
	// Caches the reconstructed channel proxy, which rebuilds the control channel map for keying.
	Section->GetChannelProxy();
	if (const TSharedPtr<ISequencer> Sequencer = SequencerLibraryDetail::GetSequencerFocusedOn(*Section))
	{
		// Restores pre-animated state, as the Active Channels menu does.
		Sequencer->RestorePreAnimatedState();
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
		// Re-evaluates so the Control Rig, unbound by the restore, is bound again and later sets key.
		Sequencer->ForceEvaluate();
	}
}

void UControlRigSequencerEditorLibrary::KeyControlRigSectionZeroValue(UMovieSceneSection* InSection, FFrameNumber Frame, bool bSelectedControlsOnly, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("KeyControlRigSectionZeroValue");
	UMovieSceneControlRigParameterSection* Section = SequencerLibraryScripting::RequireControlRigSection(InSection, true, FunctionName);
	const UMovieScene* MovieScene = Section ? Section->GetTypedOuter<UMovieScene>() : nullptr;
	if (!Section)
	{
		return;
	}
	if (!MovieScene || !Section->GetControlRig())
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The section has no movie scene or Control Rig"), FunctionName));
		return;
	}

	const TSharedPtr<ISequencer> Sequencer = SequencerLibraryDetail::GetSequencerFocusedOn(*Section);
	const FScopedTransaction Transaction(LOCTEXT("KeyControlRigSectionZeroValue_Transaction", "Key Zero Value"));
	Section->Modify();
	Section->KeyZeroValue(SequencerLibraryDetail::ToTickFrame(*MovieScene, Frame, TimeUnit),
		Sequencer ? Sequencer->GetKeyInterpolation() : EMovieSceneKeyInterpolation::SmartAuto, bSelectedControlsOnly);
	if (Sequencer)
	{
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}
}

void UControlRigSequencerEditorLibrary::KeyControlRigSectionWeight(UMovieSceneSection* InSection, FFrameNumber Frame, float Weight, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("KeyControlRigSectionWeight");
	UMovieSceneControlRigParameterSection* Section = SequencerLibraryScripting::RequireControlRigSection(InSection, true, FunctionName);
	const UMovieScene* MovieScene = Section ? Section->GetTypedOuter<UMovieScene>() : nullptr;
	if (!Section)
	{
		return;
	}
	if (!MovieScene)
	{
		Scripting::RaiseError(FString::Printf(TEXT("%s: The section is not in a movie scene"), FunctionName));
		return;
	}

	const TSharedPtr<ISequencer> Sequencer = SequencerLibraryDetail::GetSequencerFocusedOn(*Section);
	const FScopedTransaction Transaction(LOCTEXT("KeyControlRigSectionWeight_Transaction", "Key Weight"));
	Section->Modify();
	const EMovieSceneTransformChannel Channels = Section->GetTransformMask().GetChannels();
	if (!EnumHasAnyFlags(Channels, EMovieSceneTransformChannel::Weight))
	{
		Section->SetTransformMask(FMovieSceneTransformMask(Channels | EMovieSceneTransformChannel::Weight));
		// Caches the reconstructed channel proxy, which rebuilds the control channel map for keying.
		Section->GetChannelProxy();
		if (Sequencer)
		{
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
		}
	}
	Section->KeyWeightValue(SequencerLibraryDetail::ToTickFrame(*MovieScene, Frame, TimeUnit),
		Sequencer ? Sequencer->GetKeyInterpolation() : EMovieSceneKeyInterpolation::SmartAuto, Weight);
	if (Sequencer)
	{
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}
}

bool UControlRigSequencerEditorLibrary::IsFKControlRig(UControlRig* InControlRig)
{
	return UE::ControlRigEditor::Scripting::CheckNotNull(InControlRig, TEXT("IsFKControlRig"), TEXT("The Control Rig is null")) && InControlRig->IsA<UFKControlRig>();
}

bool UControlRigSequencerEditorLibrary::IsLayeredControlRig(UControlRig* InControlRig)
{
	return UE::ControlRigEditor::Scripting::CheckNotNull(InControlRig, TEXT("IsLayeredControlRig"), TEXT("The Control Rig is null")) && InControlRig->IsAdditive();
}

bool UControlRigSequencerEditorLibrary::MarkLayeredModeOnTrackDisplay(UMovieSceneControlRigParameterTrack* InTrack)
{
	if (!InTrack)
	{
		FFrame::KismetExecutionMessage(TEXT("Invalid track"), ELogVerbosity::Error);
		return false;
	}

	UControlRig* ControlRig = InTrack->GetControlRig();
	if (!ControlRig)
	{
		FFrame::KismetExecutionMessage(TEXT("Track does not have a control rig"), ELogVerbosity::Error);
		return false;
	}

	if (ControlRig->IsAdditive())
	{
		InTrack->SetColorTint(UMovieSceneControlRigParameterTrack::LayeredRigTrackColor);
	}
	else
	{
		InTrack->SetColorTint(UMovieSceneControlRigParameterTrack::AbsoluteRigTrackColor);
	}

	return true;
}

bool UControlRigSequencerEditorLibrary::SetControlRigLayeredMode(UMovieSceneControlRigParameterTrack* InTrack, bool bSetIsLayered)
{
	if (!InTrack)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("SetControlRigLayeredMode: The track is null"));
		return false;
	}

	UControlRig* ControlRig = InTrack->GetControlRig();
	if (!ControlRig)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("SetControlRigLayeredMode: The track has no Control Rig"));
		return false;
	}

	if (ControlRig->IsAdditive() == bSetIsLayered)
	{
		if(bSetIsLayered)
		{
			UE::ControlRigEditor::Scripting::RaiseError(TEXT("SetControlRigLayeredMode: The Control Rig is already in layered mode"));
		}
		else
		{
			UE::ControlRigEditor::Scripting::RaiseError(TEXT("SetControlRigLayeredMode: The Control Rig is already in absolute mode"));
		}
		return false;
	}
	if (bSetIsLayered && !ControlRig->IsA<UFKControlRig>() && !ControlRig->SupportsBackwardsSolve())
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetControlRigLayeredMode: A layered Control Rig requires a backwards solve event, which '%s' does not have"), *ControlRig->GetName()));
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("ConvertToLayeredControlRig_Transaction", "Convert to Layered Control Rig"));
	InTrack->Modify();
	ControlRig->Modify();

	if (UFKControlRig* FKRig = Cast<UFKControlRig>(ControlRig))
	{
		FKRig->SetApplyMode(bSetIsLayered ? EControlRigFKRigExecuteMode::Additive : EControlRigFKRigExecuteMode::Replace);
	}
	else
	{
		ControlRig->ClearPoseBeforeBackwardsSolve();
		ControlRig->ResetControlValues();
		ControlRig->SetIsAdditive(bSetIsLayered);

		ControlRig->Evaluate_AnyThread();
	}

	FString ObjectName = ControlRig->GetClass()->GetName(); //GetDisplayNameText().ToString();
	ObjectName.RemoveFromEnd(TEXT("_C"));
	InTrack->SetTrackName(FName(*ObjectName));
	
	MarkLayeredModeOnTrackDisplay(InTrack);

	FControlRigEditMode* ControlRigEditMode = IsRunningCommandlet() ? nullptr : static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
	if (ControlRigEditMode)
	{
		ControlRigEditMode->ZeroTransforms(false, true, ControlRig);
	}

	for (UMovieSceneSection* Section : InTrack->GetAllSections())
	{
		if (Section)
		{
			UMovieSceneControlRigParameterSection* CRSection = Cast<UMovieSceneControlRigParameterSection>(Section);
			if (CRSection)
			{
				Section->Modify();
				CRSection->ClearAllParameters();
				CRSection->RecreateWithThisControlRig(CRSection->GetControlRig(), true);
				CRSection->GetChannelProxy();
			}
		}
	}

	TWeakPtr<ISequencer> WeakSequencer = GetSequencerFromAsset();
	if (WeakSequencer.IsValid())
	{
		WeakSequencer.Pin()->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	}

	return true;
}

EControlRigFKRigExecuteMode UControlRigSequencerEditorLibrary::GetFKControlRigApplyMode(UControlRig* InControlRig)
{
	EControlRigFKRigExecuteMode ApplyMode = EControlRigFKRigExecuteMode::Direct;
	if (!UE::ControlRigEditor::Scripting::CheckNotNull(InControlRig, TEXT("GetFKControlRigApplyMode"), TEXT("The Control Rig is null")))
	{
		return ApplyMode;
	}
	if (UFKControlRig* FKRig = Cast<UFKControlRig>(InControlRig))
	{
		ApplyMode = FKRig->GetApplyMode();
	}
	else
	{
		UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("GetFKControlRigApplyMode: Control Rig '%s' is not an FK Control Rig"), *InControlRig->GetName()));
	}
	return ApplyMode;
}

bool UControlRigSequencerEditorLibrary::SetControlRigApplyMode(UControlRig* InControlRig, EControlRigFKRigExecuteMode InApplyMode)
{
	if (!UE::ControlRigEditor::Scripting::CheckAccess(InControlRig, true, TEXT("SetControlRigApplyMode"), TEXT("The Control Rig is null")))
	{
		return false;
	}
	if (UFKControlRig* FKRig = Cast<UFKControlRig>(InControlRig))
	{
		FKRig->SetApplyMode(InApplyMode);
		return true;
	}
	UE::ControlRigEditor::Scripting::RaiseError(FString::Printf(TEXT("SetControlRigApplyMode: Control Rig '%s' is not an FK Control Rig"), *InControlRig->GetName()));
	return false;
}

TArray<FName> UControlRigSequencerEditorLibrary::GetFKControlRigActiveControls(UControlRig* ControlRig)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("GetFKControlRigActiveControls");
	TArray<FName> Active;
	if (!CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null")))
	{
		return Active;
	}
	UFKControlRig* FKControlRig = Cast<UFKControlRig>(ControlRig);
	if (!FKControlRig)
	{
		RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' is not an FK Control Rig"), FunctionName, *ControlRig->GetName()));
		return Active;
	}
	const URigHierarchy* Hierarchy = FKControlRig->GetHierarchy();
	for (const FName& ControlName : FKControlRig->GetControlNames())
	{
		if (Hierarchy && FKControlRig->GetControlActive(Hierarchy->GetIndex(FRigElementKey(ControlName, ERigElementType::Control))))
		{
			Active.Add(ControlName);
		}
	}
	return Active;
}

void UControlRigSequencerEditorLibrary::SetFKControlRigControlsActive(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames, bool bActive)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetFKControlRigControlsActive");
	const TSharedPtr<ISequencer> Sequencer = RequireFocusedSequencer(LevelSequence, FunctionName);
	if (!Sequencer || !UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, FunctionName) || !CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null")))
	{
		return;
	}
	UFKControlRig* FKControlRig = Cast<UFKControlRig>(ControlRig);
	if (!FKControlRig)
	{
		RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' is not an FK Control Rig"), FunctionName, *ControlRig->GetName()));
		return;
	}
	const URigHierarchy* Hierarchy = FKControlRig->GetHierarchy();
	const TArray<FName> RigControlNames = FKControlRig->GetControlNames();
	TArray<int32> Indices;
	for (const FName& ControlName : ControlNames)
	{
		const int32 Index = Hierarchy && RigControlNames.Contains(ControlName) ? Hierarchy->GetIndex(FRigElementKey(ControlName, ERigElementType::Control)) : INDEX_NONE;
		if (Index == INDEX_NONE)
		{
			RaiseError(FString::Printf(TEXT("%s: Control '%s' does not exist on Control Rig '%s'"), FunctionName, *ControlName.ToString(), *ControlRig->GetName()));
			return;
		}
		Indices.Add(Index);
	}
	const FScopedTransaction Transaction(LOCTEXT("SetFKControlsActive_Transaction", "Select Bones To Animate"), !GIsTransacting);
	if (UMovieSceneControlRigParameterTrack* Track = FControlRigSequencerHelpers::FindControlRigTrack(LevelSequence, ControlRig))
	{
		for (UMovieSceneSection* Section : Track->GetAllSections())
		{
			if (UMovieSceneControlRigParameterSection* ControlRigSection = Cast<UMovieSceneControlRigParameterSection>(Section))
			{
				ControlRigSection->Modify();
				for (const FName& ControlName : ControlNames)
				{
					ControlRigSection->SetControlNameMask(ControlName, bActive, false);
				}
				ControlRigSection->ReconstructChannelProxy();
				ControlRigSection->GetChannelProxy();
			}
		}
	}
	FKControlRig->Modify();
	for (const int32 Index : Indices)
	{
		FKControlRig->SetControlActive(Index, bActive);
	}
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
}

namespace UE::ControlRigEditor::SequencerLibraryScripting
{
	/** Returns the open Sequencer's anim layers; raises and returns null when there is no Sequencer or no layers (and none could be added). */
	static UAnimLayers* RequireAnimLayers(TSharedPtr<ISequencer>& OutSequencer, bool bAddIfDoesNotExist, const TCHAR* FunctionName)
	{
		OutSequencer = RequireSequencer(FunctionName);
		if (!OutSequencer.IsValid())
		{
			return nullptr;
		}
		UAnimLayers* AnimLayers = UAnimLayers::GetAnimLayers(OutSequencer.Get(), bAddIfDoesNotExist);
		if (!AnimLayers)
		{
			RaiseError(FString::Printf(TEXT("%s: The level sequence has no anim layers"), FunctionName));
		}
		return AnimLayers;
	}

	/** Raises and returns false when Index is not a valid anim layer index. */
	static bool CheckAnimLayerIndex(const UAnimLayers* AnimLayers, int32 Index, const TCHAR* FunctionName)
	{
		if (!AnimLayers->AnimLayers.IsValidIndex(Index))
		{
			RaiseError(FString::Printf(TEXT("%s: Anim layer index %d is out of range; the sequence has %d layers"), FunctionName, Index, AnimLayers->AnimLayers.Num()));
			return false;
		}
		return true;
	}

	/** Rebuilds the channel proxies of every anim layer section. */
	static void CacheAnimLayerChannelProxies(const UAnimLayers* AnimLayers)
	{
		if (!AnimLayers)
		{
			return;
		}
		for (const UAnimLayer* AnimLayer : AnimLayers->AnimLayers)
		{
			TArray<UMovieSceneSection*> Sections;
			if (AnimLayer)
			{
				AnimLayer->GetSections(Sections);
			}
			for (UMovieSceneSection* Section : Sections)
			{
				if (Section)
				{
					Section->GetChannelProxy();
				}
			}
		}
	}
}

bool UControlRigSequencerEditorLibrary::DeleteAnimLayer(int32 Index)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("DeleteAnimLayer");
	TSharedPtr<ISequencer> SequencerPtr;
	UAnimLayers* AnimLayers = RequireAnimLayers(SequencerPtr, false, FunctionName);
	if (!AnimLayers || !CheckAnimLayerIndex(AnimLayers, Index, FunctionName))
	{
		return false;
	}
	if (Index == 0)
	{
		RaiseError(FString::Printf(TEXT("%s: The Base layer cannot be deleted"), FunctionName));
		return false;
	}
	if (!AnimLayers->DeleteAnimLayer(SequencerPtr.Get(), Index))
	{
		RaiseError(FString::Printf(TEXT("%s: Deleting anim layer %d failed"), FunctionName, Index));
		return false;
	}
	return true;
}

int32 UControlRigSequencerEditorLibrary::DuplicateAnimLayer(int32 Index)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("DuplicateAnimLayer");
	TSharedPtr<ISequencer> SequencerPtr;
	UAnimLayers* AnimLayers = RequireAnimLayers(SequencerPtr, false, FunctionName);
	if (!AnimLayers || !CheckAnimLayerIndex(AnimLayers, Index, FunctionName))
	{
		return INDEX_NONE;
	}
	CacheSequenceChannelProxies(SequencerPtr->GetFocusedMovieSceneSequence());
	const int32 NewIndex = AnimLayers->DuplicateAnimLayer(SequencerPtr.Get(), Index);
	CacheAnimLayerChannelProxies(AnimLayers);
	if (NewIndex == INDEX_NONE)
	{
		RaiseError(FString::Printf(TEXT("%s: Duplicating anim layer %d failed"), FunctionName, Index));
	}
	return NewIndex;
}

int32 UControlRigSequencerEditorLibrary::ExtractAnimLayer(int32 Index)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("ExtractAnimLayer");
	TSharedPtr<ISequencer> SequencerPtr;
	UAnimLayers* AnimLayers = RequireAnimLayers(SequencerPtr, false, FunctionName);
	if (!AnimLayers || !CheckAnimLayerIndex(AnimLayers, Index, FunctionName))
	{
		return INDEX_NONE;
	}
	CacheSequenceChannelProxies(SequencerPtr->GetFocusedMovieSceneSequence());
	const int32 NewIndex = AnimLayers->ExtractSelectedObjects(SequencerPtr.Get(), Index);
	CacheAnimLayerChannelProxies(AnimLayers);
	if (NewIndex == INDEX_NONE)
	{
		RaiseError(FString::Printf(TEXT("%s: Extracting from anim layer %d failed; select objects in that layer first"), FunctionName, Index));
	}
	return NewIndex;
}

int32 UControlRigSequencerEditorLibrary::AddAnimLayerFromSelection()
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("AddAnimLayerFromSelection");
	TSharedPtr<ISequencer> SequencerPtr;
	UAnimLayers* AnimLayers = RequireAnimLayers(SequencerPtr, true, FunctionName);
	if (!AnimLayers)
	{
		return INDEX_NONE;
	}
	const int32 NewIndex = AnimLayers->AddAnimLayerFromSelection(SequencerPtr.Get());
	CacheAnimLayerChannelProxies(AnimLayers);
	if (NewIndex == INDEX_NONE)
	{
		RaiseError(FString::Printf(TEXT("%s: Adding an anim layer failed; select controls or objects first"), FunctionName));
	}
	return NewIndex;
}

bool UControlRigSequencerEditorLibrary::CreateAnimLayersFromSelectedTracks(bool bAddToExistingLayers)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("CreateAnimLayersFromSelectedTracks");
	TSharedPtr<ISequencer> SequencerPtr = RequireSequencer(FunctionName);
	if (!SequencerPtr.IsValid())
	{
		return false;
	}
	CacheSequenceChannelProxies(SequencerPtr->GetFocusedMovieSceneSequence());
	if (!UAnimLayers::CreateAnimLayersFromSelectedTracks(SequencerPtr.Get(), bAddToExistingLayers))
	{
		RaiseError(FString::Printf(TEXT("%s: No anim layers were created; select tracks with sections first"), FunctionName));
		return false;
	}
	CacheAnimLayerChannelProxies(UAnimLayers::GetAnimLayers(SequencerPtr.Get(), false));
	return true;
}

bool UControlRigSequencerEditorLibrary::ReorderAnimLayers(int32 OldIndex, int32 NewIndex)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("ReorderAnimLayers");
	TSharedPtr<ISequencer> SequencerPtr;
	UAnimLayers* AnimLayers = RequireAnimLayers(SequencerPtr, false, FunctionName);
	if (!AnimLayers || !CheckAnimLayerIndex(AnimLayers, OldIndex, FunctionName) || !CheckAnimLayerIndex(AnimLayers, NewIndex, FunctionName))
	{
		return false;
	}
	if (OldIndex == NewIndex)
	{
		return true;
	}
	if (OldIndex == 0 || NewIndex == 0)
	{
		RaiseError(FString::Printf(TEXT("%s: The Base layer (index 0) cannot be moved, and no layer can move to index 0"), FunctionName));
		return false;
	}
	if (!AnimLayers->ReorderAnimLayers(SequencerPtr.Get(), OldIndex, NewIndex))
	{
		RaiseError(FString::Printf(TEXT("%s: Moving anim layer %d to %d failed"), FunctionName, OldIndex, NewIndex));
		return false;
	}
	return true;
}

//remove after 5.7
bool UControlRigSequencerEditorLibrary::MergeAnimLayers(const TArray<int32>& Indices)
{
	TWeakPtr<ISequencer> WeakSequencer = GetSequencerFromAsset();
	if (WeakSequencer.IsValid() == false)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("MergeAnimLayers: No level sequence is open in Sequencer"));
		return false;
	}
	TSharedPtr<ISequencer> SequencerPtr = WeakSequencer.Pin();
	if (UAnimLayers* AnimLayers = UAnimLayers::GetAnimLayers(SequencerPtr.Get()))
	{
		UE::ControlRigEditor::SequencerLibraryScripting::CacheSequenceChannelProxies(SequencerPtr->GetFocusedMovieSceneSequence());
		const bool bMerged = AnimLayers->MergeAnimLayers(SequencerPtr, Indices, nullptr);
		UE::ControlRigEditor::SequencerLibraryScripting::CacheSequenceChannelProxies(SequencerPtr->GetFocusedMovieSceneSequence());
		return bMerged;
	}
	else
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("MergeAnimLayers: No Anim Layers on Level Sequence"));
	}
	return false;
}

bool UControlRigSequencerEditorLibrary::MergeAnimLayersWithSettings(const TArray<int32>& Indices, const FMergeAnimLayerSettings& MergeAnimLayerSettings)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("MergeAnimLayersWithSettings");
	TSharedPtr<ISequencer> SequencerPtr;
	UAnimLayers* AnimLayers = RequireAnimLayers(SequencerPtr, false, FunctionName);
	if (!AnimLayers)
	{
		return false;
	}
	if (Indices.Num() == 0)
	{
		RaiseError(FString::Printf(TEXT("%s: Indices is empty"), FunctionName));
		return false;
	}
	for (const int32 Index : Indices)
	{
		if (!CheckAnimLayerIndex(AnimLayers, Index, FunctionName))
		{
			return false;
		}
	}
	CacheSequenceChannelProxies(SequencerPtr->GetFocusedMovieSceneSequence());
	if (!AnimLayers->MergeAnimLayers(SequencerPtr, Indices, &MergeAnimLayerSettings))
	{
		RaiseError(FString::Printf(TEXT("%s: Merging the anim layers failed"), FunctionName));
		return false;
	}
	CacheSequenceChannelProxies(SequencerPtr->GetFocusedMovieSceneSequence());
	return true;
}

TArray<UAnimLayer*> UControlRigSequencerEditorLibrary::GetAnimLayers(bool bAddIfDoesNotExist)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	TArray<UAnimLayer*> AnimLayersArray;
	TSharedPtr<ISequencer> SequencerPtr = RequireSequencer(TEXT("GetAnimLayers"));
	if (!SequencerPtr.IsValid())
	{
		return AnimLayersArray;
	}
	UAnimLayers* AnimLayers = UAnimLayers::GetAnimLayers(SequencerPtr.Get(), false);
	if (bAddIfDoesNotExist && (!AnimLayers || AnimLayers->AnimLayers.IsEmpty()))
	{
		ULevelSequence* LevelSequence = Cast<ULevelSequence>(SequencerPtr->GetFocusedMovieSceneSequence());
		if (!UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, TEXT("GetAnimLayers")))
		{
			return AnimLayersArray;
		}
		// Adds the anim layer data and its Base layer in one transaction, as adding the first anim layer does.
		const FScopedTransaction Transaction(LOCTEXT("GetAnimLayers_AddBaseLayer", "Add Base Anim Layer"));
		LevelSequence->Modify();
		CacheSequenceChannelProxies(LevelSequence);
		AnimLayers = UAnimLayers::GetAnimLayers(LevelSequence, true);
		if (AnimLayers)
		{
			AnimLayers->Modify();
			AnimLayers->SetUpBaseLayerSections();
		}
		CacheSequenceChannelProxies(LevelSequence);
	}
	if (AnimLayers)
	{
		return AnimLayers->AnimLayers;
	}
	if (bAddIfDoesNotExist)
	{
		RaiseError(TEXT("GetAnimLayers: Adding anim layers to the level sequence failed"));
	}
	return AnimLayersArray;
}

int32 UControlRigSequencerEditorLibrary::GetAnimLayerIndex(UAnimLayer* AnimLayer)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("GetAnimLayerIndex");
	if (!CheckNotNull(AnimLayer, FunctionName, TEXT("The anim layer is null")))
	{
		return INDEX_NONE;
	}
	TSharedPtr<ISequencer> SequencerPtr;
	UAnimLayers* AnimLayers = RequireAnimLayers(SequencerPtr, false, FunctionName);
	if (!AnimLayers)
	{
		return INDEX_NONE;
	}
	const int32 Index = AnimLayers->GetAnimLayerIndex(AnimLayer);
	if (Index == INDEX_NONE)
	{
		RaiseError(FString::Printf(TEXT("%s: The anim layer does not belong to the level sequence open in Sequencer"), FunctionName));
	}
	return Index;
}

void UControlRigSequencerEditorLibrary::SetAnimLayerKey(int32 Index)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetAnimLayerKey");
	TSharedPtr<ISequencer> SequencerPtr;
	UAnimLayers* AnimLayers = RequireAnimLayers(SequencerPtr, false, FunctionName);
	if (!AnimLayers || !CheckAnimLayerIndex(AnimLayers, Index, FunctionName))
	{
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("SetAnimLayerKey_Transaction", "Key Anim Layer"));
	if (!AnimLayers->SetKey(SequencerPtr.Get(), Index))
	{
		RaiseError(FString::Printf(TEXT("%s: Keying anim layer %d failed"), FunctionName, Index));
	}
}

void UControlRigSequencerEditorLibrary::SetAnimLayerPassthroughKey(int32 Index)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetAnimLayerPassthroughKey");
	TSharedPtr<ISequencer> SequencerPtr;
	UAnimLayers* AnimLayers = RequireAnimLayers(SequencerPtr, false, FunctionName);
	if (!AnimLayers || !CheckAnimLayerIndex(AnimLayers, Index, FunctionName))
	{
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("SetAnimLayerPassthroughKey_Transaction", "Passthrough Key Anim Layer"));
	if (!AnimLayers->SetPassthroughKey(SequencerPtr.Get(), Index))
	{
		RaiseError(FString::Printf(TEXT("%s: Setting a passthrough key on anim layer %d failed"), FunctionName, Index));
	}
}

void UControlRigSequencerEditorLibrary::AdjustmentBlendAnimLayer(int32 Index)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("AdjustmentBlendAnimLayer");
	TSharedPtr<ISequencer> SequencerPtr;
	UAnimLayers* AnimLayers = RequireAnimLayers(SequencerPtr, false, FunctionName);
	if (!AnimLayers || !CheckAnimLayerIndex(AnimLayers, Index, FunctionName))
	{
		return;
	}
	if (Index == 0)
	{
		RaiseError(FString::Printf(TEXT("%s: The Base layer cannot be adjustment blended into itself"), FunctionName));
		return;
	}
	if (!AnimLayers->AdjustmentBlendLayers(SequencerPtr.Get(), Index))
	{
		RaiseError(FString::Printf(TEXT("%s: Adjustment blending anim layer %d failed"), FunctionName, Index));
	}
}

namespace UE::ControlRigEditor::SequencerLibraryScripting
{
	/** The anim layer at Index in the sequence open in Sequencer, or null after raising. */
	static UAnimLayer* RequireAnimLayer(int32 Index, const TCHAR* FunctionName)
	{
		TSharedPtr<ISequencer> SequencerPtr;
		UAnimLayers* AnimLayers = RequireAnimLayers(SequencerPtr, false, FunctionName);
		if (!AnimLayers || !CheckAnimLayerIndex(AnimLayers, Index, FunctionName))
		{
			return nullptr;
		}
		if (!AnimLayers->AnimLayers[Index])
		{
			RaiseError(FString::Printf(TEXT("%s: Anim layer %d is null"), FunctionName, Index));
		}
		return AnimLayers->AnimLayers[Index];
	}

	static EControlRigAnimLayerType ToControlRigAnimLayerType(EAnimLayerType InType)
	{
		switch (InType)
		{
		case EAnimLayerType::Base: return EControlRigAnimLayerType::Base;
		case EAnimLayerType::Override: return EControlRigAnimLayerType::Override;
		default: return EControlRigAnimLayerType::Additive;
		}
	}

	static EAnimLayerType ToAnimLayerType(EControlRigAnimLayerType InType)
	{
		switch (InType)
		{
		case EControlRigAnimLayerType::Base: return EAnimLayerType::Base;
		case EControlRigAnimLayerType::Override: return EAnimLayerType::Override;
		default: return EAnimLayerType::Additive;
		}
	}
}

FControlRigAnimLayerProperties UControlRigSequencerEditorLibrary::GetAnimLayerProperties(int32 Index)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	FControlRigAnimLayerProperties Properties;
	const UAnimLayer* AnimLayer = RequireAnimLayer(Index, TEXT("GetAnimLayerProperties"));
	if (!AnimLayer)
	{
		return Properties;
	}
	Properties.Name = AnimLayer->GetName().ToString();
	Properties.bActive = AnimLayer->GetActive();
	Properties.bLock = AnimLayer->GetLock();
	Properties.Weight = AnimLayer->GetWeight();
	Properties.Type = ToControlRigAnimLayerType(AnimLayer->GetType());
	Properties.bKeyed = AnimLayer->GetKeyed() == ECheckBoxState::Checked;
	return Properties;
}

void UControlRigSequencerEditorLibrary::SetAnimLayerProperties(int32 Index, const FControlRigAnimLayerProperties& Properties)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetAnimLayerProperties");
	UAnimLayer* AnimLayer = RequireAnimLayer(Index, FunctionName);
	if (!AnimLayer)
	{
		return;
	}
	const FControlRigAnimLayerProperties Current = GetAnimLayerProperties(Index);
	if (Properties.Name.TrimStartAndEnd().IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("%s: The anim layer name cannot be empty"), FunctionName));
		return;
	}
	if ((Index == 0) != (Properties.Type == EControlRigAnimLayerType::Base))
	{
		RaiseError(FString::Printf(TEXT("%s: %s"), FunctionName, Index == 0
			? TEXT("The Base layer's type must be Base")
			: TEXT("Only the Base layer can have the Base type; use Additive or Override")));
		return;
	}
	if (Current.bKeyed && !Properties.bKeyed)
	{
		RaiseError(FString::Printf(TEXT("%s: Anim layer %d is the keyed layer; set bKeyed on another layer to change it"), FunctionName, Index));
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetAnimLayerProperties_Transaction", "Set Anim Layer Properties"));
	if (Properties.Name != Current.Name)
	{
		AnimLayer->SetName(FText::FromString(Properties.Name));
	}
	if (Properties.Type != Current.Type)
	{
		AnimLayer->SetType(ToAnimLayerType(Properties.Type));
	}
	if (!FMath::IsNearlyEqual(Properties.Weight, Current.Weight))
	{
		AnimLayer->SetWeight(Properties.Weight);
	}
	if (Properties.bActive != Current.bActive)
	{
		AnimLayer->SetActive(Properties.bActive);
	}
	if (Properties.bLock != Current.bLock)
	{
		AnimLayer->SetLock(Properties.bLock);
	}
	if (Properties.bKeyed && !Current.bKeyed)
	{
		AnimLayer->SetKeyed();
	}
}

bool UControlRigSequencerEditorLibrary::AddSelectedToAnimLayer(int32 Index)
{
	UAnimLayer* AnimLayer = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimLayer(Index, TEXT("AddSelectedToAnimLayer"));
	if (!AnimLayer || !AnimLayer->AddSelectedInSequencer())
	{
		return false;
	}
	UE::ControlRigEditor::SequencerLibraryScripting::CacheAnimLayerChannelProxies(AnimLayer->GetTypedOuter<UAnimLayers>());
	return true;
}

bool UControlRigSequencerEditorLibrary::RemoveSelectedFromAnimLayer(int32 Index)
{
	UAnimLayer* AnimLayer = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimLayer(Index, TEXT("RemoveSelectedFromAnimLayer"));
	return AnimLayer && AnimLayer->RemoveSelectedInSequencer();
}

void UControlRigSequencerEditorLibrary::SelectAnimLayerObjects(int32 Index, bool bClearSelection)
{
	if (UAnimLayer* AnimLayer = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimLayer(Index, TEXT("SelectAnimLayerObjects")))
	{
		constexpr bool bSelected = true;
		AnimLayer->SetSelected(bSelected, bClearSelection);
	}
}

void UControlRigSequencerEditorLibrary::SelectAnimLayerWeightChannel(int32 Index, bool bClearSelection)
{
	if (UAnimLayer* AnimLayer = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimLayer(Index, TEXT("SelectAnimLayerWeightChannel")))
	{
		AnimLayer->SelectWeightChannel(bClearSelection);
	}
}


UAIESelectionSets* UControlRigSequencerEditorLibrary::GetSelectionSets(bool bAddIfDoesNotExist)
{
	TSharedPtr<ISequencer> SequencerPtr = UE::ControlRigEditor::SequencerLibraryScripting::RequireSequencer(TEXT("GetSelectionSets"));
	if (!SequencerPtr.IsValid())
	{
		return nullptr;
	}
	UAIESelectionSets* SelectionSets = UAIESelectionSets::GetSelectionSets(SequencerPtr, bAddIfDoesNotExist);
	if (!SelectionSets && bAddIfDoesNotExist)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("GetSelectionSets: Adding selection sets to the level sequence failed"));
	}
	return SelectionSets;
}

namespace UE::ControlRigEditor::SequencerLibraryScripting
{
	/**
	 * The selection sets of the focused level sequence, with their actors set up from Sequencer if the panel never did;
	 * raises and returns null when there is no Sequencer, or no sets and bAddIfDoesNotExist is false.
	 */
	static UAIESelectionSets* RequireSelectionSets(TSharedPtr<ISequencer>& OutSequencer, bool bAddIfDoesNotExist, const TCHAR* FunctionName)
	{
		OutSequencer = RequireSequencer(FunctionName);
		if (!OutSequencer.IsValid())
		{
			return nullptr;
		}
		UAIESelectionSets* SelectionSets = UAIESelectionSets::GetSelectionSets(OutSequencer, bAddIfDoesNotExist);
		if (!SelectionSets)
		{
			RaiseError(bAddIfDoesNotExist
				? FString::Printf(TEXT("%s: Adding selection sets to the level sequence failed"), FunctionName)
				: FString::Printf(TEXT("%s: The level sequence has no selection sets"), FunctionName));
			return nullptr;
		}
		if (SelectionSets->ActorsWithSelectionSets.ActorsWithSet.IsEmpty())
		{
			SelectionSets->SequencerBindingsAdded(OutSequencer);
		}
		return SelectionSets;
	}
}

TArray<FControlRigSelectionSetInfo> UControlRigSequencerEditorLibrary::GetSelectionSetInfos()
{
	TArray<FControlRigSelectionSetInfo> Infos;
	TSharedPtr<ISequencer> SequencerPtr = UE::ControlRigEditor::SequencerLibraryScripting::RequireSequencer(TEXT("GetSelectionSetInfos"));
	const UAIESelectionSets* SelectionSets = SequencerPtr.IsValid() ? UAIESelectionSets::GetSelectionSets(SequencerPtr, false) : nullptr;
	if (!SelectionSets)
	{
		return Infos;
	}
	for (const TPair<FGuid, FAIESelectionSetItem>& Pair : SelectionSets->SelectionSets)
	{
		FControlRigSelectionSetInfo& Info = Infos.AddDefaulted_GetRef();
		Info.Id = Pair.Key;
		Info.Properties.Name = Pair.Value.ItemName.ToString();
		Info.Properties.Color = Pair.Value.ViewData.Color;
		Info.Properties.Row = Pair.Value.ViewData.Row;
		Info.bMultiAsset = Pair.Value.IsMultiAsset();
		for (const FAIESelectionSetItemName& Member : Pair.Value.Names)
		{
			Info.Members.Add(Member.Name);
		}
	}
	Algo::SortBy(Infos, [](const FControlRigSelectionSetInfo& Info) { return Info.Properties.Row; });
	return Infos;
}

FGuid UControlRigSequencerEditorLibrary::CreateSelectionSetFromSelection()
{
	TSharedPtr<ISequencer> SequencerPtr;
	UAIESelectionSets* SelectionSets = UE::ControlRigEditor::SequencerLibraryScripting::RequireSelectionSets(SequencerPtr, true, TEXT("CreateSelectionSetFromSelection"));
	return SelectionSets ? SelectionSets->CreateSetItemFromSelection() : FGuid();
}

FGuid UControlRigSequencerEditorLibrary::CreateMirroredSelectionSet(FGuid Id)
{
	TSharedPtr<ISequencer> SequencerPtr;
	UAIESelectionSets* SelectionSets = UE::ControlRigEditor::SequencerLibraryScripting::RequireSelectionSets(SequencerPtr, false, TEXT("CreateMirroredSelectionSet"));
	return SelectionSets ? SelectionSets->CreateMirror(Id) : FGuid();
}

bool UControlRigSequencerEditorLibrary::AddSelectionToSelectionSet(FGuid Id)
{
	TSharedPtr<ISequencer> SequencerPtr;
	UAIESelectionSets* SelectionSets = UE::ControlRigEditor::SequencerLibraryScripting::RequireSelectionSets(SequencerPtr, false, TEXT("AddSelectionToSelectionSet"));
	return SelectionSets && SelectionSets->AddSelectionToSetItem(Id);
}

bool UControlRigSequencerEditorLibrary::RemoveSelectionFromSelectionSet(FGuid Id)
{
	TSharedPtr<ISequencer> SequencerPtr;
	UAIESelectionSets* SelectionSets = UE::ControlRigEditor::SequencerLibraryScripting::RequireSelectionSets(SequencerPtr, false, TEXT("RemoveSelectionFromSelectionSet"));
	return SelectionSets && SelectionSets->RemoveSelectionFromSetItem(Id);
}

void UControlRigSequencerEditorLibrary::SetSelectionSetProperties(FGuid Id, const FControlRigSelectionSetProperties& Properties)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetSelectionSetProperties");
	TSharedPtr<ISequencer> SequencerPtr;
	UAIESelectionSets* SelectionSets = RequireSelectionSets(SequencerPtr, false, FunctionName);
	if (!SelectionSets)
	{
		return;
	}
	const FAIESelectionSetItem* Item = SelectionSets->SelectionSets.Find(Id);
	if (!Item)
	{
		RaiseError(FString::Printf(TEXT("%s: Selection set '%s' does not exist"), FunctionName, *Id.ToString()));
		return;
	}
	if (Properties.Name.TrimStartAndEnd().IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("%s: The selection set name cannot be empty"), FunctionName));
		return;
	}
	if (Properties.Row < 0)
	{
		RaiseError(FString::Printf(TEXT("%s: The row cannot be negative"), FunctionName));
		return;
	}
	const bool bRename = Item->ItemName.ToString() != Properties.Name;
	const bool bRecolor = !Item->ViewData.Color.Equals(Properties.Color);
	const bool bMove = Item->ViewData.Row != Properties.Row;
	const FScopedTransaction Transaction(LOCTEXT("SetSelectionSetProperties_Transaction", "Set Selection Set Properties"), !GIsTransacting && (bRename || bRecolor || bMove));
	if (bRename)
	{
		SelectionSets->RenameSetItem(Id, FText::FromString(Properties.Name));
	}
	if (bRecolor)
	{
		SelectionSets->SetItemColor(Id, Properties.Color);
	}
	if (bMove)
	{
		SelectionSets->SetItemRow(Id, Properties.Row);
	}
}

bool UControlRigSequencerEditorLibrary::DeleteSelectionSet(FGuid Id)
{
	TSharedPtr<ISequencer> SequencerPtr;
	UAIESelectionSets* SelectionSets = UE::ControlRigEditor::SequencerLibraryScripting::RequireSelectionSets(SequencerPtr, false, TEXT("DeleteSelectionSet"));
	return SelectionSets && SelectionSets->DeleteSetItem(Id);
}

bool UControlRigSequencerEditorLibrary::DeleteAllSelectionSets()
{
	TSharedPtr<ISequencer> SequencerPtr = UE::ControlRigEditor::SequencerLibraryScripting::RequireSequencer(TEXT("DeleteAllSelectionSets"));
	UAIESelectionSets* SelectionSets = SequencerPtr.IsValid() ? UAIESelectionSets::GetSelectionSets(SequencerPtr, false) : nullptr;
	return SelectionSets && SelectionSets->DeleteAllSetItems();
}

bool UControlRigSequencerEditorLibrary::SelectSelectionSet(FGuid Id, bool bMirror, bool bAdd, bool bToggle, bool bSelect)
{
	TSharedPtr<ISequencer> SequencerPtr;
	const UAIESelectionSets* SelectionSets = UE::ControlRigEditor::SequencerLibraryScripting::RequireSelectionSets(SequencerPtr, false, TEXT("SelectSelectionSet"));
	return SelectionSets && SelectionSets->SelectItem(Id, bMirror, bAdd, bToggle, bSelect);
}

bool UControlRigSequencerEditorLibrary::SetSelectionSetVisibility(FGuid Id, EControlRigSelectionSetVisibility Visibility, bool bMirror)
{
	TSharedPtr<ISequencer> SequencerPtr;
	const UAIESelectionSets* SelectionSets = UE::ControlRigEditor::SequencerLibraryScripting::RequireSelectionSets(SequencerPtr, false, TEXT("SetSelectionSetVisibility"));
	if (!SelectionSets)
	{
		return false;
	}
	switch (Visibility)
	{
	case EControlRigSelectionSetVisibility::Show:
		return SelectionSets->ShowOrHideControls(Id, true, bMirror);
	case EControlRigSelectionSetVisibility::Hide:
		return SelectionSets->ShowOrHideControls(Id, false, bMirror);
	case EControlRigSelectionSetVisibility::Isolate:
		return SelectionSets->IsolateControls(Id);
	case EControlRigSelectionSetVisibility::ShowAll:
		return SelectionSets->ShowAllControls(Id);
	}
	return false;
}

bool UControlRigSequencerEditorLibrary::KeySelectionSet(FGuid Id)
{
	TSharedPtr<ISequencer> SequencerPtr;
	const UAIESelectionSets* SelectionSets = UE::ControlRigEditor::SequencerLibraryScripting::RequireSelectionSets(SequencerPtr, false, TEXT("KeySelectionSet"));
	return SelectionSets && SelectionSets->KeyAll(Id);
}

FString UControlRigSequencerEditorLibrary::ExportSelectionSetsToJson()
{
	FString Json;
	TSharedPtr<ISequencer> SequencerPtr = UE::ControlRigEditor::SequencerLibraryScripting::RequireSequencer(TEXT("ExportSelectionSetsToJson"));
	if (!SequencerPtr.IsValid())
	{
		return Json;
	}
	if (const UAIESelectionSets* SelectionSets = UAIESelectionSets::GetSelectionSets(SequencerPtr, false))
	{
		SelectionSets->ExportAsJsonString(Json);
	}
	else
	{
		Json = TEXT("{\"sets\":[]}");
	}
	return Json;
}

TArray<FGuid> UControlRigSequencerEditorLibrary::ImportSelectionSetsFromJson(const FString& Json)
{
	TArray<FGuid> Added;
	TSharedPtr<ISequencer> SequencerPtr;
	UAIESelectionSets* SelectionSets = UE::ControlRigEditor::SequencerLibraryScripting::RequireSelectionSets(SequencerPtr, true, TEXT("ImportSelectionSetsFromJson"));
	if (!SelectionSets)
	{
		return Added;
	}
	TArray<FGuid> Before;
	SelectionSets->SelectionSets.GetKeys(Before);
	if (SelectionSets->LoadFromJsonString(Json))
	{
		for (const TPair<FGuid, FAIESelectionSetItem>& Pair : SelectionSets->SelectionSets)
		{
			if (!Before.Contains(Pair.Key))
			{
				Added.Add(Pair.Key);
			}
		}
	}
	return Added;
}

FControlRigSelectionSetActors UControlRigSequencerEditorLibrary::GetSelectionSetActors()
{
	FControlRigSelectionSetActors Actors;
	TSharedPtr<ISequencer> SequencerPtr = UE::ControlRigEditor::SequencerLibraryScripting::RequireSequencer(TEXT("GetSelectionSetActors"));
	UAIESelectionSets* SelectionSets = SequencerPtr.IsValid() ? UAIESelectionSets::GetSelectionSets(SequencerPtr, false) : nullptr;
	if (!SelectionSets)
	{
		return Actors;
	}
	if (SelectionSets->ActorsWithSelectionSets.ActorsWithSet.IsEmpty())
	{
		SelectionSets->SequencerBindingsAdded(SequencerPtr);
	}
	Actors.bUseViewportSelection = SelectionSets->GetShowAndSetSelectedOnly();
	Actors.AllActors.Append(SelectionSets->GetAllActors());
	Actors.ActiveActors.Append(SelectionSets->GetActiveActors());
	return Actors;
}

bool UControlRigSequencerEditorLibrary::SetSelectionSetActorActive(AActor* Actor, bool bActive)
{
	TSharedPtr<ISequencer> SequencerPtr;
	UAIESelectionSets* SelectionSets = UE::ControlRigEditor::SequencerLibraryScripting::RequireSelectionSets(SequencerPtr, true, TEXT("SetSelectionSetActorActive"));
	return SelectionSets && SelectionSets->SetActorAsActive(Actor, bActive);
}

void UControlRigSequencerEditorLibrary::SetSelectionSetsUseViewportSelection(bool bUseViewportSelection)
{
	TSharedPtr<ISequencer> SequencerPtr;
	if (UAIESelectionSets* SelectionSets = UE::ControlRigEditor::SequencerLibraryScripting::RequireSelectionSets(SequencerPtr, true, TEXT("SetSelectionSetsUseViewportSelection")))
	{
		SelectionSets->SetShowAndSetSelectedOnly(bUseViewportSelection);
	}
}

void UControlRigSequencerEditorLibrary::ShowAllSelectionSetActorControls(AActor* Actor)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("ShowAllSelectionSetActorControls");
	TSharedPtr<ISequencer> SequencerPtr;
	UAIESelectionSets* SelectionSets = RequireSelectionSets(SequencerPtr, true, FunctionName);
	if (!SelectionSets || !CheckNotNull(Actor, FunctionName, TEXT("The actor is null")))
	{
		return;
	}
	const FActorWithSelectionSet* ActorWithSet = SelectionSets->ActorsWithSelectionSets.ActorsWithSet.Find(Actor);
	if (!ActorWithSet)
	{
		RaiseError(FString::Printf(TEXT("%s: Actor '%s' is not bound in the focused level sequence"), FunctionName, *Actor->GetActorLabel()));
		return;
	}
	ActorWithSet->ShowAllControlsOnThisActor();
}

void UControlRigSequencerEditorLibrary::SaveControlRigPoseToClipboard(bool bWholePose)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("SaveControlRigPoseToClipboard");
	FControlRigEditMode* EditMode = RequireAnimationMode(FunctionName);
	if (!EditMode)
	{
		return;
	}
	if (bWholePose)
	{
		EditMode->SaveWholePose(0);
		return;
	}
	TMap<UControlRig*, TArray<FRigElementKey>> SelectedControls;
	EditMode->GetAllSelectedControls(SelectedControls);
	if (SelectedControls.IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("%s: No control is selected"), FunctionName));
		return;
	}
	EditMode->SavePose(0);
}

bool UControlRigSequencerEditorLibrary::HasControlRigPoseInClipboard()
{
	const FControlRigEditMode* EditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("HasControlRigPoseInClipboard"));
	return EditMode && EditMode->HasStoredPose(0);
}

void UControlRigSequencerEditorLibrary::PasteControlRigPoseFromClipboard(bool bMirror)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("PasteControlRigPoseFromClipboard");
	FControlRigEditMode* EditMode = RequireAnimationMode(FunctionName);
	if (!EditMode)
	{
		return;
	}
	if (!EditMode->HasStoredPose(0))
	{
		RaiseError(FString::Printf(TEXT("%s: The pose clipboard is empty; save a pose first"), FunctionName));
		return;
	}
	EditMode->PastePose(bMirror, 0);
}

void UControlRigSequencerEditorLibrary::SelectControlRigPoseClipboardControls(bool bMirror)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("SelectControlRigPoseClipboardControls");
	FControlRigEditMode* EditMode = RequireAnimationMode(FunctionName);
	if (!EditMode)
	{
		return;
	}
	if (!EditMode->HasStoredPose(0))
	{
		RaiseError(FString::Printf(TEXT("%s: The pose clipboard is empty; save a pose first"), FunctionName));
		return;
	}
	EditMode->SelectPose(bMirror, 0);
}

bool UControlRigSequencerEditorLibrary::HasControlRigWorldPoseInClipboard()
{
	const FControlRigEditMode* EditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("HasControlRigWorldPoseInClipboard"));
	return EditMode && EditMode->HasStoredWorldPose(0);
}

void UControlRigSequencerEditorLibrary::PasteControlRigWorldPoseFromClipboard(bool bRelative)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("PasteControlRigWorldPoseFromClipboard");
	FControlRigEditMode* EditMode = RequireAnimationMode(FunctionName);
	if (!EditMode)
	{
		return;
	}
	if (!EditMode->HasStoredWorldPose(0))
	{
		RaiseError(FString::Printf(TEXT("%s: The world pose clipboard is empty; save a pose first"), FunctionName));
		return;
	}
	if (bRelative)
	{
		if (!EditMode->CanPasteWorldPoseRelative(0))
		{
			RaiseError(FString::Printf(TEXT("%s: No control is selected to paste relative to"), FunctionName));
			return;
		}
		EditMode->PasteSelectedWorldPoseRelative(0);
		return;
	}
	if (!EditMode->HasPoseTarget())
	{
		RaiseError(FString::Printf(TEXT("%s: No control or Control Rig actor is selected"), FunctionName));
		return;
	}
	EditMode->PasteSelectedWorldPose(0);
}

void UControlRigSequencerEditorLibrary::SelectAllControlRigControls(bool bAlreadySelected)
{
	FControlRigEditMode* EditMode = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationMode(TEXT("SelectAllControlRigControls"));
	if (!EditMode)
	{
		return;
	}
	const TArray<UControlRig*> ControlRigs = EditMode->GetControlRigsArray(false /*bIsVisible*/);
	if (ControlRigs.IsEmpty())
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("SelectAllControlRigControls: Animation Mode has no Control Rigs"));
		return;
	}
	if (bAlreadySelected)
	{
		const bool bHasSelectedControl = Algo::AnyOf(ControlRigs, [](const UControlRig* ControlRig)
		{
			return ControlRig && !ControlRig->CurrentControlSelection().IsEmpty();
		});
		if (!bHasSelectedControl)
		{
			UE::ControlRigEditor::Scripting::RaiseError(TEXT("SelectAllControlRigControls: No Control Rig in Animation Mode has a selected control"));
			return;
		}
		EditMode->SelectAllControls();
		return;
	}

	// Selects every control on every rig, as the edit mode's Select All Controls does for the rigs with a selection.
	const FScopedTransaction Transaction(LOCTEXT("SelectAllControlRigControls_Transaction", "Select All Controls"), !GIsTransacting);
	FControlRigPoseController Controller;
	for (UControlRig* ControlRig : ControlRigs)
	{
		if (ControlRig)
		{
			ControlRig->Modify();
			Controller.SavePose(ControlRig, true /*bUseAll*/, false /*bSaveValues*/);
			Controller.SelectControls(ControlRig);
		}
	}
}

UControlRigPoseAsset* UControlRigSequencerEditorLibrary::CreateControlRigPoseAsset(UControlRig* ControlRig, const FString& PackagePath, const FString& AssetName, bool bUseAllControls)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("CreateControlRigPoseAsset");
	if (!CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null")))
	{
		return nullptr;
	}
	const FString PackageName = PackagePath / AssetName;
	if (AssetName.IsEmpty() || !FPackageName::IsValidLongPackageName(PackageName))
	{
		RaiseError(FString::Printf(TEXT("%s: '%s' is not a valid asset path"), FunctionName, *PackageName));
		return nullptr;
	}
	if (!UE::ControlRigEditor::Scripting::CheckNewAsset(PackageName + TEXT(".") + FPackageName::GetShortName(PackageName), FunctionName))
	{
		return nullptr;
	}
	if (!bUseAllControls && ControlRig->CurrentControlSelection().IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("%s: No control is selected on Control Rig '%s'"), FunctionName, *ControlRig->GetName()));
		return nullptr;
	}
	UControlRigPoseAsset* PoseAsset = Cast<UControlRigPoseAsset>(FControlRigToolAsset::SaveAsset<UControlRigPoseAsset>(ControlRig, PackagePath, AssetName, bUseAllControls));
	if (!PoseAsset)
	{
		RaiseError(FString::Printf(TEXT("%s: Creating the pose asset '%s' failed"), FunctionName, *PackageName));
	}
	return PoseAsset;
}

void UControlRigSequencerEditorLibrary::UpdateControlRigPoseAsset(UControlRigPoseAsset* PoseAsset, UControlRig* ControlRig, bool bUseAllControls)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("UpdateControlRigPoseAsset");
	if (!UE::ControlRigEditor::Scripting::CheckAccess(PoseAsset, true, FunctionName, TEXT("The pose asset is null"))
		|| !CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null")))
	{
		return;
	}
	if (!bUseAllControls && ControlRig->CurrentControlSelection().IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("%s: No control is selected on Control Rig '%s'"), FunctionName, *ControlRig->GetName()));
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("UpdatePose_Transaction", "Update Pose"), !GIsTransacting);
	PoseAsset->Modify();
	PoseAsset->SavePose(ControlRig, bUseAllControls);
}

void UControlRigSequencerEditorLibrary::PasteControlRigPoseAsset(UControlRigPoseAsset* PoseAsset, UControlRig* ControlRig, bool bKey, bool bMirror, bool bAdditive)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("PasteControlRigPoseAsset");
	if (!CheckNotNull(PoseAsset, FunctionName, TEXT("The pose asset is null")) || !CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null")))
	{
		return;
	}
	if (ControlRig->CurrentControlSelection().IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("%s: No control is selected on Control Rig '%s'"), FunctionName, *ControlRig->GetName()));
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("PastePoseAsset_Transaction", "Paste Pose"), !GIsTransacting);
	PoseAsset->PastePose(ControlRig, bKey, bMirror, bAdditive);
}

void UControlRigSequencerEditorLibrary::BlendControlRigPoseAsset(UControlRigPoseAsset* PoseAsset, UControlRig* ControlRig, float BlendValue, bool bKey, bool bMirror, bool bAdditive)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("BlendControlRigPoseAsset");
	if (!CheckNotNull(PoseAsset, FunctionName, TEXT("The pose asset is null")) || !CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null")))
	{
		return;
	}
	if (ControlRig->CurrentControlSelection().IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("%s: No control is selected on Control Rig '%s'"), FunctionName, *ControlRig->GetName()));
		return;
	}
	FControlRigControlPose InitialPose;
	PoseAsset->GetCurrentPose(ControlRig, InitialPose);
	const FScopedTransaction Transaction(LOCTEXT("BlendPoseAsset_Transaction", "Blend Pose"), !GIsTransacting);
	PoseAsset->BlendWithInitialPoses(InitialPose, ControlRig, bKey, bMirror, BlendValue, bAdditive);
}

void UControlRigSequencerEditorLibrary::SelectControlRigPoseAssetControls(UControlRigPoseAsset* PoseAsset, UControlRig* ControlRig, bool bMirror, bool bClearSelection)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("SelectControlRigPoseAssetControls");
	if (!CheckNotNull(PoseAsset, FunctionName, TEXT("The pose asset is null")) || !CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null")))
	{
		return;
	}
	if (!PoseAsset->GetControlNames().ContainsByPredicate([ControlRig](const FName& Name) { return ControlRig->FindControl(Name) != nullptr; }))
	{
		RaiseError(FString::Printf(TEXT("%s: None of the pose's controls exist on Control Rig '%s'"), FunctionName, *ControlRig->GetName()));
		return;
	}
	PoseAsset->SelectControls(ControlRig, bMirror, bClearSelection);
}

TArray<FName> UControlRigSequencerEditorLibrary::GetControlRigPoseAssetControls(UControlRigPoseAsset* PoseAsset)
{
	return UE::ControlRigEditor::Scripting::CheckNotNull(PoseAsset, TEXT("GetControlRigPoseAssetControls"), TEXT("The pose asset is null")) ? PoseAsset->GetControlNames() : TArray<FName>();
}

void UControlRigSequencerEditorLibrary::RenameControlRigPoseAssetControl(UControlRigPoseAsset* PoseAsset, FName CurrentName, FName NewName)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("RenameControlRigPoseAssetControl");
	if (!UE::ControlRigEditor::Scripting::CheckAccess(PoseAsset, true, FunctionName, TEXT("The pose asset is null")))
	{
		return;
	}
	const TArray<FName> PoseControls = PoseAsset->GetControlNames();
	if (!PoseControls.Contains(CurrentName))
	{
		RaiseError(FString::Printf(TEXT("%s: Control '%s' is not in the pose"), FunctionName, *CurrentName.ToString()));
		return;
	}
	if (NewName.IsNone() || PoseControls.Contains(NewName))
	{
		RaiseError(FString::Printf(TEXT("%s: The new name '%s' is empty or already in the pose"), FunctionName, *NewName.ToString()));
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("RenamePoseControl_Transaction", "Rename Controls"), !GIsTransacting);
	PoseAsset->Modify();
	PoseAsset->ReplaceControlName(CurrentName, NewName);
}

namespace UE::ControlRigEditor::SequencerLibraryScripting
{
	/** The Control Rig, or its module's rig when ModuleName is set; raises and returns null otherwise. */
	static UControlRig* RequireRigOrModule(UControlRig* ControlRig, const FString& ModuleName, const TCHAR* FunctionName)
	{
		if (!CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null")))
		{
			return nullptr;
		}
		if (ModuleName.IsEmpty())
		{
			return ControlRig;
		}
		UModularRig* ModularRig = Cast<UModularRig>(ControlRig);
		if (!ModularRig)
		{
			RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' is not a modular rig"), FunctionName, *ControlRig->GetName()));
			return nullptr;
		}
		const FRigModuleInstance* Module = ModularRig->FindModule(FName(*ModuleName));
		UControlRig* ModuleRig = Module ? Module->GetRig() : nullptr;
		if (!ModuleRig)
		{
			RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' has no module '%s'"), FunctionName, *ControlRig->GetName(), *ModuleName));
		}
		return ModuleRig;
	}

	/** The Animation Mode toolkit's name for a tool. */
	static FName GetAnimationModeToolName(EControlRigAnimationModeTool Tool)
	{
		switch (Tool)
		{
		case EControlRigAnimationModeTool::PoseLibrary: return FControlRigEditModeToolkit::PoseTabName;
		case EControlRigAnimationModeTool::AnimLayers: return FControlRigEditModeToolkit::AnimLayerTabName;
#if SELECTION_SETS_AS_TAB
		case EControlRigAnimationModeTool::SelectionSets: return FControlRigEditModeToolkit::SelectionSetsTabName;
#else
		case EControlRigAnimationModeTool::SelectionSets: return FControlRigEditModeToolkit::SelectionSetsOverlayName;
#endif
		case EControlRigAnimationModeTool::Tween: return FControlRigEditModeToolkit::TweenOverlayName;
		case EControlRigAnimationModeTool::Constraints: return FControlRigEditModeToolkit::ConstrainingTabName;
		case EControlRigAnimationModeTool::Snapper: return FControlRigEditModeToolkit::SnapperTabName;
		case EControlRigAnimationModeTool::MotionTrails: return FControlRigEditModeToolkit::MotionTrailTabName;
		case EControlRigAnimationModeTool::Details: return FControlRigEditModeToolkit::DetailsTabName;
		case EControlRigAnimationModeTool::Outliner: return FControlRigEditModeToolkit::OutlinerTabName;
		}
		return NAME_None;
	}

	/** The active Animation Mode's toolkit; raises and returns null when Animation Mode is not active or has no toolkit. */
	static TSharedPtr<FControlRigEditModeToolkit> RequireAnimationModeToolkit(const TCHAR* FunctionName)
	{
		FControlRigEditMode* EditMode = RequireAnimationMode(FunctionName);
		TSharedPtr<FControlRigEditModeToolkit> Toolkit = EditMode ? StaticCastSharedPtr<FControlRigEditModeToolkit>(EditMode->GetToolkit()) : nullptr;
		if (EditMode && !Toolkit.IsValid())
		{
			RaiseError(FString::Printf(TEXT("%s: Animation Mode has no toolkit"), FunctionName));
		}
		return Toolkit;
	}
}

bool UControlRigSequencerEditorLibrary::GetControlRigControlsVisible(UControlRig* ControlRig, const FString& ModuleName)
{
	const UControlRig* Rig = UE::ControlRigEditor::SequencerLibraryScripting::RequireRigOrModule(ControlRig, ModuleName, TEXT("GetControlRigControlsVisible"));
	return Rig && Rig->GetControlsVisible();
}

void UControlRigSequencerEditorLibrary::SetControlRigControlsVisible(UControlRig* ControlRig, bool bVisible, const FString& ModuleName)
{
	UControlRig* Rig = UE::ControlRigEditor::SequencerLibraryScripting::RequireRigOrModule(ControlRig, ModuleName, TEXT("SetControlRigControlsVisible"));
	if (!Rig)
	{
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("SetControlsVisibility_Transaction", "Toggle Controls Visibility"), !GIsTransacting);
	Rig->Modify();
	Rig->SetControlsVisible(bVisible);
	FControlRigEditMode* EditMode = IsRunningCommandlet() ? nullptr : static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
	if (EditMode && EditMode->OnControlRigVisibilityChanged().IsBound())
	{
		EditMode->OnControlRigVisibilityChanged().Broadcast({ Rig });
	}
}

void UControlRigSequencerEditorLibrary::SetAnimationModeToolOpen(EControlRigAnimationModeTool Tool, bool bOpen)
{
	if (const TSharedPtr<FControlRigEditModeToolkit> Toolkit = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationModeToolkit(TEXT("SetAnimationModeToolOpen")))
	{
		const FName ToolName = UE::ControlRigEditor::SequencerLibraryScripting::GetAnimationModeToolName(Tool);
		if (bOpen)
		{
			Toolkit->TryInvokeToolkitUI(ToolName);
		}
		else
		{
			Toolkit->TryCloseToolkitUI(ToolName);
		}
	}
}

bool UControlRigSequencerEditorLibrary::IsAnimationModeToolOpen(EControlRigAnimationModeTool Tool)
{
	const TSharedPtr<FControlRigEditModeToolkit> Toolkit = UE::ControlRigEditor::SequencerLibraryScripting::RequireAnimationModeToolkit(TEXT("IsAnimationModeToolOpen"));
	return Toolkit.IsValid() && Toolkit->IsToolkitUIActive(UE::ControlRigEditor::SequencerLibraryScripting::GetAnimationModeToolName(Tool));
}

namespace UE::ControlRigEditor::SequencerLibraryScripting
{
	/** A control setting path from the forms SetControlRigOverride takes, mapping Anim Details' names to control paths. */
	static FString ToControlOverridePath(const FString& InPath)
	{
		static const TPair<const TCHAR*, const TCHAR*> AnimDetailsPaths[] = {
			{ TEXT("DisplayName"), TEXT("TopologyControlSettings->DisplayName") },
			{ TEXT("Shape->bVisible"), TEXT("TopologyControlSettings->bShapeVisible") },
			{ TEXT("Shape->Name"), TEXT("ShapeName") },
			{ TEXT("Shape->Color"), TEXT("ShapeColor") },
			{ TEXT("Shape->Transform"), TEXT("ShapeTransform") },
		};
		for (const TPair<const TCHAR*, const TCHAR*>& Pair : AnimDetailsPaths)
		{
			if (InPath == Pair.Key)
			{
				return Pair.Value;
			}
			if (InPath.StartsWith(FString(Pair.Key) + TEXT("->")))
			{
				return Pair.Value + InPath.RightChop(FCString::Strlen(Pair.Key));
			}
		}
		return InPath;
	}

	/** True for paths on FRigControlShapeData rather than FRigControlElement. */
	static bool IsShapeDataOverridePath(const FString& InPath)
	{
		return InPath == TEXT("ShapeName") || InPath == TEXT("ShapeColor") || InPath.StartsWith(TEXT("ShapeTransform"));
	}

	/** Raises and returns false when the ControlRig.Overrides console variable is off. */
	static bool CheckOverridesEnabled(const TCHAR* FunctionName)
	{
		const IConsoleVariable* OverridesEnabled = IConsoleManager::Get().FindConsoleVariable(TEXT("ControlRig.Overrides"));
		if (!OverridesEnabled || !OverridesEnabled->GetBool())
		{
			RaiseError(FString::Printf(TEXT("%s: Anim overrides are disabled; set ControlRig.Overrides to 1"), FunctionName));
			return false;
		}
		return true;
	}

	/** Reconstructs the rig so its overrides apply, and asks Sequencer to evaluate. */
	static void ApplyOverrides(UControlRig* ControlRig)
	{
		ControlRig->ExecuteConstructionEvents();
		if (const TSharedPtr<ISequencer> Sequencer = GetSequencerFromAsset())
		{
			Sequencer->RequestEvaluate();
		}
	}
}

TArray<FControlRigOverrideInfo> UControlRigSequencerEditorLibrary::GetControlRigOverrides(UControlRig* ControlRig)
{
	TArray<FControlRigOverrideInfo> Overrides;
	if (!UE::ControlRigEditor::Scripting::CheckNotNull(ControlRig, TEXT("GetControlRigOverrides"), TEXT("The Control Rig is null")))
	{
		return Overrides;
	}
	for (int32 AssetIndex = 0; AssetIndex < ControlRig->NumOverrideAssets(); ++AssetIndex)
	{
		if (const UControlRigOverrideAsset* OverrideAsset = ControlRig->GetOverrideAsset(AssetIndex))
		{
			for (const FControlRigOverrideValue& Value : OverrideAsset->Overrides)
			{
				FControlRigOverrideInfo& Info = Overrides.AddDefaulted_GetRef();
				Info.ControlName = Value.GetSubjectKey();
				Info.PropertyPath = Value.GetPath();
				Info.Value = Value.ToString();
			}
		}
	}
	return Overrides;
}

void UControlRigSequencerEditorLibrary::SetControlRigOverride(UControlRig* ControlRig, FName ControlName, const FString& PropertyPath, const FString& Value)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetControlRigOverride");
	if (!CheckOverridesEnabled(FunctionName))
	{
		return;
	}
	const FRigControlElement* ControlElement = RequireControl(ControlRig, ControlName, FunctionName);
	URigHierarchy* Hierarchy = ControlElement ? ControlRig->GetHierarchy() : nullptr;
	if (!Hierarchy)
	{
		return;
	}
	const FString Path = ToControlOverridePath(PropertyPath);
	const bool bShapeData = IsShapeDataOverridePath(Path);
	const UStruct* SubjectStruct = bShapeData ? FRigControlShapeData::StaticStruct() : FRigControlElement::StaticStruct();
	const void* SubjectPtr = bShapeData ? static_cast<const void*>(&Hierarchy->GetControlSettingsShapeData(ControlElement)) : static_cast<const void*>(ControlElement);
	FControlRigOverrideValue OverrideValue(Path, SubjectStruct, SubjectPtr, ControlName);
	if (!OverrideValue.IsValid())
	{
		RaiseError(FString::Printf(TEXT("%s: '%s' is not a setting of control '%s'"), FunctionName, *PropertyPath, *ControlName.ToString()));
		return;
	}
	TArray<FString> ImportMessages;
	if (!Value.IsEmpty() && !OverrideValue.SetFromString(Value, [&ImportMessages](const TCHAR* InMessage, ELogVerbosity::Type) { ImportMessages.Add(InMessage); }))
	{
		RaiseError(FString::Printf(TEXT("%s: '%s' cannot be read as the value of '%s' (%s)"), FunctionName, *Value, *PropertyPath, *FString::Join(ImportMessages, TEXT("; "))));
		return;
	}

	UControlRigOverrideAsset* ExistingAsset = nullptr;
	bool bHasParentOverride = false;
	for (int32 AssetIndex = 0; AssetIndex < ControlRig->NumOverrideAssets(); ++AssetIndex)
	{
		if (UControlRigOverrideAsset* LinkedAsset = ControlRig->GetOverrideAsset(AssetIndex))
		{
			if (LinkedAsset->Overrides.Contains(Path, ControlName))
			{
				ExistingAsset = LinkedAsset;
			}
			bHasParentOverride |= LinkedAsset->Overrides.ContainsParentPathOf(Path, ControlName);
		}
	}
	if (!ExistingAsset && bHasParentOverride)
	{
		RaiseError(FString::Printf(TEXT("%s: A parent of '%s' is already overridden on control '%s'; edit or remove that override"), FunctionName, *PropertyPath, *ControlName.ToString()));
		return;
	}

	const bool bCreateOverrideAsset = !ExistingAsset && ControlRig->NumOverrideAssets() == 0;
	if (bCreateOverrideAsset)
	{
		const UObject* RigAsset = ControlRig->GetAssetReference().Get();
		if (!RigAsset)
		{
			RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' has no asset to name an override asset after"), FunctionName, *ControlRig->GetName()));
			return;
		}
		// The asset UControlRigOverrideAsset::CreateOverrideAssetInDeveloperFolder creates.
		const FString AssetName = FPaths::GetBaseFilename(RigAsset->GetOutermost()->GetName()) + TEXT("_Override");
		const FString PackageName = FPaths::Combine(FPackageName::FilenameToLongPackageName(FPaths::GameUserDeveloperDir()).LeftChop(1), TEXT("Overrides"), AssetName);
		if (!UE::ControlRigEditor::Scripting::CheckNewAsset(PackageName + TEXT(".") + AssetName, FunctionName))
		{
			return;
		}
	}
	else if (!UE::ControlRigEditor::Scripting::CheckAccess(ExistingAsset ? ExistingAsset : ControlRig->GetLastOverrideAsset(), true, FunctionName, TEXT("The override asset is null")))
	{
		return;
	}
	const FScopedTransaction Transaction(Value.IsEmpty() ? LOCTEXT("AddOverride_Transaction", "Add Override") : LOCTEXT("EditOverride_Transaction", "Edit Override Value"), !GIsTransacting);
	if (bCreateOverrideAsset)
	{
		UControlRigOverrideAsset* CreatedAsset = UControlRigOverrideAsset::CreateOverrideAssetInDeveloperFolder(ControlRig);
		if (!CreatedAsset)
		{
			RaiseError(FString::Printf(TEXT("%s: Creating an override asset for Control Rig '%s' failed"), FunctionName, *ControlRig->GetName()));
			return;
		}
		CreatedAsset->Overrides.SetUsesKeyForSubject(false);
		ControlRig->LinkOverrideAsset(CreatedAsset);
	}
	UControlRigOverrideAsset* OverrideAsset = ExistingAsset ? ExistingAsset : ControlRig->GetLastOverrideAsset();
	if (!OverrideAsset)
	{
		RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' has no override asset"), FunctionName, *ControlRig->GetName()));
		return;
	}
	OverrideAsset->Modify();
	if (!OverrideAsset->Overrides.FindOrAdd(OverrideValue))
	{
		RaiseError(FString::Printf(TEXT("%s: Overriding '%s' on control '%s' failed"), FunctionName, *PropertyPath, *ControlName.ToString()));
		return;
	}
	OverrideAsset->BroadcastChanged();
	ApplyOverrides(ControlRig);
}

bool UControlRigSequencerEditorLibrary::RemoveControlRigOverride(UControlRig* ControlRig, FName ControlName, const FString& PropertyPath)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	if (!CheckNotNull(ControlRig, TEXT("RemoveControlRigOverride"), TEXT("The Control Rig is null")))
	{
		return false;
	}
	const FString Path = ToControlOverridePath(PropertyPath);
	for (int32 AssetIndex = 0; AssetIndex < ControlRig->NumOverrideAssets(); ++AssetIndex)
	{
		const UControlRigOverrideAsset* OverrideAsset = ControlRig->GetOverrideAsset(AssetIndex);
		if (OverrideAsset && OverrideAsset->Overrides.Contains(Path, ControlName)
			&& !UE::ControlRigEditor::Scripting::CheckAccess(OverrideAsset, true, TEXT("RemoveControlRigOverride"), TEXT("The override asset is null")))
		{
			return false;
		}
	}
	const FScopedTransaction Transaction(LOCTEXT("ClearOverride_Transaction", "Clear Override"), !GIsTransacting);
	bool bRemoved = false;
	for (int32 AssetIndex = 0; AssetIndex < ControlRig->NumOverrideAssets(); ++AssetIndex)
	{
		UControlRigOverrideAsset* OverrideAsset = ControlRig->GetOverrideAsset(AssetIndex);
		if (OverrideAsset && OverrideAsset->Overrides.Contains(Path, ControlName))
		{
			OverrideAsset->Modify();
			OverrideAsset->Overrides.Remove(Path, ControlName);
			OverrideAsset->BroadcastChanged();
			bRemoved = true;
		}
	}
	if (bRemoved)
	{
		ApplyOverrides(ControlRig);
	}
	return bRemoved;
}

void UControlRigSequencerEditorLibrary::SetActorWorldTransform(ULevelSequence* LevelSequence, AActor* Actor, FFrameNumber Frame, const FTransform& WorldTransform, EMovieSceneTimeUnit TimeUnit)
{
	SetActorWorldTransforms(LevelSequence, Actor, { Frame }, { WorldTransform }, TimeUnit);
}

void UControlRigSequencerEditorLibrary::SetActorWorldTransforms(ULevelSequence* LevelSequence, AActor* Actor, const TArray<FFrameNumber>& Frames, const TArray<FTransform>& WorldTransforms,
	EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("SetActorWorldTransforms");
	const TSharedPtr<ISequencer> Sequencer = RequireFocusedSequencer(LevelSequence, FunctionName);
	UMovieScene* MovieScene = Sequencer ? UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, FunctionName) : nullptr;
	if (!MovieScene || !CheckNotNull(Actor, FunctionName, TEXT("The actor is null")))
	{
		return;
	}
	if (Frames.Num() != WorldTransforms.Num())
	{
		RaiseError(FString::Printf(TEXT("%s: %d frames and %d world transforms were given; the counts must match"), FunctionName, Frames.Num(), WorldTransforms.Num()));
		return;
	}
	USceneComponent* RootComponent = Actor->GetRootComponent();
	const FGuid Binding = Sequencer->GetHandleToObject(Actor, false);
	if (!RootComponent || !Binding.IsValid())
	{
		RaiseError(FString::Printf(TEXT("%s: Actor '%s' is not bound in level sequence '%s'"), FunctionName, *Actor->GetActorLabel(), *LevelSequence->GetName()));
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetActorWorldTransforms_Transaction", "Set Actor World Transforms"), !GIsTransacting);
	UMovieScene3DTransformTrack* Track = MovieScene->FindTrack<UMovieScene3DTransformTrack>(Binding);
	if (!Track)
	{
		MovieScene->Modify();
		Track = MovieScene->AddTrack<UMovieScene3DTransformTrack>(Binding);
	}
	const auto IsAbsolute = [](const UMovieSceneSection* InSection)
	{
		return InSection && (!InSection->GetBlendType().IsValid() || InSection->GetBlendType().Get() == EMovieSceneBlendType::Absolute);
	};
	UMovieScene3DTransformSection* Section = Track ? Cast<UMovieScene3DTransformSection>(Track->GetSectionToKey()) : nullptr;
	if (!IsAbsolute(Section))
	{
		Section = nullptr;
		for (UMovieSceneSection* TrackSection : Track ? Track->GetAllSections() : TArray<UMovieSceneSection*>())
		{
			if (IsAbsolute(TrackSection))
			{
				Section = Cast<UMovieScene3DTransformSection>(TrackSection);
				break;
			}
		}
	}
	if (Track && !Section && !Track->GetAllSections().IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("%s: The Transform track of actor '%s' has no Absolute section to key world transforms into"), FunctionName, *Actor->GetActorLabel()));
		return;
	}
	if (Track && !Section)
	{
		Track->Modify();
		Section = Cast<UMovieScene3DTransformSection>(Track->CreateNewSection());
		if (Section)
		{
			Section->SetRange(TRange<FFrameNumber>::All());
			Track->AddSection(*Section);
		}
	}
	if (!Section)
	{
		RaiseError(FString::Printf(TEXT("%s: Adding a Transform section for actor '%s' failed"), FunctionName, *Actor->GetActorLabel()));
		return;
	}
	Section->Modify();

	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	const FConstraintsManagerController& Controller = FConstraintsManagerController::Get(Actor->GetWorld());
	TArrayView<FMovieSceneDoubleChannel*> Channels = Section->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
	if (Channels.Num() < 9)
	{
		RaiseError(FString::Printf(TEXT("%s: The Transform section of actor '%s' has no location, rotation and scale channels"), FunctionName, *Actor->GetActorLabel()));
		return;
	}
	TArray<FFrameNumber> Ticks;
	ConvertFramesToTickResolution(MovieScene, Frames, TimeUnit, Ticks);
	// Reads the attach parent at each frame, including parents switched by an Attach track.
	const TArray<FTransform> ParentTransforms = SampleWorldTransforms(Sequencer.Get(), Actor, Ticks, [RootComponent]()
	{
		const USceneComponent* AttachParent = RootComponent->GetAttachParent();
		return AttachParent ? AttachParent->GetSocketTransform(RootComponent->GetAttachSocketName()) : FTransform::Identity;
	});
	for (int32 Index = 0; Index < Frames.Num(); ++Index)
	{
		const FFrameNumber Tick = Ticks[Index];
		const FFrameTime RootTime = Sequencer->GetFocusedMovieSceneSequenceTransformUnwarped().Inverse().TryTransformTime(FFrameTime(Tick)).Get(FFrameTime(Tick));
		const FMovieSceneContext Context = FMovieSceneContext(FMovieSceneEvaluationRange(RootTime, TickResolution), Sequencer->GetPlaybackStatus()).SetHasJumped(true);
		Sequencer->GetEvaluationTemplate().EvaluateSynchronousBlocking(Context);
		Controller.EvaluateAllConstraints();
		Section->ExpandToFrame(Tick);

		const FTransform ParentTransform = ParentTransforms.IsValidIndex(Index) ? ParentTransforms[Index] : FTransform::Identity;
		const FTransform& WorldTransform = WorldTransforms[Index];
		FTransform LocalTransform = WorldTransform.GetRelativeTransform(ParentTransform);
		TArray<TWeakObjectPtr<UTickableConstraint>> Constraints;
		UE::TransformConstraintUtil::GetParentConstraints(Actor->GetWorld(), Actor, Constraints);
		if (Constraints.IsValidIndex(UE::TransformConstraintUtil::GetLastActiveConstraintIndex(Constraints)))
		{
			if (const TOptional<FTransform> Relative = UE::TransformConstraintUtil::GetConstraintsRelativeTransform(Constraints, LocalTransform, WorldTransform))
			{
				LocalTransform = *Relative;
			}
		}

		FRotator Rotation = LocalTransform.GetRotation().Rotator();
		double CurveRoll = 0.0, CurvePitch = 0.0, CurveYaw = 0.0;
		if (Channels[3]->Evaluate(FFrameTime(Tick), CurveRoll) && Channels[4]->Evaluate(FFrameTime(Tick), CurvePitch) && Channels[5]->Evaluate(FFrameTime(Tick), CurveYaw))
		{
			// Winds the rotation to the curve's value at this frame.
			FRotator(CurvePitch, CurveYaw, CurveRoll).SetClosestToMe(Rotation);
		}
		const FVector Location = LocalTransform.GetLocation();
		const FVector Scale = LocalTransform.GetScale3D();
		const double Values[9] = { Location.X, Location.Y, Location.Z, Rotation.Roll, Rotation.Pitch, Rotation.Yaw, Scale.X, Scale.Y, Scale.Z };
		for (int32 ChannelIndex = 0; ChannelIndex < 9; ++ChannelIndex)
		{
			TMovieSceneChannelData<FMovieSceneDoubleValue> ChannelData = Channels[ChannelIndex]->GetData();
			MovieSceneToolHelpers::SetOrAddKey(ChannelData, Tick, Values[ChannelIndex]);
		}
	}
	for (int32 ChannelIndex = 0; ChannelIndex < 9; ++ChannelIndex)
	{
		Channels[ChannelIndex]->AutoSetTangents();
	}
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	// Re-evaluates the sequence at the current time.
	Sequencer->ForceEvaluate();
}

namespace UE::ControlRigEditor::SequencerLibraryScripting
{
	/** Removes a channel's keys, keeping the first key's value as its default; returns how many were removed. */
	template<typename ChannelType>
	static int32 RemoveKeysKeepingFirstValue(ChannelType& Channel)
	{
		TArray<FFrameNumber> Times;
		TArray<FKeyHandle> Handles;
		Channel.GetKeys(TRange<FFrameNumber>::All(), &Times, &Handles);
		if (Handles.IsEmpty())
		{
			return 0;
		}
		const auto FirstValue = Channel.GetData().GetValues()[0];
		if constexpr (std::is_same_v<ChannelType, FMovieSceneFloatChannel>)
		{
			Channel.SetDefault(FirstValue.Value);
		}
		else
		{
			Channel.SetDefault(FirstValue);
		}
		Channel.DeleteKeys(Handles);
		return Handles.Num();
	}

	/** Raises unless every control exists on the rig. */
	static bool RequireControls(UControlRig* ControlRig, const TArray<FName>& ControlNames, const TCHAR* FunctionName)
	{
		if (!CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null")))
		{
			return false;
		}
		for (const FName& ControlName : ControlNames)
		{
			if (!RequireControl(ControlRig, ControlName, FunctionName))
			{
				return false;
			}
		}
		return true;
	}
}

int32 UControlRigSequencerEditorLibrary::DeleteControlRigControlKeys(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("DeleteControlRigControlKeys");
	const TSharedPtr<ISequencer> Sequencer = RequireFocusedSequencer(LevelSequence, FunctionName);
	if (!Sequencer || !UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, true, FunctionName) || !RequireControls(ControlRig, ControlNames, FunctionName))
	{
		return 0;
	}
	UMovieSceneControlRigParameterTrack* Track = FControlRigSequencerHelpers::FindControlRigTrack(LevelSequence, ControlRig);
	if (!Track || Track->GetAllSections().IsEmpty())
	{
		RaiseError(FString::Printf(TEXT("%s: Control Rig '%s' has no track in the level sequence"), FunctionName, *ControlRig->GetName()));
		return 0;
	}
	const FScopedTransaction Transaction(LOCTEXT("DeleteControlKeys_Transaction", "Remove All Keys"), !GIsTransacting);
	int32 NumRemoved = 0;
	for (const FName& ControlName : ControlNames)
	{
		UMovieSceneSection* SectionToKey = Track->GetSectionToKey(ControlName);
		UMovieSceneControlRigParameterSection* Section = Cast<UMovieSceneControlRigParameterSection>(SectionToKey ? SectionToKey : Track->GetAllSections()[0]);
		if (!Section)
		{
			continue;
		}
		Section->Modify();
		for (FMovieSceneFloatChannel* Channel : FControlRigSequencerHelpers::GetFloatChannels(ControlRig, ControlName, Section))
		{
			NumRemoved += Channel ? RemoveKeysKeepingFirstValue(*Channel) : 0;
		}
		for (FMovieSceneBoolChannel* Channel : FControlRigSequencerHelpers::GetBoolChannels(ControlRig, ControlName, Section))
		{
			NumRemoved += Channel ? RemoveKeysKeepingFirstValue(*Channel) : 0;
		}
		for (FMovieSceneIntegerChannel* Channel : FControlRigSequencerHelpers::GetIntegerChannels(ControlRig, ControlName, Section))
		{
			NumRemoved += Channel ? RemoveKeysKeepingFirstValue(*Channel) : 0;
		}
		for (FMovieSceneByteChannel* Channel : FControlRigSequencerHelpers::GetByteChannels(ControlRig, ControlName, Section))
		{
			NumRemoved += Channel ? RemoveKeysKeepingFirstValue(*Channel) : 0;
		}
	}
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	return NumRemoved;
}

void UControlRigSequencerEditorLibrary::ResetControlRigControlsToDefault(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames, bool bSetKey)
{
	using namespace UE::ControlRigEditor::SequencerLibraryScripting;
	static const TCHAR* FunctionName = TEXT("ResetControlRigControlsToDefault");
	const TSharedPtr<ISequencer> Sequencer = RequireFocusedSequencer(LevelSequence, FunctionName);
	if (!Sequencer || !UE::ControlRigEditor::Scripting::CheckMovieScene(LevelSequence, bSetKey, FunctionName) || !RequireControls(ControlRig, ControlNames, FunctionName))
	{
		return;
	}
	const FScopedTransaction Transaction(LOCTEXT("ResetValueToDefault_Transaction", "Reset Value To Default"), !GIsTransacting);
	FRigControlModifiedContext Context;
	Context.SetKey = bSetKey ? EControlRigSetKey::Always : EControlRigSetKey::DoNotCare;
	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
	for (const FName& ControlName : ControlNames)
	{
		if (FRigControlElement* ControlElement = ControlRig->FindControl(ControlName))
		{
			const FRigControlValue InitialValue = Hierarchy->GetControlValue(ControlElement, ERigControlValueType::Initial);
			const ERigControlType ControlType = Hierarchy->GetControlType(ControlElement);
			const bool bHasEulerAngle = ControlType == ERigControlType::Rotator || ControlType == ERigControlType::EulerTransform
				|| ControlType == ERigControlType::Transform || ControlType == ERigControlType::TransformNoScale;
			const FVector InitialEulerAngle = Hierarchy->GetControlSpecifiedEulerAngle(ControlElement, true);
			if (bHasEulerAngle)
			{
				Hierarchy->SetControlSpecifiedEulerAngle(ControlElement, InitialEulerAngle);
			}
			ControlRig->SetControlValueImpl(ControlName, InitialValue, true, Context);
			if (bHasEulerAngle)
			{
				Hierarchy->SetControlSpecifiedEulerAngle(ControlElement, InitialEulerAngle);
			}
		}
	}
	ControlRig->Evaluate_AnyThread();
}

bool UControlRigSequencerEditorLibrary::RecreateControlRigWithNewSettings(UMovieSceneControlRigParameterTrack* InTrack, const TMap<FName, FString>& InSettingsToOverride)
{
	if (!UE::ControlRigEditor::SequencerLibraryScripting::RequireControlRigTrack(InTrack, true, TEXT("RecreateControlRigWithNewSettings")))
	{
		return false;
	}

	UControlRig* ControlRig = InTrack->GetControlRig();
	if (!ControlRig)
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("RecreateControlRigWithNewSettings: The track has no Control Rig"));
		return false;
	}

	FInstancedPropertyBag NewSettings = InTrack->BuildNewRigSettings(InSettingsToOverride);
	if (!NewSettings.IsValid())
	{
		UE::ControlRigEditor::Scripting::RaiseError(TEXT("RecreateControlRigWithNewSettings: The settings overrides did not produce valid rig settings"));
		return false;
	}
	
	FScopedTransaction Transaction(LOCTEXT("RecreateControlRigWithNewSettings_Transaction", "Recreated Control Rig with New Settings"));
	
	InTrack->UpdateControlRigSettingsOverrides(NewSettings);
	InTrack->RecreateControlRig();

	TWeakPtr<ISequencer> WeakSequencer = GetSequencerFromAsset();
	if (WeakSequencer.IsValid())
	{
		WeakSequencer.Pin()->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	}
	
	return true;
}

namespace UE::ControlRigEditor::SequencerLibraryAsync
{
	using UE::ControlRigEditor::Scripting::FScopedErrorCapture;

	/** Keeps a call's UObject inputs alive until its deferred work runs, and reports whether any was destroyed meanwhile. */
	class FInputs
	{
	public:
		FInputs(std::initializer_list<const UObject*> InObjects)
		{
			for (const UObject* Object : InObjects)
			{
				Add(Object);
			}
		}

		void Add(const UObject* Object)
		{
			if (Object)
			{
				Objects.Emplace(Object);
			}
		}

		bool AreAlive() const
		{
			return Algo::AllOf(Objects, [](const TStrongObjectPtr<const UObject>& Object) { return IsValid(Object.Get()); });
		}

	private:
		TArray<TStrongObjectPtr<const UObject>> Objects;
	};

	/** Runs Validate with script errors captured; fails Result and returns false when it raised or returned false. */
	template<typename ValidateT>
	bool ValidateNow(UAsyncFunctionResult* Result, const TCHAR* FunctionName, ValidateT&& Validate)
	{
		FScopedErrorCapture Capture;
		const bool bValid = Validate();
		if (bValid && !Capture.HasErrors())
		{
			return true;
		}
		Result->SetError(Capture.HasErrors() ? Capture.GetErrors() : FString::Printf(TEXT("%s: Invalid arguments"), FunctionName));
		return false;
	}

	UE::Sequencer::FAsyncCompletion FailWith(UAsyncFunctionResult* Result, FString Error)
	{
		return [Result, Error = MoveTemp(Error)]()
		{
			Result->SetError(Error);
		};
	}

	FString DestroyedInputError(const TCHAR* FunctionName)
	{
		return FString::Printf(TEXT("%s: An input was destroyed before the operation ran"), FunctionName);
	}

	/** Depth of deferred Control Rig async work currently running. */
	static int32 RunningWorkDepth = 0;

	/** World-tick timeout for work rescheduled behind other running Control Rig async work. */
	static constexpr double RescheduledWorkTimeoutSeconds = 600.0;

	/** After a world tick, runs Edit with script errors captured, then completes Result after the next world tick. */
	void EditAfterWorldTick(UAsyncFunctionResultVoid* Result, const TCHAR* FunctionName, FInputs&& Inputs, TUniqueFunction<bool()>&& Edit, double TimeoutSeconds = 10.0)
	{
		UE::Sequencer::AfterWorldTick(Result, [Result, FunctionName, Inputs = MoveTemp(Inputs), Edit = MoveTemp(Edit)]() mutable -> UE::Sequencer::FAsyncCompletion
		{
			if (RunningWorkDepth > 0)
			{
				// Reschedules after the next world tick instead of running inside another call's work and capture step.
				return [Result, FunctionName, Inputs = MoveTemp(Inputs), Edit = MoveTemp(Edit)]() mutable
				{
					EditAfterWorldTick(Result, FunctionName, MoveTemp(Inputs), MoveTemp(Edit), RescheduledWorkTimeoutSeconds);
				};
			}
			if (!Inputs.AreAlive())
			{
				return FailWith(Result, DestroyedInputError(FunctionName));
			}
			TGuardValue<int32> DepthGuard(RunningWorkDepth, RunningWorkDepth + 1);
			FScopedErrorCapture Capture;
			const bool bSucceeded = Edit();
			if (Capture.HasErrors() || !bSucceeded)
			{
				return FailWith(Result, Capture.HasErrors() ? Capture.GetErrors() : FString::Printf(TEXT("%s: The operation failed"), FunctionName));
			}
			return [Result]()
			{
				UE::Sequencer::CompleteAfterWorldTick(Result);
			};
		}, {}, TimeoutSeconds);
	}

	/** After a world tick, runs Read with script errors captured and completes Result with its value. */
	template<typename ResultT, typename ReadT>
	void ReadAfterWorldTick(ResultT* Result, const TCHAR* FunctionName, FInputs&& Inputs, ReadT Read, double TimeoutSeconds = 10.0)
	{
		UE::Sequencer::AfterWorldTick(Result, [Result, FunctionName, Inputs = MoveTemp(Inputs), Read = MoveTemp(Read)]() mutable -> UE::Sequencer::FAsyncCompletion
		{
			if (RunningWorkDepth > 0)
			{
				// Reschedules after the next world tick instead of running inside another call's work and capture step.
				return [Result, FunctionName, Inputs = MoveTemp(Inputs), Read = MoveTemp(Read)]() mutable
				{
					ReadAfterWorldTick(Result, FunctionName, MoveTemp(Inputs), MoveTemp(Read), RescheduledWorkTimeoutSeconds);
				};
			}
			if (!Inputs.AreAlive())
			{
				return FailWith(Result, DestroyedInputError(FunctionName));
			}
			TGuardValue<int32> DepthGuard(RunningWorkDepth, RunningWorkDepth + 1);
			FScopedErrorCapture Capture;
			decltype(Read()) Value = Read();
			if (Capture.HasErrors())
			{
				return FailWith(Result, Capture.GetErrors());
			}
			return [Result, Value = MoveTemp(Value)]() mutable
			{
				Result->SetValue(MoveTemp(Value));
			};
		}, {}, TimeoutSeconds);
	}

	/** EditAfterWorldTick for an edit that returns a value: completes Result with that value after the next world tick. */
	template<typename ResultT, typename EditT>
	void EditWithValueAfterWorldTick(ResultT* Result, const TCHAR* FunctionName, FInputs&& Inputs, EditT Edit, double TimeoutSeconds = 10.0)
	{
		UE::Sequencer::AfterWorldTick(Result, [Result, FunctionName, Inputs = MoveTemp(Inputs), Edit = MoveTemp(Edit)]() mutable -> UE::Sequencer::FAsyncCompletion
		{
			if (RunningWorkDepth > 0)
			{
				// Reschedules after the next world tick instead of running inside another call's work and capture step.
				return [Result, FunctionName, Inputs = MoveTemp(Inputs), Edit = MoveTemp(Edit)]() mutable
				{
					EditWithValueAfterWorldTick(Result, FunctionName, MoveTemp(Inputs), MoveTemp(Edit), RescheduledWorkTimeoutSeconds);
				};
			}
			if (!Inputs.AreAlive())
			{
				return FailWith(Result, DestroyedInputError(FunctionName));
			}
			TGuardValue<int32> DepthGuard(RunningWorkDepth, RunningWorkDepth + 1);
			FScopedErrorCapture Capture;
			decltype(Edit()) Value = Edit();
			if (Capture.HasErrors())
			{
				return FailWith(Result, Capture.GetErrors());
			}
			return [Result, Value = MoveTemp(Value)]() mutable
			{
				UE::Sequencer::AfterWorldTick(Result, [Result, Value = MoveTemp(Value)]() mutable -> UE::Sequencer::FAsyncCompletion
				{
					return [Result, Value = MoveTemp(Value)]() mutable
					{
						Result->SetValue(MoveTemp(Value));
					};
				});
			};
		}, {}, TimeoutSeconds);
	}

	bool CheckReference(const FControlRigAssetStrongReference& InRef, const TCHAR* FunctionName)
	{
		if (!InRef.IsValid())
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: The Control Rig reference is not valid"), FunctionName));
			return false;
		}
		return true;
	}
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::BakeToControlRigFromReferenceAsync(UWorld* World, ULevelSequence* LevelSequence, const FControlRigAssetStrongReference& InRef,
	UAnimSeqExportOption* ExportOptions, bool bReduceKeys, float Tolerance, const FMovieSceneBindingProxy& Binding, bool bResetControls)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("BakeToControlRigFromReferenceAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [World, LevelSequence, &InRef, ExportOptions]()
	{
		return Scripting::CheckNotNull(World, FunctionName, TEXT("The world is null"))
			&& Scripting::CheckMovieScene(LevelSequence, true, FunctionName)
			&& SequencerLibraryAsync::CheckReference(InRef, FunctionName)
			&& Scripting::CheckAssetReference(LevelSequence, Scripting::GetRigReferenceAsset(InRef), FunctionName)
			&& Scripting::CheckNotNull(ExportOptions, FunctionName, TEXT("The export options are null"));
	}))
	{
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName,
			{ World, LevelSequence, ExportOptions, Binding.Sequence.Get(), InRef.GetBlueprintClass().Get(), InRef.GetControlRigAsset().Get() },
			[World, LevelSequence, InRef, ExportOptions, bReduceKeys, Tolerance, Binding, bResetControls]()
		{
			return BakeToControlRigFromReference(World, LevelSequence, InRef, ExportOptions, bReduceKeys, Tolerance, Binding, bResetControls);
		});
	}
	return Result;
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::LoadAnimSequenceIntoControlRigSectionWithRangeAsync(UMovieSceneSection* MovieSceneSection, UAnimSequence* AnimSequence,
	USkeletalMeshComponent* SkelMeshComp, FFrameNumber InStartFrame, bool bUseCustomAnimRange, FFrameNumber AnimStartRange, FFrameNumber AnimEndRange,
	EMovieSceneTimeUnit TimeUnit, bool bKeyReduce, float Tolerance, EMovieSceneKeyInterpolation Interpolation, bool bResetControls, bool bOntoSelectedControls)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("LoadAnimSequenceIntoControlRigSectionWithRangeAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [MovieSceneSection, AnimSequence]()
	{
		return Scripting::CheckAccess(MovieSceneSection, true, FunctionName, TEXT("The section is null"))
			&& Scripting::CheckAccess(AnimSequence, false, FunctionName, TEXT("The animation sequence is null"));
	}))
	{
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName, { MovieSceneSection, AnimSequence, SkelMeshComp },
			[MovieSceneSection, AnimSequence, SkelMeshComp, InStartFrame, bUseCustomAnimRange, AnimStartRange, AnimEndRange, TimeUnit, bKeyReduce, Tolerance,
				Interpolation, bResetControls, bOntoSelectedControls]()
		{
			return LoadAnimSequenceIntoControlRigSectionWithRange(MovieSceneSection, AnimSequence, SkelMeshComp, InStartFrame, bUseCustomAnimRange, AnimStartRange,
				AnimEndRange, TimeUnit, bKeyReduce, Tolerance, Interpolation, bResetControls, bOntoSelectedControls);
		});
	}
	return Result;
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::BakeControlRigSpaceAsync(ULevelSequence* InSequence, UControlRig* InControlRig, const TArray<FName>& InControlNames,
	FRigSpacePickerBakeSettings InSettings, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("BakeControlRigSpaceAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [InControlRig]()
	{
		return Scripting::CheckNotNull(InControlRig, FunctionName, TEXT("The Control Rig is null"));
	}))
	{
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName, { InSequence, InControlRig },
			[InSequence, InControlRig, InControlNames, InSettings, TimeUnit]()
		{
			return BakeControlRigSpace(InSequence, InControlRig, InControlNames, InSettings, TimeUnit);
		});
	}
	return Result;
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::BakeConstraintsWithSettingsAsync(UWorld* World, const TArray<UTickableConstraint*>& Constraints, const FBakingAnimationKeySettings& Settings)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("BakeConstraintsWithSettingsAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [World]()
	{
		return Scripting::CheckNotNull(World, FunctionName, TEXT("The world is null"));
	}))
	{
		SequencerLibraryAsync::FInputs Inputs{ World };
		for (const UTickableConstraint* Constraint : Constraints)
		{
			Inputs.Add(Constraint);
		}
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName, MoveTemp(Inputs), [World, Constraints, Settings]()
		{
			return BakeConstraintsWithSettings(World, Constraints, Settings);
		});
	}
	return Result;
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::BakeInvertedPoseAsync(ULevelSequence* LevelSequence, UControlRig* ControlRig)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("BakeInvertedPoseAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [LevelSequence, ControlRig]()
	{
		return Scripting::CheckMovieScene(LevelSequence, true, FunctionName) != nullptr && Scripting::CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null"));
	}))
	{
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName, { LevelSequence, ControlRig }, [LevelSequence, ControlRig]()
		{
			BakeInvertedPose(LevelSequence, ControlRig);
			return true;
		});
	}
	return Result;
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::CollapseControlRigAnimLayersWithSettingsAsync(ULevelSequence* InSequence, UMovieSceneControlRigParameterTrack* InTrack,
	const FBakingAnimationKeySettings& InSettings)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("CollapseControlRigAnimLayersWithSettingsAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [InTrack]()
	{
		return Scripting::CheckAccess(InTrack, true, FunctionName, TEXT("The track is null"));
	}))
	{
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName, { InSequence, InTrack }, [InSequence, InTrack, InSettings]()
		{
			return CollapseControlRigAnimLayersWithSettings(InSequence, InTrack, InSettings);
		});
	}
	return Result;
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::MergeAnimLayersWithSettingsAsync(const TArray<int32>& Indices, const FMergeAnimLayerSettings& MergeAnimLayerSettings)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("MergeAnimLayersWithSettingsAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [&Indices]()
	{
		if (Indices.IsEmpty())
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: No anim layer indices were given"), FunctionName));
			return false;
		}
		return true;
	}))
	{
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName, {}, [Indices, MergeAnimLayerSettings]()
		{
			return MergeAnimLayersWithSettings(Indices, MergeAnimLayerSettings);
		});
	}
	return Result;
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::SnapControlRigAsync(ULevelSequence* LevelSequence, FFrameNumber StartFrame, FFrameNumber EndFrame,
	const FControlRigSnapperSelection& ChildrenToSnap, const FControlRigSnapperSelection& ParentToSnap, const UControlRigSnapSettings* SnapSettings, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("SnapControlRigAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [LevelSequence]()
	{
		return Scripting::CheckMovieScene(LevelSequence, true, FunctionName) != nullptr;
	}))
	{
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName, { LevelSequence, SnapSettings },
			[LevelSequence, StartFrame, EndFrame, ChildrenToSnap, ParentToSnap, SnapSettings, TimeUnit]()
		{
			return SnapControlRig(LevelSequence, StartFrame, EndFrame, ChildrenToSnap, ParentToSnap, SnapSettings, TimeUnit);
		});
	}
	return Result;
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::ExportAnimSequenceFromSequencerAsync(UAnimSequence* AnimSequence, UAnimSeqExportOption* ExportOption,
	const FMovieSceneBindingProxy& Binding, bool bCreateLink)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("ExportAnimSequenceFromSequencerAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [AnimSequence, ExportOption, &Binding, bCreateLink]()
	{
		return Scripting::CheckAccess(AnimSequence, true, FunctionName, TEXT("The animation sequence is null"))
			&& Scripting::CheckAccess(Binding.Sequence, bCreateLink, FunctionName, TEXT("The binding has no sequence"))
			&& (!bCreateLink || LinkedAnimScripting::CheckCanLinkAnimSequence(Cast<ULevelSequence>(Binding.Sequence.Get()), AnimSequence, ExportOption, Binding, FunctionName));
	}))
	{
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName, { AnimSequence, ExportOption, Binding.Sequence.Get() },
			[AnimSequence, ExportOption, Binding, bCreateLink]()
		{
			return ExportAnimSequenceFromSequencer(AnimSequence, ExportOption, Binding, bCreateLink);
		});
	}
	return Result;
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::ImportFBXToControlRigTrackAsync(UWorld* World, ULevelSequence* InSequence, UMovieSceneControlRigParameterTrack* InTrack,
	UMovieSceneControlRigParameterSection* InSection, const TArray<FString>& SelectedControlRigNames,
	UMovieSceneUserImportFBXControlRigSettings* ImportFBXControlRigSettings, const FString& ImportFilename)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("ImportFBXToControlRigTrackAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [World, InSequence, InTrack, ImportFBXControlRigSettings]()
	{
		return Scripting::CheckNotNull(World, FunctionName, TEXT("The world is null"))
			&& Scripting::CheckMovieScene(InSequence, true, FunctionName)
			&& Scripting::CheckAccess(InTrack, true, FunctionName, TEXT("The track is null"))
			&& Scripting::CheckNotNull(ImportFBXControlRigSettings, FunctionName, TEXT("The import settings are null"));
	}))
	{
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName, { World, InSequence, InTrack, InSection, ImportFBXControlRigSettings },
			[World, InSequence, InTrack, InSection, SelectedControlRigNames, ImportFBXControlRigSettings, ImportFilename]()
		{
			return ImportFBXToControlRigTrack(World, InSequence, InTrack, InSection, SelectedControlRigNames, ImportFBXControlRigSettings, ImportFilename);
		});
	}
	return Result;
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::ExportFBXFromControlRigSectionAsync(ULevelSequence* Sequence, const UMovieSceneControlRigParameterSection* Section,
	const UMovieSceneUserExportFBXControlRigSettings* ExportFBXControlRigSettings)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("ExportFBXFromControlRigSectionAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [Sequence, Section, ExportFBXControlRigSettings]()
	{
		return Scripting::CheckMovieScene(Sequence, false, FunctionName)
			&& Scripting::CheckAccess(Section, false, FunctionName, TEXT("The section is null"))
			&& Scripting::CheckNotNull(ExportFBXControlRigSettings, FunctionName, TEXT("The export settings are null"));
	}))
	{
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName, { Sequence, Section, ExportFBXControlRigSettings },
			[Sequence, Section, ExportFBXControlRigSettings]()
		{
			return ExportFBXFromControlRigSection(Sequence, Section, ExportFBXControlRigSettings);
		});
	}
	return Result;
}

UAsyncFunctionResultInt* UControlRigSequencerEditorLibrary::RebakeLinkedAnimSequencesAsync(const FMovieSceneBindingProxy& Binding)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("RebakeLinkedAnimSequencesAsync");
	UAsyncFunctionResultInt* Result = NewObject<UAsyncFunctionResultInt>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [&Binding]()
	{
		return Scripting::CheckAccess(Cast<ULevelSequence>(Binding.Sequence), false, FunctionName, TEXT("The binding has no level sequence"));
	}))
	{
		SequencerLibraryAsync::EditWithValueAfterWorldTick(Result, FunctionName, { Binding.Sequence.Get() }, [Binding]()
		{
			return RebakeLinkedAnimSequences(Binding);
		});
	}
	return Result;
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::SetActorWorldTransformsAsync(ULevelSequence* LevelSequence, AActor* Actor, const TArray<FFrameNumber>& Frames,
	const TArray<FTransform>& WorldTransforms, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("SetActorWorldTransformsAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [LevelSequence, Actor, &Frames, &WorldTransforms]()
	{
		if (Frames.Num() != WorldTransforms.Num())
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: %d frames and %d world transforms were given; the counts must match"), FunctionName, Frames.Num(), WorldTransforms.Num()));
			return false;
		}
		return Scripting::CheckMovieScene(LevelSequence, true, FunctionName)
			&& Scripting::CheckNotNull(Actor, FunctionName, TEXT("The actor is null"));
	}))
	{
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName, { LevelSequence, Actor },
			[LevelSequence, Actor, Frames, WorldTransforms, TimeUnit]()
		{
			SetActorWorldTransforms(LevelSequence, Actor, Frames, WorldTransforms, TimeUnit);
			return true;
		});
	}
	return Result;
}

UAsyncFunctionResultVoid* UControlRigSequencerEditorLibrary::TransformControlsAboutPivotAsync(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames,
	const TArray<FFrameNumber>& Frames, const FTransform& Delta, const FControlRigSnapperSelection& PivotObject, const FTransform& PivotTransform, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("TransformControlsAboutPivotAsync");
	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [LevelSequence, ControlRig, &ControlNames, &Frames]()
	{
		if (ControlNames.IsEmpty() || Frames.IsEmpty())
		{
			Scripting::RaiseError(FString::Printf(TEXT("%s: ControlNames and Frames must not be empty"), FunctionName));
			return false;
		}
		return Scripting::CheckMovieScene(LevelSequence, true, FunctionName)
			&& Scripting::CheckAccess(ControlRig, true, FunctionName, TEXT("The Control Rig is null"));
	}))
	{
		SequencerLibraryAsync::FInputs Inputs{ LevelSequence, ControlRig };
		for (const FActorForWorldTransforms& PivotActor : PivotObject.Actors)
		{
			Inputs.Add(PivotActor.Actor.Get());
		}
		for (const FControlRigForWorldTransforms& PivotRig : PivotObject.ControlRigs)
		{
			Inputs.Add(PivotRig.ControlRig.Get());
		}
		SequencerLibraryAsync::EditAfterWorldTick(Result, FunctionName, MoveTemp(Inputs),
			[LevelSequence, ControlRig, ControlNames, Frames, Delta, PivotObject, PivotTransform, TimeUnit]()
		{
			TransformControlsAboutPivot(LevelSequence, ControlRig, ControlNames, Frames, Delta, PivotObject, PivotTransform, TimeUnit);
			return true;
		});
	}
	return Result;
}

UControlRigSequencerTransformsAsyncResult* UControlRigSequencerEditorLibrary::GetActorWorldTransformsAsync(ULevelSequence* LevelSequence, AActor* Actor, const TArray<FFrameNumber>& Frames,
	EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("GetActorWorldTransformsAsync");
	UControlRigSequencerTransformsAsyncResult* Result = NewObject<UControlRigSequencerTransformsAsyncResult>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [LevelSequence, Actor]()
	{
		return Scripting::CheckMovieScene(LevelSequence, false, FunctionName)
			&& Scripting::CheckNotNull(Actor, FunctionName, TEXT("The actor is null"));
	}))
	{
		SequencerLibraryAsync::ReadAfterWorldTick(Result, FunctionName, { LevelSequence, Actor }, [LevelSequence, Actor, Frames, TimeUnit]()
		{
			return GetActorWorldTransforms(LevelSequence, Actor, Frames, TimeUnit);
		});
	}
	return Result;
}

UControlRigSequencerTransformsAsyncResult* UControlRigSequencerEditorLibrary::GetSkeletalMeshComponentWorldTransformsAsync(ULevelSequence* LevelSequence,
	USkeletalMeshComponent* SkeletalMeshComponent, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit, FName ReferenceName)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("GetSkeletalMeshComponentWorldTransformsAsync");
	UControlRigSequencerTransformsAsyncResult* Result = NewObject<UControlRigSequencerTransformsAsyncResult>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [LevelSequence, SkeletalMeshComponent]()
	{
		return Scripting::CheckMovieScene(LevelSequence, false, FunctionName)
			&& Scripting::CheckNotNull(SkeletalMeshComponent, FunctionName, TEXT("The skeletal mesh component is null"));
	}))
	{
		SequencerLibraryAsync::ReadAfterWorldTick(Result, FunctionName, { LevelSequence, SkeletalMeshComponent },
			[LevelSequence, SkeletalMeshComponent, Frames, TimeUnit, ReferenceName]()
		{
			return GetSkeletalMeshComponentWorldTransforms(LevelSequence, SkeletalMeshComponent, Frames, TimeUnit, ReferenceName);
		});
	}
	return Result;
}

UControlRigSequencerTransformsAsyncResult* UControlRigSequencerEditorLibrary::GetControlRigWorldTransformsAsync(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName,
	const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("GetControlRigWorldTransformsAsync");
	UControlRigSequencerTransformsAsyncResult* Result = NewObject<UControlRigSequencerTransformsAsyncResult>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [LevelSequence, ControlRig]()
	{
		return Scripting::CheckMovieScene(LevelSequence, false, FunctionName)
			&& Scripting::CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null"));
	}))
	{
		SequencerLibraryAsync::ReadAfterWorldTick(Result, FunctionName, { LevelSequence, ControlRig }, [LevelSequence, ControlRig, ControlName, Frames, TimeUnit]()
		{
			return GetControlRigWorldTransforms(LevelSequence, ControlRig, ControlName, Frames, TimeUnit);
		});
	}
	return Result;
}

UControlRigSequencerControlValuesAsyncResult* UControlRigSequencerEditorLibrary::GetControlValuesAsync(ULevelSequence* LevelSequence, UControlRig* ControlRig,
	const TArray<FName>& ControlNames, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("GetControlValuesAsync");
	UControlRigSequencerControlValuesAsyncResult* Result = NewObject<UControlRigSequencerControlValuesAsyncResult>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [LevelSequence, ControlRig]()
	{
		// A null LevelSequence falls back to the sequence open in Sequencer when the read runs.
		return (!LevelSequence || Scripting::CheckMovieScene(LevelSequence, false, FunctionName))
			&& Scripting::CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null"));
	}))
	{
		SequencerLibraryAsync::ReadAfterWorldTick(Result, FunctionName, { LevelSequence, ControlRig }, [LevelSequence, ControlRig, ControlNames, Frames, TimeUnit]()
		{
			return GetControlValues(LevelSequence, ControlRig, ControlNames, Frames, TimeUnit);
		});
	}
	return Result;
}

UControlRigSequencerControlTransformsAsyncResult* UControlRigSequencerEditorLibrary::BatchGetControlTransformsAsync(ULevelSequence* LevelSequence, UControlRig* ControlRig,
	const TArray<FName>& ControlNames, const TArray<FFrameNumber>& Frames, EControlRigTransformSpace Space, EMovieSceneTimeUnit TimeUnit)
{
	using namespace UE::ControlRigEditor;
	static const TCHAR* FunctionName = TEXT("BatchGetControlTransformsAsync");
	UControlRigSequencerControlTransformsAsyncResult* Result = NewObject<UControlRigSequencerControlTransformsAsyncResult>();
	if (SequencerLibraryAsync::ValidateNow(Result, FunctionName, [LevelSequence, ControlRig]()
	{
		// A null LevelSequence falls back to the sequence open in Sequencer when the read runs.
		return (!LevelSequence || Scripting::CheckMovieScene(LevelSequence, false, FunctionName))
			&& Scripting::CheckNotNull(ControlRig, FunctionName, TEXT("The Control Rig is null"));
	}))
	{
		SequencerLibraryAsync::ReadAfterWorldTick(Result, FunctionName, { LevelSequence, ControlRig }, [LevelSequence, ControlRig, ControlNames, Frames, Space, TimeUnit]()
		{
			return BatchGetControlTransforms(LevelSequence, ControlRig, ControlNames, Frames, Space, TimeUnit);
		});
	}
	return Result;
}

#undef LOCTEXT_NAMESPACE

