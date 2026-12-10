// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphEditorDataSource.h"

#include "AudioDevice.h"
#include "AudioDeviceHandle.h"
#include "AudioDeviceManager.h"
#include "Bindings/MovieSceneReplaceableBinding.h"
#include "Bindings/MovieSceneReplaceableDirectorBlueprintBinding.h"
#include "Bindings/MovieSceneSpawnableActorBinding.h"
#include "Bindings/MovieSceneSpawnableDirectorBlueprintBinding.h"
#include "Camera/CameraComponent.h"
#include "ContentStreaming.h"
#include "CoreGlobals.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "EditorViewportClient.h"
#include "Engine/Blueprint.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EntitySystem/MovieSceneSharedPlaybackState.h"
#include "Features/IModularFeatures.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Actor.h"
#include "Graph/MovieGraphBlueprintLibrary.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphDataTypes.h"
#include "Graph/MovieGraphLinearTimeStep.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/MovieGraphRenderLayerSubsystem.h"
#include "Graph/Nodes/MovieGraphCameraNode.h"
#include "Graph/Nodes/MovieGraphCollectionNode.h"
#include "Graph/Nodes/MovieGraphCommandLineEncoderNode.h"
#include "Graph/Nodes/MovieGraphGlobalGameOverrides.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "Graph/Nodes/MovieGraphModifierNode.h"
#include "Graph/Nodes/MovieGraphSamplingMethodNode.h"
#include "Graph/Nodes/MovieGraphSetStartEndConsoleCommandsNode.h"
#include "ILevelSequenceEditorToolkit.h"
#include "IPackageAutoSaver.h"
#include "IPIEAuthorizer.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "LevelEditorViewport.h"
#include "LevelSequence.h"
#include "LevelSequenceSpawnRegister.h"
#include "Misc/App.h"
#include "Misc/Optional.h"
#include "Modules/ModuleManager.h"
#include "MoviePipelineQueue.h"
#include "MoviePipelineUtils.h"
#include "MovieRenderPipelineCoreModule.h"
#include "MovieScene.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneCommonHelpers.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieSceneSection.h"
#include "MovieSceneSpawnableAnnotation.h"
#include "MovieSceneTrack.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "Sections/MovieSceneEventSectionBase.h"
#include "Sections/MovieSceneSubSection.h"
#include "SequencerSettings.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"
#include "Widgets/SWindow.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphEditorDataSource)

#define LOCTEXT_NAMESPACE "MovieGraphEditorDataSource"

/**
 * Takes the editor over for the duration of a render and gives it back afterwards. The constructor swaps in a
 * non-realtime audio device, suspends every Sequencer, freezes the level viewports, disables the editor's windows, and
 * blocks PIE and map loads; RestoreEditorState() undoes all of that except the PIE and map-load blocks, which last until
 * the session is destroyed.
 */
struct FMovieGraphEditorCaptureSession : IPIEAuthorizer
{
	/** A level viewport's camera and lock state from before the capture, restored afterwards. */
	struct FViewportState
	{
		FLevelEditorViewportClient* Viewport = nullptr;

		/** Actor the viewport was piloting for a camera cut, if any. */
		FLevelViewportActorLock CinematicLock;

		// Optional because FViewportCameraTransform's default constructor is not exported from UnrealEd.
		TOptional<FViewportCameraTransform> CameraTransform;
		float FieldOfView = 90.f;

		/** Whether the viewport's view was locked to a camera actor. */
		bool bLockedCameraView = false;
	};

	/** Suppresses package auto-save for the life of the session. */
	FPackageAutoSaverScopeGuard AutoSaveGuard;

	/** Holds every Sequencer host except the capture's own until RestoreEditorState. */
	TOptional<UE::Sequencer::FScopedGlobalEvaluationSuspension> SequencerSuspension;

	// Weak so the toolkit remains the only persistent owner that FSequencer::Tick expects.
	TArray<TWeakPtr<ISequencer>> OpenLevelSequenceEditors;

	/** Top-level windows that were enabled when the session started. */
	TArray<TWeakPtr<SWindow>> DisabledWindows;

	/** Level viewports as they were before the capture. */
	TArray<FViewportState> Viewports;

	/** Identifies this session's realtime overrides on viewport clients. */
	const FText RealtimeOverrideName = LOCTEXT("RealtimeOverride", "Editor World (no PIE) Render");

	/** Dirty state of each package from before its first dirty-state change during the capture. */
	TMap<TWeakObjectPtr<UPackage>, bool> PackageDirtyStates;

	/** Hidden-in-game and temporarily-hidden state of each live spawnable the capture hid or borrowed. */
	TMap<TWeakObjectPtr<AActor>, TPair<bool, bool>> BorrowedVisibility;

	/** Handles for the map-load veto, package dirty-state listener, and CPU throttling opt-out registered by the constructor. */
	FDelegateHandle MapLoadHandle;
	FDelegateHandle PackageDirtyHandle;
	FDelegateHandle ThrottleOptOutHandle;

	/** Widgetless realtime viewport client that keeps the editor world ticking without drawing. */
	TUniquePtr<FEditorViewportClient> TickingViewportClient;

	/** Editor world being captured. */
	TWeakObjectPtr<UWorld> World;

	/** Device the world used before the non-realtime capture device replaced it. Only valid when bSwappedAudioDevice is set. */
	FAudioDeviceHandle PreviousAudioDevice;
	bool bSwappedAudioDevice = false;

	/** Editor delta time from before the pipeline's custom time step took over. */
	double PreviousDeltaTime = FApp::GetDeltaTime();

	/** Set by RestoreEditorState() so the destructor does not restore a second time. */
	bool bEditorStateRestored = false;

	explicit FMovieGraphEditorCaptureSession(UWorld* InWorld)
		: World(InWorld)
	{
		// Registers IsPIEAuthorizedInternal, which refuses PIE and Simulate for the life of the session.
		IModularFeatures::Get().RegisterModularFeature(IPIEAuthorizer::GetModularFeatureName(), this);

		// The audio renderer can only capture from a non-realtime device, which it renders manually each frame. Give the editor
		// world its own, configured like the device PIE creates for renders, and silence anything already playing on the shared
		// device. NonRealtime rather than Deterministic: a live editor world cannot promise a repeatable render.
		FAudioDeviceManager* AudioDeviceManager = GEngine->GetAudioDeviceManager();
		if (AudioDeviceManager && InWorld->bAllowAudioPlayback)
		{
			PreviousAudioDevice = InWorld->GetAudioDevice();
			if (PreviousAudioDevice.IsValid())
			{
				PreviousAudioDevice->Flush(InWorld);
			}

			FAudioDeviceParams DeviceParams = AudioDeviceManager->GetDefaultParamsForNewWorld();
			DeviceParams.Scope = EAudioDeviceScope::Unique;
			DeviceParams.AssociatedWorld = InWorld;
			DeviceParams.RenderMode = Audio::EDeviceRenderMode::NonRealtime;
			DeviceParams.BufferSizeOverride = 32;
			DeviceParams.NumBuffersOverride = 2;
			InWorld->SetAudioDevice(AudioDeviceManager->RequestAudioDevice(DeviceParams));
			bSwappedAudioDevice = true;
		}

		// Every Sequencer host, not only the Level Sequence editor, can evaluate into the editor world. The capture's own
		// Sequencer is exempted when it is created.
		SequencerSuspension.Emplace();

		// Level Sequence editors are still enumerated so their spawnables can be borrowed.
		UAssetEditorSubsystem* AssetEditors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		for (UObject* Asset : AssetEditors->GetAllEditedAssets())
		{
			if (!Asset->IsA<ULevelSequence>())
			{
				continue;
			}

			for (IAssetEditorInstance* Editor : AssetEditors->FindEditorsForAsset(Asset))
			{
				if (Editor->GetEditorName() == FName("LevelSequenceEditor"))
				{
					TSharedPtr<ISequencer> Sequencer = static_cast<ILevelSequenceEditorToolkit*>(Editor)->GetSequencer();
					if (Sequencer && !OpenLevelSequenceEditors.Contains(Sequencer))
					{
						OpenLevelSequenceEditors.Add(Sequencer);
					}
				}
			}
		}

		for (FLevelEditorViewportClient* Viewport : GEditor->GetLevelViewportClients())
		{
			FViewportState& State = Viewports.AddDefaulted_GetRef();
			State.Viewport = Viewport;
			State.CinematicLock = Viewport->GetCinematicActorLock();
			State.CameraTransform = Viewport->GetViewTransform();
			State.FieldOfView = Viewport->ViewFOV;
			State.bLockedCameraView = Viewport->bLockedCameraView;
			Viewport->AddRealtimeOverride(false, RealtimeOverrideName);
		}

		// The editor only ticks components, including skeletal mesh animation, while a viewport client of its world is realtime,
		// but only draws visible ones. A client without a widget is never visible, so it keeps the world ticking undrawn.
		TickingViewportClient = MakeUnique<FEditorViewportClient>(nullptr);
		TickingViewportClient->AddRealtimeOverride(true, RealtimeOverrideName);

		// Background throttling would otherwise make every viewport client non-realtime whenever the editor loses focus.
		ThrottleOptOutHandle = GEditor->ShouldDisableCPUThrottlingDelegates.Add_GetRef(
			UEditorEngine::FShouldDisableCPUThrottling::CreateLambda([]() { return true; })).GetHandle();

		// Nothing may edit the world while the capture owns it. Windows created later, such as the progress window, stay enabled.
		for (const TSharedRef<SWindow>& Window : FSlateApplication::Get().GetTopLevelWindows())
		{
			if (Window->IsEnabled())
			{
				DisabledWindows.Add(Window);
				Window->EnableWindow(false);
			}
		}

		// A map load would destroy the world mid-capture.
		MapLoadHandle = FEditorDelegates::OnMapLoad.AddLambda([](const FString&, FCanLoadMap& CanLoad)
		{
			CanLoad.SetFalse();
		});

		// The event fires after the flag changes, so the pre-capture state is the inverse of the first observed state.
		PackageDirtyHandle = UPackage::PackageDirtyStateChangedEvent.AddLambda([this](UPackage* Package)
		{
			PackageDirtyStates.FindOrAdd(Package, !Package->IsDirty());
		});
	}

	virtual ~FMovieGraphEditorCaptureSession() override
	{
		RestoreEditorState();
		FEditorDelegates::OnMapLoad.Remove(MapLoadHandle);
		IModularFeatures::Get().UnregisterModularFeature(IPIEAuthorizer::GetModularFeatureName(), this);
	}

	/** Undoes the constructor's editor changes, apart from the PIE and map-load blocks. Safe to call more than once. */
	void RestoreEditorState()
	{
		if (bEditorStateRestored)
		{
			return;
		}

		bEditorStateRestored = true;

		for (const TPair<TWeakObjectPtr<AActor>, TPair<bool, bool>>& Visibility : BorrowedVisibility)
		{
			if (AActor* Actor = Visibility.Key.Get())
			{
				Actor->SetActorHiddenInGame(Visibility.Value.Key);
				Actor->SetIsTemporarilyHiddenInEditor(Visibility.Value.Value);
			}
		}

		UPackage::PackageDirtyStateChangedEvent.Remove(PackageDirtyHandle);
		GEditor->ShouldDisableCPUThrottlingDelegates.RemoveAll([this](const UEditorEngine::FShouldDisableCPUThrottling& Delegate)
		{
			return Delegate.GetHandle() == ThrottleOptOutHandle;
		});
		TickingViewportClient.Reset();

		// The dirty-state listener is already removed, so restoring the flags is not recorded as another change.
		for (const TPair<TWeakObjectPtr<UPackage>, bool>& Package : PackageDirtyStates)
		{
			if (Package.Key.IsValid())
			{
				Package.Key->SetDirtyFlag(Package.Value);
			}
		}

		// The custom time step left the last rendered frame's delta time behind; code later this frame expects the editor's.
		FApp::SetDeltaTime(PreviousDeltaTime);

		if (UWorld* CaptureWorld = World.Get(); CaptureWorld && bSwappedAudioDevice)
		{
			if (FAudioDeviceHandle CaptureDevice = CaptureWorld->GetAudioDevice())
			{
				CaptureDevice->Flush(CaptureWorld);
			}

			CaptureWorld->SetAudioDevice(PreviousAudioDevice);
			PreviousAudioDevice.Reset();
		}

		SequencerSuspension.Reset();

		for (const FViewportState& State : Viewports)
		{
			FLevelEditorViewportClient* Viewport = State.Viewport;
			if (GEditor->GetLevelViewportClients().Contains(Viewport))
			{
				Viewport->SetCinematicActorLock(State.CinematicLock);
				Viewport->bLockedCameraView = State.bLockedCameraView;
				Viewport->GetViewTransform() = State.CameraTransform.GetValue();
				Viewport->ViewFOV = State.FieldOfView;
				Viewport->RemoveRealtimeOverride(RealtimeOverrideName, false);
				Viewport->Invalidate();
			}
		}

		for (const TWeakPtr<SWindow>& WeakWindow : DisabledWindows)
		{
			if (TSharedPtr<SWindow> Window = WeakWindow.Pin())
			{
				Window->EnableWindow(true);
			}
		}
	}

	/** Refuses PIE and Simulate while the session exists. */
	virtual TValueOrError<bool, FText> IsPIEAuthorizedInternal(bool bIsSimulateInEditor) const override
	{
		return MakeError(LOCTEXT("CaptureBlocksPIE", "Wait for the Editor World (no PIE) render to finish before starting PIE or Simulate."));
	}
};

namespace UE::MovieGraph::Private
{
	/** Borrow live Sequencer spawnables without transferring their destruction ownership. */
	class FEditorCaptureSpawnRegister : public FLevelSequenceSpawnRegister
	{
	public:
		/** Open editors whose root is the captured sequence's original. */
		TArray<TWeakPtr<ISequencer>> Editors;

		/** Objects taken from an editor's spawn register. Hidden rather than destroyed when their binding expires. */
		TSet<TWeakObjectPtr<UObject>> BorrowedObjects;

		/** Owned by the capture session, which restores each borrowed actor's pre-capture visibility. */
		TMap<TWeakObjectPtr<AActor>, TPair<bool, bool>>* BorrowedVisibility = nullptr;

		using FLevelSequenceSpawnRegister::SpawnObject;
		using FLevelSequenceSpawnRegister::DestroySpawnedObject;

		/** Reuses the root-level spawnable an open editor already owns, otherwise spawns privately with capture-bound ownership. */
		virtual UObject* SpawnObject(
			const FGuid& BindingId,
			UMovieScene& MovieScene,
			FMovieSceneSequenceIDRef TemplateId,
			TSharedRef<const FSharedPlaybackState> SharedPlaybackState,
			int32 BindingIndex) override
		{
			if (UObject* Existing = FindSpawnedObject(BindingId, TemplateId, BindingIndex).Get())
			{
				return Existing;
			}

			for (const TWeakPtr<ISequencer>& WeakEditor : Editors)
			{
				const TSharedPtr<ISequencer> Editor = WeakEditor.Pin();

				// Subsequence IDs include asset paths and change during duplication. Recreate those actors
				// privately instead of borrowing a potentially different instance of a repeated subsequence.
				if (!Editor || TemplateId != MovieSceneSequenceID::Root)
				{
					continue;
				}

				if (UObject* Object = Editor->GetSpawnRegister().FindSpawnedObject(BindingId, TemplateId, BindingIndex).Get())
				{
					BorrowedObjects.Add(Object);
					if (AActor* Actor = Cast<AActor>(Object))
					{
						const TPair<bool, bool>& Visibility = BorrowedVisibility->FindOrAdd(Actor, TPair<bool, bool>(Actor->IsHidden(), Actor->IsTemporarilyHiddenInEditor()));
						Actor->SetActorHiddenInGame(Visibility.Key);
						Actor->SetIsTemporarilyHiddenInEditor(Visibility.Value);
					}

					// Expiring a subsequence must hide its borrowed actors, without destroying them.
					Register.Add(FMovieSceneSpawnRegisterKey(TemplateId, BindingId, BindingIndex), FSpawnedObject(BindingId, *Object, ESpawnOwnership::InnerSequence));
					return Object;
				}
			}

			// Nothing to borrow, so spawn privately.
			UObject* Object = FMovieSceneSpawnRegister::SpawnObject(BindingId, MovieScene, TemplateId, SharedPlaybackState, BindingIndex);
			if (FSpawnedObject* Spawned = Register.Find(FMovieSceneSpawnRegisterKey(TemplateId, BindingId, BindingIndex)))
			{
				// External lifetime cannot extend beyond a private editor capture.
				if (Spawned->Ownership == ESpawnOwnership::External)
				{
					Spawned->Ownership = ESpawnOwnership::RootSequence;
				}
			}

			return Object;
		}

	protected:
		/** Borrowed actors are hidden and left to their owning editor; everything else is destroyed as usual. */
		virtual void DestroySpawnedObject(UObject& Object, UMovieSceneSpawnableBindingBase* CustomBinding) override
		{
			if (!BorrowedObjects.Contains(&Object))
			{
				FLevelSequenceSpawnRegister::DestroySpawnedObject(Object, CustomBinding);
			}
			else if (AActor* Actor = Cast<AActor>(&Object))
			{
				Actor->SetActorHiddenInGame(true);
				Actor->SetIsTemporarilyHiddenInEditor(true);
			}
		}
	};
}

UMovieGraphEditorDataSource::UMovieGraphEditorDataSource() = default;
UMovieGraphEditorDataSource::~UMovieGraphEditorDataSource() = default;

void UMovieGraphEditorDataSource::BeginDestroy()
{
	// Restores the editor on the game thread while it is still fully alive, rather than from the destructor during garbage collection.
	Session.Reset();
	Super::BeginDestroy();
}

void UMovieGraphEditorDataSource::Configure(const FMovieGraphEditorRenderSettings& InSettings)
{
	check(InSettings.CameraNames.Num() == InSettings.Cameras.Num());
	Settings = InSettings;
	SourceSequence = InSettings.SourceSequence.Get();
}

bool UMovieGraphEditorDataSource::ValidateGraph(const UMovieGraphEvaluatedConfig* InConfig, FText& OutError)
{
	OutError = FText::GetEmpty();
	if (!InConfig)
	{
		OutError = LOCTEXT("InvalidGraph", "The Movie Render Graph could not be evaluated.");
		return false;
	}

	// Per-shot flushing stalls the game thread in the pipeline's shot teardown until every frame is on disk. Slate does not tick
	// while it waits, so the progress window's cancel button is dead and the locked editor looks hung for the duration.
	const UMovieGraphGlobalOutputSettingNode* GlobalOutput = InConfig->GetSettingForBranch<UMovieGraphGlobalOutputSettingNode>(UMovieGraphNode::GlobalsPinName);
	if (GlobalOutput->bFlushDiskWritesPerShot)
	{
		OutError = LOCTEXT("PerShotFlush", "Editor World (no PIE) requires Flush Disk Writes Per Shot to be disabled so cancellation remains available.");
		return false;
	}

	for (const FName Branch : InConfig->GetBranchNames())
	{
		for (const UMovieGraphSettingNode* Node : InConfig->GetSettingsForBranch<UMovieGraphSettingNode>(Branch, false))
		{
			if (!Node->SupportsEditorWorldRendering())
			{
				OutError = FText::Format(LOCTEXT("UnsupportedNode", "Editor World (no PIE) does not support {0} on branch {1}. It depends on gameplay that only PIE provides."), Node->GetNodeTitle(), FText::FromName(Branch));
				return false;
			}

			if (const UMovieGraphGlobalGameOverridesNode* Overrides = Cast<UMovieGraphGlobalGameOverridesNode>(Node))
			{
				if (Overrides->bOverride_SoftGameModeOverride && !Overrides->SoftGameModeOverride.IsNull())
				{
					OutError = LOCTEXT("GameMode", "Editor World (no PIE) cannot apply a Game Mode override. Disable that override or use PIE.");
					return false;
				}
			}

			// Render layers are applied straight to the world and reverted only by each modifier's own UndoModifier(). PIE discards
			// its world afterwards, so an incomplete undo costs nothing there, but here it would silently leave the user's level
			// changed. The built-in modifiers cache and restore exact prior state; a project, Blueprint, or Python one makes no such
			// guarantee that can be checked. Built-in queries are likewise read-only, where a custom one can run arbitrary code.
			if (const UMovieGraphCollectionNode* CollectionNode = Cast<UMovieGraphCollectionNode>(Node))
			{
				if (CollectionNode->Collection)
				{
					for (const UMovieGraphConditionGroup* Group : CollectionNode->Collection->GetConditionGroups())
					{
						for (const UMovieGraphConditionGroupQueryBase* Query : Group->GetQueries())
						{
							if (Query->GetClass()->GetPackage()->GetFName() != FName("/Script/MovieRenderPipelineCore"))
							{
								OutError = LOCTEXT("CustomQuery", "Editor World (no PIE) does not support custom collection queries. Use built-in queries or PIE.");
								return false;
							}
						}
					}
				}
			}

			if (const UMovieGraphModifierNode* ModifierNode = Cast<UMovieGraphModifierNode>(Node))
			{
				for (const UMovieGraphModifierBase* Modifier : ModifierNode->GetAllModifiers())
				{
					if (Modifier->GetClass() != UMovieGraphMaterialModifier::StaticClass() && Modifier->GetClass() != UMovieGraphRenderPropertyModifier::StaticClass())
					{
						OutError = LOCTEXT("CustomModifier", "Editor World (no PIE) does not support custom collection modifiers. Use built-in modifiers or PIE.");
						return false;
					}
				}
			}

			if (const UMovieGraphSamplingMethodNode* Sampling = Cast<UMovieGraphSamplingMethodNode>(Node))
			{
				if (Sampling->SamplingMethodClass != FSoftClassPath(UMovieGraphLinearTimeStep::StaticClass()))
				{
					OutError = LOCTEXT("CustomSampling", "Editor World (no PIE) supports linear sampling only. Custom sampling methods require PIE.");
					return false;
				}
			}

			if (const UMovieGraphCommandLineEncoderNode* Encoder = Cast<UMovieGraphCommandLineEncoderNode>(Node))
			{
				const UMovieGraphGlobalOutputSettingNode* Output = InConfig->GetSettingForBranch<UMovieGraphGlobalOutputSettingNode>(Branch);
				const FString EncodePath = Output->OutputDirectory.Path / Encoder->FileNameFormat;

				// Either token makes the encoder run once per shot (see UMovieGraphCommandLineEncoderNode::NeedsPerShotFlushing), and the
				// pipeline's shot teardown then sleeps the game thread until that encode exits, with the same dead cancel button as
				// per-shot flushing above. A job-level encode runs from the Export state after the editor has been handed back.
				if (EncodePath.Contains(TEXT("{shot_name}")) || EncodePath.Contains(TEXT("{camera_name}")))
				{
					OutError = LOCTEXT("PerShotEncode", "Editor World (no PIE) supports command-line encoding after the job only. Remove shot_name and camera_name from the encoder path or use PIE.");
					return false;
				}
			}

			if (const UMovieGraphSetStartEndConsoleCommandsNode* Commands = Cast<UMovieGraphSetStartEndConsoleCommandsNode>(Node))
			{
				if (Commands->ConsoleCommands && (!Commands->ConsoleCommands->AddStartCommands.IsEmpty() || !Commands->ConsoleCommands->AddEndCommands.IsEmpty()))
				{
					OutError = LOCTEXT("Commands", "Editor World (no PIE) cannot run start/end console commands because their editor-world changes cannot be restored.");
					return false;
				}
			}
		}
	}

	return true;
}

namespace UE::MovieGraph::Private
{
	/**
	 * Actor spawnables, including project subclasses, and Director Blueprint spawnables spawn through the capture's spawn
	 * register as they do for the open Sequencer. Replaceable bindings never resolve at runtime in an editor world; they
	 * spawn their preview spawnable instead.
	 */
	bool IsEditorEvaluableBinding(const UMovieSceneCustomBinding* InBinding)
	{
		const UMovieSceneReplaceableBindingBase* Replaceable = Cast<UMovieSceneReplaceableBindingBase>(InBinding);
		if (Replaceable && !Replaceable->PreviewSpawnable)
		{
			return true;
		}

		const UMovieSceneCustomBinding* Spawnable = Replaceable ? Replaceable->PreviewSpawnable.Get() : InBinding;
		return Spawnable->IsA<UMovieSceneSpawnableActorBindingBase>() || Spawnable->IsA<UMovieSceneSpawnableDirectorBlueprintBinding>();
	}

	/** Returns whether any valid binding ID held by InObject or anything it owns, at any depth, matches InPredicate. */
	bool HasBindingID(const UObject* InObject, TFunctionRef<bool(const FMovieSceneObjectBindingID&)> InPredicate)
	{
		TArray<UObject*> Objects;
		GetObjectsWithOuter(InObject, Objects, EGetObjectsFlags::IncludeNestedObjects);
		Objects.Add(const_cast<UObject*>(InObject));
		for (const UObject* Object : Objects)
		{
			for (TPropertyValueIterator<FStructProperty> Property(Object->GetClass(), Object); Property; ++Property)
			{
				if (Property.Key()->Struct == FMovieSceneObjectBindingID::StaticStruct())
				{
					const FMovieSceneObjectBindingID& Binding = *static_cast<const FMovieSceneObjectBindingID*>(Property.Value());
					if (Binding.IsValid() && InPredicate(Binding))
					{
						return true;
					}
				}
			}
		}

		return false;
	}

	/**
	 * Returns whether any valid binding ID a Director Blueprint carries matches InPredicate. Binding IDs reach its graphs
	 * through pin defaults, which are strings on non-UObject pins the property scan cannot see, and its variables through
	 * the generated class defaults.
	 */
	bool HasDirectorBlueprintBindingID(const UBlueprint* InBlueprint, TFunctionRef<bool(const FMovieSceneObjectBindingID&)> InPredicate)
	{
		TArray<UEdGraph*> Graphs;
		InBlueprint->GetAllGraphs(Graphs);
		for (const UEdGraph* Graph : Graphs)
		{
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				for (const UEdGraphPin* Pin : Node->Pins)
				{
					if (Pin->Direction != EGPD_Input || !Pin->LinkedTo.IsEmpty() || Pin->DefaultValue.IsEmpty()
						|| Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Struct || Pin->PinType.PinSubCategoryObject != FMovieSceneObjectBindingID::StaticStruct())
					{
						continue;
					}

					// Read as the Blueprint compiler does for a literal: fields omitted from the default keep the struct's constructed values.
					FMovieSceneObjectBindingID Binding;
					FMovieSceneObjectBindingID::StaticStruct()->ImportText(*Pin->DefaultValue, &Binding, nullptr, PPF_SerializedAsImportText, GLog, FMovieSceneObjectBindingID::StaticStruct()->GetName());
					if (Binding.IsValid() && InPredicate(Binding))
					{
						return true;
					}
				}
			}
		}

		const UObject* ClassDefaults = InBlueprint->GeneratedClass ? InBlueprint->GeneratedClass->GetDefaultObject(false) : nullptr;
		return ClassDefaults && HasBindingID(ClassDefaults, InPredicate);
	}

	/**
	 * Records the sequence ID of every subsequence path below a sequence the capture evaluates in place. Those IDs are
	 * unchanged, but duplicated parents accumulate them into their own paths.
	 */
	void GatherSharedSequenceIDs(UMovieSceneSequence* InSequence, TMap<UMovieSceneSequence*, TArray<TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>>>& OutSequenceIDs)
	{
		if (OutSequenceIDs.Contains(InSequence))
		{
			return;
		}

		// Added before recursing so a cycle, which validation rejects, cannot recurse forever.
		OutSequenceIDs.Add(InSequence);
		TArray<TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>> SequenceIDs;
		if (const UMovieScene* MovieScene = InSequence->GetMovieScene())
		{
			for (const UMovieSceneSection* Section : MovieScene->GetAllSections())
			{
				const UMovieSceneSubSection* SubSection = Cast<UMovieSceneSubSection>(Section);
				if (!SubSection)
				{
					continue;
				}

				const FMovieSceneSequenceID SubSequenceID = SubSection->GetSequenceID();
				SequenceIDs.Emplace(SubSequenceID, SubSequenceID);
				if (UMovieSceneSequence* SubSequence = SubSection->GetSequence())
				{
					GatherSharedSequenceIDs(SubSequence, OutSequenceIDs);
					for (const TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>& ChildID : OutSequenceIDs[SubSequence])
					{
						SequenceIDs.Emplace(ChildID.Key.AccumulateParentID(SubSequenceID), ChildID.Value.AccumulateParentID(SubSequenceID));
					}
				}
			}
		}

		OutSequenceIDs[InSequence] = MoveTemp(SequenceIDs);
	}

	/** Work item for ValidateSequence()'s explicit depth-first traversal of the subsequence hierarchy. */
	struct FPendingSequenceValidation
	{
		UMovieSceneSequence* Sequence = nullptr;

		/** Evaluated in place rather than duplicated, as are all sequences below one that isn't a Level Sequence. */
		bool bShared = false;

		/** Post-order entry that removes Sequence from the current path once its children have been visited. */
		bool bExit = false;
	};
}

bool UMovieGraphEditorDataSource::ValidateSequence(ULevelSequence* InSequence, FText& OutError)
{
	using namespace UE::MovieGraph::Private;

	OutError = FText::GetEmpty();
	if (!InSequence)
	{
		OutError = LOCTEXT("MissingSequence", "The sequence requested for editor-world evaluation is unavailable.");
		return false;
	}

	TSet<TPair<UMovieSceneSequence*, bool>> Visited;
	TSet<UMovieSceneSequence*> Visiting;
	TArray<FPendingSequenceValidation> Pending = { { InSequence } };
	while (!Pending.IsEmpty())
	{
		const FPendingSequenceValidation Entry = Pending.Pop();
		UMovieSceneSequence* Sequence = Entry.Sequence;
		if (Entry.bExit)
		{
			Visiting.Remove(Sequence);
			Visited.Add(TPair<UMovieSceneSequence*, bool>(Sequence, Entry.bShared));
			continue;
		}

		if (!Sequence || !Sequence->GetMovieScene() || Visited.Contains(TPair<UMovieSceneSequence*, bool>(Sequence, Entry.bShared)))
		{
			continue;
		}

		if (Visiting.Contains(Sequence))
		{
			OutError = LOCTEXT("SequenceCycle", "Editor World (no PIE) cannot evaluate a cyclic subsequence hierarchy.");
			return false;
		}

		// Depth-first with an explicit exit entry, so Visiting holds only the current path and a cycle is told apart from a
		// sequence that is simply reused.
		Visiting.Add(Sequence);
		Pending.Add({ Sequence, Entry.bShared, true });

		if (Entry.bShared)
		{
			// Nothing below a shared sequence is duplicated, so its local binding IDs still resolve, but IDs reaching up into
			// the duplicated parents, or down from the root through them, cannot be remapped without editing the source.
			if (HasBindingID(Sequence, [](const FMovieSceneObjectBindingID& Binding)
				{
					return Binding.IsFixedBinding() || Binding != FMovieSceneObjectBindingID(UE::MovieScene::FRelativeObjectBindingID(Binding.GetGuid(), Binding.GetRelativeSequenceID()));
				}))
			{
				OutError = FText::Format(LOCTEXT("SharedSequenceParentBinding", "Editor World (no PIE) cannot evaluate {0}: it binds to objects in its parent sequences. Use PIE."),
					FText::FromString(Sequence->GetName()));
				return false;
			}
		}
		else if (const UBlueprint* DirectorBlueprint = CastChecked<ULevelSequence>(Sequence)->GetDirectorBlueprint())
		{
			// Binding IDs in the duplicated sequences are remapped to the duplicates' sequence IDs, but the Director Blueprint is
			// shared with the source rather than duplicated, so a binding that stores a subsequence's ID would resolve to nothing.
			// Bindings resolved structurally (local, through a parent index, or fixed to the root) store only the root ID and are unaffected.
			if (HasDirectorBlueprintBindingID(DirectorBlueprint, [](const FMovieSceneObjectBindingID& Binding)
				{
					return Binding.GetRelativeSequenceID() != MovieSceneSequenceID::Root;
				}))
			{
				OutError = LOCTEXT("CrossSequenceDirectorBinding", "Editor World (no PIE) cannot evaluate Director Blueprint bindings to objects in a subsequence. Use bindings local to the sequence, or PIE.");
				return false;
			}
		}

		if (const FMovieSceneBindingReferences* Bindings = Sequence->GetBindingReferences())
		{
			for (const FMovieSceneBindingReference& Binding : Bindings->GetAllReferences())
			{
				if (Binding.CustomBinding && !IsEditorEvaluableBinding(Binding.CustomBinding))
				{
					OutError = FText::Format(LOCTEXT("CustomBinding", "Editor World (no PIE) cannot evaluate '{0}' in {1}: {2} bindings are not supported. Use possessables, actor spawnables, replaceable actors, or PIE."),
						Sequence->GetMovieScene()->GetObjectDisplayName(Binding.ID), FText::FromString(Sequence->GetName()), Binding.CustomBinding->GetBindingTypePrettyName());
					return false;
				}
			}
		}

		for (UMovieSceneSection* Section : Sequence->GetMovieScene()->GetAllSections())
		{
			// Mirror the compiler's filtering so subsequences disabled via deactivation or mute/solo are not validated.
			const UMovieSceneTrack* Track = Section->GetTypedOuter<UMovieSceneTrack>();
			if (!Section->IsActive() || Section->IsLocalEvalDisabled() || (Track && (Track->IsEvalDisabled() || Track->IsRowEvalDisabled(Section->GetRowIndex()))))
			{
				continue;
			}

			if (const UMovieSceneSubSection* SubSection = Cast<UMovieSceneSubSection>(Section))
			{
				UMovieSceneSequence* SubSequence = SubSection->GetSequence();
				Pending.Add({ SubSequence, Entry.bShared || !Cast<ULevelSequence>(SubSequence) });
			}
		}
	}

	return true;
}

bool UMovieGraphEditorDataSource::ValidateEvaluatedConfig(const UMovieGraphEvaluatedConfig* InConfig, FText& OutError) const
{
	if (!ValidateGraph(InConfig, OutError))
	{
		return false;
	}

	if (Settings.bStill)
	{
		const UMovieGraphGlobalOutputSettingNode* Output = InConfig->GetSettingForBranch<UMovieGraphGlobalOutputSettingNode>(UMovieGraphNode::GlobalsPinName);
		if (Output->HandleFrameCount != 0)
		{
			OutError = LOCTEXT("StillHandles", "Viewport stills render one frame per camera. Set Handle Frame Count to zero or use a sequence-range mode.");
			return false;
		}
	}

	if (Settings.bUseFixedCamera)
	{
		const UMovieGraphCameraSettingNode* Camera = InConfig->GetSettingForBranch<UMovieGraphCameraSettingNode>(UMovieGraphNode::GlobalsPinName);
		if (Camera->bRenderAllCameras)
		{
			OutError = LOCTEXT("FixedCameraConflict", "Render All Cameras conflicts with Quick Render's fixed viewport/selected camera mode. Disable Render All Cameras or select Current Sequence.");
			return false;
		}
	}

	return true;
}

ULevelSequence* UMovieGraphEditorDataSource::DuplicateSequence(ULevelSequence* InSequence, TMap<UMovieSceneSequence*, TArray<TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>>>& OutSequenceIDs)
{
	if (const TObjectPtr<ULevelSequence>* Existing = DuplicatedSequences.Find(InSequence))
	{
		return *Existing;
	}

	// A package per duplicate lets each keep its source's name, which subsequences often share.
	UPackage* CapturePackage = CreatePackage(*MakeUniqueObjectName(nullptr, UPackage::StaticClass(), FName("/Temp/MovieGraphEditorCapture")).ToString());
	CapturePackage->SetFlags(RF_Transient);

	// Copies must not be transactional, public, or standalone: nothing may undo, reference, or keep them alive.
	FObjectDuplicationParameters Parameters(InSequence, CapturePackage);
	Parameters.FlagMask = RF_AllFlags & ~(RF_Transactional | RF_Public | RF_Standalone);
	Parameters.ApplyFlags = RF_Transient;
	TMap<UObject*, UObject*> CreatedObjects;
	Parameters.CreatedObjects = &CreatedObjects;

	// Share the source's Director Blueprint, as PIE does, instead of copying it: each copy recompiles into a new class and
	// runs a garbage collection. Its contents are seeded too, because event sections reference its graph nodes, and the
	// duplicator would otherwise copy those nodes back into the original Blueprint.
	if (UBlueprint* DirectorBlueprint = InSequence->GetDirectorBlueprint())
	{
		// Compile pending edits first, as the user's Sequencer would on its next evaluation, so the copy's events bind to
		// current functions. The capture Sequencer doesn't compile on evaluate, which would happen mid-render.
		if (DirectorBlueprint->Status == BS_Unknown || DirectorBlueprint->Status == BS_Dirty)
		{
			FKismetEditorUtilities::CompileBlueprint(DirectorBlueprint, EBlueprintCompileOptions::SkipGarbageCollection);
		}

		Parameters.DuplicationSeed.Add(DirectorBlueprint, DirectorBlueprint);
		ForEachObjectWithOuter(DirectorBlueprint, [&Parameters](UObject* Inner)
		{
			Parameters.DuplicationSeed.Add(Inner, Inner);
		});
	}

	ULevelSequence* Duplicate = nullptr;
	{
		// The editor's post-duplicate hook would clear every event endpoint in the shared Blueprint, since it lives in another
		// sequence, and register the transient sections with that Blueprint. The copies' events are already correct.
		TGuardValue<UMovieSceneEventSectionBase::FPostDuplicateEvent> EventFixupGuard(UMovieSceneEventSectionBase::PostDuplicateSectionEvent,
			UMovieSceneEventSectionBase::FPostDuplicateEvent::CreateLambda([](UMovieSceneEventSectionBase*) {}));
		Duplicate = CastChecked<ULevelSequence>(StaticDuplicateObjectEx(Parameters));
	}

	DuplicatedSequences.Add(InSequence, Duplicate);

	// Local mute/solo state is transient, so duplication drops it. Carry it over so the render matches what Sequencer evaluates.
	for (const TPair<UObject*, UObject*>& Pair : CreatedObjects)
	{
		if (const UMovieSceneSection* SourceSection = Cast<UMovieSceneSection>(Pair.Key))
		{
			CastChecked<UMovieSceneSection>(Pair.Value)->SetLocalEvalDisabled(SourceSection->IsLocalEvalDisabled());
		}
		else if (const UMovieSceneTrack* SourceTrack = Cast<UMovieSceneTrack>(Pair.Key))
		{
			UMovieSceneTrack* DuplicateTrack = CastChecked<UMovieSceneTrack>(Pair.Value);
			DuplicateTrack->SetLocalEvalDisabled(SourceTrack->IsLocalEvalDisabled());
			for (const UMovieSceneSection* Section : SourceTrack->GetAllSections())
			{
				const int32 RowIndex = Section->GetRowIndex();
				DuplicateTrack->SetLocalRowEvalDisabled(SourceTrack->IsLocalRowEvalDisabled(RowIndex), RowIndex);
			}
		}
		else if (const UMovieSceneSpawnableDirectorBlueprintBinding* SourceSpawnable = Cast<UMovieSceneSpawnableDirectorBlueprintBinding>(Pair.Key))
		{
			// Director bindings drop their endpoint when duplicated into another package, but the endpoint lives in the shared
			// Director Blueprint, so the source's still applies. The replaceable variant below is the same.
			CastChecked<UMovieSceneSpawnableDirectorBlueprintBinding>(Pair.Value)->DynamicBinding = SourceSpawnable->DynamicBinding;
		}
		else if (const UMovieSceneReplaceableDirectorBlueprintBinding* SourceReplaceable = Cast<UMovieSceneReplaceableDirectorBlueprintBinding>(Pair.Key))
		{
			CastChecked<UMovieSceneReplaceableDirectorBlueprintBinding>(Pair.Value)->DynamicBinding = SourceReplaceable->DynamicBinding;
		}
	}

	// The capture expands shot ranges on the copy, which a read-only or range-locked source would refuse.
	Duplicate->GetMovieScene()->SetReadOnly(false);
	Duplicate->GetMovieScene()->SetPlaybackRangeLocked(false);

	TArray<TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>> SequenceIDs;
	for (const TPair<UObject*, UObject*>& Pair : CreatedObjects)
	{
		const UMovieSceneSubSection* SourceSubSection = Cast<UMovieSceneSubSection>(Pair.Key);
		if (!SourceSubSection)
		{
			continue;
		}

		UMovieSceneSubSection* DuplicateSubSection = CastChecked<UMovieSceneSubSection>(Pair.Value);

		// Other sequence types are evaluated in place, along with everything below them.
		UMovieSceneSequence* SubSequence = SourceSubSection->GetSequence();
		if (ULevelSequence* SubLevelSequence = Cast<ULevelSequence>(SubSequence))
		{
			DuplicateSubSection->SetSequence(DuplicateSequence(SubLevelSequence, OutSequenceIDs));
		}
		else if (SubSequence)
		{
			UE::MovieGraph::Private::GatherSharedSequenceIDs(SubSequence, OutSequenceIDs);
		}

		// Subsequence IDs hash the subsequence's path, so each duplicate's differs from its source's.
		const FMovieSceneSequenceID SourceID = SourceSubSection->GetSequenceID();
		const FMovieSceneSequenceID DuplicateID = DuplicateSubSection->GetSequenceID();
		SequenceIDs.Emplace(SourceID, DuplicateID);

		// Deeper paths accumulate each parent's ID onto the child-most one. Missing only within a cycle, which validation rejects.
		if (const TArray<TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>>* ChildIDs = SubSequence ? OutSequenceIDs.Find(SubSequence) : nullptr)
		{
			for (const TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>& ChildID : *ChildIDs)
			{
				SequenceIDs.Emplace(ChildID.Key.AccumulateParentID(SourceID), ChildID.Value.AccumulateParentID(DuplicateID));
			}
		}
	}

	OutSequenceIDs.Add(InSequence, MoveTemp(SequenceIDs));
	return Duplicate;
}

void UMovieGraphEditorDataSource::RemapBindingSequenceIDs(const TMap<UMovieSceneSequence*, TArray<TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>>>& InSequenceIDs)
{
	// A binding's sequence ID is a path from its own sequence (local), from one of its parents (external), or from the root
	// (fixed). Every path below every sequence is mapped, so all three resolve without knowing where each sequence is nested.
	// Source and duplicate IDs are each a function of the same path, so sequences sharing a path agree on its mapping.
	TMap<FMovieSceneSequenceID, FMovieSceneSequenceID> DuplicateIDs;
	for (const TPair<UMovieSceneSequence*, TArray<TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>>>& Sequence : InSequenceIDs)
	{
		for (const TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>& SequenceID : Sequence.Value)
		{
			DuplicateIDs.Add(SequenceID.Key, SequenceID.Value);
		}
	}

	if (DuplicateIDs.IsEmpty())
	{
		return;
	}

	// The binding ID exposes no setter for its sequence ID that preserves the parent index it resolves from.
	static const FIntProperty* SequenceIDProperty = CastFieldChecked<FIntProperty>(FMovieSceneObjectBindingID::StaticStruct()->FindPropertyByName("SequenceID"));
	for (const TPair<TObjectPtr<ULevelSequence>, TObjectPtr<ULevelSequence>>& Pair : DuplicatedSequences)
	{
		TArray<UObject*> SequenceObjects;
		GetObjectsWithOuter(Pair.Value, SequenceObjects, EGetObjectsFlags::IncludeNestedObjects);
		for (UObject* Object : SequenceObjects)
		{
			for (TPropertyValueIterator<FStructProperty> Property(Object->GetClass(), Object); Property; ++Property)
			{
				if (Property.Key()->Struct == FMovieSceneObjectBindingID::StaticStruct())
				{
					// The iterator only yields const values, but walks the duplicate's own mutable memory.
					void* Binding = const_cast<void*>(Property.Value());
					const FMovieSceneSequenceID SequenceID = static_cast<const FMovieSceneObjectBindingID*>(Binding)->GetRelativeSequenceID();
					if (const FMovieSceneSequenceID* DuplicateID = DuplicateIDs.Find(SequenceID))
					{
						SequenceIDProperty->SetPropertyValue_InContainer(Binding, static_cast<int32>(DuplicateID->GetInternalValue()));
					}
				}
			}
		}
	}
}

void UMovieGraphEditorDataSource::CacheDataPreJob(const FMovieGraphInitConfig& InInitConfig)
{
	Session = MakeUnique<FMovieGraphEditorCaptureSession>(GetWorld());

	// The editor world's subsystem is long-lived and may hold layers the user registered and activated to preview them. The
	// pipeline Resets the subsystem when it populates it, which would revert that preview and discard those layers, so they
	// are parked here instead, with their modifiers still applied, and swapped back in OnCaptureFinished once the render's
	// own layers have been reverted and cleared.
	GetWorld()->GetSubsystem<UMovieGraphRenderLayerSubsystem>()->SwapRenderLayers(CachedRenderLayers, CachedActiveRenderLayer);

	if (Settings.bEvaluateSequence)
	{
		TMap<UMovieSceneSequence*, TArray<TPair<FMovieSceneSequenceID, FMovieSceneSequenceID>>> SequenceIDs;
		CaptureSequence = DuplicateSequence(SourceSequence, SequenceIDs);
		RemapBindingSequenceIDs(SequenceIDs);

		// Live spawnables outside the capture's current time must not remain visible behind the private evaluation.
		for (TActorIterator<AActor> Actor(GetWorld()); Actor; ++Actor)
		{
			const TOptional<FMovieSceneSpawnableAnnotation> Annotation = FMovieSceneSpawnableAnnotation::Find(*Actor);
			if (Annotation && SequenceIDs.Contains(Annotation->OriginatingSequence.Get()))
			{
				Session->BorrowedVisibility.Add(*Actor, TPair<bool, bool>(Actor->IsHidden(), Actor->IsTemporarilyHiddenInEditor()));
				Actor->SetActorHiddenInGame(true);
				Actor->SetIsTemporarilyHiddenInEditor(true);
			}
		}
	}
	else
	{
		CaptureSequence = NewObject<ULevelSequence>(this, SourceSequence ? SourceSequence->GetFName() : FName("Viewport"), RF_Transient);
		CaptureSequence->Initialize();
		UMovieScene* CaptureMovieScene = CaptureSequence->GetMovieScene();
		if (SourceSequence)
		{
			const UMovieScene* SourceMovieScene = SourceSequence->GetMovieScene();
			CaptureMovieScene->SetDisplayRate(SourceMovieScene->GetDisplayRate());
			CaptureMovieScene->SetTickResolutionDirectly(SourceMovieScene->GetTickResolution());
			CaptureMovieScene->SetPlaybackRange(SourceMovieScene->GetPlaybackRange());
		}

		if (CaptureMovieScene->GetPlaybackRange().IsEmpty())
		{
			CaptureMovieScene->SetPlaybackRange(0, GetTickResolution().AsFrameNumber(1.0).Value);
		}
	}

	// The pipeline builds its shot list from the job's sequence, so point it at the private copy.
	GetOwningGraph()->GetCurrentJob()->Sequence = FSoftObjectPath(CaptureSequence);

	// The job-level output settings decide the capture range. Validating the same flattened graph costs nothing extra.
	FMovieGraphTraversalContext Context;
	Context.Job = GetOwningGraph()->GetCurrentJob();
	Context.RootGraph = Context.Job->GetGraphPreset();
	FString Error;
	const UMovieGraphEvaluatedConfig* Config = Context.RootGraph->CreateFlattenedGraph(Context, Error);
	if (!GetOwningGraph()->ValidateDataSourceConfig(Config))
	{
		return;
	}

	UMovieGraphGlobalOutputSettingNode* Output = Config->GetSettingForBranch<UMovieGraphGlobalOutputSettingNode>(UMovieGraphNode::GlobalsPinName);
	OverrideSequencePlaybackRangeFromGlobalOutputSettings(CaptureSequence, Output);

	// A still is exactly one output frame: snap the range to the output-rate frame that contains the playback start.
	if (Settings.bStill)
	{
		UMovieScene* MovieScene = CaptureSequence->GetMovieScene();
		const FFrameRate OutputRate = UMovieGraphBlueprintLibrary::GetEffectiveFrameRate(Output, GetDisplayRate());
		const FFrameNumber OutputFrame = FFrameRate::TransformTime(MovieScene->GetPlaybackRange().GetLowerBoundValue(), GetTickResolution(), OutputRate).FloorToFrame();
		const FFrameNumber Start = FFrameRate::TransformTime(OutputFrame, OutputRate, GetTickResolution()).CeilToFrame();
		const FFrameNumber End = FFrameRate::TransformTime(OutputFrame + 1, OutputRate, GetTickResolution()).FloorToFrame();
		MovieScene->SetPlaybackRange(TRange<FFrameNumber>(Start, End));
	}

	if (Settings.bEvaluateSequence)
	{
		TSharedRef<UE::MovieGraph::Private::FEditorCaptureSpawnRegister> SpawnRegister = MakeShared<UE::MovieGraph::Private::FEditorCaptureSpawnRegister>();
		SpawnRegister->Editors = Session->OpenLevelSequenceEditors.FilterByPredicate([this](const TWeakPtr<ISequencer>& WeakEditor)
		{
			const TSharedPtr<ISequencer> Editor = WeakEditor.Pin();
			return Editor && Editor->GetRootMovieSceneSequence() == SourceSequence;
		});
		SpawnRegister->BorrowedVisibility = &Session->BorrowedVisibility;

		FSequencerInitParams Parameters;
		Parameters.RootSequence = CaptureSequence;

		// Must be bound: Sequencer re-reads only bound attributes on evaluation, and resets a constant one to null.
		Parameters.PlaybackContext = TAttribute<UObject*>::CreateLambda([WeakWorld = MakeWeakObjectPtr(GetWorld())]() -> UObject*
		{
			return WeakWorld.Get();
		});
		Parameters.EventContexts = TAttribute<TArray<UObject*>>(TArray<UObject*>());
		Parameters.SpawnRegister = SpawnRegister;
		Parameters.ViewParams.UniqueName = TEXT("MovieGraphEditorCapture");
		Parameters.ViewParams.bReadOnly = true;

		// Simple View extends a menu shared by every Sequencer, which rebuilds all editor toolbars, and removing it when the
		// capture ends also strips the entries the user's open Sequencer added.
		Parameters.HostCapabilities.bSupportsSimpleView = false;
		CaptureSequencer = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer").CreateSequencer(Parameters);

		// The session holds every other Sequencer; this one evaluates only while SyncDataSourceTime lifts its own suspension.
		CaptureSequencer->SetExemptFromGlobalEvaluationSuspension(true);
		CaptureSequencer->GetSequencerSettings()->SetRerunConstructionScripts(false);
		CaptureSequencer->GetSequencerSettings()->SetCompileDirectorOnEvaluate(false);
		CaptureSequencer->SetPerspectiveViewportCameraCutEnabled(false);
		CaptureSequencer->EnterSilentMode();
		CaptureSequencer->PreAnimatedState.EnableGlobalPreAnimatedStateCapture();

		// Lets the audio renderer keep sequence audio playing across shot boundaries, as it does for a sequence player.
		CaptureSequencer->GetSharedPlaybackState()->SetOrAddCapability<UE::MovieScene::FMovieSceneAudioRecordingCapability>();

		// Held until SyncDataSourceTime asks for a frame.
		CaptureSequencer->SetPlaybackStatus(EMovieScenePlayerStatus::Stopped);
		CaptureSequencer->SuspendEvaluation();
	}
}

void UMovieGraphEditorDataSource::UpdateShotList()
{
	Super::UpdateShotList();

	// Stills get one synthetic shot per camera, cloned from the single shot the base class built for the range.
	if (Settings.bStill && !GetOwningGraph()->GetCurrentJob()->ShotInfo.IsEmpty())
	{
		UMoviePipelineExecutorJob* Job = GetOwningGraph()->GetCurrentJob();
		UMoviePipelineExecutorShot* TemplateShot = Job->ShotInfo[0];
		Job->ShotInfo.Reset();
		for (int32 Index = 0; Index < Settings.Cameras.Num(); ++Index)
		{
			UMoviePipelineExecutorShot* Shot = DuplicateObject<UMoviePipelineExecutorShot>(TemplateShot, Job);

			// ShotInfo is not reflected, so DuplicateObject leaves it default.
			Shot->ShotInfo = TemplateShot->ShotInfo;
			Shot->InnerName = Settings.CameraNames[Index];
			Shot->SidecarCameras.Reset();
			Shot->SidecarCameras.AddDefaulted_GetRef().Name = Shot->InnerName;
			Job->ShotInfo.Add(Shot);
		}
	}
}

void UMovieGraphEditorDataSource::CacheHierarchyForShot(const TObjectPtr<UMoviePipelineExecutorShot>& InShot)
{
	if (!Settings.bStill)
	{
		Super::CacheHierarchyForShot(InShot);
	}
}

void UMovieGraphEditorDataSource::RestoreHierarchyForShot(const TObjectPtr<UMoviePipelineExecutorShot>& InShot)
{
	if (!Settings.bStill)
	{
		Super::RestoreHierarchyForShot(InShot);
	}
}

void UMovieGraphEditorDataSource::MuteShot(const TObjectPtr<UMoviePipelineExecutorShot>& InShot)
{
	if (!Settings.bStill)
	{
		Super::MuteShot(InShot);
	}
}

void UMovieGraphEditorDataSource::UnmuteShot(const TObjectPtr<UMoviePipelineExecutorShot>& InShot)
{
	if (!Settings.bStill)
	{
		Super::UnmuteShot(InShot);
	}
}

void UMovieGraphEditorDataSource::ExpandShot(
	const TObjectPtr<UMoviePipelineExecutorShot>& InShot,
	int32 InLeftDeltaFrames,
	int32 InLeftDeltaFramesUserPoV,
	int32 InRightDeltaFrames,
	bool bInPrepass)
{
	// Each still camera samples the same scene; its synthetic shot must not mute or expand that scene.
	if (!Settings.bStill)
	{
		Super::ExpandShot(InShot, InLeftDeltaFrames, InLeftDeltaFramesUserPoV, InRightDeltaFrames, bInPrepass);
	}
}

FFrameRate UMovieGraphEditorDataSource::GetTickResolution() const
{
	if (ensure(CaptureSequence))
	{
		return CaptureSequence->GetMovieScene()->GetTickResolution();
	}

	return FFrameRate(24000, 1);
}

FFrameRate UMovieGraphEditorDataSource::GetDisplayRate() const
{
	if (ensure(CaptureSequence))
	{
		return CaptureSequence->GetMovieScene()->GetDisplayRate();
	}

	return FFrameRate(24, 1);
}

void UMovieGraphEditorDataSource::SyncDataSourceTime(const FFrameTime& InTime)
{
	UMoviePipelineExecutorShot* CurrentShot = GetOwningGraph()->GetActiveShotList()[GetOwningGraph()->GetCurrentShotIndex()];

	// Stills without sequence evaluation have no Sequencer; the scene stays as the editor left it, but their fixed
	// cameras still need streaming.
	if (CaptureSequencer)
	{
		CaptureSequencer->ResumeEvaluation();
		if (Settings.bStill)
		{
			CaptureSequencer->SetGlobalTime(Settings.StillEvaluationTime, false);
			CaptureSequencer->ForceEvaluate();
		}
		else
		{
			// Audio only starts, and stays in sync, when evaluated as continuous forward playback between samples.
			const bool bHasJumped = !bIsPlaying || EvaluatedShot != CurrentShot || InTime < LastEvaluatedTime;
			CaptureSequencer->EvaluateGlobalTime(InTime, bIsPlaying ? EMovieScenePlayerStatus::Playing : EMovieScenePlayerStatus::Stopped, bHasJumped);
		}

		CaptureSequencer->SuspendEvaluation();
	}

	EvaluatedShot = CurrentShot;
	LastEvaluatedTime = InTime;
	AddStreamingViews(CurrentShot);
}

void UMovieGraphEditorDataSource::PlayDataSource()
{
	bIsPlaying = true;
}

void UMovieGraphEditorDataSource::PauseDataSource()
{
	bIsPlaying = false;
}

void UMovieGraphEditorDataSource::StopDataSource()
{
	bIsPlaying = false;
}

void UMovieGraphEditorDataSource::SetIsRecordingAudio(bool bInIsRecordingAudio)
{
	if (CaptureSequencer)
	{
		if (UE::MovieScene::FMovieSceneAudioRecordingCapability* AudioRecording = CaptureSequencer->GetSharedPlaybackState()->FindCapability<UE::MovieScene::FMovieSceneAudioRecordingCapability>())
		{
			AudioRecording->bIsRecordingAudio = bInIsRecordingAudio;
		}
	}
}

TArray<UE::MovieGraph::FMinimalCameraInfo> UMovieGraphEditorDataSource::GetCameraInformation(UMoviePipelineExecutorShot* InShot, bool bIncludeSidecar) const
{
	TArray<UE::MovieGraph::FMinimalCameraInfo> Cameras;
	int32 MissingCameraIndex = INDEX_NONE;
	if (!ResolveCameraInformation(InShot, bIncludeSidecar, Cameras, MissingCameraIndex))
	{
		// Warm-up output is discarded, and a spawnable camera's spawn section can begin after the warm-up range, so only a
		// frame that would produce output needs the camera.
		if (InShot->ShotInfo.State != EMovieRenderShotState::WarmingUp)
		{
			UE_LOGF(LogMovieRenderPipeline, Error, "Editor World render could not resolve camera %d for shot '%ls'.", MissingCameraIndex, *InShot->InnerName);
			GetOwningGraph()->RequestShutdown(true);
		}

		return {};
	}

	return Cameras;
}

void UMovieGraphEditorDataSource::AddStreamingViews(UMoviePipelineExecutorShot* InShot) const
{
	// Without a time step, the evaluation was not requested for a frame that will render.
	const UMovieGraphTimeStepBase* TimeStep = GetOwningGraph()->GetTimeStepInstance();
	UMovieGraphEvaluatedConfig* Config = TimeStep ? TimeStep->GetCalculatedTimeData().EvaluatedConfig.Get() : nullptr;
	if (!Config)
	{
		return;
	}

	const UMovieGraphCameraSettingNode* CameraSetting = Config->GetSettingForBranch<UMovieGraphCameraSettingNode>(UMovieGraphNode::GlobalsPinName);
	TArray<UE::MovieGraph::FMinimalCameraInfo> Cameras;
	int32 MissingCameraIndex = INDEX_NONE;

	// An unresolved camera is reported, and the render stopped, when the renderer asks for it.
	ResolveCameraInformation(InShot, CameraSetting && CameraSetting->bRenderAllCameras, Cameras, MissingCameraIndex);
	const float ScreenSize = static_cast<float>(UMovieGraphBlueprintLibrary::GetOverscannedResolution(Config).X);
	for (const UE::MovieGraph::FMinimalCameraInfo& Camera : Cameras)
	{
		// Otherwise only the editor viewports are streamed for, and they stay where the user left them during the capture.
		// Not an override location: the streaming manager ignores those unless a movie is playing.
		const float FOVScreenSize = ScreenSize / FMath::Tan(FMath::DegreesToRadians(Camera.ViewInfo.FOV * 0.5f));
		IStreamingManager::Get().AddViewInformation(Camera.ViewInfo.Location, ScreenSize, FOVScreenSize, 1.0f, false, 0.0f, nullptr, GetWorld());
	}
}

bool UMovieGraphEditorDataSource::ResolveCameraInformation(UMoviePipelineExecutorShot* InShot, bool bIncludeSidecar, TArray<UE::MovieGraph::FMinimalCameraInfo>& OutCameras, int32& OutMissingCameraIndex) const
{
	if (Settings.bUseFixedCamera)
	{
		const int32 Index = Settings.bStill ? GetOwningGraph()->GetCurrentJob()->ShotInfo.IndexOfByKey(InShot) : 0;
		if (Settings.Cameras.IsValidIndex(Index))
		{
			OutCameras = { Settings.Cameras[Index] };
			return true;
		}
	}

	// The shot has not been synced yet, so its bindings are unresolved. Report no cameras rather than a missing one; the
	// first sync happens before any output frame.
	if (EvaluatedShot != InShot)
	{
		return true;
	}

	// Entry 0 is the camera cut's camera; sidecar cameras follow it in the shot's list.
	OutCameras.SetNum(bIncludeSidecar ? InShot->SidecarCameras.Num() : 1);
	for (int32 Index = 0; Index < OutCameras.Num(); ++Index)
	{
		UCameraComponent* Camera = nullptr;
		const TSharedPtr<::MoviePipeline::FCameraCutSubSectionHierarchyNode>& Hierarchy = InShot->ShotInfo.SubSectionHierarchy;
		if (CaptureSequencer && Hierarchy && Hierarchy->CameraCutSection.IsValid())
		{
			const FMovieSceneObjectBindingID& Binding = Hierarchy->CameraCutSection->GetCameraBindingID();
			const TArrayView<TWeakObjectPtr<UObject>> Objects = Binding.ResolveBoundObjects(Hierarchy->NodeID, *CaptureSequencer);
			Camera = Objects.IsEmpty() ? nullptr : MovieSceneHelpers::CameraComponentFromRuntimeObject(Objects[0].Get());
		}

		// With sidecars, the shot's own camera list is authoritative, entry 0 included.
		if (bIncludeSidecar && CaptureSequencer)
		{
			const FMoviePipelineSidecarCamera& Sidecar = InShot->SidecarCameras[Index];
			TArrayView<TWeakObjectPtr<UObject>> Objects = CaptureSequencer->FindBoundObjects(Sidecar.BindingId, Sidecar.SequenceId);
			Camera = Objects.IsEmpty() ? nullptr : MovieSceneHelpers::CameraComponentFromRuntimeObject(Objects[0].Get());
		}

		// The editor world has no player camera manager; the camera's own post-process settings apply directly.
		OutCameras[Index].bUseCameraManagerPostProcess = false;
		if (Camera)
		{
			Camera->GetCameraView(GetWorld()->GetDeltaSeconds(), OutCameras[Index].ViewInfo);
			OutCameras[Index].ViewActor = Camera->GetOwner();
		}
		else
		{
			OutCameras.Reset();
			OutMissingCameraIndex = Index;
			return false;
		}
	}

	return true;
}

void UMovieGraphEditorDataSource::OnCaptureFinished()
{
	if (!Session || Session->bEditorStateRestored)
	{
		return;
	}

	// Reset reverts every modifier the render applied before the user's layers are swapped back in.
	UMovieGraphRenderLayerSubsystem* Layers = GetWorld()->GetSubsystem<UMovieGraphRenderLayerSubsystem>();
	Layers->Reset();

	if (CaptureSequencer)
	{
		CaptureSequencer->RestorePreAnimatedState();
		CaptureSequencer->GetSpawnRegister().CleanUp(CaptureSequencer->GetSharedPlaybackState());

		// Released while still suspended, so a lingering reference can't re-evaluate into the restored editor world.
		CaptureSequencer.Reset();
	}

	Layers->SwapRenderLayers(CachedRenderLayers, CachedActiveRenderLayer);

	// Output encoding still retains the pipeline's editor-world outer, so map loads remain blocked.
	Session->RestoreEditorState();
}

void UMovieGraphEditorDataSource::RestoreCachedDataPostJob()
{
	OnCaptureFinished();
	Session.Reset();
}

#undef LOCTEXT_NAMESPACE

