// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorBlueprintLibrary.h"

#include "Filters/ISequencerTrackFilters.h"
#include "ISequencer.h"
#include "MVVM/Extensions/IOutlinerExtension.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SectionModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/SectionModelStorageExtension.h"
#include "MVVM/Selection/Selection.h"
#include "IKeyArea.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorScriptingAccess.h"
#include "Factories/LevelSequenceFactoryNew.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetScriptingUtils.h"
#include "IAssetTools.h"
#include "PackageTools.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"
#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneChannelProxy.h"

#include "LevelEditorViewport.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "SequencerScriptingAccess.h"
#include "MovieSceneFolder.h"
#include "MovieSceneBindingProxy.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Stack.h"

#include "ExtensionLibraries/MovieSceneSectionExtensions.h"

#include "MovieSceneObjectBindingID.h"
#include "MovieSceneSequencePlayer.h"

//For custom colors on channels, stored in editor pref's
#include "CurveEditorSettings.h"

#include "Sections/MovieSceneSubSection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LevelSequenceEditorBlueprintLibrary)

namespace
{
	static TWeakPtr<ISequencer> CurrentSequencer;
}

using UE::LevelSequenceEditor::Private::RaiseScriptingError;

bool ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(ULevelSequence* LevelSequence)
{
	if (LevelSequence)
	{
		return GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(LevelSequence);
	}

	return false;
}

ULevelSequence* ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence()
{
	if (CurrentSequencer.IsValid())
	{
		return Cast<ULevelSequence>(CurrentSequencer.Pin()->GetRootMovieSceneSequence());
	}
	return nullptr;
}

ULevelSequence* ULevelSequenceEditorBlueprintLibrary::CreateLevelSequence(const FString& PackagePath, const FString& AssetName)
{
	if (PackagePath.IsEmpty() || AssetName.IsEmpty())
	{
		RaiseScriptingError(PackagePath.IsEmpty() ? TEXT("Package path is empty") : TEXT("Asset name is empty"));
		return nullptr;
	}

	const FString PackageName = PackagePath / AssetName;
	if (UPackageTools::SanitizePackageName(PackageName) != PackageName)
	{
		RaiseScriptingError(TEXT("Package path or asset name would be changed by package-name sanitization"));
		return nullptr;
	}
	FText InvalidReason;
	if (!FName::IsValidXName(AssetName, INVALID_OBJECTNAME_CHARACTERS, &InvalidReason))
	{
		RaiseScriptingError(FString::Printf(TEXT("Asset name '%s' is not a valid object name: %s"), *AssetName, *InvalidReason.ToString()));
		return nullptr;
	}
	if (!FPackageName::IsValidLongPackageName(PackageName, false, &InvalidReason))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is not a package path under a mounted content root: %s"), *PackageName, *InvalidReason.ToString()));
		return nullptr;
	}
	const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *PackageName, *AssetName);
	IAssetTools& AssetTools = IAssetTools::Get();
	if (AssetScriptingUtils::GetNewAssetAccess(ObjectPath) != AssetScriptingUtils::EAssetAccess::Allowed)
	{
		RaiseScriptingError(FString::Printf(TEXT("Asset path '%s' is not writable in this editor"), *PackageName));
		return nullptr;
	}
	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	if (AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ObjectPath)).IsValid() || FindObject<UObject>(nullptr, *ObjectPath)
		|| FindPackage(nullptr, *PackageName) || FPackageName::DoesPackageExist(PackageName))
	{
		RaiseScriptingError(FString::Printf(TEXT("An asset already exists at '%s'"), *PackageName));
		return nullptr;
	}

	ULevelSequenceFactoryNew* Factory = NewObject<ULevelSequenceFactoryNew>();
	ULevelSequence* Sequence = Cast<ULevelSequence>(AssetTools.CreateAsset(AssetName, PackagePath, ULevelSequence::StaticClass(), Factory));
	if (!Sequence)
	{
		RaiseScriptingError(FString::Printf(TEXT("Failed to create Level Sequence '%s' at '%s'"), *AssetName, *PackagePath));
	}
	return Sequence;
}

ULevelSequence* ULevelSequenceEditorBlueprintLibrary::GetFocusedLevelSequence()
{
	if (CurrentSequencer.IsValid())
	{
		return Cast<ULevelSequence>(CurrentSequencer.Pin()->GetFocusedMovieSceneSequence());
	}
	return nullptr;
}

void ULevelSequenceEditorBlueprintLibrary::FocusLevelSequence(UMovieSceneSubSection* SubSection)
{
	if (CurrentSequencer.IsValid() && IsValid(SubSection))
	{
		CurrentSequencer.Pin()->FocusSequenceInstance(*SubSection);
	}
}

void ULevelSequenceEditorBlueprintLibrary::FocusParentSequence()
{
	if (CurrentSequencer.IsValid())
	{
		const TArray<FMovieSceneSequenceID>& Hierarchy = CurrentSequencer.Pin()->GetSubSequenceHierarchy();

		if (Hierarchy.Num() > 1)
		{
			// Copy the sequence ID since PopToSequenceInstance takes it by reference
			FMovieSceneSequenceID SequenceID = Hierarchy[Hierarchy.Num() -2];
			CurrentSequencer.Pin()->PopToSequenceInstance(SequenceID);
		}
	}
}

TArray<UMovieSceneSubSection*> ULevelSequenceEditorBlueprintLibrary::GetSubSequenceHierarchy()
{
	TArray<UMovieSceneSubSection*> SectionsHierarchy;
	
	if (CurrentSequencer.IsValid())
	{
		const TArray<FMovieSceneSequenceID>& Hierarchy = CurrentSequencer.Pin()->GetSubSequenceHierarchy();

		for (const FMovieSceneSequenceID Item : Hierarchy)
		{
			if (Item != MovieSceneSequenceID::Root)
			{
				// We return the whole hierarchy anyways, leaving it to the user to check for invalid pointers.
				SectionsHierarchy.Add(CurrentSequencer.Pin()->FindSubSection(Item));
			}
		}
	}
	return SectionsHierarchy;
}

void ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence()
{
	if (CurrentSequencer.IsValid())
	{
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(CurrentSequencer.Pin()->GetRootMovieSceneSequence());
	}
}

void ULevelSequenceEditorBlueprintLibrary::Play()
{
	const bool bTogglePlay = false;
	if (CurrentSequencer.IsValid())
	{
		CurrentSequencer.Pin()->OnPlay(bTogglePlay);
	}
}

void ULevelSequenceEditorBlueprintLibrary::Pause()
{
	if (CurrentSequencer.IsValid())
	{
		CurrentSequencer.Pin()->Pause();
	}
}

void ULevelSequenceEditorBlueprintLibrary::SetCurrentTime(int32 NewFrame)
{
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		FFrameTime GlobalTime = ConvertFrameTime(NewFrame, DisplayRate, TickResolution);
		if (GlobalTime == CurrentSequencer.Pin()->GetGlobalTime().Time)
		{
			CurrentSequencer.Pin()->ForceEvaluate();
		}
		else
		{
			CurrentSequencer.Pin()->SetGlobalTime(GlobalTime);
		}
	}
}

void ULevelSequenceEditorBlueprintLibrary::SetGlobalPosition(FMovieSceneSequencePlaybackParams PlaybackParams, EMovieSceneTimeUnit TimeUnit)
{
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		UMovieSceneSequence* Sequence = CurrentSequencer.Pin()->GetFocusedMovieSceneSequence();

		FFrameTime Position = PlaybackParams.GetPlaybackPosition(Sequence);
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			Position = ConvertFrameTime(Position, DisplayRate, TickResolution);
		}

		if (Position == CurrentSequencer.Pin()->GetGlobalTime().Time)
		{
			CurrentSequencer.Pin()->ForceEvaluate();
		}
		else
		{
			CurrentSequencer.Pin()->SetGlobalTime(Position);
		}
	}
}

int32 ULevelSequenceEditorBlueprintLibrary::GetCurrentTime()
{
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		return ConvertFrameTime(CurrentSequencer.Pin()->GetGlobalTime().Time, TickResolution, DisplayRate).FloorToFrame().Value;
	}
	return 0;
}

FMovieSceneSequencePlaybackParams ULevelSequenceEditorBlueprintLibrary::GetGlobalPosition(EMovieSceneTimeUnit TimeUnit)
{
	FMovieSceneSequencePlaybackParams Params;
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		FQualifiedFrameTime GlobalTime = CurrentSequencer.Pin()->GetGlobalTime();

		Params.Frame = TimeUnit == EMovieSceneTimeUnit::DisplayRate ? ConvertFrameTime(GlobalTime.Time, TickResolution, DisplayRate) : GlobalTime.Time;
		Params.Timecode = GlobalTime.ToTimecode();
		Params.Time = GlobalTime.AsSeconds();
		
		return Params;
	}
	return Params;
}

void ULevelSequenceEditorBlueprintLibrary::SetCurrentLocalTime(int32 NewFrame)
{
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		FFrameTime LocalTime = ConvertFrameTime(NewFrame, DisplayRate, TickResolution);
		if (LocalTime == CurrentSequencer.Pin()->GetLocalTime().Time)
		{
			CurrentSequencer.Pin()->ForceEvaluate();
		}
		else
		{
			CurrentSequencer.Pin()->SetLocalTime(LocalTime);
		}
	}
}

void ULevelSequenceEditorBlueprintLibrary::SetLocalPosition(FMovieSceneSequencePlaybackParams PlaybackParams, EMovieSceneTimeUnit TimeUnit)
{
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		UMovieSceneSequence* Sequence = CurrentSequencer.Pin()->GetFocusedMovieSceneSequence();
		FFrameTime Position = PlaybackParams.GetPlaybackPosition(Sequence);
		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			Position = ConvertFrameTime(Position, DisplayRate, TickResolution);
		}

		if (Position == CurrentSequencer.Pin()->GetLocalTime().Time)
		{
			CurrentSequencer.Pin()->ForceEvaluate();
		}
		else
		{
			CurrentSequencer.Pin()->SetLocalTime(Position);
		}
	}
}

int32 ULevelSequenceEditorBlueprintLibrary::GetCurrentLocalTime()
{
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		return ConvertFrameTime(CurrentSequencer.Pin()->GetLocalTime().Time, TickResolution, DisplayRate).FloorToFrame().Value;
	}
	return 0;
}

FMovieSceneSequencePlaybackParams ULevelSequenceEditorBlueprintLibrary::GetLocalPosition(EMovieSceneTimeUnit TimeUnit)
{
	FMovieSceneSequencePlaybackParams Params;
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		FQualifiedFrameTime LocalTime = CurrentSequencer.Pin()->GetLocalTime();

		Params.Frame = TimeUnit == EMovieSceneTimeUnit::DisplayRate ? ConvertFrameTime(LocalTime.Time, TickResolution, DisplayRate) : LocalTime.Time;
		Params.Timecode = LocalTime.ToTimecode();
		Params.Time = LocalTime.AsSeconds();

		return Params;
	}
	return Params;
}

void ULevelSequenceEditorBlueprintLibrary::SetPlaybackSpeed(float NewPlaybackSpeed)
{
	// A negative speed plays in reverse; zero would never advance the playhead.
	if (!FMath::IsFinite(NewPlaybackSpeed) || NewPlaybackSpeed == 0.f)
	{
		RaiseScriptingError(TEXT("Playback speed must be non-zero and finite"));
		return;
	}

	if (CurrentSequencer.IsValid())
	{
		CurrentSequencer.Pin()->SetPlaybackSpeed(NewPlaybackSpeed);
	}
}

float ULevelSequenceEditorBlueprintLibrary::GetPlaybackSpeed()
{
	if (CurrentSequencer.IsValid())
	{
		return CurrentSequencer.Pin()->GetPlaybackSpeed();
	}

	return 0.f;
}

void ULevelSequenceEditorBlueprintLibrary::SetLoopMode(ESequencerLoopMode NewLoopMode)
{
	if (CurrentSequencer.IsValid())
	{
		CurrentSequencer.Pin()->GetSequencerSettings()->SetLoopMode(NewLoopMode);
	}
}

ESequencerLoopMode ULevelSequenceEditorBlueprintLibrary::GetLoopMode()
{
	if (CurrentSequencer.IsValid())
	{
		return CurrentSequencer.Pin()->GetSequencerSettings()->GetLoopMode();
	}

	return ESequencerLoopMode::SLM_NoLoop;
}

void ULevelSequenceEditorBlueprintLibrary::PlayTo(FMovieSceneSequencePlaybackParams PlaybackParams, EMovieSceneTimeUnit TimeUnit)
{
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		if (TimeUnit == EMovieSceneTimeUnit::DisplayRate)
		{
			PlaybackParams.Frame = ConvertFrameTime(PlaybackParams.Frame, DisplayRate, TickResolution);
		}

		CurrentSequencer.Pin()->PlayTo(PlaybackParams);
	}
}

FMovieSceneSequencePlaybackParams ULevelSequenceEditorBlueprintLibrary::GetPlaybackStartPosition(EMovieSceneTimeUnit TimeUnit)
{
	FMovieSceneSequencePlaybackParams Params;

	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		UMovieSceneSequence* Sequence = CurrentSequencer.Pin()->GetFocusedMovieSceneSequence();
		TRange<FFrameNumber> PlaybackRange = Sequence->GetMovieScene()->GetPlaybackRange();
		FQualifiedFrameTime StartPosition(UE::MovieScene::DiscreteInclusiveLower(PlaybackRange), TickResolution);

		Params.Frame = TimeUnit == EMovieSceneTimeUnit::DisplayRate ? ConvertFrameTime(StartPosition.Time, TickResolution, DisplayRate) : StartPosition.Time;
		Params.Timecode = StartPosition.ToTimecode();
		Params.Time = StartPosition.AsSeconds();
	}

	return Params;
}

FMovieSceneSequencePlaybackParams ULevelSequenceEditorBlueprintLibrary::GetPlaybackEndPosition(EMovieSceneTimeUnit TimeUnit)
{
	FMovieSceneSequencePlaybackParams Params;

	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		UMovieSceneSequence* Sequence = CurrentSequencer.Pin()->GetFocusedMovieSceneSequence();
		TRange<FFrameNumber> PlaybackRange = Sequence->GetMovieScene()->GetPlaybackRange();

		FFrameTime OneFrame = FFrameRate::TransformTime(FFrameTime(1), DisplayRate, TickResolution);
		FQualifiedFrameTime EndPosition(UE::MovieScene::DiscreteExclusiveUpper(PlaybackRange) - OneFrame, TickResolution);

		Params.Frame = TimeUnit == EMovieSceneTimeUnit::DisplayRate ? ConvertFrameTime(EndPosition.Time, TickResolution, DisplayRate) : EndPosition.Time;
		Params.Timecode = EndPosition.ToTimecode();
		Params.Time = EndPosition.AsSeconds();
	}

	return Params;
}

bool ULevelSequenceEditorBlueprintLibrary::IsPlaying()
{
	if (CurrentSequencer.IsValid())
	{
		return CurrentSequencer.Pin()->GetPlaybackStatus() == EMovieScenePlayerStatus::Playing;
	}
	return false;
}

TArray<UMovieSceneTrack*> ULevelSequenceEditorBlueprintLibrary::GetSelectedTracks()
{
	TArray<UMovieSceneTrack*> OutSelectedTracks;
	if (CurrentSequencer.IsValid())
	{
		CurrentSequencer.Pin()->GetSelectedTracks(OutSelectedTracks);
	}
	return OutSelectedTracks;
}

TArray<UMovieSceneSection*> ULevelSequenceEditorBlueprintLibrary::GetSelectedSections()
{
	TArray<UMovieSceneSection*> OutSelectedSections;
	if (CurrentSequencer.IsValid())
	{
		CurrentSequencer.Pin()->GetSelectedSections(OutSelectedSections);
	}
	return OutSelectedSections;
}

TArray<FSequencerChannelProxy> ULevelSequenceEditorBlueprintLibrary::GetSelectedChannels()
{
	TArray<FSequencerChannelProxy> OutSelectedChannels;
	if (CurrentSequencer.IsValid())
	{
		TArray<const IKeyArea*> SelectedKeyAreas;

		CurrentSequencer.Pin()->GetSelectedKeyAreas(SelectedKeyAreas);

		for (const IKeyArea* KeyArea : SelectedKeyAreas)
		{
			if (KeyArea)
			{
				FSequencerChannelProxy ChannelProxy(KeyArea->GetName(), KeyArea->GetOwningSection());
				OutSelectedChannels.Add(ChannelProxy);
			}
		}
	}
	return OutSelectedChannels;
}

TArray<FSequencerChannelProxy> ULevelSequenceEditorBlueprintLibrary::GetChannelsWithSelectedKeys()
{
	using namespace UE::Sequencer;

	TArray<FSequencerChannelProxy> OutSelectedChannels;
	TSet<FChannelModel*> ChannelModels;
	if (CurrentSequencer.IsValid())
	{
		const FKeySelection KeySelection = CurrentSequencer.Pin()->GetViewModel()->GetSelection()->KeySelection;

		for (FKeyHandle Key : KeySelection)
		{
			TSharedPtr<FChannelModel> Channel = KeySelection.GetModelForKey(Key);
			if (Channel)
			{
				ChannelModels.Add(Channel.Get());
			}
		}

		for (FChannelModel* Channel : ChannelModels)
		{
			if (Channel)
			{
				FSequencerChannelProxy ChannelProxy(Channel->GetChannelName(), Channel->GetSection());
				OutSelectedChannels.Add(ChannelProxy);
			}
		}
	}
	return OutSelectedChannels;
}

TArray<int32> ULevelSequenceEditorBlueprintLibrary::GetSelectedKeys(const FSequencerChannelProxy& ChannelProxy)
{
	TArray<int32> SelectedKeys;
	using namespace UE::Sequencer;

	if (CurrentSequencer.IsValid())
	{
		const FKeySelection KeySelection = CurrentSequencer.Pin()->GetViewModel()->GetSelection()->KeySelection;

		for (FKeyHandle Key : KeySelection)
		{
			if (TSharedPtr<FChannelModel> Channel = KeySelection.GetModelForKey(Key))
			{
				if (Channel->GetChannelName() == ChannelProxy.ChannelName)
				{
					int32 Index = Channel->GetChannel()->GetIndex(Key);
					if (Index != INDEX_NONE)
					{
						SelectedKeys.Add(Index);
					}
				}
			}
		}
	}
	return SelectedKeys;
}

TArray<UMovieSceneFolder*> ULevelSequenceEditorBlueprintLibrary::GetSelectedFolders()
{
	TArray<UMovieSceneFolder*> OutSelectedFolders;
	if (CurrentSequencer.IsValid())
	{
		CurrentSequencer.Pin()->GetSelectedFolders(OutSelectedFolders);
	}
	return OutSelectedFolders;
}

TArray<UMovieSceneFolder*> ULevelSequenceEditorBlueprintLibrary::GetDirectlySelectedFolders()
{
	TArray<UMovieSceneFolder*> OutSelectedFolders;
	if (const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin())
	{
		Sequencer->GetDirectlySelectedFolders(OutSelectedFolders);
	}
	return OutSelectedFolders;
}

TArray<FMovieSceneBindingProxy> ULevelSequenceEditorBlueprintLibrary::GetSelectedBindings()
{
	TArray<FMovieSceneBindingProxy> OutSelectedBindings;
	if (CurrentSequencer.IsValid())
	{
		UMovieSceneSequence* Sequence = CurrentSequencer.Pin()->GetFocusedMovieSceneSequence();
		if (!Sequence)
		{
			return OutSelectedBindings;
		}

		TArray<FGuid> OutSelectedGuids;
		CurrentSequencer.Pin()->GetSelectedObjects(OutSelectedGuids);

		for (const FGuid& SelectedGuid : OutSelectedGuids)
		{
			OutSelectedBindings.Add(FMovieSceneBindingProxy(SelectedGuid, Sequence));
		}
	}
	return OutSelectedBindings;
}

static bool IsSelectableInFocusedMovieScene(const UObject* Object, const UMovieScene* FocusedMovieScene)
{
	return IsValid(Object) && Object->GetTypedOuter<UMovieScene>() == FocusedMovieScene;
}

/** Reports a failure on the executing script frame. Does not unwind: callers must return immediately afterwards. */
static void RaiseSelectionScriptError(const FString& Message)
{
	if (FFrame::GetThreadLocalTopStackFrame())
	{
		UKismetSystemLibrary::RaiseScriptError(Message);
	}
	else
	{
		FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Error);
	}
}

/**
 * Whether ISequencer::SelectByChannels would find a node for Name on the section: Name is the metadata name of
 * one of the section's channels or the label of the outliner node that contains a channel group.
 */
static bool HasChannelNamed(ISequencer& Sequencer, const UMovieSceneSection* Section, FName Name)
{
	using namespace UE::Sequencer;

	FSectionModelStorageExtension* SectionModelStorage = Sequencer.GetViewModel()->GetRootModel()->CastDynamic<FSectionModelStorageExtension>();
	const TSharedPtr<FSectionModel> SectionModel = SectionModelStorage ? SectionModelStorage->FindModelForSection(Section) : nullptr;
	if (!SectionModel)
	{
		return false;
	}

	const TSharedPtr<FViewModel> TrackNode = SectionModel->GetParentSectionOwnerModel().AsModel();
	for (const TViewModelPtr<FChannelGroupOutlinerModel>& KeyAreaNode : TrackNode->GetDescendantsOfType<FChannelGroupOutlinerModel>())
	{
		const TViewModelPtr<IOutlinerExtension> Parent = KeyAreaNode->FindAncestorOfType<IOutlinerExtension>();
		if (Parent && FName(*Parent->GetLabel().ToString()) == Name)
		{
			return true;
		}

		for (const TSharedRef<IKeyArea>& KeyArea : KeyAreaNode->GetAllKeyAreas())
		{
			const FMovieSceneChannelMetaData* MetaData = KeyArea->GetChannel().GetMetaData();
			if (MetaData && MetaData->Name == Name)
			{
				return true;
			}
		}
	}
	return false;
}

/** The focused movie scene that selection entries must belong to; raises and returns null when there is none. */
static UMovieScene* GetSelectionMovieSceneOrRaise(const TSharedPtr<ISequencer>& Sequencer)
{
	if (!Sequencer.IsValid())
	{
		RaiseSelectionScriptError(TEXT("No level sequence is open in Sequencer"));
		return nullptr;
	}
	const UMovieSceneSequence* FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
	UMovieScene* FocusedMovieScene = FocusedSequence ? FocusedSequence->GetMovieScene() : nullptr;
	if (!FocusedMovieScene)
	{
		RaiseSelectionScriptError(TEXT("Sequencer has no focused movie scene"));
	}
	return FocusedMovieScene;
}

void ULevelSequenceEditorBlueprintLibrary::SelectTracks(const TArray<UMovieSceneTrack*>& Tracks)
{
	const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
	const UMovieScene* FocusedMovieScene = GetSelectionMovieSceneOrRaise(Sequencer);
	if (!FocusedMovieScene)
	{
		return;
	}

	for (UMovieSceneTrack* Track : Tracks)
	{
		if (!IsSelectableInFocusedMovieScene(Track, FocusedMovieScene))
		{
			RaiseSelectionScriptError(TEXT("All tracks must belong to the focused level sequence"));
			return;
		}
	}

	for (UMovieSceneTrack* Track : Tracks)
	{
		Sequencer->SelectTrack(Track);
	}
}

void ULevelSequenceEditorBlueprintLibrary::SelectSections(const TArray<UMovieSceneSection*>& Sections)
{
	const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
	const UMovieScene* FocusedMovieScene = GetSelectionMovieSceneOrRaise(Sequencer);
	if (!FocusedMovieScene)
	{
		return;
	}

	for (UMovieSceneSection* Section : Sections)
	{
		if (!IsSelectableInFocusedMovieScene(Section, FocusedMovieScene))
		{
			RaiseSelectionScriptError(TEXT("All sections must belong to the focused level sequence"));
			return;
		}
	}

	for (UMovieSceneSection* Section : Sections)
	{
		Sequencer->SelectSection(Section);
	}
}

void ULevelSequenceEditorBlueprintLibrary::SelectChannels(const TArray<FSequencerChannelProxy>& Channels)
{
	const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
	const UMovieScene* FocusedMovieScene = GetSelectionMovieSceneOrRaise(Sequencer);
	if (!FocusedMovieScene)
	{
		return;
	}

	for (const FSequencerChannelProxy& ChannelProxy : Channels)
	{
		if (!IsSelectableInFocusedMovieScene(ChannelProxy.Section, FocusedMovieScene))
		{
			RaiseSelectionScriptError(TEXT("All channels must belong to the focused level sequence"));
			return;
		}

		if (!HasChannelNamed(*Sequencer, ChannelProxy.Section, ChannelProxy.ChannelName))
		{
			RaiseSelectionScriptError(FString::Printf(TEXT("Channel '%s' does not exist on its section"), *ChannelProxy.ChannelName.ToString()));
			return;
		}
	}

	for (const FSequencerChannelProxy& ChannelProxy : Channels)
	{
		TArray<FName> ChannelNames;
		ChannelNames.Add(ChannelProxy.ChannelName);
		Sequencer->SelectByChannels(ChannelProxy.Section, ChannelNames, false, true);
	}
}

void ULevelSequenceEditorBlueprintLibrary::SelectKeys(const FSequencerChannelProxy& ChannelProxy, const TArray<int32>& Indices)
{
	using namespace UE::Sequencer;
	if (CurrentSequencer.IsValid())
	{
		if (UMovieSceneSection* Section = ChannelProxy.Section)
		{
			FSectionModelStorageExtension* SectionModelStorage = CurrentSequencer.Pin()->GetViewModel()->GetRootModel()->CastDynamic<FSectionModelStorageExtension>();
			check(SectionModelStorage);

			TSharedPtr<FSectionModel> SectionHandle = SectionModelStorage->FindModelForSection(Section);
			if (SectionHandle)
			{
				TParentFirstChildIterator<FChannelGroupModel> KeyAreaNodes = SectionHandle->GetParentSectionOwnerModel().AsModel()->GetDescendantsOfType<FChannelGroupModel>();
				for (const TViewModelPtr<FChannelGroupModel>& KeyAreaNode : KeyAreaNodes)
				{
					if (KeyAreaNode->GetChannelName() == ChannelProxy.ChannelName)
					{
						if (TSharedPtr<FChannelModel> ChannelModel = KeyAreaNode->GetChannel(Section))
						{
							FMovieSceneChannel* MovieSceneChannel = ChannelModel->GetChannel();
							FKeySelection& KeySelection = CurrentSequencer.Pin()->GetViewModel()->GetSelection()->KeySelection;
							for (int32 Index : Indices)
							{
								if (Index >= 0 && Index < MovieSceneChannel->GetNumKeys())
								{
									FKeyHandle KeyHandle = MovieSceneChannel->GetHandle(Index);
									KeySelection.Select(ChannelModel, KeyHandle);
								}
							}
							break;
						}
					}
				}
			}
		}
	}
}

void ULevelSequenceEditorBlueprintLibrary::SelectFolders(const TArray<UMovieSceneFolder*>& Folders)
{
	const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
	const UMovieScene* FocusedMovieScene = GetSelectionMovieSceneOrRaise(Sequencer);
	if (!FocusedMovieScene)
	{
		return;
	}

	for (UMovieSceneFolder* Folder : Folders)
	{
		if (!IsSelectableInFocusedMovieScene(Folder, FocusedMovieScene))
		{
			RaiseSelectionScriptError(TEXT("All folders must belong to the focused level sequence"));
			return;
		}
	}

	for (UMovieSceneFolder* Folder : Folders)
	{
		Sequencer->SelectFolder(Folder);
	}
}

void ULevelSequenceEditorBlueprintLibrary::SelectBindings(const TArray<FMovieSceneBindingProxy>& ObjectBindings)
{
	const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
	const UMovieScene* FocusedMovieScene = GetSelectionMovieSceneOrRaise(Sequencer);
	if (!FocusedMovieScene)
	{
		return;
	}
	const UMovieSceneSequence* FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();

	for (const FMovieSceneBindingProxy& ObjectBinding : ObjectBindings)
	{
		if (ObjectBinding.Sequence.Get() != FocusedSequence || !ObjectBinding.BindingID.IsValid()
			|| !FocusedMovieScene->FindBinding(ObjectBinding.BindingID))
		{
			RaiseSelectionScriptError(TEXT("All bindings must belong to the focused level sequence"));
			return;
		}
	}

	for (const FMovieSceneBindingProxy& ObjectBinding : ObjectBindings)
	{
		Sequencer->SelectObject(ObjectBinding.BindingID);
	}
}

void ULevelSequenceEditorBlueprintLibrary::DeselectBindings(const TArray<FMovieSceneBindingProxy>& ObjectBindings)
{
	if (CurrentSequencer.IsValid())
	{
		for (const FMovieSceneBindingProxy& ObjectBinding : ObjectBindings)
		{
			CurrentSequencer.Pin()->DeselectObject(ObjectBinding.BindingID);
		}
	}
}

static TSharedPtr<UE::Sequencer::FSequencerSelection> GetViewModelSelection()
{
	using namespace UE::Sequencer;

	const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return nullptr;
	}

	const TSharedPtr<FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
	if (!ViewModel.IsValid())
	{
		return nullptr;
	}

	return ViewModel->GetSelection();
}

TArray<int32> ULevelSequenceEditorBlueprintLibrary::GetSelectedMarkedFrames()
{
	const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = GetViewModelSelection();
	return Selection.IsValid() ? Selection->MarkedFrames.GetSelected().Array() : TArray<int32>{};
}

void ULevelSequenceEditorBlueprintLibrary::SelectMarkedFrames(const TArray<int32>& MarkedFrameIndices)
{
	const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	const UMovieSceneSequence* const FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
	if (!FocusedSequence)
	{
		return;
	}

	const UMovieScene* const MovieScene = FocusedSequence->GetMovieScene();
	if (!MovieScene)
	{
		return;
	}

	const TSharedPtr<UE::Sequencer::FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
	if (!ViewModel.IsValid())
	{
		return;
	}

	const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = ViewModel->GetSelection();
	if (!Selection.IsValid())
	{
		return;
	}

	// Only indices of marked frames that exist on the focused movie scene may
	// enter the selection set, mirroring the per-index validation SelectKeys
	// does above.
	const int32 NumMarkedFrames = MovieScene->GetMarkedFrames().Num();
	for (const int32 MarkedFrameIndex : MarkedFrameIndices)
	{
		if (MarkedFrameIndex >= 0 && MarkedFrameIndex < NumMarkedFrames)
		{
			Selection->MarkedFrames.Select(MarkedFrameIndex);
		}
	}
}

void ULevelSequenceEditorBlueprintLibrary::DeselectMarkedFrames(const TArray<int32>& MarkedFrameIndices)
{
	const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = GetViewModelSelection();
	if (!Selection.IsValid())
	{
		return;
	}

	for (const int32 MarkedFrameIndex : MarkedFrameIndices)
	{
		Selection->MarkedFrames.Deselect(MarkedFrameIndex);
	}
}

void ULevelSequenceEditorBlueprintLibrary::EmptySelection()
{
	if (CurrentSequencer.IsValid())
	{
		CurrentSequencer.Pin()->EmptySelection();
	}
}

void ULevelSequenceEditorBlueprintLibrary::EmptyMarkedFrameSelection()
{
	const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = GetViewModelSelection();
	if (!Selection.IsValid())
	{
		return;
	}

	Selection->MarkedFrames.Empty();
}

void ULevelSequenceEditorBlueprintLibrary::EmptyKeySelection()
{
	const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = GetViewModelSelection();
	if (!Selection.IsValid())
	{
		return;
	}

	Selection->KeySelection.Empty();
}

void ULevelSequenceEditorBlueprintLibrary::SetSelectionRangeStart(int32 NewFrame)
{
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		CurrentSequencer.Pin()->SetSelectionRangeStart(ConvertFrameTime(NewFrame, DisplayRate, TickResolution));
	}
}

void ULevelSequenceEditorBlueprintLibrary::SetSelectionRangeEnd(int32 NewFrame)
{
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		CurrentSequencer.Pin()->SetSelectionRangeEnd(ConvertFrameTime(NewFrame, DisplayRate, TickResolution));
	}
}

int32 ULevelSequenceEditorBlueprintLibrary::GetSelectionRangeStart()
{
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		return ConvertFrameTime(CurrentSequencer.Pin()->GetSelectionRange().GetLowerBoundValue(), TickResolution, DisplayRate).FloorToFrame().Value;
	}

	return 0;
}

int32 ULevelSequenceEditorBlueprintLibrary::GetSelectionRangeEnd()
{
	if (CurrentSequencer.IsValid())
	{
		FFrameRate DisplayRate = CurrentSequencer.Pin()->GetFocusedDisplayRate();
		FFrameRate TickResolution = CurrentSequencer.Pin()->GetFocusedTickResolution();

		return ConvertFrameTime(CurrentSequencer.Pin()->GetSelectionRange().GetUpperBoundValue(), TickResolution, DisplayRate).FloorToFrame().Value;
	}

	return 0;
}

/** GetSelectionMovieSceneOrRaise that also raises when the focused sequence is not visible to scripting. */
static UMovieScene* GetVisibleSelectionMovieSceneOrRaise(const TSharedPtr<ISequencer>& Sequencer)
{
	UMovieScene* MovieScene = GetSelectionMovieSceneOrRaise(Sequencer);
	FString AccessError;
	if (MovieScene && !UE::SequencerScripting::IsObjectAccessibleForScripting(MovieScene, /* bRequireWritable */ false, AccessError))
	{
		RaiseSelectionScriptError(AccessError);
		return nullptr;
	}
	return MovieScene;
}

bool ULevelSequenceEditorBlueprintLibrary::HasSelectionRange()
{
	const UMovieScene* MovieScene = GetVisibleSelectionMovieSceneOrRaise(CurrentSequencer.Pin());
	return MovieScene && !MovieScene->GetSelectionRange().IsEmpty();
}

void ULevelSequenceEditorBlueprintLibrary::ClearSelectionRange()
{
	// Read access only, as for the selection range setters and Sequencer's Clear Selection Range: the selection range is
	// editor view state that Sequencer lets users change on read-only and locked sequences.
	UMovieScene* MovieScene = GetVisibleSelectionMovieSceneOrRaise(CurrentSequencer.Pin());
	if (!MovieScene || MovieScene->GetSelectionRange().IsEmpty())
	{
		return;
	}

	// Its own undo step, like the selection range start and end setters, which go through Sequencer's transaction.
	const FScopedTransaction Transaction(NSLOCTEXT("LevelSequenceEditorBlueprintLibrary", "ClearSelectionRange", "Clear Selection Range"));
	MovieScene->Modify();
	MovieScene->SetSelectionRange(TRange<FFrameNumber>::Empty());
}

void ULevelSequenceEditorBlueprintLibrary::SetSequencer(TSharedRef<ISequencer> InSequencer)
{
	CurrentSequencer = TWeakPtr<ISequencer>(InSequencer);
}

TSharedPtr<ISequencer> ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer()
{
	return CurrentSequencer.Pin();
}

void ULevelSequenceEditorBlueprintLibrary::RefreshCurrentLevelSequence()
{
	if (CurrentSequencer.IsValid())
	{
		CurrentSequencer.Pin()->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::Unknown);
	}
}

void ULevelSequenceEditorBlueprintLibrary::ForceUpdate()
{
	if (CurrentSequencer.IsValid())
	{
		CurrentSequencer.Pin()->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
	}
}

void ULevelSequenceEditorBlueprintLibrary::RestorePreAnimatedState()
{
	// RestorePreAnimatedState is inherited from IMovieScenePlayer (ISequencer's
	// base) and restores all captured state globally, regardless of section
	// completion mode.
	if (CurrentSequencer.IsValid())
	{
		CurrentSequencer.Pin()->RestorePreAnimatedState();
	}
}

TArray<UObject*> ULevelSequenceEditorBlueprintLibrary::GetBoundObjects(FMovieSceneObjectBindingID ObjectBinding)
{
	TArray<UObject*> BoundObjects;
	if (CurrentSequencer.IsValid())
	{
		for (TWeakObjectPtr<> WeakObject : ObjectBinding.ResolveBoundObjects(CurrentSequencer.Pin()->GetFocusedTemplateID(), *CurrentSequencer.Pin()))
		{
			if (WeakObject.IsValid())
			{
				BoundObjects.Add(WeakObject.Get());
			}
		}

	}
	return BoundObjects;
}


bool ULevelSequenceEditorBlueprintLibrary::IsLevelSequenceLocked()
{
	if (CurrentSequencer.IsValid())
	{
		TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
		UMovieSceneSequence* FocusedMovieSceneSequence = Sequencer->GetFocusedMovieSceneSequence();
		if (FocusedMovieSceneSequence) 
		{
			if (FocusedMovieSceneSequence->GetMovieScene()->IsReadOnly()) 
			{
				return true;
			}
			else
			{
				TArray<UMovieScene*> DescendantMovieScenes;
				MovieSceneHelpers::GetDescendantMovieScenes(Sequencer->GetFocusedMovieSceneSequence(), DescendantMovieScenes);

				for (UMovieScene* DescendantMovieScene : DescendantMovieScenes)
				{
					if (DescendantMovieScene && DescendantMovieScene->IsReadOnly())
					{
						return true;
					}
				}
			}
		}
	}
	return false;
}

void ULevelSequenceEditorBlueprintLibrary::SetLockLevelSequence(bool bLock)
{
	if (CurrentSequencer.IsValid())
	{
		TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();

		if (Sequencer->GetFocusedMovieSceneSequence())
		{
			UMovieScene* MovieScene = Sequencer->GetFocusedMovieSceneSequence()->GetMovieScene();

			if (bLock != MovieScene->IsReadOnly()) 
			{
				MovieScene->Modify();
				MovieScene->SetReadOnly(bLock);
			}

			TArray<UMovieScene*> DescendantMovieScenes;
			MovieSceneHelpers::GetDescendantMovieScenes(Sequencer->GetFocusedMovieSceneSequence(), DescendantMovieScenes);

			for (UMovieScene* DescendantMovieScene : DescendantMovieScenes)
			{
				if (DescendantMovieScene && bLock != DescendantMovieScene->IsReadOnly())
				{
					DescendantMovieScene->Modify();
					DescendantMovieScene->SetReadOnly(bLock);
				}
			}

			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::Unknown);
		}
	}
}

bool ULevelSequenceEditorBlueprintLibrary::IsTrackFilterEnabled(const FText& TrackFilterName)
{
	return IsTrackFilterActive(TrackFilterName);
}

bool ULevelSequenceEditorBlueprintLibrary::IsTrackFilterActive(const FText& TrackFilterName)
{
	if (const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin())
	{
		return Sequencer->GetFilterInterface()->IsFilterActiveByDisplayName(TrackFilterName.ToString());
	}
	return false;
}

void ULevelSequenceEditorBlueprintLibrary::SetTrackFilterEnabled(const FText& TrackFilterName, bool bEnabled)
{
	return SetTrackFilterActive(TrackFilterName, bEnabled);
}

void ULevelSequenceEditorBlueprintLibrary::SetTrackFilterActive(const FText& TrackFilterName, bool bActive)
{
	const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
	if (!Sequencer)
	{
		RaiseSelectionScriptError(TEXT("No level sequence is open in Sequencer"));
		return;
	}
	const TSharedRef<ISequencerTrackFilters> Filters = Sequencer->GetFilterInterface();
	const FString FilterName = TrackFilterName.ToString();
	// Filter bars match display names without regard to case.
	auto MatchesFilterName = [&FilterName](const FText& DisplayName)
	{
		return DisplayName.ToString().Equals(FilterName, ESearchCase::IgnoreCase);
	};
	if (!Filters->GetFilterDisplayNames().ContainsByPredicate(MatchesFilterName)
		&& !Filters->GetCustomTextFilterNames().ContainsByPredicate(MatchesFilterName))
	{
		RaiseSelectionScriptError(FString::Printf(TEXT("No track filter is named '%s'"), *FilterName));
		return;
	}
	Filters->SetFilterActiveByDisplayName(FilterName, bActive);
}

TArray<FText> ULevelSequenceEditorBlueprintLibrary::GetTrackFilterNames()
{
	if (const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin())
	{
		return Sequencer->GetFilterInterface()->GetFilterDisplayNames();
	}
	return {};
}

FString ULevelSequenceEditorBlueprintLibrary::GetTrackFilterText()
{
	const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		RaiseSelectionScriptError(TEXT("No level sequence is open in Sequencer"));
		return FString();
	}

	return Sequencer->GetFilterInterface()->GetTextFilterString();
}

void ULevelSequenceEditorBlueprintLibrary::SetTrackFilterText(const FString& FilterText)
{
	const TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
	if (!Sequencer.IsValid())
	{
		RaiseSelectionScriptError(TEXT("No level sequence is open in Sequencer"));
		return;
	}

	Sequencer->GetFilterInterface()->SetTextFilterString(FilterText);
}

bool ULevelSequenceEditorBlueprintLibrary::HasCustomColorForChannel(UClass* Class, const FString& Identifier)
{
	const UCurveEditorSettings* Settings = GetDefault<UCurveEditorSettings>();
	if (Settings)
	{
		TOptional<FLinearColor> OptColor = Settings->GetCustomColor(Class, Identifier);
		return OptColor.IsSet();
	}
	return false;
}

FLinearColor ULevelSequenceEditorBlueprintLibrary::GetCustomColorForChannel(UClass* Class, const FString& Identifier)
{
	FLinearColor Color(FColor::White);
	const UCurveEditorSettings* Settings = GetDefault<UCurveEditorSettings>();
	if (Settings)
	{
		TOptional<FLinearColor> OptColor = Settings->GetCustomColor(Class, Identifier);
		if (OptColor.IsSet())
		{
			return OptColor.GetValue();
		}
	}
	return Color;
}

void ULevelSequenceEditorBlueprintLibrary::SetCustomColorForChannel(UClass* Class, const FString& Identifier, const FLinearColor& NewColor)
{
	UCurveEditorSettings* Settings = GetMutableDefault<UCurveEditorSettings>();
	if (Settings)
	{
		Settings->SetCustomColor(Class, Identifier, NewColor);
	}
}

void ULevelSequenceEditorBlueprintLibrary::SetCustomColorForChannels(UClass* Class, const TArray<FString>& Identifiers, const TArray<FLinearColor>& NewColors)
{
	if (Identifiers.Num() != NewColors.Num())
	{
		return;
	}
	UCurveEditorSettings* Settings = GetMutableDefault<UCurveEditorSettings>();
	if (Settings)
	{
		for (int32 Index = 0; Index < Identifiers.Num(); ++Index)
		{
			const FString& Identifier = Identifiers[Index];
			const FLinearColor& NewColor = NewColors[Index];
			Settings->SetCustomColor(Class, Identifier, NewColor);
		}
	}
}

void ULevelSequenceEditorBlueprintLibrary::DeleteColorForChannels(UClass* Class, const FString& Identifier)
{
	UCurveEditorSettings* Settings = GetMutableDefault<UCurveEditorSettings>();
	if (Settings)
	{
		Settings->DeleteCustomColor(Class, Identifier);
	}
}

void ULevelSequenceEditorBlueprintLibrary::SetRandomColorForChannels(UClass* Class, const TArray<FString>& Identifiers)
{
	UCurveEditorSettings* Settings = GetMutableDefault<UCurveEditorSettings>();
	if (Settings)
	{
		for (int32 Index = 0; Index < Identifiers.Num(); ++Index)
		{
			const FString& Identifier = Identifiers[Index];
			FLinearColor NewColor = UCurveEditorSettings::GetNextRandomColor();
			Settings->SetCustomColor(Class, Identifier, NewColor);
		}
	}
}

bool ULevelSequenceEditorBlueprintLibrary::IsCameraCutLockedToViewport()
{
	if (CurrentSequencer.IsValid())
	{
		TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
		return Sequencer->IsPerspectiveViewportCameraCutEnabled();
	}

	return false;
}

void ULevelSequenceEditorBlueprintLibrary::SetLockCameraCutToViewport(bool bLock)
{
	if (CurrentSequencer.IsValid())
	{
		TSharedPtr<ISequencer> Sequencer = CurrentSequencer.Pin();
		Sequencer->SetPerspectiveViewportCameraCutEnabled(bLock);
		Sequencer->ForceEvaluate();
	}
}


