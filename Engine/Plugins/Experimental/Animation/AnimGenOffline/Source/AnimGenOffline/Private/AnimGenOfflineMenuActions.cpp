// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineMenuActions.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "AnimGenOfflineCharacterRigSelection.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformTime.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Notifications/INotificationWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateTypes.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Docking/SDockTab.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineModule.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "AnimGenOfflineRetargeting.h"
#include "AnimGenOfflineWorkerProcess.h"
#include "DynamicRHI.h"
#include "Components/ActorComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "ControlRig.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "GameFramework/Actor.h"
#include "IControlRigObjectBinding.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSequence.h"
#include "Rigs/RigHierarchyDefines.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Tracks/MovieScene3DAttachTrack.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "RHIStats.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "AssetToolsModule.h"
#include "ContentBrowserModule.h"
#include "EditorDirectories.h"
#include "Factories/Factory.h"
#include "IAssetTools.h"
#include "IContentBrowserSingleton.h"
#include "ISettingsModule.h"
#include "Misc/PackageName.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ImageUtils.h"
#include "LevelEditorViewport.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Editor.h"
#include "LevelSequence.h"
#include "Misc/MessageDialog.h"
#include "MovieScene.h"
#include "MovieSceneFolder.h"
#include "MovieSceneTrack.h"
#include "MVVM/FolderModelStorageExtension.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/FolderModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/ViewModels/ViewModel.h"
#include "ScopedTransaction.h"
#include "Selection.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/UObjectIterator.h"
#include "UObject/StrongObjectPtr.h"
#include "UnrealClient.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineMenuActions"

namespace UE::AnimGenOffline
{
	static TWeakPtr<SDockTab> PendingSettingsTab;
	static TWeakPtr<FActiveTimerHandle> PendingSettingsTimer;

	class FCharacterAdditionProgressContent : public INotificationWidget
	{
	public:
		FCharacterAdditionProgressContent()
		{
			Widget = SNew(SBox)
				.WidthOverride(360.0f)
				.Padding(8.0f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0f, 0.0f, 8.0f, 0.0f)
						[
							SAssignNew(ActivityIndicator, SThrobber)
							.Tag("AnimGenOffline.CharacterActivity")
						]
						+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
						[
							SAssignNew(Title, STextBlock)
							.Font(FAppStyle::Get().GetFontStyle("NotificationList.FontBold"))
							.Text(LOCTEXT("AddingCharacterProgress", "Adding character..."))
						]
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f)
					[
						SAssignNew(Status, STextBlock)
						.Tag("AnimGenOffline.CharacterStatus")
						.TextStyle(&FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("NotificationList.WidgetText"))
						.WrapTextAt(344.0f)
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SAssignNew(ProgressArea, SBox)
						.Tag("AnimGenOffline.CharacterProgress")
						.HeightOverride(6.0f)
						.Visibility(EVisibility::Collapsed)
						[
							SAssignNew(ProgressBar, SProgressBar)
							.Percent(0.0f)
						]
					]
				];
		}

		virtual ~FCharacterAdditionProgressContent() = default;

		void Update(const FText& InStatus, TOptional<float> Progress)
		{
			if (Status && ProgressBar && ProgressArea)
			{
				const bool bShowProgress = Progress.IsSet() && Progress.GetValue() > 0.0f && Progress.GetValue() < 1.0f;
				Status->SetText(InStatus);
				ProgressBar->SetPercent(bShowProgress ? Progress.GetValue() : 0.0f);
				ProgressArea->SetVisibility(bShowProgress ? EVisibility::Visible : EVisibility::Collapsed);
			}
		}

		virtual void OnSetCompletionState(SNotificationItem::ECompletionState State) override
		{
			if (!Title || !ProgressArea || !ActivityIndicator)
			{
				return;
			}
			if (State == SNotificationItem::CS_Pending)
			{
				Title->SetText(LOCTEXT("AddingCharacterProgress", "Adding character..."));
				ActivityIndicator->SetVisibility(EVisibility::Visible);
				return;
			}
			Title->SetText(State == SNotificationItem::CS_Success
				? LOCTEXT("CharacterAdditionComplete", "Character added")
				: State == SNotificationItem::CS_Fail
					? LOCTEXT("CharacterAdditionFailed", "Character setup incomplete")
					: LOCTEXT("CharacterAdditionCanceled", "Character setup canceled"));
			ProgressArea->SetVisibility(EVisibility::Collapsed);
			ActivityIndicator->SetVisibility(EVisibility::Collapsed);
		}

		virtual TSharedRef<SWidget> AsWidget() override
		{
			return Widget.ToSharedRef();
		}

	private:
		TSharedPtr<SWidget> Widget;
		TSharedPtr<STextBlock> Title;
		TSharedPtr<STextBlock> Status;
		TSharedPtr<SProgressBar> ProgressBar;
		TSharedPtr<SBox> ProgressArea;
		TSharedPtr<SThrobber> ActivityIndicator;
	};

	class FCharacterAdditionNotification
	{
	public:
		FCharacterAdditionNotification()
		{
			if (!FSlateApplication::IsInitialized())
			{
				return;
			}
			Content = MakeShared<FCharacterAdditionProgressContent>();
			Content->Update(LOCTEXT("CharacterAdditionQueued", "Preparing to load character assets..."), TOptional<float>());
			FNotificationInfo Info(Content);
			Info.bFireAndForget = false;
			Info.bAllowThrottleWhenFrameRateIsLow = false;
			Info.FadeInDuration = 0.0f;
			Info.FadeOutDuration = 0.5f;
			Info.ExpireDuration = 2.0f;
			Info.DefaultState = SNotificationItem::CS_Pending;
			Notification = FSlateNotificationManager::Get().AddNotification(Info);
		}

		~FCharacterAdditionNotification()
		{
			Finish(SNotificationItem::CS_None, LOCTEXT("CharacterAdditionStopped", "Pending character setup was canceled."));
		}

		void Update(const FText& Status, TOptional<float> Progress = TOptional<float>())
		{
			if (Content && !bFinished)
			{
				Content->Update(Status, Progress);
			}
		}

		void Finish(SNotificationItem::ECompletionState State, const FText& Status)
		{
			if (bFinished)
			{
				return;
			}
			Update(Status);
			bFinished = true;
			if (const TSharedPtr<SNotificationItem> Item = Notification.Pin())
			{
				Item->SetCompletionState(State);
				Item->SetExpireDuration(State == SNotificationItem::CS_Fail ? 8.0f : 2.0f);
				Item->ExpireAndFadeout();
			}
		}

		TSharedPtr<SNotificationItem> GetNotification() const
		{
			return Notification.Pin();
		}

	private:
		TSharedPtr<FCharacterAdditionProgressContent> Content;
		TWeakPtr<SNotificationItem> Notification;
		bool bFinished = false;
	};

	static bool AddCharacterWithProgress(const FAnimGenOfflineAddCharacterOptions& Options,
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput& OutCreation,
		const TSharedRef<FCharacterAdditionNotification>& Progress);

	struct FDeferredCharacterRigSetup
	{
		TWeakPtr<ISequencer> Sequencer;
		TWeakObjectPtr<ULevelSequence> Sequence;
		TWeakObjectPtr<AActor> Actor;
		FGuid Binding;
		FAnimGenOfflineCharacterSettings Settings;
		TSharedPtr<FAnimGenOfflineCharacterRigResolver> Resolver;
		TSharedPtr<FAnimGenOfflinePreparedCharacter> PreparedCharacter;
		TOptional<FSoftObjectPath> ResolvedRig;
		TStrongObjectPtr<UObject> RigAsset;
		FText RigFallbackReason;
		TSharedPtr<FCharacterAdditionNotification> Progress;
		bool bRigLoadAnnounced = false;
		bool bReadyToSetup = false;
		bool bSucceeded = false;
		TSharedPtr<FStreamableHandle> LoadHandle;
		FTSTicker::FDelegateHandle Timer;
		double StartTime = FPlatformTime::Seconds();

		void Cancel()
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_DeferredRigSetupCleanup);
			FTSTicker::GetCoreTicker().RemoveTicker(Timer);
			Timer.Reset();
			if (Resolver)
			{
				if (!bSucceeded)
				{
					Resolver->Cancel();
				}
				Resolver.Reset();
			}
			PreparedCharacter.Reset();
			RigAsset.Reset();
			Progress.Reset();
			if (LoadHandle)
			{
				LoadHandle->CancelHandle();
				LoadHandle.Reset();
			}
			TRACE_BOOKMARK(TEXT("AnimGenOffline DeferredRigSetup released Task=%p ElapsedMs=%.3f"), this, (FPlatformTime::Seconds() - StartTime) * 1000.0);
		}

		bool Tick()
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_DeferredRigSetupTick);
			if (!Progress)
			{
				return false;
			}
			if (FPlatformTime::Seconds() - StartTime >= 60.0)
			{
				Progress->Finish(SNotificationItem::CS_Fail,
					LOCTEXT("CharacterRigSetupTimeoutDetail", "The character was added, but Control Rig setup timed out. Configure its Control Rig after the assets finish loading."));
				return false;
			}
			if (IsGarbageCollecting())
			{
				return true;
			}
			const TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin();
			ULevelSequence* LevelSequence = Sequence.Get();
			AActor* CharacterActor = Actor.Get();
			if (!PinnedSequencer || !LevelSequence || !CharacterActor || !IsValid(CharacterActor) ||
				PinnedSequencer->GetFocusedMovieSceneSequence() != LevelSequence || !PinnedSequencer->IsAllowedToChange())
			{
				return false;
			}
			UMovieScene* MovieScene = LevelSequence->GetMovieScene();
			if (!MovieScene || MovieScene->IsReadOnly() || !MovieScene->FindBinding(Binding))
			{
				return false;
			}
			if (GEditor && GEditor->IsTransactionActive())
			{
				return true;
			}
			FText Error;
			if (!ResolvedRig.IsSet() && !Resolver && Settings.RigSelection != EAnimGenOfflineRigSelection::Auto)
			{
				ResolvedRig = Settings.RigSelection == EAnimGenOfflineRigSelection::FK ? FSoftObjectPath() : Settings.ControlRigAssetPath;
			}
			if (!ResolvedRig.IsSet())
			{
				if (!Resolver)
				{
					Resolver = MakeShared<FAnimGenOfflineCharacterRigResolver>(Settings, CharacterActor, true);
				}
				FText RigStatus;
				TOptional<float> RigProgress;
				Resolver->GetProgress(RigStatus, RigProgress);
				Progress->Update(RigStatus, RigProgress);
				Resolver->Tick();
				Resolver->GetProgress(RigStatus, RigProgress);
				Progress->Update(RigStatus, RigProgress);
				if (!Resolver->IsComplete())
				{
					return true;
				}
				Error = Resolver->GetError();
				if (Resolver->IsSuccessful())
				{
					ResolvedRig = Resolver->GetResolvedRig();
				}
				else if (Settings.RigSelection != EAnimGenOfflineRigSelection::Auto)
				{
					ResolvedRig = Settings.RigSelection == EAnimGenOfflineRigSelection::FK ? FSoftObjectPath() : Settings.ControlRigAssetPath;
				}
			}
			if (ResolvedRig.IsSet())
			{
				const FSoftObjectPath& RigPath = ResolvedRig.GetValue();
				if (!RigPath.IsNull() && !RigPath.ResolveObject() && !LoadHandle)
				{
					if (!bRigLoadAnnounced)
					{
						bRigLoadAnnounced = true;
						Progress->Update(FText::Format(LOCTEXT("LoadingAddedCharacterRig", "Loading Control Rig and referenced assets: {0}"),
						FText::FromString(RigPath.GetAssetName())));
						return true;
					}
					LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(RigPath);
					if (LoadHandle)
					{
						return true;
					}
				}
				if (LoadHandle && !LoadHandle->HasLoadCompleted() && !LoadHandle->WasCanceled())
				{
					Progress->Update(FText::Format(LOCTEXT("LoadingAddedCharacterRig", "Loading Control Rig and referenced assets: {0}"),
						FText::FromString(RigPath.GetAssetName())));
					return true;
				}
				if (!RigPath.IsNull() && !RigPath.ResolveObject())
				{
					Progress->Finish(SNotificationItem::CS_Fail,
						LOCTEXT("CharacterRigLoadFailedDetail", "The character was added, but the selected Control Rig could not be loaded."));
					return false;
				}

				// The dialog can confirm before it has checked the rig, or check it against another sequence.
				// Auto therefore falls back to FK bone controls here when this sequence refuses the rig.
				FText ReferenceError;
				if (Settings.RigSelection == EAnimGenOfflineRigSelection::Auto &&
					!FAnimGenOfflineControlRigAuthoring::IsRigReferenceAllowed(LevelSequence, RigPath, ReferenceError))
				{
					RigFallbackReason = ReferenceError;
					ResolvedRig.GetValue().Reset();
				}
				RigAsset.Reset(RigPath.ResolveObject());
				if (!bReadyToSetup)
				{
					bReadyToSetup = true;
					Progress->Update(RigPath.IsNull()
						? LOCTEXT("CreatingAddedCharacterFKTrack", "Creating FK track and bone controls...")
						: FText::Format(LOCTEXT("CreatingAddedCharacterRigTrack", "Creating Control Rig track and controls: {0}"),
							FText::FromString(RigPath.GetAssetName())));
					return true;
				}
				const FScopedTransaction Transaction(LOCTEXT("SetupAddedCharacterRig", "Set Up Character Control Rig"));
				if (FAnimGenOfflineControlRigAuthoring::Setup(*PinnedSequencer, Binding, RigPath, Error, true, false))
				{
					bSucceeded = true;
					Progress->Finish(SNotificationItem::CS_Success, RigFallbackReason.IsEmpty()
						? LOCTEXT("CharacterAdditionReady", "Character and Sequencer tracks are ready.")
						: FText::Format(LOCTEXT("CharacterAdditionReadyFKFallback", "Character and Sequencer tracks are ready. {0} Auto used FK bone controls."), RigFallbackReason));
					return false;
				}
			}
			Progress->Finish(SNotificationItem::CS_Fail,
				FText::Format(LOCTEXT("CharacterRigSetupFailed", "The character was added, but Control Rig setup failed. {0}"), Error));
			return false;
		}
	};

	static TArray<TSharedPtr<FDeferredCharacterRigSetup>> PendingCharacterRigSetups;

	static void QueueCharacterRigSetup(
		const TSharedRef<ISequencer>& Sequencer,
		ULevelSequence& Sequence,
		const FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput& Creation,
		const FAnimGenOfflineCharacterSettings& Settings,
		const FAnimGenOfflineAddCharacterOptions& Options,
		const TSharedRef<FCharacterAdditionNotification>& Progress)
	{
		const TSharedRef<FDeferredCharacterRigSetup> Task = MakeShared<FDeferredCharacterRigSetup>();
		Task->Sequencer = Sequencer;
		Task->Sequence = &Sequence;
		Task->Actor = Creation.MainActor;
		Task->Binding = Creation.MainActorBinding;
		Task->Settings = Settings;
		Task->ResolvedRig = Options.ResolvedControlRigAssetPath;
		Task->RigAsset = Options.PreparedControlRigAsset;
		Task->Resolver = Options.ControlRigResolver;
		Task->PreparedCharacter = Options.ControlRigResolver ? Options.PreparedCharacter : nullptr;
		Task->Progress = Progress;
		Progress->Update(LOCTEXT("PreparingAddedCharacterRig", "Preparing Control Rig..."));
		TRACE_BOOKMARK(TEXT("AnimGenOffline DeferredRigSetup queued Task=%p Binding=%s"), &Task.Get(), *Creation.MainActorBinding.ToString());
		PendingCharacterRigSetups.Add(Task);
		const TWeakPtr<FDeferredCharacterRigSetup> WeakTask = Task;
		Task->Timer = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakTask](float DeltaTime)
		{
			const TSharedPtr<FDeferredCharacterRigSetup> PinnedTask = WeakTask.Pin();
			if (!PinnedTask)
			{
				return false;
			}
			if (PinnedTask->Tick())
			{
				return true;
			}
			PinnedTask->Cancel();
			PendingCharacterRigSetups.Remove(PinnedTask);
			return false;
		}));
	}

	struct FDeferredCharacterCreation
	{
		TWeakPtr<ISequencer> Sequencer;
		TWeakObjectPtr<ULevelSequence> Sequence;
		FAnimGenOfflineAddCharacterOptions Options;
		TSharedPtr<FCharacterAdditionNotification> Progress;
		TStrongObjectPtr<UClass> GeneratorClass;
		TStrongObjectPtr<UObject> SourceAsset;
		FSoftObjectPath SourcePath;
		TSharedPtr<FStreamableHandle> LoadHandle;
		FTSTicker::FDelegateHandle Timer;
		double StartTime = FPlatformTime::Seconds();
		bool bLoadRequested = false;
		bool bStarted = false;
		bool bPreparationStarted = false;
		bool bReadyToCreate = false;

		void Cancel()
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_DeferredCharacterCreationCleanup);
			FTSTicker::GetCoreTicker().RemoveTicker(Timer);
			Timer.Reset();
			if (LoadHandle)
			{
				LoadHandle->CancelHandle();
				LoadHandle.Reset();
			}
			if (Options.ControlRigResolver)
			{
				Options.ControlRigResolver->Cancel();
				Options.ControlRigResolver.Reset();
			}
			Options.PreparedControlRigAsset.Reset();
			Options.PreparedCharacter.Reset();
			GeneratorClass.Reset();
			SourceAsset.Reset();
			Progress.Reset();
			TRACE_BOOKMARK(TEXT("AnimGenOffline DeferredCharacterCreation released Task=%p ElapsedMs=%.3f"), this, (FPlatformTime::Seconds() - StartTime) * 1000.0);
		}

		bool Fail(const FText& Error)
		{
			if (Progress)
			{
				Progress->Finish(SNotificationItem::CS_Fail, Error);
			}
			return false;
		}

		bool Tick()
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_DeferredCharacterCreationTick);
			if (!Progress)
			{
				return false;
			}
			if (!bStarted)
			{
				bStarted = true;
				return true;
			}
			if (FPlatformTime::Seconds() - StartTime >= 60.0)
			{
				return Fail(LOCTEXT("CharacterCreationTimedOut", "Character loading timed out. Try adding the character again after its assets finish loading."));
			}
			if (IsGarbageCollecting())
			{
				return true;
			}
			const TSharedPtr<ISequencer> PinnedSequencer = Sequencer.Pin();
			ULevelSequence* LevelSequence = Sequence.Get();
			if (!PinnedSequencer || !LevelSequence ||
				ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence() != LevelSequence ||
				PinnedSequencer->GetFocusedMovieSceneSequence() != LevelSequence || !PinnedSequencer->IsAllowedToChange())
			{
				return false;
			}
			UMovieScene* MovieScene = LevelSequence->GetMovieScene();
			if (!MovieScene || MovieScene->IsReadOnly())
			{
				return false;
			}
			if (GEditor && GEditor->IsTransactionActive())
			{
				return true;
			}
			if (!bLoadRequested)
			{
				bLoadRequested = true;
				if (!SourcePath.ResolveObject())
				{
					LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(SourcePath);
					if (!LoadHandle)
					{
						return Fail(LOCTEXT("CharacterLoadRequestFailed", "The selected character could not be loaded."));
					}
					return true;
				}
			}
			if (LoadHandle && !LoadHandle->HasLoadCompleted())
			{
				if (LoadHandle->WasCanceled())
				{
					return false;
				}
				return true;
			}
			if (!bPreparationStarted)
			{
				bPreparationStarted = true;
				Progress->Update(FText::Format(LOCTEXT("PreparingAddedCharacter", "Preparing character and skeletal meshes: {0}"),
					FText::FromString(SourcePath.GetAssetName())));
				return true;
			}
			if (!SourceAsset.IsValid())
			{
				SourceAsset.Reset(Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh
					? Options.SkeletalMeshPath.ResolveObject() : Options.ActorClassPath.ResolveClass());
			}
			if (Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh)
			{
				USkeletalMesh* Mesh = Cast<USkeletalMesh>(Options.SkeletalMeshPath.ResolveObject());
				if (!Mesh)
				{
					return Fail(LOCTEXT("CharacterMeshLoadFailed", "The selected skeletal mesh could not be loaded."));
				}
				if (Mesh->IsCompiling())
				{
					Progress->Update(FText::Format(LOCTEXT("CompilingCharacterMesh", "Waiting for skeletal mesh compilation: {0}"),
						FText::FromString(Mesh->GetName())));
					return true;
				}
			}
			else
			{
				if (!Options.ActorClassPath.ResolveClass())
				{
					return Fail(LOCTEXT("CharacterBlueprintLoadFailed", "The selected Actor Blueprint could not be loaded."));
				}
				if (!Options.PreparedCharacter)
				{
					FAnimGenOfflineCharacterSettings Settings;
					Settings.Source = Options.Source;
					Settings.ActorClassPath = Options.ActorClassPath;
					Settings.MainMesh = Options.MainMesh;
					Options.PreparedCharacter = MakeShared<FAnimGenOfflinePreparedCharacter>();
					if (!Options.PreparedCharacter->Prepare(Settings))
					{
						return Fail(Options.PreparedCharacter->GetError());
					}
				}
				if (Options.PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Pending)
				{
					AActor* PreparedActor = Options.PreparedCharacter->GetActor();
					if (PreparedActor)
					{
						TInlineComponentArray<USkeletalMeshComponent*> Components;
						PreparedActor->GetComponents(Components, true);
						for (const USkeletalMeshComponent* Component : Components)
						{
							const USkeletalMesh* Mesh = Component ? Component->GetSkeletalMeshAsset() : nullptr;
							if (Mesh && Mesh->IsCompiling())
							{
								Progress->Update(FText::Format(LOCTEXT("CompilingCharacterMesh", "Waiting for skeletal mesh compilation: {0}"),
									FText::FromString(Mesh->GetName())));
								break;
							}
						}
					}
					Options.PreparedCharacter->Refresh();
					return true;
				}
				if (Options.PreparedCharacter->GetState() != EAnimGenOfflinePreparationState::Ready)
				{
					return Fail(Options.PreparedCharacter->GetError());
				}
				if (Options.MainMesh.IsEmpty())
				{
					Options.MainMesh = Options.PreparedCharacter->GetUnambiguousMainMesh();
					if (Options.MainMesh.IsEmpty())
					{
						return Fail(LOCTEXT("CharacterMainMeshRequired", "Choose a Main Mesh for this character before adding it."));
					}
				}
			}
			if (!bReadyToCreate)
			{
				bReadyToCreate = true;
				Progress->Update(FText::Format(LOCTEXT("CreatingAddedCharacterTracks", "Creating character and Sequencer tracks: {0}"),
					FText::FromString(SourcePath.GetAssetName())));
				return true;
			}
			Options.bDeferCharacterCreation = false;
			FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
			if (AddCharacterWithProgress(Options, Creation, Progress.ToSharedRef()))
			{
				Options.ControlRigResolver.Reset();
				Options.PreparedControlRigAsset.Reset();
				Progress.Reset();
				AActor* CharacterActor = Creation.MainActor.Get();
				if (CharacterActor && GEditor)
				{
					GEditor->MoveViewportCamerasToActor(*CharacterActor, true);
				}
			}
			return false;
		}
	};

	static TArray<TSharedPtr<FDeferredCharacterCreation>> PendingCharacterCreations;

	static void QueueCharacterCreation(
		const TSharedRef<ISequencer>& Sequencer,
		ULevelSequence& Sequence,
		const FAnimGenOfflineAddCharacterOptions& Options,
		const TSharedRef<FCharacterAdditionNotification>& Progress)
	{
		const TSharedRef<FDeferredCharacterCreation> Task = MakeShared<FDeferredCharacterCreation>();
		Task->Sequencer = Sequencer;
		Task->Sequence = &Sequence;
		Task->Options = Options;
		Task->Progress = Progress;
		Task->SourcePath = Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh
			? Options.SkeletalMeshPath : FSoftObjectPath(Options.ActorClassPath.ToString());
		Progress->Update(FText::Format(Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh
			? LOCTEXT("LoadingCharacterMesh", "Loading skeletal mesh and referenced assets: {0}")
			: LOCTEXT("LoadingCharacterBlueprint", "Loading character Blueprint and referenced assets: {0}"),
			FText::FromString(Task->SourcePath.GetAssetName())));
		Task->GeneratorClass.Reset(Options.PoseGeneratorClass.Get());
		Task->SourceAsset.Reset(Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh
			? Options.SkeletalMeshPath.ResolveObject() : Options.ActorClassPath.ResolveClass());
		TRACE_BOOKMARK(TEXT("AnimGenOffline DeferredCharacterCreation queued Task=%p Source=%s"), &Task.Get(),
			Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh ? *Options.SkeletalMeshPath.ToString() : *Options.ActorClassPath.ToString());
		PendingCharacterCreations.Add(Task);
		const TWeakPtr<FDeferredCharacterCreation> WeakTask = Task;
		Task->Timer = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakTask](float DeltaTime)
		{
			const TSharedPtr<FDeferredCharacterCreation> PinnedTask = WeakTask.Pin();
			if (!PinnedTask)
			{
				return false;
			}
			if (PinnedTask->Tick())
			{
				return true;
			}
			PinnedTask->Cancel();
			PendingCharacterCreations.Remove(PinnedTask);
			return false;
		}));
	}

	void FAnimGenOfflineMenuActions::CancelPendingCharacterRigSetups()
	{
		TArray<TSharedPtr<FDeferredCharacterCreation>> PreviousCreations = MoveTemp(PendingCharacterCreations);
		for (const TSharedPtr<FDeferredCharacterCreation>& Task : PreviousCreations)
		{
			if (Task)
			{
				Task->Cancel();
			}
		}
		TArray<TSharedPtr<FDeferredCharacterRigSetup>> PreviousTasks = MoveTemp(PendingCharacterRigSetups);
		for (const TSharedPtr<FDeferredCharacterRigSetup>& Task : PreviousTasks)
		{
			if (Task)
			{
				Task->Cancel();
			}
		}
	}

#if WITH_DEV_AUTOMATION_TESTS
	int32 FAnimGenOfflineMenuActions::GetNumPendingCharacterTasks()
	{
		return PendingCharacterCreations.Num() + PendingCharacterRigSetups.Num();
	}

	void FAnimGenOfflineMenuActions::GetPendingCharacterNotifications(TArray<TSharedPtr<SNotificationItem>>& OutNotifications)
	{
		OutNotifications.Reset();
		for (const TSharedPtr<FDeferredCharacterCreation>& Task : PendingCharacterCreations)
		{
			if (Task && Task->Progress)
			{
				OutNotifications.AddUnique(Task->Progress->GetNotification());
			}
		}
		for (const TSharedPtr<FDeferredCharacterRigSetup>& Task : PendingCharacterRigSetups)
		{
			if (Task && Task->Progress)
			{
				OutNotifications.AddUnique(Task->Progress->GetNotification());
			}
		}
	}
#endif

	static constexpr double BytesPerGB = 1024.0 * 1024.0 * 1024.0;

	// Formats a byte count as "12.3 GB". Zero is meaningful here (no worker holding GPU
	// memory) rather than unavailable, so it renders as a regular value.
	static FText FormatMemoryUsedValue(uint64 UsedBytes)
	{
		const double UsedGB = static_cast<double>(UsedBytes) / BytesPerGB;
		return FText::FromString(FString::Printf(TEXT("%.1f GB"), UsedGB));
	}

	// Reports an action precondition failure both to the AnimGenOffline log and in a modal dialog.
	static void LogAndShowMessage(ELogVerbosity::Type Verbosity, const FText& Message)
	{
		AnimGenOfflineLog(Verbosity, Message.ToString());
		FMessageDialog::Open(EAppMsgType::Ok, Message);
	}

	TSharedPtr<ISequencer> FAnimGenOfflineMenuActions::GetLevelEditorSequencerChecked()
	{
		TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		if (!Sequencer.IsValid())
		{
			LogAndShowMessage(ELogVerbosity::Warning,
				LOCTEXT("NoSequencer", "Failed to find the level editor sequencer. Try opening a level sequence first."));
		}
		return Sequencer;
	}

	// Runs the Create Level Sequence flow: pick an asset location through the save-asset dialog,
	// create the level sequence, and open it in Sequencer. Returns true only when the sequence opened.
	static bool CreateAndOpenLevelSequence();

	// Recursively collects every binding GUID, master track, and sub-folder reachable from Folder.
	// The sets dedupe items reachable through multiple selected folders.
	static void CollectFolderContents(const UMovieSceneFolder& Folder,
	                                  TSet<FGuid>& OutBindings,
	                                  TSet<UMovieSceneTrack*>& OutTracks,
	                                  TSet<UMovieSceneFolder*>& OutSubFolders)
	{
		OutBindings.Append(Folder.GetChildObjectBindings());
		for (UMovieSceneTrack* Track : Folder.GetChildTracks())
		{
			if (Track)
			{
				OutTracks.Add(Track);
			}
		}

		for (UMovieSceneFolder* SubFolder : Folder.GetChildFolders())
		{
			if (SubFolder)
			{
				OutSubFolders.Add(SubFolder);
				CollectFolderContents(*SubFolder, OutBindings, OutTracks, OutSubFolders);
			}
		}
	}

	// Match selected folders through FFolderModelStorageExtension because FFolderModel is not exported.
	// bIncludeTrackAreaSelection includes track area folders. Delete Selected uses only outliner folders.
	static void CollectSelectedOutlinerFolders(ISequencer& Sequencer,
	                                           UMovieScene& MovieScene,
	                                           TSet<UMovieSceneFolder*>& OutFolders,
	                                           bool bIncludeTrackAreaSelection)
	{
		using namespace UE::Sequencer;

		const TSharedPtr<FSequencerEditorViewModel> ViewModel = Sequencer.GetViewModel();
		const TSharedPtr<FSequencerSelection> Selection = ViewModel.IsValid() ? ViewModel->GetSelection() : nullptr;
		const TSharedPtr<FViewModel> RootModel = ViewModel.IsValid() ? ViewModel->GetRootModel() : nullptr;
		const FFolderModelStorageExtension* FolderStorage = RootModel.IsValid()
			? RootModel->CastDynamic<FFolderModelStorageExtension>()
			: nullptr;
		if (!Selection.IsValid() || !FolderStorage)
		{
			return;
		}

		// GetMovieSceneFoldersRecursive adds the root folders themselves as well as their children.
		TArray<UMovieSceneFolder*> AllFolders;
		GetMovieSceneFoldersRecursive(MovieScene.GetRootFolders(), AllFolders);

		TMap<const FViewModel*, UMovieSceneFolder*> ModelToFolder;
		ModelToFolder.Reserve(AllFolders.Num());
		for (UMovieSceneFolder* CandidateFolder : AllFolders)
		{
			if (!CandidateFolder)
			{
				continue;
			}
			const TSharedPtr<FViewModel> CandidateModel = FolderStorage->FindModelForFolder(CandidateFolder);
			if (CandidateModel.IsValid())
			{
				ModelToFolder.Add(CandidateModel.Get(), CandidateFolder);
			}
		}

		for (const FViewModelPtr& OutlinerNode : Selection->Outliner)
		{
			UMovieSceneFolder* const* Found = ModelToFolder.Find(OutlinerNode.Get());
			if (Found && *Found)
			{
				OutFolders.Add(*Found);
			}
		}

		if (!bIncludeTrackAreaSelection)
		{
			return;
		}

		for (const FWeakViewModelPtr& TrackAreaNode : Selection->TrackArea)
		{
			UMovieSceneFolder* const* Found = ModelToFolder.Find(TrackAreaNode.Pin().Get());
			if (Found && *Found)
			{
				OutFolders.Add(*Found);
			}
		}
	}

	// Gathers everything Delete Selected acts on, deduped by GUID/pointer so nothing is deleted twice.
	// Shared by OnDeleteSelected and CanDeleteSelected so the enabled state matches the action.
	static void GatherDeleteSelectedTargets(ISequencer& Sequencer,
	                                        UMovieScene& MovieScene,
	                                        TSet<FGuid>& OutBindingGuids,
	                                        TSet<UMovieSceneTrack*>& OutTracks,
	                                        TSet<UMovieSceneFolder*>& OutFolders)
	{
		using namespace UE::Sequencer;
		check(GEditor);

		// (a) Actor selection, shared between the level viewport and the World Outliner.
		{
			USelection* SelectedActors = GEditor->GetSelectedActors();
			TArray<AActor*> Actors;
			SelectedActors->GetSelectedObjects<AActor>(Actors);
			for (AActor* Actor : Actors)
			{
				if (!Actor)
				{
					continue;
				}

				// The Sequencer's evaluation state handles both possessables (via BindingReferences) and
				// spawnables (via the live spawn-register cache the editor session already populated).
				const FGuid ActorBindingGuid = Sequencer.FindObjectId(*Actor, Sequencer.GetFocusedTemplateID());
				if (ActorBindingGuid.IsValid())
				{
					OutBindingGuids.Add(ActorBindingGuid);
				}
			}
		}

		// (b) Sequencer folder selection, recursively pulling in everything underneath.
		TSet<UMovieSceneFolder*> SelectedFolders;
		CollectSelectedOutlinerFolders(Sequencer, MovieScene, SelectedFolders, /*bIncludeTrackAreaSelection*/ false);
		for (UMovieSceneFolder* SelectedFolder : SelectedFolders)
		{
			OutFolders.Add(SelectedFolder);
			CollectFolderContents(*SelectedFolder, OutBindingGuids, OutTracks, OutFolders);
		}
	}

	static FLevelEditorViewportClient* FindActiveLevelViewportClient(FViewport*& OutViewport)
	{
		OutViewport = GEditor ? GEditor->GetActiveViewport() : nullptr;
		if (GEditor && OutViewport)
		{
			for (FLevelEditorViewportClient* ViewportClient : GEditor->GetLevelViewportClients())
			{
				if (ViewportClient && ViewportClient->Viewport == OutViewport)
				{
					return ViewportClient;
				}
			}
		}

		if (GCurrentLevelEditingViewportClient && GCurrentLevelEditingViewportClient->Viewport)
		{
			OutViewport = GCurrentLevelEditingViewportClient->Viewport;
			return GCurrentLevelEditingViewportClient;
		}
		OutViewport = nullptr;
		return nullptr;
	}

	bool FAnimGenOfflineMenuActions::CaptureCharacterThumbnail(TArray<FColor>& OutBitmap, FText& OutError)
	{
		FViewport* Viewport = nullptr;
		FLevelEditorViewportClient* ViewportClient = FindActiveLevelViewportClient(Viewport);
		if (!ViewportClient || !Viewport)
		{
			OutError = LOCTEXT("NoLevelViewport", "Open and focus a level viewport before capturing a character thumbnail.");
			return false;
		}

		const bool bWasInGameView = ViewportClient->IsInGameView();
		const bool bWereScreenMessagesEnabled = GAreScreenMessagesEnabled;
		FLevelEditorViewportClient* PreviousCurrentViewportClient = GCurrentLevelEditingViewportClient;
		ViewportClient->SetGameView(true);
		GAreScreenMessagesEnabled = false;
		GCurrentLevelEditingViewportClient = nullptr;
		ON_SCOPE_EXIT
		{
			GCurrentLevelEditingViewportClient = PreviousCurrentViewportClient;
			GAreScreenMessagesEnabled = bWereScreenMessagesEnabled;
			ViewportClient->SetGameView(bWasInGameView);
			if (!bWasInGameView)
			{
				ViewportClient->ShowWidget(true);
			}
			Viewport->Draw();
		};

		Viewport->Draw();
		TArray<FColor> ViewportBitmap;
		if (!GetViewportScreenShot(Viewport, ViewportBitmap))
		{
			OutError = LOCTEXT("ViewportReadbackFailed", "Could not read the active level viewport.");
			return false;
		}

		const FIntPoint ViewportSize = Viewport->GetSizeXY();
		const int32 ThumbnailSize = ThumbnailTools::DefaultThumbnailSize;
		FImageUtils::CropAndScaleImage(
			ViewportSize.X,
			ViewportSize.Y,
			ThumbnailSize,
			ThumbnailSize,
			ViewportBitmap,
			OutBitmap);
		for (FColor& Pixel : OutBitmap)
		{
			Pixel.A = 255;
		}
		if (OutBitmap.Num() != ThumbnailSize * ThumbnailSize)
		{
			OutError = LOCTEXT("ThumbnailResizeFailed", "Could not resize the viewport capture for the character thumbnail.");
			return false;
		}
		return true;
	}

	static FGuid ResolveFavoriteActorBinding(UMovieScene& MovieScene, FGuid BindingGuid)
	{
		const int32 MaxParentDepth = MovieScene.GetPossessableCount();
		for (int32 ParentDepth = 0; BindingGuid.IsValid(); ++ParentDepth)
		{
			const FMovieScenePossessable* Possessable = MovieScene.FindPossessable(BindingGuid);
			if (!Possessable || !Possessable->GetParent().IsValid())
			{
				return BindingGuid;
			}
			if (ParentDepth >= MaxParentDepth)
			{
				return FGuid();
			}
			BindingGuid = Possessable->GetParent();
		}
		return FGuid();
	}

	static void AddFavoriteFolderBindings(UMovieScene& MovieScene, const UMovieSceneFolder& Folder, TSet<FGuid>& OutBindings)
	{
		for (const FGuid& BindingGuid : Folder.GetChildObjectBindings())
		{
			OutBindings.Add(ResolveFavoriteActorBinding(MovieScene, BindingGuid));
		}
		for (const UMovieSceneFolder* ChildFolder : Folder.GetChildFolders())
		{
			if (ChildFolder)
			{
				AddFavoriteFolderBindings(MovieScene, *ChildFolder, OutBindings);
			}
		}
	}

	static bool IsFavoriteCharacterSelected(UMovieScene& MovieScene, const FGuid& CharacterBinding, const TSet<FGuid>& SelectedBindings)
	{
		if (SelectedBindings.Contains(CharacterBinding))
		{
			return true;
		}
		const FMovieSceneBinding* Binding = MovieScene.FindBinding(CharacterBinding);
		if (!Binding)
		{
			return false;
		}
		for (const UMovieSceneTrack* Track : Binding->GetTracks())
		{
			const UMovieScene3DAttachTrack* AttachTrack = Cast<UMovieScene3DAttachTrack>(Track);
			if (!AttachTrack)
			{
				continue;
			}
			for (const UMovieSceneSection* Section : AttachTrack->GetAllSections())
			{
				const UMovieScene3DAttachSection* AttachSection = Cast<UMovieScene3DAttachSection>(Section);
				if (AttachSection && SelectedBindings.Contains(ResolveFavoriteActorBinding(MovieScene, AttachSection->GetConstraintBindingID().GetGuid())))
				{
					return true;
				}
			}
		}
		return false;
	}

	FName FAnimGenOfflineMenuActions::FindSelectedCharacterFavoriteId()
	{
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		const UMovieSceneSequence* Sequence = Sequencer.IsValid() ? Sequencer->GetFocusedMovieSceneSequence() : nullptr;
		UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!GEditor || !Sequencer.IsValid() || !MovieScene)
		{
			return NAME_None;
		}

		const UMovieScene& ConstMovieScene = *MovieScene;
		const int32 NumBindings = ConstMovieScene.GetBindings().Num();
		TSet<FGuid> SelectedBindings;
		SelectedBindings.Reserve(NumBindings);
		const auto AddActorBinding = [MovieScene, &Sequencer, &SelectedBindings](AActor* Actor)
			{
				if (!Actor)
				{
					return;
				}
				const FGuid BindingGuid = FAnimGenOfflineEditorHelpers::GetBindingGuidForActor(*Sequencer, Actor);
				if (BindingGuid.IsValid())
				{
					SelectedBindings.Add(ResolveFavoriteActorBinding(*MovieScene, BindingGuid));
				}
			};
		bool bHasExplicitSelection = false;
		FControlRigEditMode* RigEditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
		if (RigEditMode)
		{
			for (const TWeakObjectPtr<UControlRig>& WeakRig : RigEditMode->GetControlRigs())
			{
				UControlRig* Rig = WeakRig.Get();
				if (!Rig || !RigEditMode->AreRigElementsSelected(static_cast<uint32>(ERigElementType::Control), Rig))
				{
					continue;
				}
				bHasExplicitSelection = true;
				const TSharedPtr<IControlRigObjectBinding> ObjectBinding = Rig->GetObjectBinding();
				UObject* BoundObject = ObjectBinding.IsValid() ? ObjectBinding->GetBoundObject() : nullptr;
				const UActorComponent* Component = Cast<UActorComponent>(BoundObject);
				AddActorBinding(Component ? Component->GetOwner() : Cast<AActor>(BoundObject));
			}
		}

		if (!bHasExplicitSelection)
		{
			TArray<FGuid> BindingGuids;
			Sequencer->GetSelectedObjects(BindingGuids);
			for (const FGuid& BindingGuid : BindingGuids)
			{
				SelectedBindings.Add(ResolveFavoriteActorBinding(*MovieScene, BindingGuid));
			}
			TSet<UMovieSceneFolder*> SelectedFolders;
			CollectSelectedOutlinerFolders(*Sequencer, *MovieScene, SelectedFolders, /*bIncludeTrackAreaSelection*/ true);
			for (UMovieSceneFolder* Folder : SelectedFolders)
			{
				AddFavoriteFolderBindings(*MovieScene, *Folder, SelectedBindings);
			}

			const TSharedPtr<UE::Sequencer::FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
			const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = ViewModel.IsValid() ? ViewModel->GetSelection() : nullptr;
			bHasExplicitSelection = !BindingGuids.IsEmpty() ||
				(Selection.IsValid() && (Selection->Outliner.Num() > 0 || Selection->TrackArea.Num() > 0 || Selection->KeySelection.Num() > 0));
		}

		if (!bHasExplicitSelection)
		{
			TArray<UActorComponent*> Components;
			GEditor->GetSelectedComponents()->GetSelectedObjects<UActorComponent>(Components);
			TArray<AActor*> Actors;
			GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(Actors);
			bHasExplicitSelection = !Components.IsEmpty() || !Actors.IsEmpty();
			for (const UActorComponent* Component : Components)
			{
				AddActorBinding(Component->GetOwner());
			}
			if (Components.IsEmpty())
			{
				for (AActor* Actor : Actors)
				{
					AddActorBinding(Actor);
				}
			}
		}
		if (bHasExplicitSelection && SelectedBindings.IsEmpty())
		{
			return NAME_None;
		}

		TArray<UAnimGenOfflineGeneratorSection*> GeneratorSections;
		GeneratorSections.Reserve(NumBindings);
		FAnimGenOfflineEditorHelpers::CollectAllGeneratorSections(*Sequencer, GeneratorSections);
		FName SelectedFavoriteId;
		for (const UAnimGenOfflineGeneratorSection* Section : GeneratorSections)
		{
			const FGuid CharacterBinding = ResolveFavoriteActorBinding(*MovieScene, Section->GetBindingGuid());
			if (bHasExplicitSelection && !IsFavoriteCharacterSelected(*MovieScene, CharacterBinding, SelectedBindings))
			{
				continue;
			}
			const FName FavoriteId = Section->GetSourceCharacterFavoriteId();
			if (FavoriteId.IsNone())
			{
				continue;
			}
			if (!SelectedFavoriteId.IsNone() && SelectedFavoriteId != FavoriteId)
			{
				return NAME_None;
			}
			SelectedFavoriteId = FavoriteId;
		}
		return SelectedFavoriteId;
	}
	void FAnimGenOfflineMenuActions::OnAddCharacter()
	{
		// Without an open level sequence, offer the Create Level Sequence flow before opening the character picker.
		ULevelSequence* LevelSequence = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence();
		if (!LevelSequence)
		{
			const FText Question = LOCTEXT("NoLevelSequenceCreatePrompt",
				"Adding a character requires an open level sequence.\nDo you want to create a new level sequence now?");
			if (FMessageDialog::Open(EAppMsgType::YesNo, Question) != EAppReturnType::Yes)
			{
				return;
			}
			if (!CreateAndOpenLevelSequence())
			{
				return;
			}
			LevelSequence = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence();
			if (!LevelSequence)
			{
				LogAndShowMessage(ELogVerbosity::Warning,
					LOCTEXT("NoLevelSequence", "No level sequence is currently open. Open a level sequence first."));
				return;
			}
		}

		const TSharedPtr<ISequencer> Sequencer = GetLevelEditorSequencerChecked();
		if (!Sequencer.IsValid())
		{
			return;
		}
		UMovieScene* MovieScene = LevelSequence->GetMovieScene();
		if (!MovieScene || MovieScene->IsReadOnly())
		{
			LogAndShowMessage(ELogVerbosity::Warning, LOCTEXT("ReadOnlyMovieScene", "The current level sequence is read-only."));
			return;
		}

		SAnimGenOfflineAddCharacterDialog::ShowAddCharacterDialog(
			SAnimGenOfflineAddCharacterDialog::FOnAddCharacter::CreateLambda([](const FAnimGenOfflineAddCharacterOptions& Options)
				{
					FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput CreationOutput;
					if (!AddCharacter(Options, CreationOutput))
					{
						return false;
					}
					if (AActor* CharacterActor = CreationOutput.MainActor.Get())
					{
						GEditor->MoveViewportCamerasToActor(*CharacterActor, /*bActiveViewportOnly*/ true);
					}
					return true;
				}), FindSelectedCharacterFavoriteId());
	}

	bool FAnimGenOfflineMenuActions::AddCharacter(const FAnimGenOfflineAddCharacterOptions& Options,
	                                              FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput& OutCreation)
	{
		return AddCharacterWithProgress(Options, OutCreation, MakeShared<FCharacterAdditionNotification>());
	}

	static bool AddCharacterWithProgress(const FAnimGenOfflineAddCharacterOptions& Options,
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput& OutCreation,
		const TSharedRef<FCharacterAdditionNotification>& Progress)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_CreateCharacter);
		const auto ReportCreationError = [bNonModal = Options.bDeferControlRigSetup, Progress](ELogVerbosity::Type Verbosity, const FText& Error)
		{
			Progress->Finish(SNotificationItem::CS_Fail, Error);
			if (bNonModal)
			{
				AnimGenOfflineLog(Verbosity, Error.ToString());
			}
			else
			{
				LogAndShowMessage(Verbosity, Error);
			}
		};
		ULevelSequence* LevelSequence = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence();
		if (!LevelSequence)
		{
			ReportCreationError(ELogVerbosity::Warning,
				LOCTEXT("NoLevelSequence", "No level sequence is currently open. Open a level sequence first."));
			return false;
		}
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineMenuActions::GetLevelEditorSequencerChecked();
		if (!Sequencer.IsValid())
		{
			Progress->Finish(SNotificationItem::CS_Fail, LOCTEXT("CharacterSequencerUnavailable", "The character could not be added because Sequencer is unavailable."));
			return false;
		}
		UMovieScene* MovieScene = LevelSequence->GetMovieScene();
		if (!MovieScene || MovieScene->IsReadOnly())
		{
			ReportCreationError(ELogVerbosity::Warning, LOCTEXT("ReadOnlyMovieScene", "The current level sequence is read-only."));
			return false;
		}

		if (Options.bDeferCharacterCreation)
		{
			OutCreation = FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput();
			QueueCharacterCreation(Sequencer.ToSharedRef(), *LevelSequence, Options, Progress);
			return true;
		}

		if (Options.Source != EAnimGenOfflineCharacterSource::SkeletalMesh &&
			(!Options.PreparedCharacter || Options.PreparedCharacter->GetState() != EAnimGenOfflinePreparationState::Ready || !Options.PreparedCharacter->GetActor()))
		{
			ReportCreationError(ELogVerbosity::Error, LOCTEXT("CharacterSourceNotReady", "Character setup is not ready. Select the character source again and wait for setup to complete."));
			return false;
		}

		// Create the generator once with the transient package as outer. The helpers reparent it under
		// the section it creates. RF_Transactional makes its property mutations participate in undo.
		UAnimGenOfflinePoseGenerator* PoseGenerator = nullptr;
		if (Options.PoseGeneratorClass)
		{
			PoseGenerator = NewObject<UAnimGenOfflinePoseGenerator>(GetTransientPackage(), Options.PoseGeneratorClass);
			if (!PoseGenerator)
			{
				ReportCreationError(ELogVerbosity::Error, LOCTEXT("FailedToCreateGenerator", "Failed to instantiate the selected generator."));
				return false;
			}
			PoseGenerator->SetFlags(RF_Transactional);
		}

		USkeletalMesh* SkeletalMesh = nullptr;
		if (Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh)
		{
			SkeletalMesh = Cast<USkeletalMesh>(Options.bDeferControlRigSetup
				? Options.SkeletalMeshPath.ResolveObject() : Options.SkeletalMeshPath.TryLoad());
		}
		else if (Options.PreparedCharacter)
		{
			AActor* PreparedActor = Options.PreparedCharacter->GetActor();
			USkeletalMeshComponent* Component = PreparedActor ? Options.MainMesh.ResolveComponent(*PreparedActor) : nullptr;
			SkeletalMesh = Component ? Component->GetSkeletalMeshAsset() : nullptr;
		}
		if (!SkeletalMesh && Options.Source == EAnimGenOfflineCharacterSource::SkeletalMesh)
		{
			ReportCreationError(ELogVerbosity::Error, LOCTEXT("FailedToLoadSelectedMesh", "Select a valid skeletal mesh before adding a character."));
			return false;
		}

		const UAnimGenOfflineEditorSettings* Settings = GetDefault<UAnimGenOfflineEditorSettings>();
		const FColor SplineColor = Settings
			? Settings->GetDefaultSplineColor()
			: FColor::White;

		const FString SequencerFolderName = TEXT("AnimGenOffline Character");
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput CreationInput;
		CreationInput.SkeletalMesh = SkeletalMesh;
		CreationInput.PreparedActor = Options.PreparedCharacter ? Options.PreparedCharacter->GetActor() : nullptr;
		CreationInput.MainMesh = Options.MainMesh;
		CreationInput.FolderName = SequencerFolderName;
		CreationInput.bAutoSelect = true;
		CreationInput.bAutoExpandFolder = true;
		CreationInput.bUseSplinePointRotation = false;
		CreationInput.bSpawnable = true;
		CreationInput.SplineColor = SplineColor;
		CreationInput.PoseGenerator = PoseGenerator;
		CreationInput.bCreateDefaultPoseGenerator = false;
		CreationInput.bCreateSpline = Options.bCreateSpline;
		CreationInput.bAddTransformTrack = Options.bAddTransformTrack;
		CreationInput.bSetupLayeredControlRig = Options.bSetupLayeredControlRig && !Options.bDeferControlRigSetup;
		CreationInput.ControlRigAssetPath = Options.ControlRigAssetPath;

		FAnimGenOfflineCharacterSettings CharacterSettings;
		CharacterSettings.Source = Options.Source;
		CharacterSettings.ActorClassPath = Options.ActorClassPath;
		CharacterSettings.MainMesh = Options.MainMesh;
		CharacterSettings.RigSelection = Options.RigSelection;
		CharacterSettings.ControlRigAssetPath = Options.ControlRigAssetPath;
		CharacterSettings.SkeletalMeshPath = Options.SkeletalMeshPath;
		CharacterSettings.PoseGeneratorClass = FSoftClassPath(Options.PoseGeneratorClass.Get());
		CharacterSettings.ForwardRetargeterPath = Options.ForwardRetargeterPath;
		CharacterSettings.ReverseRetargeterPath = Options.ReverseRetargeterPath;
		CharacterSettings.bCreateSpline = Options.bCreateSpline;
		CharacterSettings.bAddTransformTrack = Options.bAddTransformTrack;
		CharacterSettings.bSetupLayeredControlRig = Options.bSetupLayeredControlRig;
		CreationInput.CharacterSettings.InitializeAs<FAnimGenOfflineCharacterSettings>(CharacterSettings);
		if (Options.bSetupLayeredControlRig && !Options.bDeferControlRigSetup &&
			!ResolveCharacterControlRig(CharacterSettings, CreationInput.PreparedActor, CreationInput.ControlRigAssetPath, CreationInput.Error))
		{
			ReportCreationError(ELogVerbosity::Error, CreationInput.Error);
			return false;
		}

		// A transaction of the caller is never canceled, because that would cancel the edits the caller made before this call.
		const bool bJoinsCallerTransaction = GEditor && GEditor->IsTransactionActive();
		FScopedTransaction Transaction(
			AddCharacterTransactionContext,
			LOCTEXT("AddAnimGenOfflineCharacter", "Add AnimGenOffline Character"),
			LevelSequence);
		if (!FAnimGenOfflineEditorHelpers::CreateCharacter(CreationInput, OutCreation))
		{
			if (!bJoinsCallerTransaction)
			{
				Transaction.Cancel();
			}
			ReportCreationError(ELogVerbosity::Error, CreationInput.Error.IsEmpty() ? LOCTEXT("FailedToCreateCharacter", "Failed to create the character.") : CreationInput.Error);
			return false;
		}
		if (UAnimGenOfflineGeneratorSection* GeneratorSection = OutCreation.GeneratorSection.Get())
		{
			GeneratorSection->SetSourceCharacterFavoriteId(Options.CharacterFavoriteId);
			GeneratorSection->GetRetargeter() = TSoftObjectPtr<UIKRetargeter>(Options.ForwardRetargeterPath);
			GeneratorSection->GetReverseRetargeter() = TSoftObjectPtr<UIKRetargeter>(Options.ReverseRetargeterPath);
		}
		UE_LOGFMT(LogAnimGenOffline, Display, "Character created successfully.");
		if (Options.bDeferControlRigSetup)
		{
			if (Options.bSetupLayeredControlRig)
			{
				QueueCharacterRigSetup(Sequencer.ToSharedRef(), *LevelSequence, OutCreation, CharacterSettings, Options, Progress);
			}
			else
			{
				Progress->Finish(SNotificationItem::CS_Success, LOCTEXT("CharacterAdditionReady", "Character and Sequencer tracks are ready."));
			}
			return true;
		}

		// Build the retargeters now rather than on the first details-panel draw, so a mesh the auto
		// characterizer cannot handle is reported while the user is still thinking about the mesh choice.
		if (UAnimGenOfflineGeneratorSection* GeneratorSection = OutCreation.GeneratorSection.Get(); GeneratorSection && GeneratorSection->GetPoseGenerator())
		{
			const FAnimGenOfflineRetargetPair* RetargetPair = GetRetargetPairForSection(*GeneratorSection);
			if (RetargetPair && !RetargetPair->bIsValid)
			{
				FAnimGenOfflineEditorHelpers::ShowNotification(
					LOCTEXT("CharacterNeedsRetargeter", "Character needs an IK Retargeter"),
					RetargetPair->FailureReason,
					SNotificationItem::CS_Fail);
			}
		}
		Progress->Finish(SNotificationItem::CS_Success, LOCTEXT("CharacterAdditionReady", "Character and Sequencer tracks are ready."));
		return true;
	}

	void FAnimGenOfflineMenuActions::OnGenerateAllAnimations()
	{
		const TSharedPtr<ISequencer> Sequencer = GetLevelEditorSequencerChecked();
		if (!Sequencer.IsValid())
		{
			return;
		}

		FAnimGenOfflineEditorHelpers::GenerateAllAnimations(*Sequencer);
	}

	void FAnimGenOfflineMenuActions::OnExportAllAnimations()
	{
		const TSharedPtr<ISequencer> Sequencer = GetLevelEditorSequencerChecked();
		if (!Sequencer.IsValid())
		{
			return;
		}

		FAnimGenOfflineEditorHelpers::ExportAllAnimations(*Sequencer);
	}

	bool FAnimGenOfflineMenuActions::CanDeleteSelected()
	{
		if (!GEditor)
		{
			return false;
		}

		// Silent variant of the OnDeleteSelected preconditions, since this runs as a menu CanExecute.
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		if (!Sequencer.IsValid())
		{
			return false;
		}
		const ULevelSequence* LevelSequence = Cast<ULevelSequence>(Sequencer->GetFocusedMovieSceneSequence());
		UMovieScene* MovieScene = LevelSequence ? LevelSequence->GetMovieScene() : nullptr;
		if (!MovieScene)
		{
			return false;
		}

		TSet<FGuid> BindingGuidsToDelete;
		TSet<UMovieSceneTrack*> TracksToDelete;
		TSet<UMovieSceneFolder*> FoldersToDelete;
		GatherDeleteSelectedTargets(*Sequencer, *MovieScene, BindingGuidsToDelete, TracksToDelete, FoldersToDelete);

		return !BindingGuidsToDelete.IsEmpty() || !TracksToDelete.IsEmpty() || !FoldersToDelete.IsEmpty();
	}

	void FAnimGenOfflineMenuActions::OnDeleteSelected()
	{
		check(GEditor);

		const TSharedPtr<ISequencer> Sequencer = GetLevelEditorSequencerChecked();
		if (!Sequencer.IsValid())
		{
			return;
		}

		const ULevelSequence* LevelSequence = Cast<ULevelSequence>(Sequencer->GetFocusedMovieSceneSequence());
		UMovieScene* MovieScene = LevelSequence ? LevelSequence->GetMovieScene() : nullptr;
		if (!MovieScene)
		{
			return;
		}

		TSet<FGuid> BindingGuidsToDelete;
		TSet<UMovieSceneTrack*> TracksToDelete;
		TSet<UMovieSceneFolder*> FoldersToDelete;
		GatherDeleteSelectedTargets(*Sequencer, *MovieScene, BindingGuidsToDelete, TracksToDelete, FoldersToDelete);
		DeleteBindingsTracksAndFolders(*Sequencer, *MovieScene, BindingGuidsToDelete, TracksToDelete, FoldersToDelete);
	}

	bool FAnimGenOfflineMenuActions::DeleteBindingsTracksAndFolders(ISequencer& Sequencer, UMovieScene& MovieScene, const TSet<FGuid>& BindingGuids,
		const TSet<UMovieSceneTrack*>& Tracks, const TSet<UMovieSceneFolder*>& Folders)
	{
		if (BindingGuids.IsEmpty() && Tracks.IsEmpty() && Folders.IsEmpty())
		{
			return false;
		}

		// Open the transaction only after we know there's something to delete. The Modify() below covers
		// RemoveRootFolder, which (unlike the other Remove* calls) doesn't Modify() itself, so undo would miss it.
		const bool bJoinsCallerTransaction = GEditor && GEditor->IsTransactionActive();
		FScopedTransaction Transaction(LOCTEXT("DeleteAnimGenOfflineSelected", "Delete Selected"));
		MovieScene.Modify();

		bool bAnythingRemoved = false;

		for (const FGuid& BindingGuid : BindingGuids)
		{
			bAnythingRemoved |= FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(Sequencer, MovieScene, BindingGuid);
		}

		// Folder-level master tracks (tracks not attached to any binding).
		for (UMovieSceneTrack* Track : Tracks)
		{
			if (Track && MovieScene.RemoveTrack(*Track))
			{
				bAnythingRemoved = true;
			}
		}

		// Remove the folders themselves. Try the root-folder list first. If the folder isn't a
		// root it must be a sub-folder, so locate its parent in the movie scene tree and detach.
		TArray<UMovieSceneFolder*> AllFolders;
		if (!Folders.IsEmpty())
		{
			GetMovieSceneFoldersRecursive(MovieScene.GetRootFolders(), AllFolders);
		}
		for (UMovieSceneFolder* FolderToDelete : Folders)
		{
			if (!FolderToDelete)
			{
				continue;
			}
			if (MovieScene.RemoveRootFolder(FolderToDelete) > 0)
			{
				bAnythingRemoved = true;
				continue;
			}

			for (UMovieSceneFolder* Candidate : AllFolders)
			{
				if (Candidate && Candidate->GetChildFolders().Contains(FolderToDelete))
				{
					Candidate->RemoveChildFolder(FolderToDelete);
					bAnythingRemoved = true;
					break;
				}
			}
		}

		if (bAnythingRemoved)
		{
			Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::Unknown);
		}
		else if (!bJoinsCallerTransaction)
		{
			// Nothing was removed, so the empty transaction is dropped. One a caller opened is left alone, because
			// canceling inside it would cancel the edits the caller made before this call.
			Transaction.Cancel();
		}
		Sequencer.NotifyBindingsChanged();
		return bAnythingRemoved;
	}

	UFactory* FAnimGenOfflineMenuActions::FindLevelSequenceFactory()
	{
		// ULevelSequenceFactoryNew is in LevelSequenceEditor's private includes, so resolve it by class
		// metadata (SupportedClass + CanCreateNew), as LevelSequenceEditorModule does for its toolbar.
		for (TObjectIterator<UClass> ClassIterator; ClassIterator; ++ClassIterator)
		{
			UClass* CandidateClass = *ClassIterator;
			if (!CandidateClass->IsChildOf(UFactory::StaticClass()) || CandidateClass->HasAnyClassFlags(CLASS_Abstract))
			{
				continue;
			}
			UFactory* CandidateFactory = Cast<UFactory>(CandidateClass->GetDefaultObject());
			if (CandidateFactory
				&& CandidateFactory->CanCreateNew()
				&& CandidateFactory->ImportPriority >= 0
				&& CandidateFactory->SupportedClass == ULevelSequence::StaticClass())
			{
				return CandidateFactory;
			}
		}
		return nullptr;
	}

	bool CreateAndOpenLevelSequence()
	{
		UFactory* LevelSequenceFactory = FAnimGenOfflineMenuActions::FindLevelSequenceFactory();
		if (!LevelSequenceFactory)
		{
			LogAndShowMessage(ELogVerbosity::Error, LOCTEXT("FailedToFindLevelSequenceFactory",
				"Failed to locate a Level Sequence factory. Make sure the LevelSequenceEditor plugin is enabled."));
			return false;
		}

		// Seed the dialog with the most-recently-used new-asset directory so back-to-back creates don't
		// reset to /Game. We drive CreateModalSaveAssetDialog ourselves only to override its dialog title.
		FString InitialPath = TEXT("/Game");
		{
			const FString LastNewAssetDir = FEditorDirectories::Get().GetLastDirectory(ELastDirectory::NEW_ASSET);
			FString ConvertedPath;
			if (!LastNewAssetDir.IsEmpty() && FPackageName::TryConvertFilenameToLongPackageName(LastNewAssetDir, ConvertedPath))
			{
				InitialPath = ConvertedPath;
			}
		}

		FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
		FString DefaultPackageName;
		FString DefaultAssetName;
		AssetToolsModule.Get().CreateUniqueAssetName(InitialPath / TEXT("NewLevelSequence"), TEXT(""),
			DefaultPackageName, DefaultAssetName);

		FSaveAssetDialogConfig SaveAssetDialogConfig;
		SaveAssetDialogConfig.DialogTitleOverride = LOCTEXT("CreateLevelSequenceDialogTitle", "Create Level Sequence");
		SaveAssetDialogConfig.DefaultPath = InitialPath;
		SaveAssetDialogConfig.DefaultAssetName = DefaultAssetName;
		SaveAssetDialogConfig.ExistingAssetPolicy = ESaveAssetDialogExistingAssetPolicy::AllowButWarn;
		SaveAssetDialogConfig.AssetClassNames.Add(ULevelSequence::StaticClass()->GetClassPathName());

		FContentBrowserModule& ContentBrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
		const FString SaveObjectPath = ContentBrowserModule.Get().CreateModalSaveAssetDialog(SaveAssetDialogConfig);
		if (SaveObjectPath.IsEmpty())
		{
			return false;
		}

		const FString SavePackageName = FPackageName::ObjectPathToPackageName(SaveObjectPath);
		const FString SavePackagePath = FPaths::GetPath(SavePackageName);
		const FString SaveAssetName = FPaths::GetBaseFilename(SavePackageName);
		FEditorDirectories::Get().SetLastDirectory(ELastDirectory::NEW_ASSET, SavePackagePath);

		// CreateAsset only creates the in-memory package. The user must save manually.
		UObject* NewAsset = AssetToolsModule.Get().CreateAsset(SaveAssetName, SavePackagePath, ULevelSequence::StaticClass(), LevelSequenceFactory);
		if (!NewAsset)
		{
			// CanCreateAsset already surfaced any user-facing error.
			return false;
		}

		if (UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr)
		{
			return AssetEditorSubsystem->OpenEditorForAsset(NewAsset);
		}
		return false;
	}

	void FAnimGenOfflineMenuActions::OnCreateLevelSequence()
	{
		CreateAndOpenLevelSequence();
	}

	FText FAnimGenOfflineMenuActions::GetVramUsedValueText()
	{
		const FAnimGenOfflineWorkerPool* WorkerPool = FAnimGenOfflineModule::GetWorkerPool();
		const uint64 WorkerVideoBytes = WorkerPool != nullptr ? WorkerPool->GetGpuMemoryUsedBytes() : 0;

		// The RHI reports this process's own VRAM usage, because DXGI's CurrentUsage is per-process, so
		// the workers have to be added in by hand to get a figure that covers the whole tool.
		FRHIMemoryStats MemoryStats;
		if (GDynamicRHI != nullptr)
		{
			RHIGetMemoryStats(MemoryStats);
		}

		const uint64 EditorVideoBytes = MemoryStats.IsValid() ? MemoryStats.UsedLocal : 0;
		return FormatMemoryUsedValue(EditorVideoBytes + WorkerVideoBytes);
	}

	void FAnimGenOfflineMenuActions::OnOpenAnimGenOfflineSettings()
	{
		CancelPendingSettingsSelection();
		// Opening preferences can refresh the registered settings, so select the page again after the window initializes.
		ISettingsModule* SettingsModule = FModuleManager::LoadModulePtr<ISettingsModule>("Settings");
		if (!SettingsModule)
		{
			AnimGenOfflineLog(ELogVerbosity::Warning,
				TEXT("Settings module is not available; cannot open Editor Preferences."));
			return;
		}
		const UAnimGenOfflineEditorSettings* Settings = GetDefault<UAnimGenOfflineEditorSettings>();
		if (!Settings)
		{
			return;
		}
		SettingsModule->ShowViewer(Settings->GetContainerName(), Settings->GetCategoryName(), Settings->GetSectionName());
		const TSharedPtr<SDockTab> SettingsTab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(FName("EditorSettings")));
		if (!SettingsTab)
		{
			return;
		}
		PendingSettingsTab = SettingsTab;
		PendingSettingsTimer = SettingsTab->RegisterActiveTimer(0.0f, FWidgetActiveTimerDelegate::CreateLambda([](double CurrentTime, float DeltaTime)
		{
			PendingSettingsTab.Reset();
			PendingSettingsTimer.Reset();
			ISettingsModule* ActiveSettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings");
			const UAnimGenOfflineEditorSettings* ActiveSettings = GetDefault<UAnimGenOfflineEditorSettings>();
			if (ActiveSettingsModule && ActiveSettings)
			{
				ActiveSettingsModule->ShowViewer(ActiveSettings->GetContainerName(), ActiveSettings->GetCategoryName(), ActiveSettings->GetSectionName());
			}
			return EActiveTimerReturnType::Stop;
		}));
	}

	void FAnimGenOfflineMenuActions::CancelPendingSettingsSelection()
	{
		const TSharedPtr<SDockTab> SettingsTab = PendingSettingsTab.Pin();
		const TSharedPtr<FActiveTimerHandle> SettingsTimer = PendingSettingsTimer.Pin();
		PendingSettingsTab.Reset();
		PendingSettingsTimer.Reset();
		if (SettingsTab && SettingsTimer)
		{
			SettingsTab->UnRegisterActiveTimer(SettingsTimer.ToSharedRef());
		}
	}

} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
