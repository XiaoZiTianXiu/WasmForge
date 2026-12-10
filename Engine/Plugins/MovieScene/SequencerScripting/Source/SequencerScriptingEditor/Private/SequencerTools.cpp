// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerTools.h"
#include "AssetScriptingUtils.h"
#include "Interfaces/Interface_AssetUserData.h"
#include "MovieScene.h"
#include "UObject/Package.h"
#include "UObject/Stack.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Engine/SkeletalMesh.h"
#include "Evaluation/MovieSceneSequenceHierarchy.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "AutomatedLevelSequenceCapture.h"
#include "Channels/MovieSceneBoolChannel.h"
#include "LevelSequenceActor.h"
#include "Channels/MovieSceneEvent.h"
#include "FbxExporter.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "MovieSceneToolsUserSettings.h"
#include "Channels/MovieSceneIntegerChannel.h"
#include "MovieSceneToolHelpers.h"
#include "Engine/World.h"
#include "MovieSceneEventUtils.h"
#include "INodeAndChannelMappings.h"
#include "MovieSceneSequenceEditor.h"
#include "LevelSequence.h"
#include "Sections/MovieSceneEventSectionBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "MovieScenePossessable.h"
#include "ScopedTransaction.h"
#include "Exporters/AnimSeqExportOption.h"
#include "TimerManager.h"

#include "K2Node_CustomEvent.h"
#include "BlueprintFunctionNodeSpawner.h"
#include "BlueprintActionMenuItem.h"
#include "EdGraphSchema_K2.h"

#include "LevelSequenceAnimSequenceLink.h"
#include "AnimSequenceLevelSequenceLink.h"

#include "Compilation/MovieSceneCompiledDataManager.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "FCPXML/FCPXMLMovieSceneTranslator.h"
#include "MovieSceneSpawnable.h"
#include "MovieSceneTranslatorEDL.h"
#include "SequencerScriptingAccess.h"
#include "SequencerScriptingRange.h"
#include "Tracks/MovieSceneCinematicShotTrack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SequencerTools)

#define LOCTEXT_NAMESPACE "SequencerTools"

DECLARE_LOG_CATEGORY_CLASS(LogSequencerTools, Log, All);

namespace SequencerToolsPrivate
{
	// An unsaved editor world lives in a transient or /Temp package, outside every content folder a restricted
	// editor can grant, so it is the editing context rather than a content asset subject to folder permissions.
	bool IsUnsavedWorld(const UObject* Asset)
	{
		const UWorld* World = Cast<UWorld>(Asset);
		if (!World)
		{
			return false;
		}
		const UPackage* Package = World->GetPackage();
		return Package == GetTransientPackage() || Package->HasAnyFlags(RF_Transient) || FPackageName::IsTempPackage(Package->GetName());
	}

	/** CheckToolAsset without raising; fills OutError. */
	bool IsToolAssetAccessible(const UObject* Object, bool bRequireWritable, FString& OutError)
	{
		if (IsUnsavedWorld(Object))
		{
			return true;
		}
		if (!IsValid(Object))
		{
			OutError = TEXT("A valid Sequencer asset is required");
			return false;
		}
		return UE::SequencerScripting::IsObjectAccessibleForScripting(Object, bRequireWritable, OutError);
	}

	bool CheckToolAsset(const UObject* Object, bool bRequireWritable)
	{
		FString Error;
		if (!IsToolAssetAccessible(Object, bRequireWritable, Error))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(Error);
			return false;
		}
		return true;
	}

	// A link names the asset on its other end by path, so that asset has to be visible before the link is handed out.
	// The registry entry is read instead of loading the asset.
	bool IsLinkedAssetVisible(const FSoftObjectPath& LinkedPath)
	{
		if (LinkedPath.IsNull())
		{
			return true;
		}
		if (AssetScriptingUtils::GetAssetAccess(LinkedPath, /* bRequireWritable */ false) != AssetScriptingUtils::EAssetAccess::Allowed)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The link refers to an asset that is not visible in this editor"));
			return false;
		}
		return true;
	}

	/** IsBindingInSequence without raising; fills OutError. */
	bool IsBindingInSequence(const ULevelSequence* Sequence, const FMovieSceneBindingProxy& Binding, FString& OutError)
	{
		const UMovieScene* MovieScene = IsValid(Sequence) ? Sequence->GetMovieScene() : nullptr;
		if (Binding.Sequence != Sequence || !Binding.BindingID.IsValid() || !MovieScene || !IsValid(MovieScene) || !MovieScene->FindBinding(Binding.BindingID))
		{
			OutError = TEXT("The binding does not belong to the level sequence");
			return false;
		}
		return true;
	}

	bool IsBindingInSequence(const ULevelSequence* Sequence, const FMovieSceneBindingProxy& Binding)
	{
		FString Error;
		if (!IsBindingInSequence(Sequence, Binding, Error))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(Error);
			return false;
		}
		return true;
	}

	bool CheckBindings(const ULevelSequence* Sequence, const TArray<FMovieSceneBindingProxy>& Bindings)
	{
		for (const FMovieSceneBindingProxy& Binding : Bindings)
		{
			if (!IsBindingInSequence(Sequence, Binding))
			{
				return false;
			}
		}
		return true;
	}

	bool CheckTracks(const UMovieScene* MovieScene, const TArray<TObjectPtr<UMovieSceneTrack>>& Tracks)
	{
		for (UMovieSceneTrack* Track : Tracks)
		{
			if (!IsValid(Track) || Track->GetTypedOuter<UMovieScene>() != MovieScene)
			{
				UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A track does not belong to the level sequence"));
				return false;
			}
			bool bFound = MovieScene->ContainsTrack(*Track) || MovieScene->GetCameraCutTrack() == Track;
			for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
			{
				bFound |= Binding.GetTracks().Contains(Track);
			}
			if (!bFound)
			{
				UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A track does not belong to the level sequence"));
				return false;
			}
		}
		return true;
	}

	/** Whether the AnimSequence a new link would replace (same binding and export options) is writable; fills OutError. */
	bool IsLinkReplacementAssetWritable(ULevelSequence* Sequence, UAnimSequence* AnimSequence, const UAnimSeqExportOption* ExportOptions, const FMovieSceneBindingProxy& Binding, FString& OutError)
	{
		IInterface_AssetUserData* SequenceUserData = Cast<IInterface_AssetUserData>(Sequence);
		if (!SequenceUserData)
		{
			return true;
		}
		ULevelSequenceAnimSequenceLink* LevelAnimLink = SequenceUserData->GetAssetUserData<ULevelSequenceAnimSequenceLink>();
		if (!LevelAnimLink)
		{
			return true;
		}
		for (FLevelSequenceAnimSequenceLinkItem& LinkItem : LevelAnimLink->AnimSequenceLinks)
		{
			if (!LinkItem.IsEqual(Binding.BindingID, ExportOptions->bUseCustomTimeRange,
				ExportOptions->CustomStartFrame, ExportOptions->CustomEndFrame, ExportOptions->CustomDisplayRate,
				ExportOptions->bUseCustomFrameRate, ExportOptions->CustomFrameRate))
			{
				continue;
			}
			UAnimSequence* OtherAnimSequence = LinkItem.ResolveAnimSequence();
			if (OtherAnimSequence && OtherAnimSequence != AnimSequence)
			{
				if (IInterface_AssetUserData* OtherUserData = Cast<IInterface_AssetUserData>(OtherAnimSequence))
				{
					if (OtherUserData->GetAssetUserData<UAnimSequenceLevelSequenceLink>())
					{
						return IsToolAssetAccessible(OtherAnimSequence, true, OutError);
					}
				}
			}
			break;
		}
		return true;
	}

	/** Every check LinkAnimSequence makes before linking; fills OutError with the first failure. Null ExportOptions means the defaults. */
	bool ValidateLink(ULevelSequence* Sequence, UAnimSequence* AnimSequence, const UAnimSeqExportOption* ExportOptions, const FMovieSceneBindingProxy& Binding, FString& OutError)
	{
		if (!IsValid(Sequence) || !IsValid(AnimSequence) || (ExportOptions && !IsValid(ExportOptions)))
		{
			OutError = TEXT("A valid level sequence and animation sequence are required, and export options must be valid when provided");
			return false;
		}
		// The link only reads the options, so a caller's class default object is used as-is.
		const UAnimSeqExportOption* ResolvedExportOptions = ExportOptions ? ExportOptions : GetDefault<UAnimSeqExportOption>();
		if (!IsValid(Sequence->GetMovieScene()))
		{
			OutError = TEXT("The level sequence has no valid movie scene");
			return false;
		}
		return IsToolAssetAccessible(Sequence, true, OutError)
			&& IsToolAssetAccessible(AnimSequence, true, OutError)
			&& IsToolAssetAccessible(ResolvedExportOptions, false, OutError)
			&& IsBindingInSequence(Sequence, Binding, OutError)
			&& IsLinkReplacementAssetWritable(Sequence, AnimSequence, ResolvedExportOptions, Binding, OutError)
			&& UE::SequencerScripting::IsAnimSequenceLinkAllowedForScripting(Sequence, AnimSequence, OutError);
	}

	// Null export options mean the defaults, since MCP callers cannot construct them. A class default or archetype
	// object is shared engine state, so the export works on a transient copy of it instead.
	UAnimSeqExportOption* ResolveAnimSeqExportOptions(UAnimSeqExportOption* ExportOptions)
	{
		if (!ExportOptions)
		{
			return NewObject<UAnimSeqExportOption>(GetTransientPackage(), NAME_None, RF_Transient);
		}
		if (ExportOptions->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
		{
			return NewObject<UAnimSeqExportOption>(GetTransientPackage(), ExportOptions->GetClass(), NAME_None, RF_Transient, ExportOptions);
		}
		return ExportOptions;
	}

	static TArray<TStrongObjectPtr<const UObject>> DelegateObjectsTempStrongRefs;

	// Will check Condition every Interval seconds (or every frame, if Interval == 0) and execute Callback when true.
	void WaitUntil(const FCheckCanCompleteDelegate Condition, const TFunction<void()> Callback, const UWorld* World, const float Interval = 0.1f)
	{
		if (!Condition.IsBound() || !Callback.IsSet() || !World)
		{
			UE_LOGF(LogSequencerTools, Error, "WaitUntil() - One of the parameters is invalid.");
			return;
		}

		// Guard the condition delegate from GC.
		DelegateObjectsTempStrongRefs.AddUnique(TStrongObjectPtr<const UObject>(Condition.GetUObject()));

		if (Condition.Execute())
		{
			Callback();
			DelegateObjectsTempStrongRefs.Remove(TStrongObjectPtr<const UObject>(Condition.GetUObject()));
			return;
		}

		FTimerDelegate WaitDelegate = FTimerDelegate::CreateLambda([Condition, Callback, World, Interval]() { SequencerToolsPrivate::WaitUntil(Condition, Callback, World, Interval); });
		FTimerManager& TimerManager = World->GetTimerManager();

		if (Interval == 0.f)
		{
			TimerManager.SetTimerForNextTick(WaitDelegate);
		}
		else
		{
			FTimerHandle Handle; // Unnecessary to keep, but required by SetTimer().
			TimerManager.SetTimer(Handle, WaitDelegate, Interval, false);
		}
	}

	// Joins every error-severity message in Context, for inclusion in a raised script error.
	static FString CollectErrorMessages(const TSharedRef<FMovieSceneTranslatorContext>& Context)
	{
		TArray<FString> ErrorMessages;
		for (const TSharedRef<FTokenizedMessage>& Message : Context->GetMessages())
		{
			if (Message->GetSeverity() == EMessageSeverity::Error)
			{
				ErrorMessages.Add(Message->ToText().ToString());
			}
		}
		return FString::Join(ErrorMessages, TEXT(" | "));
	}
} // namespace SequencerToolsPrivate

TArray<FName> USequencerToolsFunctionLibrary::GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	if (Provider.GetObject() && Provider->IsRestricted())
	{
		// FBX, EDL and FCPXML export can write outside project content directories, so they are unavailable to restricted providers
		return {
			GET_FUNCTION_NAME_CHECKED(USequencerToolsFunctionLibrary, ExportLevelSequenceFBX),
			GET_FUNCTION_NAME_CHECKED(USequencerToolsFunctionLibrary, ExportLevelSequenceEDL),
			GET_FUNCTION_NAME_CHECKED(USequencerToolsFunctionLibrary, ExportLevelSequenceFCPXML)
		};
	}
	return {};
}


bool USequencerToolsFunctionLibrary::RenderMovie(UMovieSceneCapture* InCaptureSettings, FOnRenderMovieStopped OnFinishedCallback)
{
	IMovieSceneCaptureDialogModule& MovieSceneCaptureModule = FModuleManager::Get().LoadModuleChecked<IMovieSceneCaptureDialogModule>("MovieSceneCaptureDialog");
	
	// Because this comes from the Python/BP layer we need to soft-validate the state before we pass it onto functions that do a assert-based validation.
	if (!InCaptureSettings)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot start Render Sequence to Movie with null capture settings."), ELogVerbosity::Error);
		return false;
	}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
	if (IsRenderingMovie())
	{
		FFrame::KismetExecutionMessage(TEXT("Capture already in progress."), ELogVerbosity::Error);
		return false;
	}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

	// If they're capturing a level sequence we'll do some additional checking as there are more parameters on the Automated Level Sequence capture.
	UAutomatedLevelSequenceCapture* LevelSequenceCapture = Cast<UAutomatedLevelSequenceCapture>(InCaptureSettings);
	if (LevelSequenceCapture)
	{
		if (!LevelSequenceCapture->LevelSequenceAsset.IsValid())
		{
			// UE_LOGF(LogSequencerTools, Warning, "No Level Sequence Asset specified in UAutomatedLevelSequenceCapture.");
			FFrame::KismetExecutionMessage(TEXT("No Level Sequence Asset specified in UAutomatedLevelSequenceCapture."), ELogVerbosity::Error);
			return false;
		}

		if (!LevelSequenceCapture->bUseCustomStartFrame && !LevelSequenceCapture->bUseCustomEndFrame)
		{
			// If they don't want to use a custom start/end frame we override the default values to be the length of the sequence, as the default is [0,1)
			ULevelSequence* LevelSequence = Cast<ULevelSequence>(LevelSequenceCapture->LevelSequenceAsset.TryLoad());
			if (!LevelSequence)
			{
				const FString ErrorMessage = FString::Printf(TEXT("Specified Level Sequence Asset failed to load. Specified Asset Path: %s"), *LevelSequenceCapture->LevelSequenceAsset.GetAssetPathString());
				FFrame::KismetExecutionMessage(*ErrorMessage, ELogVerbosity::Error);
				return false;
			}

			FFrameRate DisplayRate = LevelSequence->GetMovieScene()->GetDisplayRate();
			FFrameRate TickResolution = LevelSequence->GetMovieScene()->GetTickResolution();
			
			LevelSequenceCapture->Settings.CustomFrameRate = DisplayRate;
			LevelSequenceCapture->Settings.bUseCustomFrameRate = true;
			LevelSequenceCapture->Settings.bUseRelativeFrameNumbers = false;
			TRange<FFrameNumber> Range = LevelSequence->GetMovieScene()->GetPlaybackRange();

			FFrameNumber StartFrame = UE::MovieScene::DiscreteInclusiveLower(Range);
			FFrameNumber EndFrame = UE::MovieScene::DiscreteExclusiveUpper(Range);

			FFrameNumber RoundedStartFrame = FFrameRate::TransformTime(StartFrame, TickResolution, DisplayRate).CeilToFrame();
			FFrameNumber RoundedEndFrame = FFrameRate::TransformTime(EndFrame, TickResolution, DisplayRate).CeilToFrame();

			LevelSequenceCapture->CustomStartFrame = RoundedStartFrame;
			LevelSequenceCapture->CustomEndFrame = RoundedEndFrame;
		}
	}

	auto LocalCaptureStoppedCallback = [OnFinishedCallback](bool bSuccess)
	{
		OnFinishedCallback.ExecuteIfBound(bSuccess);
	};

	MovieSceneCaptureModule.StartCapture(InCaptureSettings);
	MovieSceneCaptureModule.GetCurrentCapture()->CaptureStoppedDelegate.AddLambda(LocalCaptureStoppedCallback);
	return true;
}

void USequencerToolsFunctionLibrary::CancelMovieRender()
{
	IMovieSceneCaptureDialogModule& MovieSceneCaptureModule = FModuleManager::Get().LoadModuleChecked<IMovieSceneCaptureDialogModule>("MovieSceneCaptureDialog");
	TSharedPtr<FMovieSceneCaptureBase> CurrentCapture = MovieSceneCaptureModule.GetCurrentCapture();
	if (CurrentCapture.IsValid())
	{
		// We just invoke the capture's Cancel function. This will cause a shut-down of the capture (the same as the UI)
		// which will invoke all of the necessary callbacks as well. We don't null out CurrentCapture because that is done
		// as the result of its shutdown callbacks.
		CurrentCapture->Cancel();
	}
}

TArray<FSequencerBoundObjects> USequencerToolsFunctionLibrary::GetBoundObjects(UWorld* InWorld, ULevelSequence* InSequence, const TArray<FMovieSceneBindingProxy>& InBindings, const FSequencerScriptingRange& InRange)
{
	TArray<FSequencerBoundObjects> BoundObjects;

	if (!InSequence)
	{
		return BoundObjects;
	}

	const UMovieScene* const MovieScene = InSequence->GetMovieScene();
	if (!MovieScene)
	{
		return BoundObjects;
	}

	ALevelSequenceActor* OutActor;
	FMovieSceneSequencePlaybackSettings Settings;
	ULevelSequencePlayer* const Player = ULevelSequencePlayer::CreateLevelSequencePlayer(InWorld, InSequence, Settings, OutActor);
	if (!Player)
	{
		return BoundObjects;
	}

	// Evaluation needs to occur in order to obtain spawnables
	FFrameRate Resolution = InSequence->GetMovieScene()->GetTickResolution();
	TRange<FFrameNumber> SpecifiedRange = InRange.ToNative(Resolution, InSequence->GetMovieScene()->GetDisplayRate());
	// A default range has no start, so evaluate at the sequence's playback start rather than asking an open bound for its value
	const FFrameNumber EvaluationFrame = SpecifiedRange.HasLowerBound() ? SpecifiedRange.GetLowerBoundValue() : UE::MovieScene::DiscreteInclusiveLower(MovieScene->GetPlaybackRange());
	const FFrameTime EvaluationTime = ConvertFrameTime(EvaluationFrame, Resolution, Player->GetFrameRate());
	Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(EvaluationTime, EUpdatePositionMethod::Play));

	FMovieSceneSequenceID SequenceId = Player->GetEvaluationState()->FindSequenceId(InSequence);

	for (FMovieSceneBindingProxy Binding : InBindings)
	{
		FMovieSceneObjectBindingID ObjectBinding = UE::MovieScene::FFixedObjectBindingID(Binding.BindingID, SequenceId);
		BoundObjects.Add(FSequencerBoundObjects(Binding, Player->GetBoundObjects(ObjectBinding)));
	}

	Player->Stop();
	InWorld->DestroyActor(OutActor);
	return BoundObjects;
}


TArray<FSequencerBoundObjects> USequencerToolsFunctionLibrary::GetObjectBindings(UWorld* InWorld, ULevelSequence* InSequence, const TArray<UObject*>& InObjects, const FSequencerScriptingRange& InRange)
{
	TArray<FSequencerBoundObjects> BoundObjects;

	if (!InSequence)
	{
		return BoundObjects;
	}

	const UMovieScene* const MovieScene = InSequence->GetMovieScene();
	if (!MovieScene)
	{
		return BoundObjects;
	}

	ALevelSequenceActor* OutActor;
	FMovieSceneSequencePlaybackSettings Settings;
	ULevelSequencePlayer* const Player = ULevelSequencePlayer::CreateLevelSequencePlayer(InWorld, InSequence, Settings, OutActor);
	if (!Player)
	{
		return BoundObjects;
	}

	FFrameRate Resolution = InSequence->GetMovieScene()->GetTickResolution();
	TRange<FFrameNumber> SpecifiedRange = InRange.ToNative(Resolution, InSequence->GetMovieScene()->GetDisplayRate());
	// A default range has no start, so evaluate at the sequence's playback start rather than asking an open bound for its value
	const FFrameNumber EvaluationFrame = SpecifiedRange.HasLowerBound() ? SpecifiedRange.GetLowerBoundValue() : UE::MovieScene::DiscreteInclusiveLower(MovieScene->GetPlaybackRange());
	const FFrameTime EvaluationTime = ConvertFrameTime(EvaluationFrame, Resolution, Player->GetFrameRate());
	Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(EvaluationTime, EUpdatePositionMethod::Play));

	for (UObject* Object : InObjects)
	{
		TArray<FMovieSceneObjectBindingID> ObjectBindings = Player->GetObjectBindings(Object);
		for (FMovieSceneObjectBindingID ObjectBinding : ObjectBindings)
		{
			FMovieSceneSequenceID SequenceID = ObjectBinding.ResolveSequenceID(MovieSceneSequenceID::Root, *Player);
			FMovieSceneBindingProxy Binding(ObjectBinding.GetGuid(), Player->GetEvaluationState()->FindSequence(SequenceID));
			BoundObjects.Add(FSequencerBoundObjects(Binding, TArray<UObject*>({ Object })));
		}
	}

	Player->Stop();
	InWorld->DestroyActor(OutActor);
	return BoundObjects;
}

void GatherDescendantBindings(const FMovieSceneBindingProxy& Binding, UMovieSceneSequence* Sequence, TArray<FMovieSceneBindingProxy>& AllBindings)
{
	UMovieScene* MovieScene = Sequence->GetMovieScene();

	for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
	{
		FMovieScenePossessable& Possessable = MovieScene->GetPossessable(Index);
		if (Possessable.GetParent() == Binding.BindingID)
		{
			FMovieSceneBindingProxy ChildBinding(Possessable.GetGuid(), Sequence);
			AllBindings.Add(ChildBinding);
			GatherDescendantBindings(ChildBinding, Sequence, AllBindings);
		}
	}
}

bool ExportFBXInternal(const FSequencerExportFBXParams& InParams, UMovieSceneSequencePlayer* Player)
{
	UWorld* World = InParams.World;
	UMovieSceneSequence* Sequence = InParams.Sequence;
	UMovieSceneSequence* RootSequence = InParams.RootSequence;
	TArray<FMovieSceneBindingProxy> BindingProxies = InParams.Bindings;
	TArray<UMovieSceneTrack*> Tracks = InParams.Tracks;
	UFbxExportOption* OverrideOptions = InParams.OverrideOptions;
	FString FBXFileName = InParams.FBXFileName;

	if (!RootSequence)
	{
		RootSequence = Sequence;
	}

	if (!RootSequence)
	{
		return false;
	}

	UnFbx::FFbxExporter* Exporter = UnFbx::FFbxExporter::GetInstance();
	//Show the fbx export dialog options
	Exporter->SetExportOptionsOverride(OverrideOptions);

	UMovieScene* MovieScene = Sequence->GetMovieScene();

	TArray<FMovieSceneBindingProxy> AllBindings;
	for (const FMovieSceneBindingProxy& Binding : BindingProxies)
	{
		AllBindings.Add(Binding);

		GatherDescendantBindings(Binding, Sequence, AllBindings);
	}

	TArray<FGuid> Bindings;
	for (const FMovieSceneBindingProxy& Proxy : AllBindings)
	{
		if (Proxy.Sequence == Sequence)
		{
			Bindings.Add(Proxy.BindingID);
		}
	}

	FMovieSceneEvaluationState* State = Player->GetEvaluationState();
	State->AssignSequence(MovieSceneSequenceID::Root, *RootSequence, *Player);
	FMovieSceneSequenceIDRef Template = State->FindSequenceId(Sequence);
	UnFbx::FFbxExporter::FLevelSequenceNodeNameAdapter NodeNameAdapter(MovieScene, Player, Template);

	FMovieSceneSequenceHierarchy Hierarchy = FMovieSceneSequenceHierarchy();
	UMovieSceneCompiledDataManager::CompileHierarchy(RootSequence, &Hierarchy, EMovieSceneServerClientMask::All);

	const FMovieSceneSubSequenceData* SubSequenceData = Hierarchy.FindSubData(Template);
	FMovieSceneSequenceTransform RootToLocalTransform;

	FFrameTime StartTime = FFrameRate::TransformTime(UE::MovieScene::DiscreteInclusiveLower(MovieScene->GetPlaybackRange()).Value, MovieScene->GetTickResolution(), MovieScene->GetDisplayRate());

	if (SubSequenceData)
	{
		RootToLocalTransform = SubSequenceData->RootToSequenceTransform;
		StartTime = RootToLocalTransform.Inverse().TryTransformTime(UE::MovieScene::DiscreteInclusiveLower(SubSequenceData->PlayRange.Value)).Get(StartTime);
	}

	bool bDidExport = false;
	
	{
		FAllSpawnableRestoreState SpawnableRestoreState(Player->GetSharedPlaybackState().ToSharedPtr(), MovieScene);

		if (SpawnableRestoreState.bWasChanged)
		{
			// Evaluate at the beginning of the subscene time to ensure that spawnables are created before export
			Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(StartTime, EUpdatePositionMethod::Play));
		}

		FAnimExportSequenceParameters AESP;
		AESP.Player = Player;
		AESP.RootToLocalTransform = RootToLocalTransform;
		AESP.MovieSceneSequence = Sequence;
		AESP.RootMovieSceneSequence = RootSequence;
		bDidExport = MovieSceneToolHelpers::ExportFBX(World, AESP, Bindings, Tracks, NodeNameAdapter, Template, FBXFileName);
	}

	Player->Stop();
	Exporter->SetExportOptionsOverride(nullptr);
	
	return bDidExport;
}

bool USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(const FSequencerExportFBXParams& InParams)
{
	if (!IsValid(InParams.World) || !IsValid(InParams.Sequence))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A valid world and level sequence are required"));
		return false;
	}
	if (InParams.FBXFileName.IsEmpty())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("FBX file path is empty"));
		return false;
	}
	ULevelSequence* RootSequence = InParams.RootSequence ? InParams.RootSequence : InParams.Sequence;
	if (!IsValid(RootSequence))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A valid root sequence is required"));
		return false;
	}
	if (!SequencerToolsPrivate::CheckToolAsset(InParams.World, false)
		|| !SequencerToolsPrivate::CheckToolAsset(InParams.Sequence, false)
		|| !SequencerToolsPrivate::CheckToolAsset(RootSequence, false)
		|| (InParams.OverrideOptions && !SequencerToolsPrivate::CheckToolAsset(InParams.OverrideOptions, false)))
	{
		return false;
	}
	const UMovieScene* MovieScene = InParams.Sequence->GetMovieScene();
	const UMovieScene* RootMovieScene = RootSequence->GetMovieScene();
	if (!IsValid(MovieScene) || !IsValid(RootMovieScene))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The level sequence has no valid movie scene"));
		return false;
	}
	const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
	if (!PlaybackRange.HasLowerBound() || !PlaybackRange.HasUpperBound() || PlaybackRange.IsEmpty())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The level sequence needs a non-empty, bounded playback range"));
		return false;
	}
	if (!SequencerToolsPrivate::CheckBindings(InParams.Sequence, InParams.Bindings)
		|| !SequencerToolsPrivate::CheckTracks(MovieScene, InParams.Tracks))
	{
		return false;
	}
	if (RootSequence != InParams.Sequence)
	{
		FMovieSceneSequenceHierarchy Hierarchy;
		UMovieSceneCompiledDataManager::CompileHierarchy(RootSequence, &Hierarchy, EMovieSceneServerClientMask::All);
		bool bContainsSequence = false;
		for (const TPair<FMovieSceneSequenceID, FMovieSceneSubSequenceData>& Pair : Hierarchy.AllSubSequenceData())
		{
			bContainsSequence |= Pair.Value.GetSequence() == InParams.Sequence;
		}
		if (!bContainsSequence)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The root sequence does not contain the level sequence"));
			return false;
		}
	}

	ALevelSequenceActor* OutActor;
	FMovieSceneSequencePlaybackSettings Settings;

	ULevelSequencePlayer* Player = ULevelSequencePlayer::CreateLevelSequencePlayer(InParams.World, RootSequence, Settings, OutActor);
	if (!IsValid(Player))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Failed to create a level sequence player"));
		return false;
	}

	const bool bSuccess = ExportFBXInternal(InParams, Player);
	InParams.World->DestroyActor(OutActor);
	if (!bSuccess)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Failed to export the level sequence to FBX file '%s'"), *InParams.FBXFileName));
		return false;
	}
	return true;
}

static USkeletalMeshComponent* GetSkelMeshComponent(IMovieScenePlayer* Player, const FMovieSceneBindingProxy& Binding)
{
	FMovieSceneSequenceIDRef Template = MovieSceneSequenceID::Root;
	for (TWeakObjectPtr<UObject> RuntimeObject : Player->FindBoundObjects(Binding.BindingID, Template))
	{

		if (AActor* Actor = Cast<AActor>(RuntimeObject.Get()))
		{
			for (UActorComponent* Component : Actor->GetComponents())
			{
				if (USkeletalMeshComponent* SkeletalMeshComp = Cast<USkeletalMeshComponent>(Component))
				{
					return SkeletalMeshComp;
				}
			}
		}
		else if (USkeletalMeshComponent* SkeletalMeshComponent = Cast<USkeletalMeshComponent>(RuntimeObject.Get()))
		{
			if (SkeletalMeshComponent->GetSkeletalMeshAsset())
			{
				return SkeletalMeshComponent;
			}
		}
	}
	return nullptr;
}

bool USequencerToolsFunctionLibrary::ExportAnimSequence(UWorld* World, ULevelSequence* Sequence, UAnimSequence* AnimSequence, UAnimSeqExportOption* ExportOptions, const FMovieSceneBindingProxy& Binding, bool bCreateLink)
{
	if (!IsValid(World) || !IsValid(Sequence) || !IsValid(AnimSequence) || (ExportOptions && !IsValid(ExportOptions)))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A valid world, level sequence, and animation sequence are required, and export options must be valid when provided"));
		return false;
	}
	UAnimSeqExportOption* ResolvedExportOptions = SequencerToolsPrivate::ResolveAnimSeqExportOptions(ExportOptions);
	const UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!IsValid(MovieScene))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The level sequence has no valid movie scene"));
		return false;
	}
	if (!SequencerToolsPrivate::CheckToolAsset(Sequence, bCreateLink)
		|| !SequencerToolsPrivate::CheckToolAsset(AnimSequence, true)
		|| !SequencerToolsPrivate::CheckToolAsset(ResolvedExportOptions, true))
	{
		return false;
	}
	if (!SequencerToolsPrivate::IsBindingInSequence(Sequence, Binding))
	{
		return false;
	}
	if (ResolvedExportOptions->bUseCustomTimeRange)
	{
		const FFrameRate CustomDisplayRate = ResolvedExportOptions->CustomDisplayRate;
		if (CustomDisplayRate.Numerator <= 0 || CustomDisplayRate.Denominator <= 0 || ResolvedExportOptions->CustomEndFrame < ResolvedExportOptions->CustomStartFrame)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The custom export range needs a positive display rate and an end frame at or after its start frame"));
			return false;
		}
	}
	else
	{
		const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
		if (PlaybackRange.IsEmpty() || !PlaybackRange.HasLowerBound() || !PlaybackRange.HasUpperBound())
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The level sequence needs a non-empty, bounded playback range"));
			return false;
		}
	}
	FCheckCanCompleteDelegate EmptyDelegate;
	return ExportAnimSequenceWaitForDelegate(World, Sequence, AnimSequence, ResolvedExportOptions, Binding, bCreateLink, EmptyDelegate);
}

bool USequencerToolsFunctionLibrary::ExportAnimSequenceWaitForDelegate(UWorld* World, ULevelSequence* Sequence, UAnimSequence* AnimSequence, UAnimSeqExportOption* ExportOptions, const FMovieSceneBindingProxy& Binding, bool bCreateLink, const FCheckCanCompleteDelegate Delegate)
{
	if (!IsValid(World) || !IsValid(Sequence) || !IsValid(AnimSequence) || !IsValid(ExportOptions))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A valid world, level sequence, animation sequence, and export options are required"));
		return false;
	}
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!IsValid(MovieScene))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The level sequence has no valid movie scene"));
		return false;
	}
	if (!SequencerToolsPrivate::IsBindingInSequence(Sequence, Binding)
		|| !SequencerToolsPrivate::CheckToolAsset(Sequence, bCreateLink)
		|| !SequencerToolsPrivate::CheckToolAsset(AnimSequence, true))
	{
		return false;
	}
	FString LinkError;
	if (bCreateLink && !SequencerToolsPrivate::ValidateLink(Sequence, AnimSequence, ExportOptions, Binding, LinkError))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(LinkError);
		return false;
	}

	ALevelSequenceActor* OutActor = nullptr;
	FMovieSceneSequencePlaybackSettings Settings;
	FMovieSceneSequenceIDRef Template = MovieSceneSequenceID::Root;
	FMovieSceneSequenceTransform RootToLocalTransform;
	ULevelSequencePlayer* Player = ULevelSequencePlayer::CreateLevelSequencePlayer(World, Sequence, Settings, OutActor);
	if (!IsValid(Player))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Failed to create a level sequence player"));
		return false;
	}

	bool bResult = false;

	FAllSpawnableRestoreState SpawnableRestoreState(Player->GetSharedPlaybackState().ToSharedPtr(), MovieScene);

	// Evaluate the start frame on the export's player. Spawnables are created by it, and the animation that a bound
	// skeletal mesh plays is only set up by the first evaluation, so this keeps the first recorded key from being
	// taken before that evaluation, as happens when the tool is called straight after the animation was authored.
	// An export with a custom time range does not need a bounded playback range, which has no start frame to evaluate.
	if (MovieScene->GetPlaybackRange().HasLowerBound())
	{
		const FFrameTime StartTime = FFrameRate::TransformTime(UE::MovieScene::DiscreteInclusiveLower(MovieScene->GetPlaybackRange()).Value, MovieScene->GetTickResolution(), MovieScene->GetDisplayRate());
		Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(StartTime, EUpdatePositionMethod::Play));
	}

	if (SpawnableRestoreState.bWasChanged)
	{
		// Cannot transact changes due to in-flight spawnable transaction
		ExportOptions->bTransactRecording = false;
	}

	auto CompleteExport = [Player, Binding, AnimSequence, RootToLocalTransform, Sequence, ExportOptions, World, OutActor, bCreateLink]() 
	{
		if (!IsValid(Player) || !IsValid(AnimSequence) || !IsValid(Sequence) || !IsValid(ExportOptions) || !IsValid(World))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The export inputs were destroyed before the animation sequence export completed"));
			return false;
		}

		bool bExported = false;
		USkeletalMeshComponent* SkeletalMeshComp = GetSkelMeshComponent(Player, Binding);
		const bool bHasSkeleton = SkeletalMeshComp && SkeletalMeshComp->GetSkeletalMeshAsset() && SkeletalMeshComp->GetSkeletalMeshAsset()->GetSkeleton();
		if (bHasSkeleton)
		{
			AnimSequence->SetSkeleton(SkeletalMeshComp->GetSkeletalMeshAsset()->GetSkeleton());
			FAnimExportSequenceParameters AESQ;
			AESQ.Player = Player;
			AESQ.RootToLocalTransform = RootToLocalTransform;
			AESQ.MovieSceneSequence = Sequence;
			AESQ.RootMovieSceneSequence = Sequence;
			bExported = MovieSceneToolHelpers::ExportToAnimSequence(AnimSequence, ExportOptions, AESQ, SkeletalMeshComp);
		}

		Player->Stop();
		if (OutActor)
		{
			World->DestroyActor(OutActor);
		}

		if (!bHasSkeleton)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The binding has no skeletal mesh component with a skeleton to export from"));
			return false;
		}
		if (!bExported)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Failed to export the binding's animation to '%s'"), *AnimSequence->GetPathName()));
			return false;
		}

		// LinkAnimSequence raises its own error on failure.
		return !bCreateLink || LinkAnimSequence(Sequence, AnimSequence, ExportOptions, Binding);
	};
	
	if (Delegate.IsBound())
	{
		SequencerToolsPrivate::WaitUntil(Delegate, CompleteExport, World);
		return true;
	}
	else
	{
		return CompleteExport();
	}
}

void USequencerToolsFunctionLibrary::ClearLinkedAnimSequences(ULevelSequence* LevelSequence)
{
	if (LevelSequence)
	{
		if (IInterface_AssetUserData* LevelSequenceUserDataInterface = Cast< IInterface_AssetUserData >(LevelSequence))
		{
			ULevelSequenceAnimSequenceLink* LevelAnimLink = LevelSequenceUserDataInterface->GetAssetUserData< ULevelSequenceAnimSequenceLink >();
			if (LevelAnimLink)
			{
				for (int32 Index = 0; Index < LevelAnimLink->AnimSequenceLinks.Num(); ++Index)
				{
					FLevelSequenceAnimSequenceLinkItem& LevelAnimLinkItem = LevelAnimLink->AnimSequenceLinks[Index];
					if (UAnimSequence* AnimSequence = LevelAnimLinkItem.ResolveAnimSequence())
					{
						if (IInterface_AssetUserData* AnimAssetUserData = Cast< IInterface_AssetUserData >(AnimSequence))
						{
							UAnimSequenceLevelSequenceLink* AnimLevelLink = AnimAssetUserData->GetAssetUserData< UAnimSequenceLevelSequenceLink >();
							if (AnimLevelLink)
							{
								ULevelSequence* AnimLevelSequence = AnimLevelLink->ResolveLevelSequence();
								if (AnimLevelSequence && AnimLevelSequence == LevelSequence)
								{
									AnimAssetUserData->RemoveUserDataOfClass(UAnimSequenceLevelSequenceLink::StaticClass());
								}
							}
						}
					}
				}
				LevelSequenceUserDataInterface->RemoveUserDataOfClass(ULevelSequenceAnimSequenceLink::StaticClass());			
			}
		}
	}
}

UMovieScene3DTransformSection* USequencerToolsFunctionLibrary::ImportAnimSequenceTransforms(UMovieScene3DTransformTrack* TransformTrack, UAnimSequence* AnimSequence, FFrameNumber StartFrame,
	EMovieSceneTimeUnit TimeUnit)
{
	if (!IsValid(TransformTrack) || !IsValid(AnimSequence))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A valid Transform track and Anim Sequence are required"));
		return nullptr;
	}
	if (!SequencerToolsPrivate::CheckToolAsset(TransformTrack, true) || !SequencerToolsPrivate::CheckToolAsset(AnimSequence, false))
	{
		return nullptr;
	}
	const UMovieScene* MovieScene = TransformTrack->GetTypedOuter<UMovieScene>();
	if (!MovieScene)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Transform track '%s' is not in a movie scene"), *TransformTrack->GetName()));
		return nullptr;
	}
	if (!AnimSequence->GetDataModel() || AnimSequence->GetDataModel()->GetNumBoneTracks() == 0)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Anim Sequence '%s' has no bone tracks to import"), *AnimSequence->GetName()));
		return nullptr;
	}
	const FFrameNumber StartTick = TimeUnit == EMovieSceneTimeUnit::DisplayRate
		? FFrameRate::TransformTime(FFrameTime(StartFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame()
		: StartFrame;
	UMovieScene3DTransformSection* Section = MovieSceneToolHelpers::ImportAnimSequenceTransforms(AnimSequence, TransformTrack, StartTick);
	if (!Section)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Failed to import the root transforms of Anim Sequence '%s'"), *AnimSequence->GetName()));
	}
	return Section;
}

bool USequencerToolsFunctionLibrary::CanLinkAnimSequence(ULevelSequence* Sequence, UAnimSequence* AnimSequence, const UAnimSeqExportOption* ExportOptions, const FMovieSceneBindingProxy& Binding, FString& OutError)
{
	OutError.Reset();
	return SequencerToolsPrivate::ValidateLink(Sequence, AnimSequence, ExportOptions, Binding, OutError);
}

bool USequencerToolsFunctionLibrary::LinkAnimSequence(ULevelSequence*  Sequence,  UAnimSequence* AnimSequence, const UAnimSeqExportOption* ExportOptions,const FMovieSceneBindingProxy& Binding)
{
	FString Error;
	if (!SequencerToolsPrivate::ValidateLink(Sequence, AnimSequence, ExportOptions, Binding, Error))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(Error);
		return false;
	}
	const UAnimSeqExportOption* ResolvedExportOptions = ExportOptions ? ExportOptions : GetDefault<UAnimSeqExportOption>();

	if (Sequence && Sequence->GetClass()->ImplementsInterface(UInterface_AssetUserData::StaticClass())
		&& AnimSequence->GetClass()->ImplementsInterface(UInterface_AssetUserData::StaticClass()))
	{
		Sequence->Modify();
		AnimSequence->Modify();
		if (IInterface_AssetUserData* AnimAssetUserData = Cast< IInterface_AssetUserData >(AnimSequence))
		{
			UAnimSequenceLevelSequenceLink* AnimLevelLink = AnimAssetUserData->GetAssetUserData< UAnimSequenceLevelSequenceLink >();
			if (!AnimLevelLink)
			{
				AnimLevelLink = NewObject<UAnimSequenceLevelSequenceLink>(AnimSequence, NAME_None, RF_Public | RF_Transactional);
				AnimAssetUserData->AddAssetUserData(AnimLevelLink);
			}
			
			AnimLevelLink->SetLevelSequence(Sequence);
			AnimLevelLink->SkelTrackGuid = Binding.BindingID;
		}
		if (IInterface_AssetUserData* AssetUserDataInterface = Cast< IInterface_AssetUserData >(Sequence))
		{
			bool bAddItem = true;
			ULevelSequenceAnimSequenceLink* LevelAnimLink = AssetUserDataInterface->GetAssetUserData< ULevelSequenceAnimSequenceLink >();
			if (LevelAnimLink)
			{
				for (FLevelSequenceAnimSequenceLinkItem& LevelAnimLinkItem : LevelAnimLink->AnimSequenceLinks)
				{
					if (LevelAnimLinkItem.IsEqual(Binding.BindingID, ResolvedExportOptions->bUseCustomTimeRange,
						ResolvedExportOptions->CustomStartFrame, ResolvedExportOptions->CustomEndFrame, ResolvedExportOptions->CustomDisplayRate,
						ResolvedExportOptions->bUseCustomFrameRate, ResolvedExportOptions->CustomFrameRate))
					{
						bAddItem = false;
						UAnimSequence* OtherAnimSequence = LevelAnimLinkItem.ResolveAnimSequence();
						
						if (OtherAnimSequence != AnimSequence)
						{
							if (IInterface_AssetUserData* OtherAnimAssetUserData = Cast< IInterface_AssetUserData >(OtherAnimSequence))
							{
								UAnimSequenceLevelSequenceLink* OtherAnimLevelLink = OtherAnimAssetUserData->GetAssetUserData< UAnimSequenceLevelSequenceLink >();
								if (OtherAnimLevelLink)
								{
									OtherAnimSequence->Modify();
									OtherAnimAssetUserData->RemoveUserDataOfClass(UAnimSequenceLevelSequenceLink::StaticClass());
								}
							}
						}
						LevelAnimLinkItem.PathToAnimSequence = FSoftObjectPath(AnimSequence);
						LevelAnimLinkItem.bSetRetargetSourceAsset = ResolvedExportOptions->bSetRetargetSourceAsset;
						LevelAnimLinkItem.bExportMorphTargets = ResolvedExportOptions->bExportMorphTargets;
						LevelAnimLinkItem.bExportAttributeCurves = ResolvedExportOptions->bExportAttributeCurves;
						LevelAnimLinkItem.bExportMaterialCurves = ResolvedExportOptions->bExportMaterialCurves;
						LevelAnimLinkItem.bSkipCurvesWithZeroValue = ResolvedExportOptions->bSkipCurvesWithZeroValue;
						LevelAnimLinkItem.bExportTransforms = ResolvedExportOptions->bExportTransforms;
						LevelAnimLinkItem.Interpolation = ResolvedExportOptions->Interpolation;
						LevelAnimLinkItem.CurveInterpolation = ResolvedExportOptions->CurveInterpolation;
						LevelAnimLinkItem.bRecordInWorldSpace = ResolvedExportOptions->bRecordInWorldSpace;
						LevelAnimLinkItem.bEvaluateAllSkeletalMeshComponents = ResolvedExportOptions->bEvaluateAllSkeletalMeshComponents;
						
						LevelAnimLinkItem.IncludeAnimationNames = ResolvedExportOptions->IncludeAnimationNames;
						LevelAnimLinkItem.ExcludeAnimationNames = ResolvedExportOptions->ExcludeAnimationNames;
						LevelAnimLinkItem.bRemoveExcludedCurves = ResolvedExportOptions->bRemoveExcludedCurves;
						LevelAnimLinkItem.WarmUpFrames = ResolvedExportOptions->WarmUpFrames;
						LevelAnimLinkItem.DelayBeforeStart = ResolvedExportOptions->DelayBeforeStart;
						LevelAnimLinkItem.bUseCustomTimeRange = ResolvedExportOptions->bUseCustomTimeRange;
						LevelAnimLinkItem.CustomStartFrame = ResolvedExportOptions->CustomStartFrame;
						LevelAnimLinkItem.CustomEndFrame = ResolvedExportOptions->CustomEndFrame;
						LevelAnimLinkItem.CustomDisplayRate = ResolvedExportOptions->CustomDisplayRate;
						LevelAnimLinkItem.bUseCustomFrameRate = ResolvedExportOptions->bUseCustomFrameRate;
						LevelAnimLinkItem.CustomFrameRate = ResolvedExportOptions->CustomFrameRate;


						break;
					}
				}
			}
			else
			{
				LevelAnimLink = NewObject<ULevelSequenceAnimSequenceLink>(Sequence, NAME_None, RF_Public | RF_Transactional);
			}
			if (bAddItem == true)
			{
				FLevelSequenceAnimSequenceLinkItem LevelAnimLinkItem;
				LevelAnimLinkItem.SkelTrackGuid = Binding.BindingID;
				LevelAnimLinkItem.PathToAnimSequence = FSoftObjectPath(AnimSequence);
				LevelAnimLinkItem.bSetRetargetSourceAsset = ResolvedExportOptions->bSetRetargetSourceAsset;
				LevelAnimLinkItem.bExportMorphTargets = ResolvedExportOptions->bExportMorphTargets;
				LevelAnimLinkItem.bExportAttributeCurves = ResolvedExportOptions->bExportAttributeCurves;
				LevelAnimLinkItem.Interpolation = ResolvedExportOptions->Interpolation;
				LevelAnimLinkItem.CurveInterpolation = ResolvedExportOptions->CurveInterpolation;
				LevelAnimLinkItem.bExportMaterialCurves = ResolvedExportOptions->bExportMaterialCurves;
				LevelAnimLinkItem.bSkipCurvesWithZeroValue = ResolvedExportOptions->bSkipCurvesWithZeroValue;
				LevelAnimLinkItem.bExportTransforms = ResolvedExportOptions->bExportTransforms;
				LevelAnimLinkItem.bRecordInWorldSpace = ResolvedExportOptions->bRecordInWorldSpace;
				LevelAnimLinkItem.bEvaluateAllSkeletalMeshComponents = ResolvedExportOptions->bEvaluateAllSkeletalMeshComponents;

				LevelAnimLinkItem.IncludeAnimationNames = ResolvedExportOptions->IncludeAnimationNames;
				LevelAnimLinkItem.ExcludeAnimationNames = ResolvedExportOptions->ExcludeAnimationNames;
				LevelAnimLinkItem.bRemoveExcludedCurves = ResolvedExportOptions->bRemoveExcludedCurves;
				LevelAnimLinkItem.WarmUpFrames = ResolvedExportOptions->WarmUpFrames;
				LevelAnimLinkItem.DelayBeforeStart = ResolvedExportOptions->DelayBeforeStart;
				LevelAnimLinkItem.bUseCustomTimeRange = ResolvedExportOptions->bUseCustomTimeRange;
				LevelAnimLinkItem.CustomStartFrame = ResolvedExportOptions->CustomStartFrame;
				LevelAnimLinkItem.CustomEndFrame = ResolvedExportOptions->CustomEndFrame;
				LevelAnimLinkItem.CustomDisplayRate = ResolvedExportOptions->CustomDisplayRate;
				LevelAnimLinkItem.bUseCustomFrameRate = ResolvedExportOptions->bUseCustomFrameRate;
				LevelAnimLinkItem.CustomFrameRate = ResolvedExportOptions->CustomFrameRate;

				LevelAnimLink->AnimSequenceLinks.Add(LevelAnimLinkItem);
				AssetUserDataInterface->AddAssetUserData(LevelAnimLink);
			}
		}
	}
	return true;
}

UAnimSequenceLevelSequenceLink* USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(UAnimSequence* InAnimSequence)
{
	if (!SequencerToolsPrivate::CheckToolAsset(InAnimSequence, false))
	{
		return nullptr;
	}
	if (IInterface_AssetUserData* AnimAssetUserData = Cast< IInterface_AssetUserData >(InAnimSequence))
	{
		UAnimSequenceLevelSequenceLink* AnimLevelLink = AnimAssetUserData->GetAssetUserData< UAnimSequenceLevelSequenceLink >();
		return AnimLevelLink && !SequencerToolsPrivate::IsLinkedAssetVisible(AnimLevelLink->PathToLevelSequence) ? nullptr : AnimLevelLink;
	}
	return nullptr;
}

ULevelSequenceAnimSequenceLink* USequencerToolsFunctionLibrary::GetAnimSequenceLinkFromLevelSequence(ULevelSequence* InLevelSequence)
{
	if (!SequencerToolsPrivate::CheckToolAsset(InLevelSequence, false))
	{
		return nullptr;
	}
	if (IInterface_AssetUserData* AssetUserDataInterface = Cast< IInterface_AssetUserData >(InLevelSequence))
	{
		ULevelSequenceAnimSequenceLink* LevelAnimLink = AssetUserDataInterface->GetAssetUserData< ULevelSequenceAnimSequenceLink >();
		if (LevelAnimLink)
		{
			for (const FLevelSequenceAnimSequenceLinkItem& LinkItem : LevelAnimLink->AnimSequenceLinks)
			{
				if (!SequencerToolsPrivate::IsLinkedAssetVisible(LinkItem.PathToAnimSequence))
				{
					return nullptr;
				}
			}
		}
		return LevelAnimLink;
	}
	return nullptr;
}

bool ImportFBXInternal(UWorld* World, UMovieSceneSequence* Sequence, const TArray<FMovieSceneBindingProxy>& InBindings, UMovieSceneUserImportFBXSettings* ImportFBXSettings, const FString&  ImportFilename, UMovieSceneSequencePlayer* Player)
{
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene || MovieScene->IsReadOnly())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The level sequence has no writable movie scene"));
		return false;
	}

	TArray<FMovieSceneBindingProxy> AllBindings;
	for (const FMovieSceneBindingProxy& Binding : InBindings)
	{
		AllBindings.Add(Binding);

		GatherDescendantBindings(Binding, Sequence, AllBindings);
	}

	TMap<FGuid, FString> ObjectBindingMap;
	for (const FMovieSceneBindingProxy& Binding : AllBindings)
	{
		FString Name = MovieScene->GetObjectDisplayName(Binding.BindingID).ToString();
		ObjectBindingMap.Add(Binding.BindingID, Name);
	}

	FFBXInOutParameters InOutParams;
	if (!MovieSceneToolHelpers::ReadyFBXForImport(ImportFilename, ImportFBXSettings, InOutParams))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Failed to read FBX file '%s'"), *ImportFilename));
		return false;
	}

	const bool bMatchByNameOnly = ImportFBXSettings->bMatchByNameOnly;

	UnFbx::FFbxImporter* FbxImporter = UnFbx::FFbxImporter::GetInstance();

	const FScopedTransaction ImportFBXTransaction(NSLOCTEXT("Sequencer", "ImportFBX", "Import FBX"));

	// Import static cameras first, so the node import sees the bindings they were given
	MovieSceneToolHelpers::CreateAndImportFBXCameras(*FbxImporter, World, *Sequence, *Player, MovieSceneSequenceID::Root, ObjectBindingMap, bMatchByNameOnly, ImportFBXSettings->bCreateCameras);

	if (!MovieSceneToolHelpers::ImportFBXIfReady(World, Sequence, Player, MovieSceneSequenceID::Root, ObjectBindingMap, ImportFBXSettings, bMatchByNameOnly, InOutParams))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(FString::Printf(TEXT("Failed to import FBX file '%s' into the level sequence"), *ImportFilename));
		return false;
	}
	return true;
}

bool USequencerToolsFunctionLibrary::ImportLevelSequenceFBX(UWorld* World, ULevelSequence* Sequence, const TArray<FMovieSceneBindingProxy>& InBindings, UMovieSceneUserImportFBXSettings* ImportFBXSettings, const FString&  ImportFilename, ALevelSequenceActor* ActorContext)
{
	if (!IsValid(World) || !IsValid(Sequence) || !IsValid(ImportFBXSettings))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("A valid world, level sequence, and FBX import settings are required"));
		return false;
	}
	if (ImportFilename.IsEmpty() || !IFileManager::Get().FileExists(*ImportFilename))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("FBX input file does not exist"));
		return false;
	}
	if (!SequencerToolsPrivate::CheckToolAsset(World, true)
		|| !SequencerToolsPrivate::CheckToolAsset(Sequence, true)
		|| !SequencerToolsPrivate::CheckToolAsset(ImportFBXSettings, false))
	{
		return false;
	}
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!IsValid(MovieScene) || MovieScene->IsReadOnly())
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The level sequence has no writable movie scene"));
		return false;
	}
	if (!SequencerToolsPrivate::CheckBindings(Sequence, InBindings))
	{
		return false;
	}
	if (ActorContext && (!IsValid(ActorContext) || ActorContext->GetWorld() != World
		|| ActorContext->GetSequence() != Sequence || !IsValid(ActorContext->GetSequencePlayer())))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("The actor context does not belong to the world and level sequence"));
		return false;
	}
	ALevelSequenceActor* OutActor = nullptr;
	FMovieSceneSequencePlaybackSettings Settings;
	ULevelSequencePlayer* Player = ActorContext ? ActorContext->GetSequencePlayer() : ULevelSequencePlayer::CreateLevelSequencePlayer(World, Sequence, Settings, OutActor);
	if (!IsValid(Player))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Failed to create a level sequence player"));
		return false;
	}

	bool bSuccess = ImportFBXInternal(World, Sequence, InBindings, ImportFBXSettings, ImportFilename, Player);
	if(OutActor)
	{
		World->DestroyActor(OutActor);
	}

	return bSuccess;
}

bool USequencerToolsFunctionLibrary::ImportLevelSequenceEDL(ULevelSequence* const Sequence, const FString& ImportFilename)
{
	using namespace UE::SequencerScripting;

	if (!IsValid(Sequence))
	{
		RaiseScriptingChannelError(TEXT("A valid level sequence is required"));
		return false;
	}

	if (ImportFilename.IsEmpty() || !IFileManager::Get().FileExists(*ImportFilename))
	{
		RaiseScriptingChannelError(TEXT("EDL input file does not exist"));
		return false;
	}

	if (!SequencerToolsPrivate::CheckToolAsset(Sequence, true))
	{
		return false;
	}

	UMovieScene* const MovieScene = Sequence->GetMovieScene();
	if (!IsValid(MovieScene) || MovieScene->IsReadOnly())
	{
		RaiseScriptingChannelError(TEXT("The level sequence has no writable movie scene"));
		return false;
	}

	UMovieSceneCinematicShotTrack* const ExistingShotTrack = MovieScene->FindTrack<UMovieSceneCinematicShotTrack>();
	const int32 ShotSectionCountBeforeImport = ExistingShotTrack ? ExistingShotTrack->GetAllSections().Num() : 0;
	bool bImportSucceeded = false;
	bool bWipedExistingShots = false;
	FGuid OwnTransactionId;

	{
		FScopedTransaction Transaction(LOCTEXT("ImportEDL", "Import EDL"));

		// Capture our own transaction's unique ID immediately after BeginTransaction places it, so the check
		// below can ask "does a transaction with this exact ID still exist" via FindTransactionIndex(), rather
		// than inferring identity from a queue length or index. UTransBuffer::BeginInternal truncates existing
		// redo history before appending the new transaction, and UTransBuffer::End() restores that same redo
		// history if the transaction turns out transient (empty) -- the restored entries can land at the exact
		// index or length ours occupied, so only a GUID-based identity check tells them apart.
		if (Transaction.IsOutstanding() && GEditor && GEditor->Trans)
		{
			if (const FTransaction* const OwnTransaction = GEditor->Trans->GetTransaction(GEditor->Trans->GetQueueLength() - 1))
			{
				OwnTransactionId = OwnTransaction->GetContext().TransactionId;
			}
		}

		// ImportEDL only calls Modify() on the shot track when it creates a new shot section. When every
		// imported shot conforms an existing section instead, a stale section it removes afterward is never
		// registered with this transaction, so Undo would not restore it. Modify the track ourselves first
		// so removal is always covered, matching the "one undoable transaction" contract documented above.
		if (ExistingShotTrack)
		{
			ExistingShotTrack->Modify();
		}

		bImportSucceeded = MovieSceneTranslatorEDL::ImportEDL(MovieScene, MovieScene->GetDisplayRate(), ImportFilename);

		// ImportEDL reports success even when the file has no recognized shot events, which silently clears
		// every existing shot section. A script caller has no editor view to notice that the way a human
		// would, so treat a wipe of a previously non-empty track as a failure rather than a quiet success.
		// ExistingShotTrack is reused here rather than looked up again: ImportEDL mutates the same track
		// object in place and only calls AddTrack when FindTrack found none, so a non-null ExistingShotTrack
		// is still the live track after the call.
		if (bImportSucceeded && ShotSectionCountBeforeImport > 0 && ExistingShotTrack->GetAllSections().Num() == 0)
		{
			bWipedExistingShots = true;
		}
	}
	// The transaction is always left to commit here, even on failure or a wipe. Canceling it would only
	// drop it from the undo history, it would not revert what ImportEDL already did to MovieScene, so the
	// real revert below goes through GEditor->UndoTransaction() instead, which replays the transaction's
	// own recorded diffs. UTransBuffer::End() discards a transaction as transient, popping it back off the
	// undo buffer, when none of its records actually changed anything, which happens whenever ImportEDL
	// fails before mutating the scene. Looking our transaction up by ID catches both that case and
	// BeginTransaction failing outright (OwnTransactionId stays invalid), without which UndoTransaction()
	// would instead revert whatever unrelated transaction now occupies the slot ours used to.
	const bool bTransactionWasRecorded = OwnTransactionId.IsValid() && GEditor && GEditor->Trans && GEditor->Trans->FindTransactionIndex(OwnTransactionId) != INDEX_NONE;

	if (!bImportSucceeded)
	{
		const bool bReverted = bTransactionWasRecorded && GEditor->UndoTransaction(false);
		RaiseScriptingChannelError(bReverted
			? FString::Printf(TEXT("Failed to import EDL file '%s' into the level sequence"), *ImportFilename)
			: FString::Printf(TEXT("Failed to import EDL file '%s' into the level sequence, and the partial change could not be undone"), *ImportFilename));
		return false;
	}

	if (bWipedExistingShots)
	{
		const bool bReverted = bTransactionWasRecorded && GEditor->UndoTransaction(false);
		RaiseScriptingChannelError(bReverted
			? FString::Printf(TEXT("EDL file '%s' has no recognized shot events. The level sequence already had %d shot section(s)")
				, *ImportFilename, ShotSectionCountBeforeImport)
			: FString::Printf(TEXT("EDL file '%s' has no recognized shot events, and the change that cleared the level sequence's %d shot section(s) could not be undone")
				, *ImportFilename, ShotSectionCountBeforeImport));
		return false;
	}

	return true;
}

bool USequencerToolsFunctionLibrary::ImportLevelSequenceFCPXML(ULevelSequence* const Sequence, const FString& ImportFilename)
{
	using namespace UE::SequencerScripting;

	if (!IsValid(Sequence))
	{
		RaiseScriptingChannelError(TEXT("A valid level sequence is required"));
		return false;
	}

	if (ImportFilename.IsEmpty() || !IFileManager::Get().FileExists(*ImportFilename))
	{
		RaiseScriptingChannelError(TEXT("FCPXML input file does not exist"));
		return false;
	}

	if (!SequencerToolsPrivate::CheckToolAsset(Sequence, true))
	{
		return false;
	}

	UMovieScene* const MovieScene = Sequence->GetMovieScene();
	if (!IsValid(MovieScene) || MovieScene->IsReadOnly())
	{
		RaiseScriptingChannelError(TEXT("The level sequence has no writable movie scene"));
		return false;
	}

	FFCPXMLImporter Importer;
	const TSharedRef<FMovieSceneTranslatorContext> ImportContext(new FMovieSceneTranslatorContext);
	ImportContext->Init();

	bool bSuccess = false;
	FGuid OwnTransactionId;

	{
		FScopedTransaction Transaction(LOCTEXT("ImportFCPXML", "Import FCPXML"));

		// Capture our own transaction's unique ID immediately after BeginTransaction places it, so the check
		// below can ask "does a transaction with this exact ID still exist" via FindTransactionIndex(), rather
		// than inferring identity from a queue length or index. UTransBuffer::BeginInternal truncates existing
		// redo history before appending the new transaction, and UTransBuffer::End() restores that same redo
		// history if the transaction turns out transient (empty) -- the restored entries can land at the exact
		// index or length ours occupied, so only a GUID-based identity check tells them apart.
		if (Transaction.IsOutstanding() && GEditor && GEditor->Trans)
		{
			if (const FTransaction* const OwnTransaction = GEditor->Trans->GetTransaction(GEditor->Trans->GetQueueLength() - 1))
			{
				OwnTransactionId = OwnTransaction->GetContext().TransactionId;
			}
		}

		bSuccess = Importer.Import(MovieScene, MovieScene->GetDisplayRate(), ImportFilename, ImportContext);
	}
	// The transaction is always left to commit here, even on failure. FFCPXMLImporter::Import can add shot
	// and audio sections before a later part of the file fails to parse, and canceling the transaction
	// instead would only drop it from the undo history, leaving those sections in MovieScene with no way
	// back. GEditor->UndoTransaction() below performs the real revert by replaying the transaction's own
	// recorded diffs. UTransBuffer::End() discards a transaction as transient, popping it back off the undo
	// buffer, when none of its records actually changed anything, which happens whenever Import fails before
	// mutating the scene. Looking our transaction up by ID catches both that case and BeginTransaction
	// failing outright (OwnTransactionId stays invalid), without which UndoTransaction() would instead
	// revert whatever unrelated transaction now occupies the slot ours used to.
	const bool bTransactionWasRecorded = OwnTransactionId.IsValid() && GEditor && GEditor->Trans && GEditor->Trans->FindTransactionIndex(OwnTransactionId) != INDEX_NONE;

	MovieSceneToolHelpers::MovieSceneTranslatorLogOutput(&Importer, ImportContext);
	if (!bSuccess)
	{
		const bool bReverted = bTransactionWasRecorded && GEditor->UndoTransaction(false);

		const FString ErrorMessages = SequencerToolsPrivate::CollectErrorMessages(ImportContext);
		FString FailureReason = ErrorMessages.IsEmpty()
			? FString::Printf(TEXT("Failed to import FCPXML file '%s' into the level sequence"), *ImportFilename)
			: FString::Printf(TEXT("Failed to import FCPXML file '%s' into the level sequence: %s"), *ImportFilename, *ErrorMessages);
		if (!bReverted)
		{
			FailureReason += TEXT(", and the partial change could not be undone");
		}
		RaiseScriptingChannelError(FailureReason);
	}

	return bSuccess;
}

bool USequencerToolsFunctionLibrary::ExportLevelSequenceEDL(ULevelSequence* const Sequence
	, const FString& SaveFilename
	, const int32 HandleFrames
	, const FString& MovieExtension)
{
	using namespace UE::SequencerScripting;

	if (!IsValid(Sequence))
	{
		RaiseScriptingChannelError(TEXT("A valid level sequence is required"));
		return false;
	}

	if (SaveFilename.IsEmpty())
	{
		RaiseScriptingChannelError(TEXT("EDL output file path is empty"));
		return false;
	}

	if (HandleFrames < 0)
	{
		RaiseScriptingChannelError(TEXT("Handle frames must not be negative"));
		return false;
	}

	if (!SequencerToolsPrivate::CheckToolAsset(Sequence, false))
	{
		return false;
	}

	const UMovieScene* const MovieScene = Sequence->GetMovieScene();
	if (!IsValid(MovieScene))
	{
		RaiseScriptingChannelError(TEXT("The level sequence has no valid movie scene"));
		return false;
	}

	// ExportEDL always derives these three filenames from SaveFilename's base path and ignores the result of
	// each one's write, so a disk failure during the write would otherwise be reported as success. Capture
	// each file's timestamp and size beforehand so a write that silently fails to touch a stale file left
	// over from an earlier export is caught too, not just a write into a path that never had a file there
	// before. Checking size alongside the timestamp narrows, though it cannot fully close, the window where
	// a successful overwrite within the same one-second timestamp resolution (notably on Linux, where
	// FUnixPlatformFile::GetTimeStamp only has whole-second precision) would otherwise be misreported as a
	// failure: a write that changes the file's byte count is still caught even when its timestamp is not.
	static const TCHAR* const SiblingExtensions[] = { TEXT(".rv"), TEXT(".edl"), TEXT(".bat") };
	const FString SaveBasename = FPaths::GetPath(SaveFilename) / FPaths::GetBaseFilename(SaveFilename);

	FDateTime TimestampsBeforeExport[UE_ARRAY_COUNT(SiblingExtensions)];
	int64 FileSizesBeforeExport[UE_ARRAY_COUNT(SiblingExtensions)];

	for (int32 Index = 0; Index < UE_ARRAY_COUNT(SiblingExtensions); ++Index)
	{
		const FString SiblingFilename = SaveBasename + SiblingExtensions[Index];
		TimestampsBeforeExport[Index] = IFileManager::Get().GetTimeStamp(*SiblingFilename);
		FileSizesBeforeExport[Index] = IFileManager::Get().FileSize(*SiblingFilename);
	}

	if (!MovieSceneTranslatorEDL::ExportEDL(MovieScene, MovieScene->GetDisplayRate(), SaveFilename, HandleFrames, MovieExtension))
	{
		RaiseScriptingChannelError(FString::Printf(TEXT("Failed to export EDL file '%s' from the level sequence"), *SaveFilename));
		return false;
	}

	for (int32 Index = 0; Index < UE_ARRAY_COUNT(SiblingExtensions); ++Index)
	{
		const FString SiblingFilename = SaveBasename + SiblingExtensions[Index];
		const bool bTimestampUnchanged = IFileManager::Get().GetTimeStamp(*SiblingFilename) == TimestampsBeforeExport[Index];
		const bool bSizeUnchanged = IFileManager::Get().FileSize(*SiblingFilename) == FileSizesBeforeExport[Index];
		if (bTimestampUnchanged && bSizeUnchanged)
		{
			RaiseScriptingChannelError(FString::Printf(TEXT("Failed to write EDL output file '%s'"), *SiblingFilename));
			return false;
		}
	}

	return true;
}

bool USequencerToolsFunctionLibrary::ExportLevelSequenceFCPXML(ULevelSequence* const Sequence
	, const FString& SaveFilename
	, const FString& FilenameFormat
	, const int32 ResX
	, const int32 ResY
	, const int32 HandleFrames
	, const FString& MovieExtension)
{
	using namespace UE::SequencerScripting;

	if (!IsValid(Sequence))
	{
		RaiseScriptingChannelError(TEXT("A valid level sequence is required"));
		return false;
	}

	if (SaveFilename.IsEmpty())
	{
		RaiseScriptingChannelError(TEXT("FCPXML output file path is empty"));
		return false;
	}

	if (ResX <= 0 || ResY <= 0)
	{
		RaiseScriptingChannelError(TEXT("Resolution width and height must be positive"));
		return false;
	}

	if (HandleFrames < 0)
	{
		RaiseScriptingChannelError(TEXT("Handle frames must not be negative"));
		return false;
	}

	if (!SequencerToolsPrivate::CheckToolAsset(Sequence, false))
	{
		return false;
	}

	const UMovieScene* const MovieScene = Sequence->GetMovieScene();
	if (!IsValid(MovieScene))
	{
		RaiseScriptingChannelError(TEXT("The level sequence has no valid movie scene"));
		return false;
	}

	FFCPXMLExporter Exporter;
	const TSharedRef<FMovieSceneTranslatorContext> ExportContext(new FMovieSceneTranslatorContext);
	ExportContext->Init();

	const bool bSuccess = Exporter.Export(MovieScene, FilenameFormat, MovieScene->GetDisplayRate(), static_cast<uint32>(ResX), static_cast<uint32>(ResY), HandleFrames, SaveFilename, ExportContext, MovieExtension);
	MovieSceneToolHelpers::MovieSceneTranslatorLogOutput(&Exporter, ExportContext);
	if (!bSuccess)
	{
		const FString ErrorMessages = SequencerToolsPrivate::CollectErrorMessages(ExportContext);
		RaiseScriptingChannelError(ErrorMessages.IsEmpty()
			? FString::Printf(TEXT("Failed to export FCPXML file '%s' from the level sequence"), *SaveFilename)
			: FString::Printf(TEXT("Failed to export FCPXML file '%s' from the level sequence: %s"), *SaveFilename, *ErrorMessages));
	}

	return bSuccess;
}

bool USequencerToolsFunctionLibrary::ImportFBXToControlRig(UWorld* World, ULevelSequence* Sequence, const FString& ControlRigTrackName, const TArray<FString>& ControlRigNames,
	UMovieSceneUserImportFBXControlRigSettings* ImportFBXControlRigSettings,
	const FString& ImportFilename)
{
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene || MovieScene->IsReadOnly())
	{
		return false;
	}

	bool bValid = false;

	const TArray<FMovieSceneBinding>& Bindings =  ((const UMovieScene*)MovieScene)->GetBindings();



	for (const FMovieSceneBinding& Binding : Bindings)
	{
		if (MovieScene->GetObjectDisplayName(Binding.GetObjectGuid()).ToString() == ControlRigTrackName)
		{
			
			ALevelSequenceActor* OutActor;
			FMovieSceneSequencePlaybackSettings Settings;
			ULevelSequencePlayer* Player = ULevelSequencePlayer::CreateLevelSequencePlayer(World, Sequence, Settings, OutActor);

			const TArray<UMovieSceneTrack*>& Tracks = Binding.GetTracks();
			TArray<FName> SelectedControls;
			for (UMovieSceneTrack* Track : Tracks)
			{
				INodeAndChannelMappings* ChannelMapping = Cast<INodeAndChannelMappings>(Track); 
				if (ChannelMapping)
				{
					TArray<FRigControlFBXNodeAndChannels>* NodeAndChannels = ChannelMapping->GetNodeAndChannelMappings(nullptr);
					//use passed in controls for selected, actually selected controls should almost be empty anyway since we just loaded/set everything up.
					for (const FString& StringName : ControlRigNames)
					{
						FName Name(*StringName);
						SelectedControls.Add(Name);
					}

					bValid = MovieSceneToolHelpers::ImportFBXIntoControlRigChannels(MovieScene,ImportFilename, ImportFBXControlRigSettings,
					NodeAndChannels, SelectedControls, MovieScene->GetTickResolution());

					if (NodeAndChannels)
					{
						delete NodeAndChannels;
					}
				}
			}
			return bValid;
		}
	}
	
	return false;
	

}

bool USequencerToolsFunctionLibrary::ExportFBXFromControlRig(ULevelSequence* Sequence,
	const FString& ActorWithControlRigTrack,
	const UMovieSceneUserExportFBXControlRigSettings* ExportFBXControlRigSettings)
{
	bool bValid = false;

	if (!Sequence || !ExportFBXControlRigSettings)
	{
		return false;
	}
	
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene || MovieScene->IsReadOnly())
	{
		return false;
	}

	const TArray<FMovieSceneBinding>& Bindings = ((const UMovieScene*)MovieScene)->GetBindings();
	for (const FMovieSceneBinding& Binding : Bindings)
	{
		if (MovieScene->GetObjectDisplayName(Binding.GetObjectGuid()).ToString() != ActorWithControlRigTrack)
		{
			continue;
		}

		for (UMovieSceneTrack* Track : Binding.GetTracks())
		{
			INodeAndChannelMappings* ChannelMapping = Cast<INodeAndChannelMappings>(Track);
			const UMovieSceneSection* Section = Track->GetSectionToKey();
			if (!ChannelMapping || !Section)
			{
				continue;
			}

			TArray<FName> SelectedControls;
			ChannelMapping->GetSelectedNodes(SelectedControls);

			const FMovieSceneSequenceTransform RootToLocalTransform;
			return MovieSceneToolHelpers::ExportFBXFromControlRigChannels(Section, ExportFBXControlRigSettings, SelectedControls, RootToLocalTransform);
		}
	}

	return false;
}


FMovieSceneEvent USequencerToolsFunctionLibrary::CreateEvent(UMovieSceneSequence* InSequence, UMovieSceneEventSectionBase* InSection, const FSequencerQuickBindingResult& InEndpoint, const TArray<FString>& InPayload)
{
	FMovieSceneEvent Event;

	if (InEndpoint.EventEndpoint == nullptr)
	{
		FFrame::KismetExecutionMessage(TEXT("Invalid endpoint, event will not be initialized"), ELogVerbosity::Warning);
		return Event;
	}

	UMovieScene* MovieScene = InSequence->GetMovieScene();
	FGuid ObjectBindingID;
	MovieScene->FindTrackBinding(*InSection->GetTypedOuter<UMovieSceneTrack>(), ObjectBindingID);
	UClass* BoundObjectPinClass = nullptr;
	if (FMovieScenePossessable* Possessable = MovieScene->FindPossessable(ObjectBindingID))
	{
		BoundObjectPinClass = const_cast<UClass*>(Possessable->GetPossessedObjectClass());
	}
	else if (FMovieSceneSpawnable* Spawnable = MovieScene->FindSpawnable(ObjectBindingID))
	{
		BoundObjectPinClass = Spawnable->GetObjectTemplate()->GetClass();
	}

	InSection->Modify();
	FMovieSceneEventUtils::BindEventSectionToBlueprint(InSection, InEndpoint.EventEndpoint->GetBlueprint());

	UEdGraphPin* BoundObjectPin = FMovieSceneDirectorBlueprintUtils::FindCallTargetPin(InEndpoint.EventEndpoint, BoundObjectPinClass);
	FMovieSceneEventUtils::SetEndpoint(&Event, InSection, InEndpoint.EventEndpoint, BoundObjectPin);

	if (InEndpoint.PayloadNames.Num() != InPayload.Num())
	{
		const FString Message = FString::Printf(TEXT("Wrong number of payload values, expecting %i got %i"), InEndpoint.PayloadNames.Num(), InPayload.Num());
		FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Warning);
		return Event;
	}

	for (int32 Index = 0; Index < InEndpoint.PayloadNames.Num(); Index++)
	{
		const FName PayloadName = FName(InEndpoint.PayloadNames[Index]);
		if (!Event.PayloadVariables.Contains(PayloadName))
		{
			Event.PayloadVariables.Add(PayloadName);
			Event.PayloadVariables[PayloadName].Value = InPayload[Index];
		}
	}

	return Event;
}


bool USequencerToolsFunctionLibrary::IsEventEndpointValid(const FSequencerQuickBindingResult& InEndpoint)
{
	return InEndpoint.EventEndpoint != nullptr;
}


FSequencerQuickBindingResult USequencerToolsFunctionLibrary::CreateQuickBinding(UMovieSceneSequence* InSequence, UObject* InObject, const FString& InFunctionName, bool bCallInEditor)
{
	FSequencerQuickBindingResult Result;

	FMovieSceneSequenceEditor* SequenceEditor = FMovieSceneSequenceEditor::Find(InSequence);
	if (!SequenceEditor)
	{
		return Result;
	}

	UBlueprint* Blueprint = SequenceEditor->GetOrCreateDirectorBlueprint(InSequence);
	if (!Blueprint)
	{
		return Result;
	}

	UMovieScene* MovieScene = InSequence->GetMovieScene();
	
	FMovieSceneDirectorBlueprintEndpointDefinition EndpointDefinition;
	EndpointDefinition.EndpointType = EMovieSceneDirectorBlueprintEndpointType::Event;
	EndpointDefinition.EndpointName = InFunctionName;
	EndpointDefinition.PossibleCallTargetClass = InObject->GetClass();
	EndpointDefinition.AddExtraOutputPin(InObject->GetName(), UEdGraphSchema_K2::PC_Object, InObject->GetClass());
	UFunction* Function = InObject->GetClass()->FindFunctionByName(FName(InFunctionName));
	if (Function == nullptr)
	{
		const FString Message = FString::Printf(TEXT("Cannot find function %s in class %s"), *(InFunctionName), *(InObject->GetClass()->GetName()));
		FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Warning);
		return Result;
	}

	UBlueprintFunctionNodeSpawner* BlueprintFunctionNodeSpawner = UBlueprintFunctionNodeSpawner::Create(Function);
	FBlueprintActionMenuItem Action(BlueprintFunctionNodeSpawner);

	UK2Node_CustomEvent* NewEventEndpoint = FMovieSceneDirectorBlueprintUtils::CreateEventEndpoint(Blueprint, EndpointDefinition);
	NewEventEndpoint->bCallInEditor = bCallInEditor;
	Result.EventEndpoint = NewEventEndpoint;

	UEdGraphPin* ThenPin = NewEventEndpoint->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output);
	UEdGraphPin* BoundObjectPin = FMovieSceneDirectorBlueprintUtils::FindCallTargetPin(NewEventEndpoint, EndpointDefinition.PossibleCallTargetClass);

	FVector2f NodePosition(NewEventEndpoint->NodePosX + 400.f, NewEventEndpoint->NodePosY);
	UEdGraphNode* NewNode = Action.PerformAction(NewEventEndpoint->GetGraph(), BoundObjectPin ? BoundObjectPin : ThenPin, NodePosition);

	if (NewNode == nullptr)
	{
		const FString Message = FString::Printf(TEXT("Failed creating blueprint event node for function %s"), *InFunctionName);
		FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Warning);
		return Result;
	}

	// Link execution pins
	UEdGraphPin* ExecPin = NewNode->FindPin(UEdGraphSchema_K2::PN_Execute, EGPD_Input);
	if (ensure(ThenPin && ExecPin))
	{
		ThenPin->MakeLinkTo(ExecPin);
	}

	// Link payload parameters' pins
	UK2Node_EditablePinBase* EditableNode = Cast<UK2Node_EditablePinBase>(NewEventEndpoint);
	if (EditableNode)
	{
		for (UEdGraphPin* PayloadPin : NewNode->Pins)
		{
			if (PayloadPin != BoundObjectPin && PayloadPin->Direction == EGPD_Input && PayloadPin->PinType.PinCategory != UEdGraphSchema_K2::PC_Exec && PayloadPin->LinkedTo.Num() == 0)
			{
				Result.PayloadNames.Add(PayloadPin->PinName.ToString());

				UEdGraphPin* NewPin = EditableNode->CreateUserDefinedPin(PayloadPin->PinName, PayloadPin->PinType, EGPD_Output);
				if (NewNode != NewEventEndpoint && NewPin)
				{
					NewPin->MakeLinkTo(PayloadPin);
				}
			}
		}
	}

	return Result;
}


#undef LOCTEXT_NAMESPACE // "SequencerTools"
