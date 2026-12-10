// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "GeometryCacheLevelSequenceBaker.h"

#include "Components/SkeletalMeshComponent.h"
#include "AssetToolsModule.h"
#include "EditorDirectories.h"
#include "GeometryCache.h"
#include "GeometryCacheConstantTopologyWriter.h"
#include "GeometryCacheLevelSequenceBakerModule.h"
#include "GeometryCacheTrack.h"
#include "GeometryCacheTrackStreamable.h"
#include "MovieScene.h"
#include "MovieSceneSequencePlayer.h"
#include "MovieSceneTransformTypes.h"
#include "Evaluation/MovieSceneSequenceTransform.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/PlatformMemory.h"
#include "SequencerTimeDomainOverride.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dialogs/DlgPickAssetPath.h"
#include "Framework/Notifications/NotificationManager.h"
#include "MVVM/ViewModelPtr.h"
#include "MVVM/Extensions/IObjectBindingExtension.h"
#include "MVVM/Extensions/IOutlinerExtension.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Engine/SkinnedAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Interfaces/IMainFrameModule.h"
#include "PropertyEditorModule.h"
#include "Modules/ModuleManager.h"
#include "Framework/Application/SlateApplication.h"
#include "IDetailsView.h"
#include "SequencerSettings.h"
#include "StaticMeshAttributes.h"
#include "Animation/MeshDeformerGeometryReadback.h"
#include "Async/ParallelFor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"


#define LOCTEXT_NAMESPACE "GeometryCacheLevelSequenceBaker"

const int32 FGeometryCacheLevelSequenceBaker::LODIndexToBake = 0;
const float FGeometryCacheLevelSequenceBaker::TotalAmountOfWork = 1.0f;
const float FGeometryCacheLevelSequenceBaker::AmountOfWorkGatherStage = TotalAmountOfWork / 2.0f;
const float FGeometryCacheLevelSequenceBaker::AmountOfWorkBakeStage = TotalAmountOfWork - AmountOfWorkGatherStage;

class SLevelSequenceGeometryCacheBakerOptionWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLevelSequenceGeometryCacheBakerOptionWindow) {}
		SLATE_ARGUMENT( TSharedPtr<SWindow>, WidgetWindow )
		SLATE_ARGUMENT( ULevelSequenceGeometryCacheBakerOption*, Option)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		WidgetWindow = InArgs._WidgetWindow;
		Option = InArgs._Option;


		FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
		FDetailsViewArgs DetailsViewArgs;
		DetailsViewArgs.bAllowSearch = false;
		DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		DetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
		DetailsView->SetObject(Option);
		
		this->ChildSlot
		[
			SNew(SVerticalBox)
			+SVerticalBox::Slot()
			.FillHeight(1.0f)
			[
				DetailsView.ToSharedRef()	
			]
			+SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+SHorizontalBox::Slot()
				[
					SAssignNew(BakeButton, SButton)
					.HAlign(HAlign_Center)
					.Text(LOCTEXT("LevelSequenceGeometryCacheBakerOptionsWindow_Bake", "Bake"))
					.OnClicked(this, &SLevelSequenceGeometryCacheBakerOptionWindow::OnBake)
				]
				+SHorizontalBox::Slot()
				[
					SAssignNew(CancelButton, SButton)
					.HAlign(HAlign_Center)
					.Text(LOCTEXT("LevelSequenceGeometryCacheBakerOptionsWindow_Cancel", "Cancel"))
					.OnClicked(this, &SLevelSequenceGeometryCacheBakerOptionWindow::OnCancel)
				]
			]
		];
	}

	bool SupportsKeyboardFocus() const override { return true; }
	
	FReply OnBake()
	{
		Option->bShouldBake = true;
		if ( WidgetWindow.IsValid() )
		{
			WidgetWindow.Pin()->RequestDestroyWindow();
		}
		return FReply::Handled();
	}

	FReply OnCancel()
	{
		if ( WidgetWindow.IsValid() )
		{
			WidgetWindow.Pin()->RequestDestroyWindow();
		}
		return FReply::Handled();
	}

	FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
	{
		if( InKeyEvent.GetKey() == EKeys::Escape )
		{
			return OnCancel();
		}

		return FReply::Unhandled();
	}

	TWeakPtr<SWindow> WidgetWindow;
	TObjectPtr<ULevelSequenceGeometryCacheBakerOption> Option;
	TSharedPtr<IDetailsView> DetailsView;
	TSharedPtr<SButton> BakeButton;
	TSharedPtr<SButton> CancelButton;
};



void FGeometryCacheLevelSequenceBaker::Bake(TSharedRef<ISequencer> InSequencer)
{
	if (IsBaking())
	{
		ShowErrorToast(LOCTEXT("FailToBakeGeometryCache_AlreadyBaking", "Another Geometry Cache bake is already in progress"));
		return;
	}

	TArray<FGuid> Bindings = GetBindingsToBake(InSequencer);
	if (Bindings.Num() == 0 )
	{
		return;
	}

	FString PackageName;
	FString AssetName;

	if (!GetGeometryCacheAssetPathFromUser(PackageName, AssetName))
	{
		return;
	}

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("LevelSequenceGeometryCacheBakerOptionTitle", "Bake Geometry Cache Options"))
		.SizingRule(ESizingRule::Autosized);

	ULevelSequenceGeometryCacheBakerOption* Option = NewObject<ULevelSequenceGeometryCacheBakerOption>();
	
	TSharedPtr<SLevelSequenceGeometryCacheBakerOptionWindow> OptionWindow;
	Window->SetContent
	(
		SAssignNew(OptionWindow, SLevelSequenceGeometryCacheBakerOptionWindow)
		.WidgetWindow(Window)
		.Option(Option)
	);
	
	GEditor->EditorAddModalWindow(Window);

	if (Option->bShouldBake == false)
	{
		return;
	}

	FString Error;
	if (!StartBake(InSequencer, Bindings, PackageName, Option->NumSamplesPerFrame, nullptr, nullptr, Error))
	{
		UE_LOGF(LogGeometryCacheLevelSequenceBaker, Error, "Bake to Geometry Cache failed: %ls", *Error);
		ShowErrorToast(FText::FromString(Error));
	}
}

void FGeometryCacheLevelSequenceBaker::ShowErrorToast(const FText& Message)
{
	FNotificationInfo ErrorToast(LOCTEXT("FailToBakeGeometryCache_Title", "Bake to Geometry Cache failed"));
	ErrorToast.ExpireDuration = 10.0f;
	ErrorToast.bFireAndForget = true;
	ErrorToast.Image = FCoreStyle::Get().GetBrush(TEXT("MessageLog.Error"));
	ErrorToast.SubText = Message;
	FSlateNotificationManager::Get().AddNotification(ErrorToast);
}

bool FGeometryCacheLevelSequenceBaker::IsAssetPathFree(const FString& PackageName, FString& OutError)
{
	// Writing over an existing object would reconstruct it in place, or fail fatally if its class differs
	const UPackage* Package = FindPackage(nullptr, *PackageName);
	const UObject* Existing = Package ? FindObject<UObject>(nullptr, *(PackageName + TEXT(".") + FPackageName::GetLongPackageAssetName(PackageName))) : nullptr;
	if (IsValid(Existing) || FPackageName::DoesPackageExist(PackageName))
	{
		OutError = FString::Printf(TEXT("an asset already exists at '%s'"), *PackageName);
		return false;
	}
	if (Package)
	{
		OutError = (!IsValid(Package) || Existing)
			? FString::Printf(TEXT("the asset deleted from '%s' is still in memory until garbage collection runs; use another path"), *PackageName)
			: FString::Printf(TEXT("a package is already loaded at '%s'"), *PackageName);
		return false;
	}
	return true;
}

bool FGeometryCacheLevelSequenceBaker::StartBake(
	TSharedRef<ISequencer> InSequencer,
	const TArray<FGuid>& Bindings,
	const FString& PackageName,
	int32 NumSamplesPerFrame,
	FOnBakeComplete&& OnComplete,
	TFunction<bool()>&& ShouldCancel,
	FString& OutError)
{
	if (IsBaking())
	{
		OutError = TEXT("another Geometry Cache bake is already in progress");
		return false;
	}

	if (NumSamplesPerFrame < 1 || NumSamplesPerFrame > MaxSamplesPerFrame)
	{
		OutError = FString::Printf(TEXT("NumSamplesPerFrame must be between 1 and %d"), MaxSamplesPerFrame);
		return false;
	}

	if (Bindings.Num() == 0)
	{
		OutError = TEXT("there are no bindings to bake");
		return false;
	}

	if (!FPackageName::IsValidLongPackageName(PackageName))
	{
		OutError = FString::Printf(TEXT("'%s' is not a valid package name; it must be a long package name under a mounted content root, such as /Game/GeometryCaches/MyCache"), *PackageName);
		return false;
	}

	if (!IsAssetPathFree(PackageName, OutError))
	{
		return false;
	}

	TSharedPtr<ISequencer> Sequencer = InSequencer;
	UMovieSceneSequence* MovieSceneSequence = Sequencer->GetFocusedMovieSceneSequence();
	UMovieScene* MovieScene = MovieSceneSequence ? MovieSceneSequence->GetMovieScene() : nullptr;
	if (!MovieScene)
	{
		OutError = TEXT("Sequencer has no focused sequence");
		return false;
	}

	const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
	const FFrameRate Resolution = MovieScene->GetTickResolution();
	const FFrameRate DisplayRate = MovieScene->GetDisplayRate();

	const FFrameTime Interval = FFrameRate::TransformTime(1, DisplayRate, Resolution);
	FFrameTime StartFrame = UE::MovieScene::DiscreteInclusiveLower(PlaybackRange);
	FFrameTime EndFrame = UE::MovieScene::DiscreteExclusiveUpper(PlaybackRange);

	int32 NumFrames = FMath::FloorToInt32((EndFrame.AsDecimal() - StartFrame.AsDecimal()) / Interval.AsDecimal());
	// Also capture the last frame since geometry cache use the last frame's time to compute total duration
	const int64 TotalSamples = int64(NumFrames) * NumSamplesPerFrame + 1;
	if (TotalSamples > MAX_int32)
	{
		OutError = TEXT("the playback range is too long to bake at this many samples per frame");
		return false;
	}

	const UObject* PlaybackContext = Sequencer->GetPlaybackContext();
	UWorld* PlaybackWorld = PlaybackContext ? PlaybackContext->GetWorld() : nullptr;
	if (!PlaybackWorld)
	{
		OutError = TEXT("Sequencer has no playback world to bake from");
		return false;
	}

	// Each world tick must move the focused playhead exactly one sample. A tick advances root time, so a focused
	// subsequence scaled in its parent needs the tick's delta time scaled to match.
	const FFrameRate RootResolution = Sequencer->GetRootTickResolution();
	const FMovieSceneSequenceTransform RootToLocal = Sequencer->GetFocusedMovieSceneSequenceTransformUnwarped();
	UE::MovieScene::FTransformTimeParams IgnoreClamps;
	IgnoreClamps.IgnoreClamps();
	const FFrameTime RootProbeStart = Sequencer->GetGlobalTime().Time;
	const FFrameTime RootProbeEnd = RootProbeStart + RootResolution.AsFrameTime(0.1);
	const double LocalSecondsPerRootSecond = 10.0
		* (RootToLocal.TransformTime(RootProbeEnd, IgnoreClamps) - RootToLocal.TransformTime(RootProbeStart, IgnoreClamps)).AsDecimal()
		/ Resolution.AsDecimal();
	if (!(LocalSecondsPerRootSecond > 0.0))
	{
		OutError = TEXT("the focused sequence does not play forwards in its parent sequence");
		return false;
	}

	// Setup bake task
	FGeometryCacheLevelSequenceBaker& Baker = Get();
	TUniquePtr<FBakeTask> BakeTask = MakeUnique<FBakeTask>();
	BakeTask->BakeId = ++Baker.LastBakeId;
	BakeTask->PackageName = PackageName;
	BakeTask->AssetName = FPackageName::GetLongPackageAssetName(PackageName);
	BakeTask->OnComplete = MoveTemp(OnComplete);
	BakeTask->ShouldCancel = MoveTemp(ShouldCancel);

	BakeTask->Sequencer = Sequencer;
	BakeTask->FocusedSequence = MovieSceneSequence;
	BakeTask->FocusedTemplateID = Sequencer->GetFocusedTemplateID();
	BakeTask->PlaybackWorld = PlaybackWorld;
	BakeTask->SampleIntervalTicks = Interval.AsDecimal() / NumSamplesPerFrame;
	// The slack covers float drift in the fixed delta time and the end of the root range stopping a root tick early
	const double FocusedTicksPerRootTick = LocalSecondsPerRootSecond * Resolution.AsDecimal() / RootResolution.AsDecimal();
	const double RoundingSlackTicks = 0.05 * BakeTask->SampleIntervalTicks + 2.0 * FocusedTicksPerRootTick;
	BakeTask->SampleWindowAheadTicks = RoundingSlackTicks;
	BakeTask->SampleWindowBehindTicks = RoundingSlackTicks;
	// A frame-locked root floors the playhead to one of its own display frames, which only ever moves it back
	const UMovieScene* RootMovieScene = Sequencer->GetRootMovieSceneSequence()->GetMovieScene();
	if (RootMovieScene->GetEvaluationType() == EMovieSceneEvaluationType::FrameLocked)
	{
		BakeTask->SampleWindowBehindTicks += RootMovieScene->GetDisplayRate().AsInterval() * LocalSecondsPerRootSecond * Resolution.AsDecimal();
	}
	BakeTask->Bindings = Bindings;
	BakeTask->StartFrame = StartFrame;
	BakeTask->EndFrame = EndFrame;

	BakeTask->NumSamples = static_cast<uint32>(TotalSamples);
	BakeTask->CurrentSampleIndex = 0;
	BakeTask->SamplesPerSecond = static_cast<float>(NumSamplesPerFrame * DisplayRate.AsDecimal());

	// The slow task dialog is created on the first Tick: slow tasks must be destroyed in the reverse order of creation,
	// and the caller's frame may hold one that ends long before this bake does.
	const double DeltaTime = BakeTask->SampleIntervalTicks / Resolution.AsDecimal() / LocalSecondsPerRootSecond;
	BakeTask->FixedDeltaTimeScope = MakeUnique<FEngineFixedDeltaTimeScope>(DeltaTime);
	BakeTask->SequencerStateScope = MakeUnique<FSequencerSettingScope>(Sequencer);
	BakeTask->ConsoleVariableOverrideScope = MakeUnique<FConsoleVariableOverrideScope>();
	BakeTask->WorldTickEndDelegateScope = MakeUnique<FWorldTickEndDelegateScope>();

	{
		// Readback callbacks read CurrentBakeTask under this lock on worker threads
		FScopeLock BakeTaskLifeTimeLock(&Baker.CurrentBakeTaskLifeTimeCriticalSection);
		Baker.CurrentBakeTask = MoveTemp(BakeTask);
	}
	return true;
}

bool FGeometryCacheLevelSequenceBaker::IsBaking()
{
	return Get().CurrentBakeTask.IsValid();
}

void FGeometryCacheLevelSequenceBaker::CancelBake(const FString& Reason)
{
	FGeometryCacheLevelSequenceBaker& Baker = Get();
	if (Baker.CurrentBakeTask)
	{
		if (TSharedPtr<ISequencer> Sequencer = Baker.CurrentBakeTask->Sequencer.Pin())
		{
			Sequencer->Pause();
		}
		Baker.EndTask(nullptr, Reason, true);
	}
}

bool FGeometryCacheLevelSequenceBaker::RequestCancel()
{
	FGeometryCacheLevelSequenceBaker& Baker = Get();
	if (!Baker.CurrentBakeTask)
	{
		return false;
	}
	Baker.CurrentBakeTask->bCancelRequested = true;
	return true;
}

TArray<FGuid> FGeometryCacheLevelSequenceBaker::GetBindingsToBake(TSharedRef<ISequencer> InSequencer)
{
	TSharedPtr<ISequencer> Sequencer = InSequencer;
	UMovieSceneSequence* MovieSceneSequence = Sequencer->GetFocusedMovieSceneSequence();
	UMovieScene* MovieScene = MovieSceneSequence->GetMovieScene();
	
	using namespace UE::Sequencer;

	// Bake only selected bindings if there are any, otherwise bake every binding
	TArray<FGuid> SelectedBindings;
	TSharedPtr<FSequencerEditorViewModel> EditorViewModel = Sequencer->GetViewModel();
	for (FViewModelPtr Node : EditorViewModel->GetSelection()->Outliner)
	{
		if (TViewModelPtr<IObjectBindingExtension> ObjectBindingNode = Node.ImplicitCast())
		{
			SelectedBindings.Add(ObjectBindingNode->GetObjectGuid());
		}
	}

	TArray<FGuid> CandidateBindings;
	for (const FMovieSceneBinding& MovieSceneBinding : ((const UMovieScene*)MovieScene)->GetBindings())
	{
		// If there are specific bindings to export, export those only
		if (SelectedBindings.Num() != 0 && !SelectedBindings.Contains(MovieSceneBinding.GetObjectGuid()))
		{
			continue;
		}

		CandidateBindings.Add(MovieSceneBinding.GetObjectGuid());
	}

	return RemoveChildBindings(MovieScene, CandidateBindings);
}

TArray<FGuid> FGeometryCacheLevelSequenceBaker::RemoveChildBindings(UMovieScene* MovieScene, const TArray<FGuid>& CandidateBindings)
{
	// Skip a child binding if its parent binding is already getting baked
	TArray<FMovieScenePossessable*> Possessables;
	TArray<FMovieSceneSpawnable*> Spawnables;
	for (FGuid Binding : CandidateBindings)
	{
		if (FMovieScenePossessable* Possessable = MovieScene->FindPossessable(Binding))
		{
			Possessables.Add(Possessable);
		}
		else if (FMovieSceneSpawnable* Spawnable = MovieScene->FindSpawnable(Binding))
		{
			Spawnables.Add(Spawnable);
		}
	}

	TArray<FGuid> FinalizedBindings;
	for (FMovieSceneSpawnable* Spawnable : Spawnables)
	{
		FinalizedBindings.Add(Spawnable->GetGuid());
	}
	
	for (FMovieScenePossessable* Possessable : Possessables)
	{
		check(Possessable);
		// Skip possessables that belong to a spawnable that we are already baking
		const bool bOwnedBySpawnable = Spawnables.ContainsByPredicate([Possessable](const FMovieSceneSpawnable* Spawnable)
		{
			return Spawnable->GetChildPossessables().Contains(Possessable->GetGuid());
		});
		if (bOwnedBySpawnable)
		{
			continue;
		}

		// Skip possessables that belong to a Possessable that we are already baking
		TArray<FMovieScenePossessable*> PossessableParents;
		FMovieScenePossessable* WorkItem = Possessable;
		while (WorkItem)
		{
			WorkItem = MovieScene->FindPossessable(WorkItem->GetParent());
			if (WorkItem)
			{
				PossessableParents.Add(WorkItem);
			}
		}

		bool bSkip = false;
		for (FMovieScenePossessable* Parent : PossessableParents)
		{
			if (Possessables.Contains(Parent))
			{
				bSkip = true;
				break;
			}
		}

		if (bSkip)
		{
			continue;
		}

		// Include this possessable since it does not belong to any other bindings that will be baked
		FinalizedBindings.Add(Possessable->GetGuid());
	}


	return FinalizedBindings;
}


bool FGeometryCacheLevelSequenceBaker::GetGeometryCacheAssetPathFromUser(FString& OutPackageName, FString& OutAssetName)
{
	FString NewNameSuggestion = FString(TEXT("NewGeometryCache"));
	FString DefaultPath;
	const FString DefaultDirectory = FEditorDirectories::Get().GetLastDirectory(ELastDirectory::NEW_ASSET);
	FPackageName::TryConvertFilenameToLongPackageName(DefaultDirectory, DefaultPath);

	if (DefaultPath.IsEmpty())
	{
		DefaultPath = TEXT("/Game/GeometryCaches");
	}

	FString PackageNameSuggestion = DefaultPath / NewNameSuggestion;
	FString Name;
	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
	AssetToolsModule.Get().CreateUniqueAssetName(PackageNameSuggestion, TEXT(""), PackageNameSuggestion, Name);

	// Decide where to create the geo cache asset
	TSharedPtr<SDlgPickAssetPath> PickAssetPathWidget =
				SNew(SDlgPickAssetPath)
				.Title(LOCTEXT("BakeGeometryCachePickName", "Choose New Geometry Cache Location"))
				.DefaultAssetPath(FText::FromString(PackageNameSuggestion));

	if (PickAssetPathWidget->ShowModal() == EAppReturnType::Ok)
	{
		// Get the full name of where we want to create the mesh asset.
		OutPackageName = PickAssetPathWidget->GetFullAssetPath().ToString();
		OutAssetName = FPackageName::GetLongPackageAssetName(OutPackageName);

		// Check if the user inputed a valid asset name, if they did not, give it the generated default name
		if (OutAssetName.IsEmpty())
		{
			// Use the defaults that were already generated.
			OutPackageName = PackageNameSuggestion;
			OutAssetName = *Name;
		}

		return true;
	}

	return false;
}


void FGeometryCacheLevelSequenceBaker::Tick(float DeltaTime)
{
	TSharedPtr<ISequencer> Sequencer = CurrentBakeTask->Sequencer.Pin();
	if (!Sequencer)
	{
		EndTask(nullptr, TEXT("Sequencer was closed during the bake"));
		return;
	}

	if (!CurrentBakeTask->SlowTask)
	{
		CurrentBakeTask->SlowTask = MakeUnique<FScopedSlowTask>(1.0f, LOCTEXT("BakeGeometryCacheSlowTask", "Baking Geometry Cache..."));
		CurrentBakeTask->SlowTask->MakeDialog(true);
	}

	if (CurrentBakeTask->bCancelRequested || CurrentBakeTask->SlowTask->ShouldCancel() || (CurrentBakeTask->ShouldCancel && CurrentBakeTask->ShouldCancel()))
	{
		Sequencer->Pause();
		EndTask(nullptr, TEXT("the bake was canceled"), true);
		return;
	}

	if (Sequencer->GetFocusedMovieSceneSequence() != CurrentBakeTask->FocusedSequence.Get()
		|| Sequencer->GetFocusedTemplateID() != CurrentBakeTask->FocusedTemplateID)
	{
		Sequencer->Pause();
		EndTask(nullptr, TEXT("the focused sequence changed during the bake"));
		return;
	}

	if (!CurrentBakeTask->SamplingError.IsEmpty())
	{
		Sequencer->Pause();
		EndTask(nullptr, CurrentBakeTask->SamplingError);
		return;
	}

	// Starting or stopping PIE can move Sequencer to another world, whose actors the bake must not mix in
	const UObject* PlaybackContext = Sequencer->GetPlaybackContext();
	const UWorld* PlaybackWorld = PlaybackContext ? PlaybackContext->GetWorld() : nullptr;
	if (!PlaybackWorld || PlaybackWorld != CurrentBakeTask->PlaybackWorld.Get())
	{
		Sequencer->Pause();
		EndTask(nullptr, TEXT("Sequencer's playback world changed during the bake"));
		return;
	}

	// Playback starts from the world tick, right after the first sample is taken at the start of the range
	if (CurrentBakeTask->Stage == EStage::Gather)
	{
		if (CurrentBakeTask->CurrentSampleIndex == 0)
		{
			if (!CurrentBakeTask->bPassStarted)
			{
				CurrentBakeTask->MoveSequencerToStart();
			}
			return;
		}

		if (!CurrentBakeTask->IsSequencerPlaying())
		{
			if (CurrentBakeTask->CurrentSampleIndex < CurrentBakeTask->NumSamples)
			{
				return;
			}

			CurrentBakeTask->CurrentSampleIndex = 0;
			CurrentBakeTask->bPassStarted = false;
			CurrentBakeTask->GatherStageComponentSettingScopes.Reset();
			SetupComponentBakeTasks();

			if (CurrentBakeTask->ComponentTasks.Num() == 0)
			{
				EndTask(nullptr, TEXT("the bindings have no skeletal mesh components to bake"));
				return;
			}

			// Every sample keeps a position, normal and tangent per vertex until the asset is written
			uint64 EstimatedBytes = 0;
			for (const FComponentTask& ComponentTask : CurrentBakeTask->ComponentTasks)
			{
				const FSkeletalMeshRenderData* RenderData = ComponentTask.ComponentInfo.SkeletalMeshAsset ? ComponentTask.ComponentInfo.SkeletalMeshAsset->GetResourceForRendering() : nullptr;
				const uint64 NumVertices = RenderData && RenderData->LODRenderData.IsValidIndex(LODIndexToBake) ? RenderData->LODRenderData[LODIndexToBake].GetNumVertices() : 0;
				EstimatedBytes += uint64(CurrentBakeTask->NumSamples) * NumVertices * 3 * sizeof(FVector3f);
			}
			const uint64 AvailableBytes = FPlatformMemory::GetStats().AvailablePhysical;
			if (EstimatedBytes > AvailableBytes / 2)
			{
				EndTask(nullptr, FString::Printf(TEXT("the bake would need about %.1f GB of memory but only %.1f GB is available; use fewer samples per frame or a shorter playback range"),
					EstimatedBytes / double(1 << 30), AvailableBytes / double(1 << 30)));
				return;
			}

			CurrentBakeTask->Stage = EStage::RequestReadback;
		}
	}



	if (CurrentBakeTask->Stage == EStage::RequestReadback)
	{
		if (CurrentBakeTask->CurrentSampleIndex == 0)
		{
			if (!CurrentBakeTask->bPassStarted)
			{
				CurrentBakeTask->MoveSequencerToStart();
			}
			return;
		}

		if (!CurrentBakeTask->IsSequencerPlaying())
		{
			if (CurrentBakeTask->CurrentSampleIndex < CurrentBakeTask->NumSamples)
			{
				return;
			}

			CurrentBakeTask->Stage = EStage::WriteToAsset;
		}
	}

	if (CurrentBakeTask->Stage == EStage::WriteToAsset)
	{
		if (CurrentBakeTask->NumComponentTasksPending > 0)
		{
			return;
		}

		FString Error;
		UGeometryCache* GeometryCache = WriteToAsset(Error);
		EndTask(GeometryCache, Error);
	}
}


void FGeometryCacheLevelSequenceBaker::OnWorldTickEnd(UWorld* World, ELevelTick, float)
{
	// Tick ends the bake once it sees Sequencer has closed
	TSharedPtr<ISequencer> Sequencer = CurrentBakeTask->Sequencer.Pin();
	if (!Sequencer)
	{
		return;
	}

	// Other worlds, such as asset editor preview scenes, tick too and must not add samples. If Sequencer moves to another
	// world nothing is sampled, and Tick ends the bake.
	if (!World || World != CurrentBakeTask->PlaybackWorld.Get())
	{
		return;
	}

	const bool bIsSamplingPass = CurrentBakeTask->Stage == EStage::Gather || CurrentBakeTask->Stage == EStage::RequestReadback;
	if (!bIsSamplingPass || CurrentBakeTask->CurrentSampleIndex >= CurrentBakeTask->NumSamples || !CurrentBakeTask->SamplingError.IsEmpty())
	{
		return;
	}

	// The first sample of a pass is taken with Sequencer stopped at the start of the range, and playback starts right
	// after it, so each later sample follows exactly one Sequencer update. Starting playback from Tick instead made the
	// first sample depend on whether Sequencer or this baker ticked first in that frame.
	const uint32 SampleIndex = CurrentBakeTask->CurrentSampleIndex;
	if (SampleIndex == 0 && !CurrentBakeTask->bPassStarted)
	{
		return;
	}

	// Playback is started at 1x and each tick's delta time is one sample, so anything else scaling time breaks the bake
	const bool bIsPlaying = CurrentBakeTask->IsSequencerPlaying();
	if (bIsPlaying && Sequencer->GetPlaybackSpeed() != 1.0f)
	{
		CurrentBakeTask->SamplingError = TEXT("Sequencer's playback speed was changed during the bake");
		return;
	}
	if (World->GetWorldSettings()->CinematicTimeDilation != 1.0f)
	{
		CurrentBakeTask->SamplingError = TEXT("the bake does not support cinematic time dilation, which Time Dilation tracks set");
		return;
	}

	// Each sample must be taken at its own time, measured in unwarped time like playback itself. A playhead ahead of it,
	// or a stopped one anywhere else, means something paused, moved or skipped playback and the sample would hold the
	// wrong pose.
	const double SampleTime = CurrentBakeTask->StartFrame.AsDecimal() + SampleIndex * CurrentBakeTask->SampleIntervalTicks;
	const double PlayheadOffset = Sequencer->GetUnwarpedLocalTime().Time.AsDecimal() - SampleTime;
	if (PlayheadOffset > CurrentBakeTask->SampleWindowAheadTicks)
	{
		CurrentBakeTask->SamplingError = bIsPlaying
			? TEXT("Sequencer playback moved past a sample before it was baked")
			: TEXT("Sequencer playback stopped before the end of the playback range");
		return;
	}
	if (PlayheadOffset < -CurrentBakeTask->SampleWindowBehindTicks)
	{
		if (!bIsPlaying)
		{
			CurrentBakeTask->SamplingError = TEXT("Sequencer playback stopped before the end of the playback range");
			return;
		}

		// Sequencer has not updated since the last sample. Give up if it keeps not getting closer, as in a focused
		// subsequence that loops or plays backwards in its parent.
		CurrentBakeTask->NumStalledWaits = PlayheadOffset > CurrentBakeTask->LastWaitOffsetTicks ? 0 : CurrentBakeTask->NumStalledWaits + 1;
		CurrentBakeTask->LastWaitOffsetTicks = PlayheadOffset;
		if (CurrentBakeTask->NumStalledWaits >= 3)
		{
			CurrentBakeTask->SamplingError = TEXT("Sequencer playback is not moving towards the next sample; the focused sequence may loop or play backwards in its parent");
		}
		return;
	}
	CurrentBakeTask->LastWaitOffsetTicks = TNumericLimits<double>::Lowest();
	CurrentBakeTask->NumStalledWaits = 0;

	if (CurrentBakeTask->Stage == EStage::Gather)
	{
		if (!Gather())
		{
			return;
		}
	}
	else
	{
		RequestReadback();
	}
	CurrentBakeTask->CurrentSampleIndex++;

	if (SampleIndex == 0 && CurrentBakeTask->NumSamples > 1)
	{
		CurrentBakeTask->PlaySequencerForwards();
	}
	else if (CurrentBakeTask->CurrentSampleIndex == CurrentBakeTask->NumSamples && bIsPlaying)
	{
		// The pass ends on its last sample. Sequencer's own stop at the end of the range is judged in warped time, so a
		// time warp can stop it early or never.
		Sequencer->Pause();
	}
}

bool FGeometryCacheLevelSequenceBaker::IsTickable() const
{
	return CurrentBakeTask.IsValid();
}

FGeometryCacheLevelSequenceBaker& FGeometryCacheLevelSequenceBaker::Get()
{
	static FGeometryCacheLevelSequenceBaker Instance;
	return Instance;
}

void FGeometryCacheLevelSequenceBaker::SetupComponentBakeTasks()
{
	// Create readback tasks for each skeletal mesh component
	TArray<FComponentTask>& ComponentTasks = CurrentBakeTask->ComponentTasks;
	
	for (const TPair<FGuid, TMap<FName, FComponentInfo>>& BindingToComponentInfo : CurrentBakeTask->BindingToComponentInfoMap)
	{
		for (const TPair<FName, FComponentInfo>& ComponentInfo : BindingToComponentInfo.Value)
		{
			FComponentTask& ComponentTask = ComponentTasks.AddDefaulted_GetRef();
			ComponentTask.Binding = BindingToComponentInfo.Key;
			ComponentTask.ComponentInfo = ComponentInfo.Value;
			ComponentTask.NumSamplesPending = CurrentBakeTask->NumSamples;
			ComponentTask.GeometrySamples.Init({}, ComponentTask.NumSamplesPending);
			ComponentTask.VisibilitySamples.Init({}, ComponentTask.NumSamplesPending);
		}
	}
	
	CurrentBakeTask->NumComponentTasksPending = CurrentBakeTask->ComponentTasks.Num();	
}

bool FGeometryCacheLevelSequenceBaker::Gather()
{
	TSharedPtr<ISequencer> Sequencer = CurrentBakeTask->Sequencer.Pin();
	IMovieScenePlayer* MovieScenePlayer = Sequencer.Get();
	FMovieSceneSequenceIDRef SequenceID = Sequencer->GetFocusedTemplateID();

	for (FGuid Binding : CurrentBakeTask->Bindings)
	{
		TMap<FName, FComponentInfo>& ComponentInfosRef = CurrentBakeTask->BindingToComponentInfoMap.FindOrAdd(Binding);
		TArrayView<TWeakObjectPtr<>> RuntimeObjects = MovieScenePlayer->FindBoundObjects(Binding, SequenceID);
		if (RuntimeObjects.Num() > 0)
		{
			// At the moment only support one object per binding
			TWeakObjectPtr<UObject> RuntimeObject = RuntimeObjects[0];

			TArray<USkeletalMeshComponent*> SkeletalMeshComponents;
			if (RuntimeObject.IsValid())
			{
				if (AActor* Actor = Cast<AActor>(RuntimeObject.Get()))
				{
					// Bake all the skeletal mesh components for this actor
					TArray<USkeletalMeshComponent*> ActorSkeletalMeshComponents;
					Actor->GetComponents(ActorSkeletalMeshComponents);
					for (USkeletalMeshComponent* SkeletalMeshComponent : ActorSkeletalMeshComponents)
					{
						SkeletalMeshComponents.Add(SkeletalMeshComponent);
					}
				}
				else if (USkeletalMeshComponent* SkeletalMeshComponent = Cast<USkeletalMeshComponent>(RuntimeObject.Get()))
				{
					SkeletalMeshComponents.Add(SkeletalMeshComponent);
				}
			}

			for (USkeletalMeshComponent* SkeletalMeshComponent : SkeletalMeshComponents)
			{
				if (USkeletalMesh* SkeletalMesh = SkeletalMeshComponent->GetSkeletalMeshAsset())
				{
					FName Name = SkeletalMeshComponent->GetFName();
					if (FComponentInfo* ComponentInfo = ComponentInfosRef.Find(Name))
					{
						// At the moment we don't support changing mesh assets, which a skeletal mesh track can do
						if (ComponentInfo->SkeletalMeshAsset != SkeletalMesh)
						{
							// clear the task and abort
							EndTask(nullptr, TEXT("changing the Skeletal Mesh asset during playback is not supported"));
							return false;
						}
					}

					{
						FComponentInfo Info;
						Info.Name = Name;
						Info.SkeletalMeshAsset = SkeletalMesh;
						// We need to reference the material assets instead of the dynamic instances on the component to avoid GC failure when changing level
						for (UMaterialInterface* MaterialInterface : SkeletalMeshComponent->GetMaterials())
						{
							UMaterialInterface* MaterialAsset = MaterialInterface;
							if (UMaterialInstanceDynamic* AsDynamic = Cast<UMaterialInstanceDynamic>(MaterialInterface))
							{
								MaterialAsset = AsDynamic->Parent;
							}

							check(MaterialAsset == nullptr || MaterialAsset->IsAsset());
							
							Info.Materials.Add(MaterialAsset);
						}
						ComponentInfosRef.Add(Name, MoveTemp(Info));
					}

					// Try to test-run deformers on these skeletal mesh component to make sure deformer shaders are compiled and ready
					TUniquePtr<FSkeletalMeshComponentSettingScope>& ComponentSettingScope = CurrentBakeTask->GatherStageComponentSettingScopes.
						FindOrAdd(SkeletalMeshComponent);
					if (!ComponentSettingScope.IsValid())
					{
						ComponentSettingScope = MakeUnique<FSkeletalMeshComponentSettingScope>(SkeletalMeshComponent);
					}
				}
			}
		}
	}

	CurrentBakeTask->UpdateGatherProgress();
	return true;
}

void FGeometryCacheLevelSequenceBaker::RequestReadback()
{
	TSharedPtr<ISequencer> Sequencer = CurrentBakeTask->Sequencer.Pin();
	IMovieScenePlayer* MovieScenePlayer = Sequencer.Get();
	FMovieSceneSequenceIDRef SequenceID = Sequencer->GetFocusedTemplateID();

	for (int32 TaskIndex = 0;  TaskIndex < CurrentBakeTask->ComponentTasks.Num(); ++TaskIndex)
	{
		FComponentTask& ComponentTask = CurrentBakeTask->ComponentTasks[TaskIndex];
		
		bool bReadbackRequested = false;

		USkeletalMeshComponent* Component = nullptr;
		
		TArrayView<TWeakObjectPtr<>> RuntimeObjects = MovieScenePlayer->FindBoundObjects(ComponentTask.Binding, SequenceID);
		if (RuntimeObjects.Num() > 0 && RuntimeObjects[0].IsValid())
		{
			// At the moment only support one object per binding
			TWeakObjectPtr<UObject> RuntimeObject = RuntimeObjects[0];

			if (AActor* Actor = Cast<AActor>(RuntimeObject.Get()))
			{
				// Bake all the skeletal mesh components for this actor
				TArray<USkeletalMeshComponent*> ActorSkeletalMeshComponents;
				Actor->GetComponents(ActorSkeletalMeshComponents);

				for (USkeletalMeshComponent* SkeletalMeshComponent : ActorSkeletalMeshComponents)
				{
					if (SkeletalMeshComponent->GetFName() == ComponentTask.ComponentInfo.Name)
					{
						Component = SkeletalMeshComponent;
					}
				}
			}
			else if (USkeletalMeshComponent* SkeletalMeshComponent = Cast<USkeletalMeshComponent>(RuntimeObject.Get()))
			{
				if (SkeletalMeshComponent->GetFName() == ComponentTask.ComponentInfo.Name)
				{
					Component = SkeletalMeshComponent;
				}
			}
		}

		if (Component)
		{
			if (ComponentTask.ComponentSettingScope == nullptr || ComponentTask.ComponentSettingScope->Component != Component)
			{
				ComponentTask.ComponentSettingScope = MakeUnique<FSkeletalMeshComponentSettingScope>(Component);
			}

			FTransform Transform = Component->GetComponentTransform();
			TUniquePtr<FMeshDeformerGeometryReadbackRequest> Request = MakeUnique<FMeshDeformerGeometryReadbackRequest>();

			Request->VertexDataArraysCallback_AnyThread =
				[
					Transform,
					SampleIndex = CurrentBakeTask->CurrentSampleIndex,
					TaskIndex,
					BakeId = CurrentBakeTask->BakeId
				](const FMeshDeformerGeometryReadbackVertexDataArrays& VertexDataArrays)
				{
					// Making sure current bake task is alive when this callback is invoked on a worker thread, and is the
					// bake that requested it rather than one started after it ended
					FScopeLock BakeTaskLifeTimeLock(&Get().CurrentBakeTaskLifeTimeCriticalSection);
					TUniquePtr<FBakeTask>& BakeTask = Get().CurrentBakeTask;
					if (BakeTask == nullptr || BakeTask->BakeId != BakeId)
					{
						return;
					}

					int32 NumVertices = VertexDataArrays.Positions.Num();
					
					FComponentTask& ComponentTask = BakeTask->ComponentTasks[TaskIndex];
					FFrameData& FrameData = ComponentTask.GeometrySamples[SampleIndex];
					
					bool bMeshAvailable = true;
					if (VertexDataArrays.LODIndex == INDEX_NONE || NumVertices == 0)
					{
						bMeshAvailable = false;
					}
					else if (ComponentTask.ActualLODIndexBaked != INDEX_NONE && ComponentTask.ActualLODIndexBaked != VertexDataArrays.LODIndex) // LOD changed during bake, not supported
					{
						bMeshAvailable = false;
					}
					
					if (bMeshAvailable)
					{
						 if (ComponentTask.ActualLODIndexBaked == INDEX_NONE)
						{
							ComponentTask.ActualLODIndexBaked = VertexDataArrays.LODIndex;
						}
						
						FrameData.Positions.Init({}, NumVertices);
						FrameData.Normals.Init({}, NumVertices);
						FrameData.TangentsX.Init({}, NumVertices);
						
						for (int32 Index = 0; Index < NumVertices; Index++)
						{
							FrameData.Positions[Index] = FVector3f(Transform.TransformPosition(FVector(VertexDataArrays.Positions[Index])));
							if (VertexDataArrays.Normals.IsValidIndex(Index))
							{
								FrameData.Normals[Index] = FVector3f(Transform.TransformVector(FVector(VertexDataArrays.Normals[Index])));
							}
							if (VertexDataArrays.Tangents.IsValidIndex(Index))
							{
								FrameData.TangentsX[Index] = FVector3f(Transform.TransformVector(FVector(VertexDataArrays.Tangents[Index])));
							}
						}
					}

					OnReadbackResultConfirmed(ComponentTask, SampleIndex, bMeshAvailable, BakeId);	
				};
				
			Component->RequestReadbackRenderGeometry(MoveTemp(Request));
			
			bReadbackRequested = true;
		}

		if (!bReadbackRequested)
		{
			constexpr bool bMeshAvailable = false;
			OnReadbackResultConfirmed(ComponentTask, CurrentBakeTask->CurrentSampleIndex, bMeshAvailable, CurrentBakeTask->BakeId);		
		}
	}
}

UGeometryCache* FGeometryCacheLevelSequenceBaker::WriteToAsset(FString& OutError)
{
	const bool bAnyMeshVisible = CurrentBakeTask->ComponentTasks.ContainsByPredicate([](const FComponentTask& Task)
	{
		return Task.VisibilitySamples.ContainsByPredicate([](const FVisibilitySample& Sample) { return Sample.bVisible; });
	});
	if (!bAnyMeshVisible)
	{
		OutError = TEXT("no skeletal mesh geometry could be read back during the bake; the meshes may be hidden or have no mesh deformer");
		return nullptr;
	}

	// The bake took many frames, so something may have been created at the path since it started
	if (!IsAssetPathFree(CurrentBakeTask->PackageName, OutError))
	{
		return nullptr;
	}

	UPackage* Package = CreatePackage(*CurrentBakeTask->PackageName);
	check(Package);
	UGeometryCache* GeometryCache = NewObject<UGeometryCache>(Package, *CurrentBakeTask->AssetName, RF_Public | RF_Standalone);
	
	using UE::GeometryCacheHelpers::FGeometryCacheConstantTopologyWriter;
	using UE::GeometryCacheHelpers::AddTrackWriterFromSkinnedAsset;
	using FTrackWriter = FGeometryCacheConstantTopologyWriter::FTrackWriter;
	FGeometryCacheConstantTopologyWriter::FConfig Config;
	Config.FPS = CurrentBakeTask->SamplesPerSecond;
	FGeometryCacheConstantTopologyWriter Writer(*GeometryCache, Config);

	for (FComponentTask& Task : CurrentBakeTask->ComponentTasks)
	{

		int32 FirstVisibleFrameIndex = INDEX_NONE;
		for (const FVisibilitySample& VisibilitySample : Task.VisibilitySamples)
		{
			if (VisibilitySample.bVisible && FirstVisibleFrameIndex == INDEX_NONE)
			{
				FirstVisibleFrameIndex = VisibilitySample.FrameIndex;
			}
		}

		if (FirstVisibleFrameIndex == INDEX_NONE)
		{
			continue;
		}

		int32 NumVertices = Task.GeometrySamples[FirstVisibleFrameIndex].Positions.Num();
		
		// Copy neighbor frames when visibility is changing such that frame interpolation works well
		for (const FVisibilitySample& VisibilitySample : Task.VisibilitySamples)
		{	
			if (!VisibilitySample.bVisible)
			{
				const int32 Previous = VisibilitySample.FrameIndex-1 ;
				const int32 Next = VisibilitySample.FrameIndex+1 ;
				// Copy from next if changing to visible
				if (Task.VisibilitySamples.IsValidIndex(Next) &&
					Task.VisibilitySamples[Next].bVisible)
				{
					Task.GeometrySamples[VisibilitySample.FrameIndex] = Task.GeometrySamples[Next];	
				}
				// Copy from previous if changing to invisible
				else if (Task.VisibilitySamples.IsValidIndex(Previous) && 
					Task.VisibilitySamples[Previous].bVisible)
				{
					Task.GeometrySamples[VisibilitySample.FrameIndex] = Task.GeometrySamples[Previous];	
				}
			}
		}

		// Make sure the first frame has valid data, even if it is invisible, so that the geo cache preprocessor can use it to for sanity checks
		if (!Task.VisibilitySamples[0].bVisible)
		{
			Task.GeometrySamples[0] = Task.GeometrySamples[Task.VisibilitySamples[FirstVisibleFrameIndex].FrameIndex];
		}

		for (int32 Frame = 0; Frame < Task.GeometrySamples.Num(); ++Frame)
		{
			FFrameData& FrameData = Task.GeometrySamples[Frame];
			
			if (FrameData.Positions.Num() != Task.GeometrySamples[0].Positions.Num())
			{
				if (ensure(FrameData.Positions.Num() == 0))
				{
					FrameData.Positions.Init({}, NumVertices);
					FrameData.Normals.Init({}, NumVertices);
					FrameData.TangentsX.Init({}, NumVertices);	
				}
			}
		}

		int32 TrackIndex = AddTrackWriterFromSkinnedAssetAndMaterials(Writer, *(Task.ComponentInfo.SkeletalMeshAsset), Task.ActualLODIndexBaked, Task.ComponentInfo.Materials);

		FTrackWriter& TrackWriter = Writer.GetTrackWriter(TrackIndex);

		TrackWriter.WriteAndClose(Task.GeometrySamples, Task.VisibilitySamples);
		Task.GeometrySamples.Reset();
	}

	GeometryCache->MarkPackageDirty();

	// Notify asset registry of new asset
	FAssetRegistryModule::AssetCreated(GeometryCache);

	// Display notification so users can quickly access the mesh
	if (GIsEditor)
	{
		FNotificationInfo Info(FText::Format(
			LOCTEXT("GeometryCacheBaked", "Successfully Baked to Geometry Cache"), FText::FromString(GeometryCache->GetName())));
		Info.ExpireDuration = 15.0f;
		Info.bUseLargeFont = false;
		Info.Hyperlink = FSimpleDelegate::CreateLambda([=]()
		{
			GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAssets(TArray<UObject*>({GeometryCache}));
		});
		Info.HyperlinkText = FText::Format(LOCTEXT("OpenNewGeometryCacheHyperlink", "Open {0}"), FText::FromString(GeometryCache->GetName()));
		TSharedPtr<SNotificationItem> Notification = FSlateNotificationManager::Get().AddNotification(Info);
		if (Notification.IsValid())
		{
			Notification->SetCompletionState(SNotificationItem::CS_Success);
		}
	}

	return GeometryCache;
}

FGeometryCacheLevelSequenceBaker::FSkeletalMeshComponentSettingScope::FSkeletalMeshComponentSettingScope(USkeletalMeshComponent* InComponent)
	: Component(InComponent)
{

	bPreviousAlwaysUseMeshDeformer = Component->GetAlwaysUseMeshDeformer();
	Component->SetAlwaysUseMeshDeformer(true);

	bPreviousUpdateAnimationInEditor = Component->GetUpdateAnimationInEditor();
	Component->SetUpdateAnimationInEditor(true);

	PreviousForcedLOD = Component->GetForcedLOD();
	Component->SetForcedLOD(LODIndexToBake+1);
}

FGeometryCacheLevelSequenceBaker::FSkeletalMeshComponentSettingScope::~FSkeletalMeshComponentSettingScope()
{
	if (Component.IsValid())
	{
		Component->SetAlwaysUseMeshDeformer(bPreviousAlwaysUseMeshDeformer);
		Component->SetUpdateAnimationInEditor(bPreviousUpdateAnimationInEditor);
		Component->SetForcedLOD(PreviousForcedLOD);
	}
}

void FGeometryCacheLevelSequenceBaker::OnReadbackResultConfirmed(FComponentTask& ComponentTask, int32 SampleIndex, bool bMeshAvailable, uint32 BakeId)
{
	ComponentTask.VisibilitySamples[SampleIndex].FrameIndex = SampleIndex;
	ComponentTask.VisibilitySamples[SampleIndex].bVisible = bMeshAvailable;

	if (IsInGameThread())
	{
		Get().CurrentBakeTask->UpdateBakeProgress();
	}
	else
	{
		FFunctionGraphTask::CreateAndDispatchWhenReady([BakeId]()
		{
			if (Get().CurrentBakeTask && Get().CurrentBakeTask->BakeId == BakeId)
			{
				Get().CurrentBakeTask->UpdateBakeProgress();
			}
		}, TStatId(), NULL, ENamedThreads::GameThread);
	}

	if (--ComponentTask.NumSamplesPending == 0)
	{
		--Get().CurrentBakeTask->NumComponentTasksPending;
	}
}

FGeometryCacheLevelSequenceBaker::FEngineFixedDeltaTimeScope::FEngineFixedDeltaTimeScope(double NewFixedDeltaTime)
{
	bPreviousUseFixedDeltaTime = FApp::UseFixedTimeStep();
	FApp::SetUseFixedTimeStep(true);
	
	PreviousFixedDeltaTime = FApp::GetFixedDeltaTime();
	FApp::SetFixedDeltaTime(NewFixedDeltaTime);
}

FGeometryCacheLevelSequenceBaker::FEngineFixedDeltaTimeScope::~FEngineFixedDeltaTimeScope()
{
	FApp::SetUseFixedTimeStep(bPreviousUseFixedDeltaTime);
	FApp::SetFixedDeltaTime(PreviousFixedDeltaTime);
}

FGeometryCacheLevelSequenceBaker::FSequencerSettingScope::FSequencerSettingScope(TSharedPtr<ISequencer> InSequencer)
{
	Sequencer = InSequencer;
	Settings = InSequencer->GetSequencerSettings();
	PreviousGlobalTime = InSequencer->GetGlobalTime();
	PreviousPlaybackSpeed = InSequencer->GetPlaybackSpeed();
	PreviousLoopMode = Settings->GetLoopMode();
	Settings->SetLoopMode(ESequencerLoopMode::SLM_NoLoop);

	// The time controller follows the root sequence's clock even when a subsequence is focused
	RootSequence = InSequencer->GetRootMovieSceneSequence();
	MovieScene = RootSequence->GetMovieScene();

	// ensure 1 sample per tick
	PreviousClockSource = MovieScene->GetClockSource();
	MovieScene->SetClockSource(EUpdateClockSource::Tick);
	InSequencer->ResetTimeController();
}

FGeometryCacheLevelSequenceBaker::FSequencerSettingScope::~FSequencerSettingScope()
{
	// Sequencer can close mid-bake, but the clock source is saved with the sequence and the loop mode with the
	// settings, so both must still be restored
	if (UMovieScene* PinnedMovieScene = MovieScene.Get())
	{
		PinnedMovieScene->SetClockSource(PreviousClockSource);
	}

	if (USequencerSettings* PinnedSettings = Settings.Get())
	{
		PinnedSettings->SetLoopMode(PreviousLoopMode);
	}

	if (TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin())
	{
		PinnedSequencer->ResetTimeController();
		PinnedSequencer->SetPlaybackSpeed(PreviousPlaybackSpeed);
		// The saved time belongs to the root the bake started in, which Sequencer may have replaced
		if (PinnedSequencer->GetRootMovieSceneSequence() == RootSequence.Get())
		{
			PinnedSequencer->SetGlobalTime(PreviousGlobalTime.ConvertTo(PinnedSequencer->GetRootTickResolution()));
		}
	}
}

FGeometryCacheLevelSequenceBaker::FConsoleVariableOverrideScope::FConsoleVariableOverrideScope()
{
	// Needed for metahuman which uses LODSyncComponent
	if (IConsoleVariable* CVarForceLOD = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ForceLOD")))
	{
		PreviousForceLOD = CVarForceLOD->GetInt();
		CVarForceLOD->Set(0);
	}


	if (IConsoleVariable* CVarSkeletalMeshLODBias = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SkeletalMeshLODBias")))
	{
		PreviousSkeletalMeshLODBias = CVarSkeletalMeshLODBias->GetInt();
		CVarSkeletalMeshLODBias->Set(-10);
	}
}

FGeometryCacheLevelSequenceBaker::FConsoleVariableOverrideScope::~FConsoleVariableOverrideScope()
{
	if (IConsoleVariable* CVarForceLOD = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ForceLOD")))
	{
		CVarForceLOD->Set(PreviousForceLOD);
	}

	if (IConsoleVariable* CVarSkeletalMeshLODBias = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SkeletalMeshLODBias")))
	{
		CVarSkeletalMeshLODBias->Set(PreviousSkeletalMeshLODBias);
	}
}

FGeometryCacheLevelSequenceBaker::FWorldTickEndDelegateScope::FWorldTickEndDelegateScope()
{
	OnWorldTickEndDelegate = FWorldDelegates::OnWorldTickEnd.AddRaw(&Get(), &FGeometryCacheLevelSequenceBaker::OnWorldTickEnd);
}

FGeometryCacheLevelSequenceBaker::FWorldTickEndDelegateScope::~FWorldTickEndDelegateScope()
{
	FWorldDelegates::OnWorldTickEnd.Remove(OnWorldTickEndDelegate);
}

bool FGeometryCacheLevelSequenceBaker::FBakeTask::IsSequencerPlaying()
{
	return Sequencer.Pin()->GetPlaybackStatus() == EMovieScenePlayerStatus::Playing;
}

void FGeometryCacheLevelSequenceBaker::FBakeTask::MoveSequencerToStart()
{
	TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin();
	if (IsSequencerPlaying())
	{
		PinnedSequencer->Pause();
	}
	{
		// Playback and the sample times are in unwarped time, so the start must be too
		UE::Sequencer::FTimeDomainOverride UnwarpedTime = PinnedSequencer->OverrideTimeDomain(UE::Sequencer::ETimeDomain::Unwarped);
		PinnedSequencer->SetLocalTime(StartFrame);
	}
	bPassStarted = true;
}

void FGeometryCacheLevelSequenceBaker::FBakeTask::PlaySequencerForwards()
{
	// Pausing restores the speed from before playback, so set it every time playback starts. PlayTo is avoided: it picks
	// its direction by comparing the warped playhead with an unwarped target, so a time warp can make it play backwards.
	TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin();
	PinnedSequencer->SetPlaybackSpeed(1.0f);
	PinnedSequencer->OnPlay(false);
}

void FGeometryCacheLevelSequenceBaker::FBakeTask::UpdateGatherProgress()
{
	if (SlowTask)
	{
		SlowTask->EnterProgressFrame(AmountOfWorkGatherStage/NumSamples);
	}
}

void FGeometryCacheLevelSequenceBaker::FBakeTask::UpdateBakeProgress()
{
	if (SlowTask && ComponentTasks.Num() > 0)
	{
		SlowTask->EnterProgressFrame(AmountOfWorkBakeStage/(NumSamples * ComponentTasks.Num()));
	}
}

void FGeometryCacheLevelSequenceBaker::FBakeTask::TickProgress()
{
	if (SlowTask)
	{
		SlowTask->TickProgress();
	}
}

void FGeometryCacheLevelSequenceBaker::EndTask(UGeometryCache* GeometryCache, FString Error, bool bCanceled)
{
	FOnBakeComplete OnComplete = MoveTemp(CurrentBakeTask->OnComplete);

	TUniquePtr<FBakeTask> EndedTask;
	{
		// Make sure to wait for ongoing readback callbacks to finish
		FScopeLock BakeTaskLifeTimeLock(&CurrentBakeTaskLifeTimeCriticalSection);
		EndedTask = MoveTemp(CurrentBakeTask);
	}
	// Restoring Sequencer and the components evaluates the sequence, so do it without holding the lock that readback
	// callbacks on render workers wait on
	EndedTask.Reset();

	// Logged here as well because a script caller may have dropped the result
	if (!Error.IsEmpty())
	{
		UE_LOGF(LogGeometryCacheLevelSequenceBaker, Warning, "Bake to Geometry Cache did not complete: %ls", *Error);
	}

	// Called after the task is gone so that OnComplete can start another bake
	if (OnComplete)
	{
		OnComplete(GeometryCache, Error);
	}
	else if (!Error.IsEmpty() && !bCanceled)
	{
		ShowErrorToast(FText::FromString(Error));
	}
}

#undef LOCTEXT_NAMESPACE
