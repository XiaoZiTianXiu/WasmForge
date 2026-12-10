// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineModule.h"
#include "AnimGenOfflineFavoriteThumbnailLoader.h"
#include "AnimGenOfflineCharacterCandidateFilter.h"
#include "AnimGenOfflineSequencerCustomization.h"
#include "LevelSequenceEditorModule.h"
#include "AnimGenOfflineAnimationCacheManager.h"
#include "AnimGenOfflineActorTabMenu.h"
#include "AnimGenOfflineAnimTrajectoryBatchImporter.h"
#include "AnimGenOfflineBatchImportSettings.h"
#include "AnimGenOfflineCommands.h"
#include "AnimGenOfflineEdMode.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineGenerationManager.h"
#include "AnimGenOfflineGeneratorTrackEditor.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineWorkerProcess.h"
#include "AnimGenOfflineStyle.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineRetargeting.h"
#include "SAnimGenOfflineBatchImportWindow.h"
#include "SAnimGenOfflineSimpleViewProgress.h"
#include "SimpleView/SequencerSimpleViewExtender.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineMixerMenuProvider.h"
#include "AnimGenOfflineSplineBakeHelper.h"
#include "MovieSceneToolsModule.h"
#include "Features/IModularFeatures.h"
#include "Misc/Optional.h"
#include "Scripting/AnimGenOfflineMixerExtensions.h"
#include "ToolsetCore/ToolsetRegistration.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "EditMode/ControlRigEditMode.h"
#include "EditorModeManager.h"
#include "EditorModeRegistry.h"
#include "Framework/Application/SlateApplication.h"
#include "ISinglePropertyView.h"
#include "LevelSequence.h"
#include "Misc/CoreDelegates.h"
#include "Framework/Commands/UICommandList.h"
#include "Layout/Visibility.h"
#include "LevelEditor.h"
#include "PropertyEditorModule.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "ScopedTransaction.h"
#include "SequencerToolMenuContext.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateIconFinder.h"
#include "UObject/UnrealType.h"
#include "MovieSceneAnimMixerEditor/Private/MovieSceneAnimationMixerTrackEditor.h"
#include "MessageLogModule.h"
#include "ToolMenus.h"
#include "Widgets/Text/STextBlock.h"
#include "Engine/SkeletalMesh.h"
#include "UObject/UObjectIterator.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Tests/AnimGenOfflineTestFixtures.h"
#endif

#define LOCTEXT_NAMESPACE "FAnimGenOfflineModule"

namespace UE::AnimGenOffline::Private
{
	// Offers the animation mixer scripting functions as tools while the module is loaded. Held here rather than on the
	// module so its public header does not need the toolset types.
	TOptional<UE::Toolset::FToolsetRegistration> MixerExtensionsToolsetRegistration;
}

namespace UE::AnimGenOffline
{
	void FAnimGenOfflineModule::RegisterSequencerCustomization()
	{
		if (!SequencerCustomizationHandle.IsValid())
		{
			if (ILevelSequenceEditorModule* LevelSequenceEditorModule = FModuleManager::GetModulePtr<ILevelSequenceEditorModule>("LevelSequenceEditor"))
			{
				SequencerCustomizationHandle = LevelSequenceEditorModule->RegisterAdditionalLevelSequenceEditorCustomization(
					FOnGetSequencerCustomizationInstance::CreateStatic(&CreateAnimGenOfflineSequencerCustomization));
			}
		}
	}

	void FAnimGenOfflineModule::StartupModule()
	{
#if WITH_DEV_AUTOMATION_TESTS
		const auto IsGeneratorTest = [this]()
		{
			const FString TestPath = FAutomationTestFramework::Get().GetCurrentTestFullPath();
			const int32 NamespaceEnd = TestPath.Find(TEXT("."));
			if (NamespaceEnd == INDEX_NONE)
			{
				return false;
			}
			const FStringView TestNamespace = Tests::GetTestPluginNamespace(TestPath);
			const FName ScriptPackageName(*(TEXT("/Script/") + FString(TestNamespace)));
			return TestNamespace == TEXT("AnimGenOffline") || Registry.IsPoseGeneratorModule(ScriptPackageName);
		};
		TestMemoryStartHandle = FAutomationTestFramework::Get().OnTestStartEvent.AddLambda([this, IsGeneratorTest](FAutomationTestBase* Test)
		{
			if (IsGeneratorTest())
			{
				bTestMemoryCleanupPending = true;
				Tests::BeginTestMemoryTracking();
			}
		});
		TestMemoryCleanupHandle = FAutomationTestFramework::Get().PostTestingEvent.AddLambda([IsGeneratorTest]()
		{
			if (IsGeneratorTest())
			{
				Tests::ReleaseTestMemory();
			}
		});
		TestSessionCleanupHandle = FAutomationTestFramework::Get().OnAfterAllTestsEvent.AddLambda([this]()
		{
			if (bTestMemoryCleanupPending && Tests::ReleaseTestMemory(true))
			{
				bTestMemoryCleanupPending = false;
			}
		});
#endif

		FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");
		MessageLogModule.RegisterLogListing("AnimGenOffline", FText::FromString("AnimGen Offline"));
		RegisterTransactionListener();
		if (!TransactionBuffer.IsValid())
		{
			PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddRaw(
				this, &FAnimGenOfflineModule::RegisterTransactionListener);
		}

		// Register the shared draw toggles as global settings, backed by the per-user state object. The
		// viewport Animation menu shows whichever of these the generators in the open sequence list.
		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		Registry.RegisterGlobalSetting(GlobalSettingIds::DrawFootContacts, UserState,
			UAnimGenOfflineEditorUserState::GetDrawFootContactsPropertyName());
		Registry.RegisterGlobalSetting(GlobalSettingIds::DrawTargetPoses, UserState,
			UAnimGenOfflineEditorUserState::GetDrawTargetPosesPropertyName());
		Registry.RegisterGlobalSetting(GlobalSettingIds::DrawTargetTransforms, UserState,
			UAnimGenOfflineEditorUserState::GetDrawTargetTransformsPropertyName());
		Registry.RegisterGlobalSetting(GlobalSettingIds::DrawGeneratedTrajectory, UserState,
			UAnimGenOfflineEditorUserState::GetDrawGeneratedTrajectoryPropertyName());
		Registry.RegisterGlobalSetting(GlobalSettingIds::DrawAllSections, UserState,
			UAnimGenOfflineEditorUserState::GetDrawAllSectionsPropertyName());

		// Register the hidden, non-displacing ed-mode that draws pose-generator viewport visualization.
		// Activation is driven by the generator track editor lifecycle (see RegisterSequencerForEdMode).
		FEditorModeRegistry::Get().RegisterMode<FAnimGenOfflineGeneratorEdMode>(
			FAnimGenOfflineGeneratorEdMode::EM_AnimGenOfflineGenerator,
			LOCTEXT("AnimGenOfflineGeneratorEdMode", "AnimGenOffline Generator"),
			FSlateIcon(),
			false /* bVisible */);

		// Register the plugin commands before the track editors, since every new sequencer maps the
		// generate-all command into its command list from the track editor's OnInitialize.
		FAnimGenOfflineCommands::Register();

		// The Control Rig edit mode owns the level viewport TAB menu, this appends the per-actor AnimGenOffline
		// actions to it.
		TabMenuExtensionHandle = FControlRigEditMode::OnExtendTabMenu().AddStatic(&FAnimGenOfflineActorTabMenu::Extend);

		SequencerModuleLoadedHandle = FModuleManager::Get().OnModulesChanged().AddLambda([this](FName ModuleName, EModuleChangeReason Reason)
		{
			if (ModuleName == "LevelSequenceEditor" && Reason == EModuleChangeReason::ModuleLoaded)
			{
				RegisterSequencerCustomization();
			}
		});
		RegisterSequencerCustomization();

		// Register sequencer tracks.
		ISequencerModule& SequencerModule = FModuleManager::Get().LoadModuleChecked<ISequencerModule>("Sequencer");
		GeneratorTrackCreateEditorHandle = SequencerModule.RegisterTrackEditor(
			FOnCreateTrackEditor::CreateStatic(&FAnimGenOfflineGeneratorTrackEditor::CreateTrackEditor));

		SimpleViewProgressOverlayHandle = UE::Sequencer::SimpleView::FSequencerSimpleViewExtender::RegisterOverlayWidget(
			FOnCreateSimpleViewOverlayWidget::CreateLambda([](TSharedRef<ISequencer> Sequencer) -> TSharedPtr<SWidget>
				{
					return SNew(SAnimGenOfflineSimpleViewProgress, Sequencer);
				}));

		// Register to the animation mixer.
		using namespace UE::Sequencer;
		FAnimationMixerTrackEditor::RegisterCustomMixerAnimSection(
			UAnimGenOfflineGeneratorSection::StaticClass(),
			FOnMakeSectionInterfaceDelegate::CreateLambda([](UMovieSceneSection& Section, UMovieSceneTrack& Track, FGuid Guid)
				{
					if (UAnimGenOfflineGeneratorSection* AnimGenSection = Cast<UAnimGenOfflineGeneratorSection>(&Section))
					{
						FAnimGenOfflineGeneratorSectionEditor* SectionEditor = new FAnimGenOfflineGeneratorSectionEditor(*AnimGenSection);
						TSharedRef<ISequencerSection> SectionEditorRef = MakeShareable(SectionEditor);
						return SectionEditorRef;
					}
					const TSharedPtr<ISequencerSection> SectionPtr = MakeShareable(new FSequencerSection(Section));
					return SectionPtr.ToSharedRef();
				}));
		MixerMenuProvider = MakeShared<FAnimGenOfflineMixerMenuProvider>();
		IModularFeatures::Get().RegisterModularFeature(IMovieSceneAnimMixerItemMenuProvider::GetModularFeatureName(), MixerMenuProvider.Get());
		SplineBakeHelper = MakeShared<FAnimGenOfflineSplineBakeHelper>();
		FMovieSceneToolsModule::Get().RegisterAnimationBakeHelper(SplineBakeHelper.Get());
		Private::MixerExtensionsToolsetRegistration.Emplace(UAnimGenOfflineMixerExtensions::StaticClass());

		// Create the inference worker pool and the background generation manager, then pump the manager
		// once per frame on the game thread. Both are empty shells here: no Python subprocess, shared
		// memory, or model download happens until the first generation actually needs a worker.
		WorkerPool = MakeUnique<FAnimGenOfflineWorkerPool>();
		GenerationManager = MakeUnique<FAnimGenOfflineGenerationManager>();
		RetargetCache = MakeUnique<FAnimGenOfflineRetargetCache>();
		AnimationCacheManager = MakeUnique<FAnimGenOfflineAnimationCacheManager>();
		GenerationTickHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda([this](float /*DeltaTime*/)
				{
					if (AnimationCacheManager.IsValid())
					{
						AnimationCacheManager->Tick();
					}
					if (GenerationManager.IsValid())
					{
						GenerationManager->Tick();
					}
					return true;
				}));

		// ShutdownModule can run too late or be skipped entirely, and a worker that outlives the editor
		// keeps holding its GPU memory, so shut the pool down at engine exit as well.
		EnginePreExitHandle = FCoreDelegates::OnEnginePreExit.AddRaw(this, &FAnimGenOfflineModule::HandleEnginePreExit);

		// A Slate modal loop does not pump the core ticker, so the ticker above stops draining the workers'
		// stdout. Their pipe is only a few KB and carries stderr too, so a worker writing progress during a
		// model download blocks in write() for as long as the modal is up, with nothing to time it out.
		if (FSlateApplication::IsInitialized())
		{
			ModalLoopTickHandle = FSlateApplication::Get().GetOnModalLoopTickEvent().AddRaw(
				this, &FAnimGenOfflineModule::HandleModalLoopTick);
		}

		// Add the toolbar entries and command bindings once UToolMenus is ready. Member function so
		// UnRegisterStartupCallback(this) can clean up on hot-reload.
		UToolMenus::RegisterStartupCallback(
			FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FAnimGenOfflineModule::RegisterMenus));
	}

	void FAnimGenOfflineModule::HandleEnginePreExit()
	{
		FAnimGenOfflineMenuActions::CancelPendingSettingsSelection();
		FAnimGenOfflineMenuActions::CancelPendingCharacterRigSetups();
		ShutdownFavoriteThumbnailLoader();
		// Cancel rather than fully shut the manager down, so it stays usable if the engine carries on.
		// ShutdownAll leaves reusable shells behind, which makes this safe to run twice.
		if (GenerationManager.IsValid())
		{
			GenerationManager->CancelActive();
		}
		if (WorkerPool.IsValid())
		{
			WorkerPool->ShutdownAll();
		}

		// Release editor object references before UObject teardown, ShutdownModule can run too late.
		UnregisterTransactionListener();
		CloseBatchImportWindow();
	}

	void FAnimGenOfflineModule::HandleBeforeRedoUndo(const FTransactionContext& TransactionContext)
	{
		const UTransBuffer* Transactor = TransactionBuffer.Get();
		if (AnimationCacheManager.IsValid() && Transactor != nullptr)
		{
			AnimationCacheManager->OnBeforeRedoUndo(*Transactor, TransactionContext);
		}

		if (TransactionContext.Context != AddCharacterTransactionContext)
		{
			return;
		}

		FControlRigEditMode* ControlRigEditMode =
			static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
		if (ControlRigEditMode == nullptr)
		{
			return;
		}

		// Undoing an Add Character destroys objects the edit mode still holds rigs for, and it walks its whole
		// list next tick, so any rig left behind faults. Clearing all of them is deliberate, the mode re-adds
		// the surviving characters from the selection.
		const TArray<UControlRig*> ControlRigs = ControlRigEditMode->GetControlRigsArray(false);
		for (UControlRig* ControlRig : ControlRigs)
		{
			ControlRigEditMode->RemoveControlRig(ControlRig);
		}
	}

	void FAnimGenOfflineModule::RegisterTransactionListener()
	{
		UTransBuffer* Transactor = GEditor != nullptr ? Cast<UTransBuffer>(GEditor->Trans) : nullptr;
		TransactionBuffer = Transactor;
		if (Transactor != nullptr)
		{
			BeforeRedoUndoHandle = Transactor->OnBeforeRedoUndo().AddRaw(
				this, &FAnimGenOfflineModule::HandleBeforeRedoUndo);
		}
	}

	void FAnimGenOfflineModule::UnregisterTransactionListener()
	{
		if (BeforeRedoUndoHandle.IsValid())
		{
			UTransBuffer* Transactor = TransactionBuffer.Get();
			if (Transactor != nullptr)
			{
				Transactor->OnBeforeRedoUndo().Remove(BeforeRedoUndoHandle);
			}
		}
		BeforeRedoUndoHandle.Reset();
		TransactionBuffer.Reset();
	}

	void FAnimGenOfflineModule::HandleModalLoopTick(float /*DeltaTime*/)
	{
		// Drain the worker pipes and nothing else. Ticking the generation manager here would apply
		// results, open transactions and notify Sequencer, none of which is safe to reenter under a modal.
		if (WorkerPool.IsValid())
		{
			WorkerPool->PollAll();
		}
	}

	void FAnimGenOfflineModule::ShutdownModule()
	{
		FAnimGenOfflineMenuActions::CancelPendingSettingsSelection();
		FAnimGenOfflineMenuActions::CancelPendingCharacterRigSetups();
		ShutdownFavoriteThumbnailLoader();
#if WITH_DEV_AUTOMATION_TESTS
		FAutomationTestFramework::Get().PostTestingEvent.Remove(TestMemoryCleanupHandle);
		TestMemoryCleanupHandle.Reset();
		FAutomationTestFramework::Get().OnTestStartEvent.Remove(TestMemoryStartHandle);
		TestMemoryStartHandle.Reset();
		FAutomationTestFramework::Get().OnAfterAllTestsEvent.Remove(TestSessionCleanupHandle);
		TestSessionCleanupHandle.Reset();
#endif

		// Tear down the Tools menu registrations owned by this module so hot-reload does not
		// duplicate the entry. Both statics are safe to call while the tool menus system is down.
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
		if (PostEngineInitHandle.IsValid())
		{
			FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);
		}
		PostEngineInitHandle.Reset();
		UnregisterTransactionListener();

		FModuleManager::Get().OnModulesChanged().Remove(SequencerModuleLoadedHandle);
		SequencerModuleLoadedHandle.Reset();
		if (ILevelSequenceEditorModule* LevelSequenceEditorModule = FModuleManager::GetModulePtr<ILevelSequenceEditorModule>("LevelSequenceEditor"))
		{
			LevelSequenceEditorModule->UnregisterAdditionalLevelSequenceEditorCustomization(SequencerCustomizationHandle);
		}
		SequencerCustomizationHandle.Invalidate();
		UnregisterGlobalCommandBindings();
		FControlRigEditMode::OnExtendTabMenu().Remove(TabMenuExtensionHandle);
		TabMenuExtensionHandle.Reset();
		FAnimGenOfflineCommands::Unregister();
		CloseBatchImportWindow();

		// Stop pumping and cancel and join any in-flight generation before tearing anything else down.
		if (GenerationTickHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(GenerationTickHandle);
			GenerationTickHandle.Reset();
		}
		if (EnginePreExitHandle.IsValid())
		{
			FCoreDelegates::OnEnginePreExit.Remove(EnginePreExitHandle);
			EnginePreExitHandle.Reset();
		}
		if (ModalLoopTickHandle.IsValid() && FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().GetOnModalLoopTickEvent().Remove(ModalLoopTickHandle);
		}
		ModalLoopTickHandle.Reset();
		AnimationCacheManager.Reset();
		if (GenerationManager.IsValid())
		{
			GenerationManager->Shutdown();
			GenerationManager.Reset();
		}
		if (WorkerPool.IsValid())
		{
			WorkerPool->ShutdownAll();
			WorkerPool.Reset();
		}
		RetargetCache.Reset();
		CharacterCandidateFilter.Reset();

		// Don't call GLevelEditorModeTools().DeactivateMode() here: UnregisterSequencerForEdMode already
		// deactivated the mode, and the mode-tools singleton is reset by now. UnregisterMode below is safe.
		FEditorModeRegistry::Get().UnregisterMode(FAnimGenOfflineGeneratorEdMode::EM_AnimGenOfflineGenerator);
		EdModeSequencerRefCount = 0;

		// Unregister sequencer tracks.
		if (FModuleManager::Get().IsModuleLoaded("Sequencer"))
		{
			ISequencerModule& SequencerModule = FModuleManager::Get().GetModuleChecked<ISequencerModule>("Sequencer");
			SequencerModule.UnRegisterTrackEditor(GeneratorTrackCreateEditorHandle);
			UE::Sequencer::SimpleView::FSequencerSimpleViewExtender::UnregisterOverlayWidget(SimpleViewProgressOverlayHandle);
			SimpleViewProgressOverlayHandle.Reset();
		}

		// Unregister our editor section.
		using namespace UE::Sequencer;
		FAnimationMixerTrackEditor::UnregisterCustomMixerAnimSection(UAnimGenOfflineGeneratorSection::StaticClass());
		Private::MixerExtensionsToolsetRegistration.Reset();
		if (MixerMenuProvider)
		{
			IModularFeatures::Get().UnregisterModularFeature(IMovieSceneAnimMixerItemMenuProvider::GetModularFeatureName(), MixerMenuProvider.Get());
			MixerMenuProvider.Reset();
		}
		if (SplineBakeHelper)
		{
			if (FMovieSceneToolsModule* MovieSceneToolsModule = FModuleManager::GetModulePtr<FMovieSceneToolsModule>("MovieSceneTools"))
			{
				MovieSceneToolsModule->UnregisterAnimationBakeHelper(SplineBakeHelper.Get());
			}
			SplineBakeHelper.Reset();
		}

		if (FModuleManager::Get().IsModuleLoaded("MessageLog"))
		{
			FMessageLogModule& MessageLogModule = FModuleManager::GetModuleChecked<FMessageLogModule>("MessageLog");
			MessageLogModule.UnregisterLogListing("AnimGenOffline");
		}
	}

	FAnimGenOfflineGenerationManager* FAnimGenOfflineModule::GetGenerationManager()
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		return Module ? Module->GenerationManager.Get() : nullptr;
	}

	FAnimGenOfflineWorkerPool* FAnimGenOfflineModule::GetWorkerPool()
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		return Module ? Module->WorkerPool.Get() : nullptr;
	}

	FAnimGenOfflineRetargetCache* FAnimGenOfflineModule::GetRetargetCache()
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		return Module ? Module->RetargetCache.Get() : nullptr;
	}

	FString FAnimGenOfflineModule::GetWorkerExchangeDir(const FString& WorkerScriptPath)
	{
		return FAnimGenOfflineWorkerProcess::GetExchangeDir(WorkerScriptPath);
	}

	FString FAnimGenOfflineModule::GetWorkerDerivedDataDir(const FString& SubDirName)
	{
		return FAnimGenOfflineWorkerProcess::GetDerivedDataDir(SubDirName);
	}

	int32 FAnimGenOfflineModule::GetMaxFramesPerRequest()
	{
		return FAnimGenOfflineWorkerProcess::GetMaxFramesPerRequest();
	}

	void FAnimGenOfflineModule::ShutdownWorkerProcess()
	{
		if (FAnimGenOfflineGenerationManager* Manager = GetGenerationManager())
		{
			Manager->CancelActive();
		}
		if (FAnimGenOfflineWorkerPool* Pool = GetWorkerPool())
		{
			Pool->ShutdownAll();
		}
	}

	TOptional<float> FAnimGenOfflineModule::GetGenerationProgress(const UAnimGenOfflineGeneratorSection* Section,
	                                                              uint64* OutJobSerial)
	{
		if (OutJobSerial != nullptr)
		{
			*OutJobSerial = 0;
		}
		if (FAnimGenOfflineGenerationManager* Manager = GetGenerationManager())
		{
			return Manager->GetProgress(Section, OutJobSerial);
		}
		return TOptional<float>();
	}

	FText FAnimGenOfflineModule::GetGenerationPhaseText(const UAnimGenOfflineGeneratorSection* Section)
	{
		if (FAnimGenOfflineGenerationManager* Manager = GetGenerationManager())
		{
			return Manager->GetGenerationPhaseText(Section);
		}
		return FText();
	}

	UAnimGenOfflinePoseGenerator* FAnimGenOfflineModule::CreateDefaultPoseGenerator(UObject* Owner)
	{
		const UClass* HighestPriorityClass = nullptr;
		int32 HighestPriority = TNumericLimits<int32>::Min();

		for (TObjectIterator<UClass> It; It; ++It)
		{
			const UClass* CurrentClass = *It;
			if (CurrentClass->IsChildOf(UAnimGenOfflinePoseGenerator::StaticClass()) && !CurrentClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Hidden | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				const UAnimGenOfflinePoseGenerator* CDO = Cast<UAnimGenOfflinePoseGenerator>(CurrentClass->GetDefaultObject());
				if (CDO)
				{
					if (CDO->GetPriority() > HighestPriority)
					{
						HighestPriority = CDO->GetPriority();
						HighestPriorityClass = CDO->GetClass();
					}
				}
			}
		}

		if (HighestPriorityClass)
		{
			return NewObject<UAnimGenOfflinePoseGenerator>(Owner, HighestPriorityClass);
		}

		return nullptr;
	}

	UAnimGenOfflinePoseGeneratorEditor* FAnimGenOfflineModule::GetOrCreatePoseGeneratorEditor(UAnimGenOfflinePoseGenerator* PoseGenerator)
	{
		if (!PoseGenerator)
		{
			return nullptr;
		}

		if (FModuleManager::Get().IsModuleLoaded("AnimGenOffline"))
		{
			FAnimGenOfflineModule& AnimGenOfflineModule = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline");
			return AnimGenOfflineModule.GetRegistry().GetOrCreatePoseGeneratorEditor(PoseGenerator);
		}

		return nullptr;
	}

	TSharedRef<FAnimGenOfflineCharacterCandidateFilter> FAnimGenOfflineModule::GetCharacterCandidateFilter()
	{
		if (!CharacterCandidateFilter)
		{
			CharacterCandidateFilter = MakeShared<FAnimGenOfflineCharacterCandidateFilter>();
		}
		return CharacterCandidateFilter.ToSharedRef();
	}

	FAnimGenOfflineRegistry& FAnimGenOfflineModule::GetRegistry()
	{
		return Registry;
	}

	bool FAnimGenOfflineModule::GetGlobalSettingBool(FName SettingId, bool bDefaultValue)
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		return Module ? Module->Registry.GetGlobalSettingBool(SettingId, bDefaultValue) : bDefaultValue;
	}

	void FAnimGenOfflineModule::SetGlobalSettingBool(FName SettingId, bool bValue)
	{
		if (FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline"))
		{
			Module->Registry.SetGlobalSettingBool(SettingId, bValue);
		}
	}

	FAnimGenOfflineAnimationCacheManager* FAnimGenOfflineModule::GetAnimationCacheManager()
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		return Module != nullptr ? Module->AnimationCacheManager.Get() : nullptr;
	}

	void FAnimGenOfflineModule::RegisterSequencerForEdMode(TWeakPtr<ISequencer> InSequencer)
	{
		if (IsRunningCommandlet()
			|| !FModuleManager::Get().IsModuleLoaded("AnimGenOffline")
			|| !FModuleManager::Get().IsModuleLoaded("LevelEditor"))
		{
			return;
		}

		FAnimGenOfflineModule& AnimGenOfflineModule = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline");
		if (AnimGenOfflineModule.AnimationCacheManager.IsValid())
		{
			AnimGenOfflineModule.AnimationCacheManager->RegisterSequencer(InSequencer);
		}

		// Activate the mode the first time a Sequencer registers. Further Sequencers just append.
		if (AnimGenOfflineModule.EdModeSequencerRefCount == 0)
		{
			GLevelEditorModeTools().ActivateMode(FAnimGenOfflineGeneratorEdMode::EM_AnimGenOfflineGenerator);
		}
		++AnimGenOfflineModule.EdModeSequencerRefCount;

		FAnimGenOfflineGeneratorEdMode* EdMode = static_cast<FAnimGenOfflineGeneratorEdMode*>(
			GLevelEditorModeTools().GetActiveMode(FAnimGenOfflineGeneratorEdMode::EM_AnimGenOfflineGenerator));
		if (EdMode)
		{
			EdMode->AddSequencer(InSequencer);
		}
	}

	void FAnimGenOfflineModule::UnregisterSequencerForEdMode(TWeakPtr<ISequencer> InSequencer)
	{
		if (IsRunningCommandlet()
			|| !FModuleManager::Get().IsModuleLoaded("AnimGenOffline")
			|| !FModuleManager::Get().IsModuleLoaded("LevelEditor"))
		{
			return;
		}

		FAnimGenOfflineModule& AnimGenOfflineModule = FModuleManager::GetModuleChecked<FAnimGenOfflineModule>("AnimGenOffline");
		if (AnimGenOfflineModule.AnimationCacheManager.IsValid())
		{
			AnimGenOfflineModule.AnimationCacheManager->UnregisterSequencer(InSequencer);
		}

		FAnimGenOfflineGeneratorEdMode* EdMode = static_cast<FAnimGenOfflineGeneratorEdMode*>(
			GLevelEditorModeTools().GetActiveMode(FAnimGenOfflineGeneratorEdMode::EM_AnimGenOfflineGenerator));
		if (EdMode)
		{
			EdMode->RemoveSequencer(InSequencer);
		}

		if (AnimGenOfflineModule.EdModeSequencerRefCount > 0)
		{
			--AnimGenOfflineModule.EdModeSequencerRefCount;
			if (AnimGenOfflineModule.EdModeSequencerRefCount == 0)
			{
				GLevelEditorModeTools().DeactivateMode(FAnimGenOfflineGeneratorEdMode::EM_AnimGenOfflineGenerator);
			}
		}
	}

	FSoftObjectPath FAnimGenOfflineModule::GetUEFNSkeletalMeshPath()
	{
		return FSoftObjectPath(TEXT("/AnimGenOffline/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin.SKM_UEFN_Mannequin"));
	}

	// Loads one of the plugin's own character meshes, reporting a missing asset rather than handing back a
	// silent null, since a generator that cannot find its generation mesh produces nothing at all.
	static USkeletalMesh* LoadPluginSkeletalMesh(const FString& MeshPath)
	{
		USkeletalMesh* SkeletalMesh = LoadObject<USkeletalMesh>(nullptr, *MeshPath);
		if (!SkeletalMesh)
		{
			const FText Message = FText::Format(LOCTEXT("FailedToLoadSkeletalMesh", "Failed to locate Mesh at location {0}!"),
				FText::FromString(MeshPath));
			AnimGenOfflineLog(ELogVerbosity::Error, TEXT("%s"), *Message.ToString());
		}

		return SkeletalMesh;
	}

	USkeletalMesh* FAnimGenOfflineModule::GetUEFNSkeletalMesh()
	{
		return LoadPluginSkeletalMesh(GetUEFNSkeletalMeshPath().ToString());
	}

	USkeletalMesh* FAnimGenOfflineModule::GetMannySkeletalMesh()
	{
		return LoadPluginSkeletalMesh(TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Meshes/SKM_Manny.SKM_Manny"));
	}

	void FAnimGenOfflineModule::RegisterMenus()
	{
		RegisterSequencerToolbarEntries();
		RegisterViewportAnimationMenuEntries();
		RegisterGlobalCommandBindings();
	}

	// True while the open sequence of a still valid sequencer contains at least one generator section.
	static bool SequencerHasGeneratorSections(const TWeakPtr<ISequencer>& WeakSequencer)
	{
		const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
		return Sequencer.IsValid() && FAnimGenOfflineEditorHelpers::HasAnyGeneratorSection(*Sequencer);
	}

	// True for the shared draw toggles, which live under AnimGenOffline in the viewport Animation menu
	// rather than in the Sequencer dropdown.
	static bool IsDrawToggleSettingId(FName SettingId)
	{
		return SettingId == GlobalSettingIds::DrawFootContacts
			|| SettingId == GlobalSettingIds::DrawTargetPoses
			|| SettingId == GlobalSettingIds::DrawTargetTransforms
			|| SettingId == GlobalSettingIds::DrawGeneratedTrajectory
			|| SettingId == GlobalSettingIds::DrawAllSections;
	}

	// Adds one registered bool global setting as a toggle entry, naming the generators that use it
	// in the tooltip. Shared by the Sequencer dropdown and the viewport Animation submenu.
	static void AddGlobalSettingToggleEntry(FToolMenuSection& Section, FName SettingId,
	                                        const FProperty& Property, const FString& UsedByNames)
	{
		const FText Tooltip = FText::Format(LOCTEXT("GlobalSettingMenuTooltipFormat", "{0}\nUsed by: {1}"),
			Property.GetToolTipText(), FText::FromString(UsedByNames));

		Section.AddMenuEntry(SettingId,
			Property.GetDisplayNameText(),
			Tooltip,
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([SettingId]()
					{
						FAnimGenOfflineModule::SetGlobalSettingBool(SettingId,
							!FAnimGenOfflineModule::GetGlobalSettingBool(SettingId, true));
						if (IsDrawToggleSettingId(SettingId) && GEditor)
						{
							GEditor->RedrawLevelEditingViewports();
						}
					}),
				FCanExecuteAction(),
				FIsActionChecked::CreateLambda([SettingId]()
					{
						return FAnimGenOfflineModule::GetGlobalSettingBool(SettingId, true);
					})),
			EUserInterfaceActionType::ToggleButton);
	}

	void FAnimGenOfflineModule::RegisterSequencerToolbarEntries()
	{
		FToolMenuOwnerScoped OwnerScoped(this);

		UToolMenu* SequencerToolBar = UToolMenus::Get()->ExtendMenu("Sequencer.MainToolBar");

		// Dynamic so the entries can read the sequencer from the menu context. The command supplies the
		// action, the enabled state and the key chord tooltip suffix through the sequencer's command list.
		SequencerToolBar->AddDynamicSection("AnimGenOffline", FNewToolMenuDelegate::CreateLambda([](UToolMenu* InMenu)
			{
				const USequencerToolMenuContext* ContextObject = InMenu->FindContext<USequencerToolMenuContext>();
				if (!ContextObject || !ContextObject->WeakSequencer.IsValid())
				{
					return;
				}

				const auto EntryVisibility = [SequencerWeak = ContextObject->WeakSequencer]()
					{
						return SequencerHasGeneratorSections(SequencerWeak) ? EVisibility::Visible : EVisibility::Collapsed;
					};

				// While a generation runs or waits in the queue, the button flips into an icon-only cancel-all.
				// The bound attributes keep the swap live without rebuilding the toolbar.
				const auto IsGenerating = []()
					{
						const FAnimGenOfflineGenerationManager* Manager = FAnimGenOfflineModule::GetGenerationManager();
						return Manager != nullptr && Manager->IsBusy();
					};
				FToolMenuEntry GenerateEntry = FToolMenuEntry::InitToolBarButton(
					FAnimGenOfflineCommands::Get().GenerateAllAnimations,
					TAttribute<FText>::CreateLambda([IsGenerating]()
						{
							return IsGenerating() ? FText::GetEmpty() : LOCTEXT("GenerateAllToolbarLabel", "Generate");
						}),
					TAttribute<FText>::CreateLambda([IsGenerating]()
						{
							return IsGenerating()
								? LOCTEXT("CancelAllToolbarTooltip", "Cancel every queued and running animation generation.")
								: FAnimGenOfflineCommands::Get().GenerateAllAnimations->GetDescription();
						}),
					TAttribute<FSlateIcon>::CreateLambda([IsGenerating]()
						{
							return FSlateIcon(FAppStyle::GetAppStyleSetName(), IsGenerating() ? "Icons.X" : "Icons.Refresh");
						}));
				GenerateEntry.StyleNameOverride = "SequencerToolbar";
				GenerateEntry.Visibility = EntryVisibility;

				// The AnimGenOffline dropdown: the plugin actions, toggles, and statistics.
				FToolMenuEntry DropdownEntry = FToolMenuEntry::InitComboButton(
					"AnimGenOfflineMenu",
					FToolUIActionChoice(),
					FNewToolMenuChoice(FNewToolMenuDelegate::CreateStatic(&FAnimGenOfflineModule::PopulateSequencerToolbarMenu)),
					LOCTEXT("AnimGenOfflineToolbarLabel", "AnimGenOffline"),
					LOCTEXT("AnimGenOfflineToolbarTooltip", "The AnimGenOffline actions, settings, and statistics."),
					FSlateIcon(FAnimGenOfflineStyle::Get().GetStyleSetName(), "AnimGenOffline.ToolsMenuIcon"));
				DropdownEntry.StyleNameOverride = "SequencerToolbar";

				FToolMenuSection& Section = InMenu->FindOrAddSection("AnimGenOffline");
				Section.AddEntry(DropdownEntry);
				Section.AddEntry(GenerateEntry);
			}));
	}

	void FAnimGenOfflineModule::PopulateSequencerToolbarMenu(UToolMenu* InMenu)
	{
		const USequencerToolMenuContext* ContextObject = InMenu->FindContext<USequencerToolMenuContext>();
		TSharedPtr<ISequencer> Sequencer = ContextObject ? ContextObject->WeakSequencer.Pin() : nullptr;
		if (!Sequencer.IsValid())
		{
			Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		}

		// Generate Anims and Export Anims only act on generator sections, so they gray out while the
		// open sequence has none. Resolved on every menu open, like the rest of the dropdown.
		const FCanExecuteAction HasGeneratorSections = FCanExecuteAction::CreateLambda(
			[WeakSequencer = TWeakPtr<ISequencer>(Sequencer)]()
			{
				return SequencerHasGeneratorSections(WeakSequencer);
			});

		// The plugin actions, one entry each. The handlers validate their own preconditions
		// (open sequence, sequencer).
		FToolMenuSection& ActionsSection = InMenu->AddSection("AnimGenOfflineActions", LOCTEXT("ToolbarMenuActionsSection", "Actions"));

		ActionsSection.AddMenuEntry("AddCharacter",
			LOCTEXT("AddCharacterMenuLabel", "Add Character"),
			LOCTEXT("AddCharacterMenuTooltip", "Adds a preconfigured character to the level and to sequencer."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Plus"),
			FUIAction(FExecuteAction::CreateStatic(&FAnimGenOfflineMenuActions::OnAddCharacter)));

		ActionsSection.AddMenuEntry("GenerateAnims",
			LOCTEXT("GenerateAnimsMenuLabel", "Generate Anims"),
			LOCTEXT("GenerateAnimsMenuTooltip",
				"Generates the animations for every outdated 'Generated Animation' section in the currently opened level sequence.\nSections whose inputs did not change since their last generation are skipped.\nBackground-capable sections are queued, and a notification reports the results once all of them have finished."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Refresh"),
			FUIAction(FExecuteAction::CreateStatic(&FAnimGenOfflineMenuActions::OnGenerateAllAnimations),
				HasGeneratorSections));

		ActionsSection.AddMenuEntry("ExportAnims",
			LOCTEXT("ExportAnimsMenuLabel", "Export Anims"),
			LOCTEXT("ExportAnimsMenuTooltip",
				"Batch export all 'Generated Animation' tracks in sequencer to an animation sequence asset.\nThe sections must have a valid export asset set up and must be marked to be included in batch export."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Export"),
			FUIAction(FExecuteAction::CreateStatic(&FAnimGenOfflineMenuActions::OnExportAllAnimations),
				HasGeneratorSections));

		ActionsSection.AddMenuEntry("BatchImport",
			LOCTEXT("BatchImportMenuLabel", "Batch Import"),
			LOCTEXT("BatchImportMenuTooltip",
				"Batch import a set of characters, for example with different trajectories.\nThis creates a character for each trajectory that is imported."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Import"),
			FUIAction(FExecuteAction::CreateStatic(&FAnimGenOfflineModule::OpenBatchImportWindow)));

		ActionsSection.AddMenuEntry("CreateLevelSequence",
			LOCTEXT("CreateLevelSequenceMenuLabel", "Create Level Sequence"),
			LOCTEXT("CreateLevelSequenceMenuTooltip",
				"Prompts for an asset name and location, creates a new (unsaved) Level Sequence asset there, and opens it in the sequencer."),
			FSlateIconFinder::FindIconForClass(ULevelSequence::StaticClass()),
			FUIAction(FExecuteAction::CreateStatic(&FAnimGenOfflineMenuActions::OnCreateLevelSequence)));

		ActionsSection.AddMenuEntry("DeleteSelected",
			LOCTEXT("DeleteSelectedMenuLabel", "Delete Selected"),
			LOCTEXT("DeleteSelectedMenuTooltip", "Delete the selected actors from both the level and sequencer."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Delete"),
			FUIAction(FExecuteAction::CreateStatic(&FAnimGenOfflineMenuActions::OnDeleteSelected),
				FCanExecuteAction::CreateStatic(&FAnimGenOfflineMenuActions::CanDeleteSelected)));

		// The toggles: Live Updates first, then the non-draw global settings the generators in the
		// open sequence register. The shared draw toggles live in the viewport Animation menu instead.
		FToolMenuSection& OptionsSection = InMenu->AddSection("AnimGenOfflineOptions", LOCTEXT("ToolbarMenuOptionsSection", "Options"));

		OptionsSection.AddMenuEntry("LiveUpdates",
			LOCTEXT("LiveUpdatesMenuLabel", "Live Updates"),
			LOCTEXT("LiveUpdatesMenuTooltip",
				"Globally enables automatic regeneration for sections that have Allow Auto Generate On Change enabled."),
			FSlateIcon(),
			FUIAction(
				FExecuteAction::CreateLambda([]()
					{
						UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
						UserState->SetLiveUpdateEnabled(!UserState->IsLiveUpdateEnabled());
					}),
				FCanExecuteAction(),
				FIsActionChecked::CreateLambda([]()
					{
						return GetDefault<UAnimGenOfflineEditorUserState>()->IsLiveUpdateEnabled();
					})),
			EUserInterfaceActionType::ToggleButton);

		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		if (Sequencer.IsValid() && Module)
		{
			FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

			TArray<FAnimGenOfflineEditorHelpers::FDisplayedGlobalSetting> Settings;
			FAnimGenOfflineEditorHelpers::CollectDisplayedGlobalSettings(*Sequencer, Settings);
			for (const FAnimGenOfflineEditorHelpers::FDisplayedGlobalSetting& Setting : Settings)
			{
				if (IsDrawToggleSettingId(Setting.SettingId))
				{
					continue;
				}

				UObject* SettingsObject = nullptr;
				const FProperty* Property = Module->Registry.ResolveGlobalSettingProperty(Setting.SettingId, SettingsObject);
				if (!Property || !SettingsObject)
				{
					continue;
				}

				if (CastField<FBoolProperty>(Property))
				{
					AddGlobalSettingToggleEntry(OptionsSection, Setting.SettingId, *Property, Setting.UsedByNames);
					continue;
				}

				// Non-bool settings embed the generic single-property widget.
				FSinglePropertyParams PropertyParams;
				PropertyParams.NamePlacement = EPropertyNamePlacement::Hidden;
				const TSharedPtr<ISinglePropertyView> PropertyView =
					PropertyEditorModule.CreateSingleProperty(SettingsObject, Property->GetFName(), PropertyParams);
				if (!PropertyView.IsValid())
				{
					continue;
				}
				PropertyView->SetOnPropertyValueChanged(FSimpleDelegate::CreateLambda(
					[WeakSettingsObject = TWeakObjectPtr<UObject>(SettingsObject)]()
					{
						if (UObject* SettingsObjectToSave = WeakSettingsObject.Get())
						{
							SettingsObjectToSave->SaveConfig();
						}
					}));
				OptionsSection.AddEntry(FToolMenuEntry::InitWidget(Setting.SettingId,
					PropertyView.ToSharedRef(), Property->GetDisplayNameText()));
			}
		}

		// Unlabeled footer group separated from the options, with Editor Preferences at the bottom
		// of the actionable entries.
		FToolMenuSection& WindowSection = InMenu->AddSection("AnimGenOfflineWindow");
		WindowSection.AddSeparator("BeforeWindowEntries");
		WindowSection.AddMenuEntry("PluginSettings",
			LOCTEXT("PluginSettingsMenuLabel", "Editor Preferences..."),
			LOCTEXT("PluginSettingsMenuTooltip", "Open Editor Preferences scrolled to the AnimGenOffline plugin section."),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Settings"),
			FUIAction(FExecuteAction::CreateStatic(&FAnimGenOfflineMenuActions::OnOpenAnimGenOfflineSettings)));

		// Generator plugins list their own settings and tools here. Left out while none registered a menu.
		if (Module && !Module->Registry.GetPoseGeneratorMenus().IsEmpty())
		{
			WindowSection.AddSubMenu("PoseGenerators",
				LOCTEXT("PoseGeneratorsMenuLabel", "Pose Generators"),
				LOCTEXT("PoseGeneratorsMenuTooltip", "Settings and tools of the installed pose generators."),
				FNewToolMenuDelegate::CreateStatic(&FAnimGenOfflineModule::PopulatePoseGeneratorsMenu),
				/*bInOpenSubMenuOnClick=*/ false,
				FSlateIcon(FAnimGenOfflineStyle::Get().GetStyleSetName(), "AnimGenOffline.ToolsMenuIcon"));
		}

		// Live VRAM statistic at the very bottom. Passing the label through InitWidget indents it
		// like the other entries, and the bound value text keeps updating while the menu stays open.
		FToolMenuSection& StatisticsSection = InMenu->AddSection("AnimGenOfflineStatistics", LOCTEXT("ToolbarMenuStatisticsSection", "Statistics"));
		StatisticsSection.AddEntry(FToolMenuEntry::InitWidget("VramUsed",
			SNew(STextBlock)
			.Text_Static(&FAnimGenOfflineMenuActions::GetVramUsedValueText),
			LOCTEXT("VramUsedMenuLabel", "VRAM Used"),
			/*bNoIndent=*/ false,
			/*bSearchable=*/ true,
			/*bNoPadding=*/ false,
			LOCTEXT("VramUsedMenuTooltip", "The VRAM the editor and its inference workers hold together on the GPU.")));
	}

	void FAnimGenOfflineModule::PopulatePoseGeneratorsMenu(UToolMenu* InMenu)
	{
		const FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		if (!InMenu || !Module)
		{
			return;
		}

		FToolMenuSection& Section = InMenu->FindOrAddSection("PoseGenerators");
		for (const FAnimGenOfflinePoseGeneratorMenu& GeneratorMenu : Module->Registry.GetPoseGeneratorMenus())
		{
			// The delegate owns a copy of the function, so an open menu survives its plugin unregistering.
			Section.AddSubMenu(GeneratorMenu.MenuId,
				GeneratorMenu.DisplayName,
				GeneratorMenu.Tooltip,
				FNewToolMenuDelegate::CreateLambda([PopulateMenu = GeneratorMenu.PopulateMenu](UToolMenu* InGeneratorMenu)
					{
						PopulateMenu(InGeneratorMenu);
					}));
		}
	}

	void FAnimGenOfflineModule::RegisterViewportAnimationMenuEntries()
	{
		FToolMenuOwnerScoped OwnerScoped(this);

		for (const bool bAnimationSubmenu : {true, false})
		{
			UToolMenu* AnimationMenu = UToolMenus::Get()->ExtendMenu(bAnimationSubmenu
				? "LevelEditor.ViewportToolbar.Show.Animation" : "LevelEditor.ViewportToolbar.Show");
			if (!AnimationMenu)
			{
				continue;
			}

			// Dynamic so the submenu drops out entirely while the open level sequence has no generator
			// sections, like the engine gates its HLODs submenu on partitioned worlds.
			FToolMenuSection& AnimGenOfflineSection = AnimationMenu->FindOrAddSection(
				"AnimGenOffline", FText(), FToolMenuInsert(NAME_None, EToolMenuInsertType::First));
			AnimGenOfflineSection.AddEntry(FToolMenuEntry::InitDynamicEntry(
				"AnimGenOfflineDynamic",
				FNewToolMenuSectionDelegate::CreateLambda([bAnimationSubmenu](FToolMenuSection& InDynamicSection)
					{
						if (GLevelEditorModeTools().IsModeActive(FControlRigEditMode::ModeName) != bAnimationSubmenu)
						{
							return;
						}

						const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
						if (!Sequencer.IsValid() || !FAnimGenOfflineEditorHelpers::HasAnyGeneratorSection(*Sequencer))
						{
							return;
						}

						FToolMenuEntry& SubmenuEntry = InDynamicSection.AddSubMenu("AnimGenOffline",
							LOCTEXT("ViewportAnimationSubMenuLabel", "AnimGenOffline"),
							LOCTEXT("ViewportAnimationSubMenuTooltip", "Enable AnimGenOffline drawing. Individual drawing settings are preserved while disabled."),
							FNewToolMenuDelegate::CreateStatic(&FAnimGenOfflineModule::PopulateViewportAnimationMenu),
							FUIAction(
								FExecuteAction::CreateLambda([]()
									{
										UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
										if (UserState == nullptr)
										{
											return;
										}

										UserState->SetDrawingEnabled(!UserState->IsDrawingEnabled());
										if (GEditor)
										{
											GEditor->RedrawLevelEditingViewports();
										}
									}),
								FCanExecuteAction(),
								FIsActionChecked::CreateLambda([]()
									{
										const UAnimGenOfflineEditorUserState* UserState = GetDefault<UAnimGenOfflineEditorUserState>();
										return UserState && UserState->IsDrawingEnabled();
									})),
							EUserInterfaceActionType::ToggleButton);
						SubmenuEntry.InsertPosition.Position = EToolMenuInsertType::First;
					})));
		}
	}

	void FAnimGenOfflineModule::PopulateViewportAnimationMenu(UToolMenu* InMenu)
	{
		FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline");
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		if (!Module || !Sequencer.IsValid())
		{
			return;
		}

		// Only the draw toggles the generators in the open sequence list, resolved fresh on every
		// menu open like the Sequencer dropdown.
		FToolMenuSection& Section = InMenu->FindOrAddSection(NAME_None);
		TArray<FAnimGenOfflineEditorHelpers::FDisplayedGlobalSetting> Settings;
		FAnimGenOfflineEditorHelpers::CollectDisplayedGlobalSettings(*Sequencer, Settings);
		for (const FAnimGenOfflineEditorHelpers::FDisplayedGlobalSetting& Setting : Settings)
		{
			if (!IsDrawToggleSettingId(Setting.SettingId))
			{
				continue;
			}

			UObject* SettingsObject = nullptr;
			const FProperty* Property = Module->Registry.ResolveGlobalSettingProperty(Setting.SettingId, SettingsObject);
			if (!Property || !SettingsObject || !CastField<FBoolProperty>(Property))
			{
				continue;
			}

			AddGlobalSettingToggleEntry(Section, Setting.SettingId, *Property, Setting.UsedByNames);
		}
	}

	void FAnimGenOfflineModule::RegisterGlobalCommandBindings()
	{
		// The sequencer's own command list only sees the chord while the Sequencer panel has keyboard
		// focus, so also map it globally. Remapping on a tool menu refresh just replaces the binding.
		FLevelEditorModule& LevelEditorModule = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor");
		LevelEditorModule.GetGlobalLevelEditorActions()->MapAction(
			FAnimGenOfflineCommands::Get().GenerateAllAnimations,
			FExecuteAction::CreateLambda([]()
				{
					const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
					if (Sequencer.IsValid())
					{
						FAnimGenOfflineEditorHelpers::ExecuteGenerateAllAnimationsCommand(*Sequencer);
					}
				}),
			FCanExecuteAction::CreateLambda([]()
				{
					const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
					return Sequencer.IsValid()
						&& FAnimGenOfflineEditorHelpers::CanExecuteGenerateAllAnimationsCommand(*Sequencer);
				}));
	}

	void FAnimGenOfflineModule::UnregisterGlobalCommandBindings()
	{
		FLevelEditorModule* LevelEditorModule = FModuleManager::GetModulePtr<FLevelEditorModule>("LevelEditor");
		if (LevelEditorModule)
		{
			LevelEditorModule->GetGlobalLevelEditorActions()->UnmapAction(FAnimGenOfflineCommands::Get().GenerateAllAnimations);
		}
	}

	void FAnimGenOfflineModule::OpenBatchImportWindow()
	{
		if (FAnimGenOfflineModule* Module = FModuleManager::GetModulePtr<FAnimGenOfflineModule>("AnimGenOffline"))
		{
			Module->OpenBatchImportWindowInternal();
		}
	}

	void FAnimGenOfflineModule::OpenBatchImportWindowInternal()
	{
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineMenuActions::GetLevelEditorSequencerChecked();
		if (!Sequencer.IsValid())
		{
			return;
		}

		if (BatchImportWindow.IsValid())
		{
			BatchImportWindow->ShowWindow();
			BatchImportWindow->BringToFront(true);
			return;
		}

		// The settings object persists across opens, so the window reopens on the previous configuration.
		if (!BatchImportSettings.IsValid())
		{
			BatchImportSettings = TStrongObjectPtr<UAnimGenOfflineBatchImportSettings>(
				NewObject<UAnimGenOfflineBatchImportSettings>(GetTransientPackage()));
			BatchImportSettings->SetImporter(NewObject<UAnimGenOfflineAnimTrajectoryBatchImporter>(BatchImportSettings.Get()));
		}

		// Raw bindings are safe here: CloseBatchImportWindow drops the delegates and destroys the
		// window before the module goes away.
		const TSharedRef<SAnimGenOfflineBatchImportWindow> NewWindow = SNew(SAnimGenOfflineBatchImportWindow, *BatchImportSettings.Get())
			.OnImportButtonClicked(FOnClicked::CreateRaw(this, &FAnimGenOfflineModule::OnStartBatchImport))
			.OnWindowClosed(FOnWindowClosed::CreateRaw(this, &FAnimGenOfflineModule::OnBatchImportWindowClosed));
		BatchImportWindow = NewWindow;

		FSlateApplication::Get().AddWindow(NewWindow, true);
		BatchImportWindow->BringToFront(true);
	}

	void FAnimGenOfflineModule::CloseBatchImportWindow()
	{
		if (BatchImportWindow.IsValid())
		{
			// Drop the closed callback first so destroying the window does not call back into this module.
			BatchImportWindow->SetOnWindowClosed(FOnWindowClosed());
			if (FSlateApplication::IsInitialized())
			{
				BatchImportWindow->RequestDestroyWindow();
			}
			BatchImportWindow.Reset();
		}
		BatchImportSettings.Reset();
	}

	FReply FAnimGenOfflineModule::OnStartBatchImport()
	{
		const TSharedPtr<ISequencer> Sequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
		if (Sequencer.IsValid() && BatchImportSettings.IsValid() && BatchImportSettings->GetImporter())
		{
			// Wrap the entire batch in one transaction. Otherwise each MovieScene mutator makes its own
			// micro-transaction, so Ctrl+Z leaves folders with stale binding GUIDs that crash the outliner.
			FScopedTransaction Transaction(LOCTEXT("BatchImportAnimGenOfflineCharacters", "Batch Import AnimGenOffline Characters"));
			BatchImportSettings->GetImporter()->Import(*Sequencer);
		}

		if (BatchImportWindow.IsValid())
		{
			// Drop the closed callback first so the deferred destroy cannot call back into this module.
			BatchImportWindow->SetOnWindowClosed(FOnWindowClosed());
			BatchImportWindow->RequestDestroyWindow();
			BatchImportWindow.Reset();
		}
		return FReply::Handled();
	}

	void FAnimGenOfflineModule::OnBatchImportWindowClosed(const TSharedRef<SWindow>& /*Window*/)
	{
		BatchImportWindow.Reset();
	}

	IMPLEMENT_MODULE(FAnimGenOfflineModule, AnimGenOffline)
} // namespace UE::AnimGenOffline

#undef LOCTEXT_NAMESPACE
