// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioDevice.h"
#include "Bindings/MovieSceneReplaceableActorBinding.h"
#include "Bindings/MovieSceneSpawnableActorBinding.h"
#include "Bindings/MovieSceneSpawnableDirectorBlueprintBinding.h"
#include "Graph/MovieGraphEditorDataSource.h"
#include "Graph/MovieGraphEditorExecutor.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/MovieGraphQuickRenderSettings.h"
#include "Graph/MovieGraphRenderLayerSubsystem.h"
#include "Graph/Nodes/MovieGraphApplyViewportLookNode.h"
#include "Graph/Nodes/MovieGraphCameraNode.h"
#include "Graph/Nodes/MovieGraphDeferredPassNode.h"
#include "Graph/Nodes/MovieGraphExecuteScriptNode.h"
#include "Graph/Nodes/MovieGraphGlobalGameOverrides.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "Graph/Nodes/MovieGraphOutputNode.h"
#include "Graph/Nodes/MovieGraphRenderLayerNode.h"
#include "Graph/Nodes/MovieGraphSamplingMethodNode.h"
#include "Graph/Nodes/MovieGraphUIRendererNode.h"
#include "Graph/Nodes/MovieGraphWarmUpSettingNode.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Camera/CameraActor.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "ContentStreaming.h"
#include "Engine/Blueprint.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameModeBase.h"
#include "LevelSequence.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "LevelSequenceDirector.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "MovieGraphImageSequenceOutputNode.h"
#include "MoviePipelineQueue.h"
#include "MovieRenderPipelineDataTypes.h"
#include "MovieScene.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneEventUtils.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieSceneSequenceEditor.h"
#include "MovieSceneSpawnable.h"
#include "MovieSceneToolHelpers.h"
#include "Sections/MovieSceneAudioSection.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "Sections/MovieSceneEventTriggerSection.h"
#include "Sections/MovieSceneSubSection.h"
#include "Tracks/MovieSceneSpawnTrack.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sound/SoundBase.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "Tracks/MovieSceneEventTrack.h"
#include "Tracks/MovieSceneAudioTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SWindow.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::MovieGraph::Private::Tests
{
	void AddViewportTestRenderLayer(UMovieGraphConfig* Graph)
	{
		UMovieGraphOutput* Branch = Graph->AddOutput();
		UMovieGraphRenderLayerNode* Layer = Graph->ConstructRuntimeNode<UMovieGraphRenderLayerNode>(UMovieGraphRenderLayerNode::StaticClass());
		UMovieGraphDeferredRenderPassNode* Renderer = Graph->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>(UMovieGraphDeferredRenderPassNode::StaticClass());
		UMovieGraphImageSequenceOutputNode_PNG* Images = Graph->ConstructRuntimeNode<UMovieGraphImageSequenceOutputNode_PNG>(UMovieGraphImageSequenceOutputNode_PNG::StaticClass());
		Graph->AddLabeledEdge(Renderer, NAME_None, Images, NAME_None);
		Graph->AddLabeledEdge(Images, NAME_None, Layer, NAME_None);
		Graph->AddLabeledEdge(Layer, NAME_None, Graph->GetOutputNode(), FName(Branch->GetMemberName()));
	}

	template<typename NodeType>
	NodeType* MakeViewportTestGraph(UMovieGraphConfig*& OutGraph)
	{
		OutGraph = NewObject<UMovieGraphConfig>();
		AddViewportTestRenderLayer(OutGraph);
		NodeType* Node = OutGraph->ConstructRuntimeNode<NodeType>(NodeType::StaticClass());
		OutGraph->AddLabeledEdge(Node, NAME_None, OutGraph->GetOutputNode(), UMovieGraphNode::GlobalsPinName);
		return Node;
	}

	UMovieGraphEvaluatedConfig* EvaluateViewportTestGraph(UMovieGraphConfig* Graph)
	{
		FMovieGraphTraversalContext Context;
		Context.RootGraph = Graph;
		FString Error;
		return Graph->CreateFlattenedGraph(Context, Error);
	}

	/** Returns the idle editor world a capture test can own, or null (with the reason reported) when the test must not run. */
	UWorld* GetIdleEditorWorldForTest(FAutomationTestBase* Test, bool bRequiresRenderer)
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		if (!World || GEditor->PlayWorld)
		{
			Test->AddError(TEXT("This test requires an idle editor world."));
			return nullptr;
		}

		if (bRequiresRenderer && !FApp::CanEverRender())
		{
			Test->AddInfo(TEXT("Skipped: this test renders frames and requires a renderer."));
			return nullptr;
		}

		return World;
	}

	FString MakeViewportTestOutputDirectory()
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation/EditorWorldRender"), FGuid::NewGuid().ToString());
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldDefaultsTest, "MovieGraph.EditorWorldRender.DefaultsAndSnapshot", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieGraphEditorWorldDefaultsTest::RunTest(const FString& Parameters)
{
	UMovieGraphQuickRenderModeSettings* Settings = NewObject<UMovieGraphQuickRenderModeSettings>();
	TestEqual(TEXT("Existing settings default to PIE"), Settings->ExecutionMode, EMovieGraphQuickRenderExecutionMode::PlayInEditor);
	Settings->ExecutionMode = EMovieGraphQuickRenderExecutionMode::EditorWorld;
	TestEqual(TEXT("Mode survives duplication"), DuplicateObject(Settings, GetTransientPackage())->ExecutionMode, EMovieGraphQuickRenderExecutionMode::EditorWorld);

	UMovieGraphConfig* Graph;
	UMovieGraphApplyViewportLookNode* Look = UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphApplyViewportLookNode>(Graph);
	Look->bOverride_ViewportSnapshot = true;
	Look->ViewportSnapshot.bIsValid = true;
	Look->ViewportSnapshot.ViewMode = VMI_Unlit;
	FEngineShowFlags Flags(EShowFlagInitMode::ESFIM_Editor);
	Flags.SetFog(false);
	Look->ViewportSnapshot.ShowFlags = Flags.ToString();
	UMovieGraphEvaluatedConfig* Config = UE::MovieGraph::Private::Tests::EvaluateViewportTestGraph(Graph);
	if (!TestNotNull(TEXT("Snapshot graph evaluates"), Config))
	{
		return false;
	}

	const UMovieGraphApplyViewportLookNode* EvaluatedLook = Config->GetSettingForBranch<UMovieGraphApplyViewportLookNode>(UMovieGraphNode::GlobalsPinName, false);
	if (TestNotNull(TEXT("Snapshot node survives flattening"), EvaluatedLook))
	{
		EViewModeIndex ViewMode = VMI_Lit;
		FEngineShowFlags CapturedFlags(EShowFlagInitMode::ESFIM_Game);
		TestTrue(TEXT("Snapshot is available without an active viewport"), EvaluatedLook->GetViewportInfo(CapturedFlags, ViewMode));
		TestEqual(TEXT("Captured view mode"), ViewMode, VMI_Unlit);
		TestFalse(TEXT("Captured show flags"), CapturedFlags.Fog);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldValidationTest, "MovieGraph.EditorWorldRender.GraphValidation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieGraphEditorWorldValidationTest::RunTest(const FString& Parameters)
{
	UMovieGraphConfig* Graph;
	FText Error;
	TestFalse(TEXT("Null graph rejected"), UMovieGraphEditorDataSource::ValidateGraph(nullptr, Error));
	TestFalse(TEXT("Rejection explains why"), Error.IsEmpty());

	UMovieGraphGlobalGameOverridesNode* Overrides = UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphGlobalGameOverridesNode>(Graph);
	TestTrue(TEXT("Rendering quality overrides supported"), UMovieGraphEditorDataSource::ValidateGraph(UE::MovieGraph::Private::Tests::EvaluateViewportTestGraph(Graph), Error));
	Overrides->bOverride_SoftGameModeOverride = true;
	Overrides->SoftGameModeOverride = AGameModeBase::StaticClass();
	TestFalse(TEXT("GameMode override rejected"), UMovieGraphEditorDataSource::ValidateGraph(UE::MovieGraph::Private::Tests::EvaluateViewportTestGraph(Graph), Error));

	UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphExecuteScriptNode>(Graph);
	TestFalse(TEXT("Script node rejected before allocation"), UMovieGraphEditorDataSource::ValidateGraph(UE::MovieGraph::Private::Tests::EvaluateViewportTestGraph(Graph), Error));

	UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphGlobalOutputSettingNode>(Graph);
	UMovieGraphUIRendererNode* UIRenderer = Graph->ConstructRuntimeNode<UMovieGraphUIRendererNode>(UMovieGraphUIRendererNode::StaticClass());
	for (const TObjectPtr<UMovieGraphNode>& Node : Graph->GetNodes())
	{
		if (Node->IsA<UMovieGraphDeferredRenderPassNode>())
		{
			Graph->AddLabeledEdge(UIRenderer, NAME_None, Node, NAME_None);
		}
	}

	TestFalse(TEXT("UI Renderer rejected on a render layer branch"), UMovieGraphEditorDataSource::ValidateGraph(UE::MovieGraph::Private::Tests::EvaluateViewportTestGraph(Graph), Error));

	UMovieGraphSamplingMethodNode* Sampling = UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphSamplingMethodNode>(Graph);
	TestTrue(TEXT("Default sampling supported"), UMovieGraphEditorDataSource::ValidateGraph(UE::MovieGraph::Private::Tests::EvaluateViewportTestGraph(Graph), Error));
	Sampling->bOverride_SamplingMethodClass = true;
	Sampling->SamplingMethodClass = FSoftClassPath(TEXT("/Script/MovieRenderPipelineCore.MovieGraphTimeStepBase"));
	TestFalse(TEXT("Custom time step rejected"), UMovieGraphEditorDataSource::ValidateGraph(UE::MovieGraph::Private::Tests::EvaluateViewportTestGraph(Graph), Error));

	UMovieGraphEditorDataSource* DataSource = NewObject<UMovieGraphEditorDataSource>();
	FMovieGraphEditorRenderSettings CaptureSettings;
	DataSource->Configure(CaptureSettings);
	UMovieGraphCameraSettingNode* Camera = UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphCameraSettingNode>(Graph);
	Camera->bOverride_bRenderAllCameras = true;
	Camera->bRenderAllCameras = true;
	TestFalse(TEXT("Fixed camera and Render All Cameras conflict"), DataSource->ValidateEvaluatedConfig(UE::MovieGraph::Private::Tests::EvaluateViewportTestGraph(Graph), Error));
	CaptureSettings.bUseFixedCamera = false;
	DataSource->Configure(CaptureSettings);
	TestTrue(TEXT("Sequence camera mode supports sidecars"), DataSource->ValidateEvaluatedConfig(UE::MovieGraph::Private::Tests::EvaluateViewportTestGraph(Graph), Error));

	UMovieGraphGlobalOutputSettingNode* Output = UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphGlobalOutputSettingNode>(Graph);
	Output->bOverride_HandleFrameCount = true;
	Output->HandleFrameCount = 1;
	TestFalse(TEXT("Stills cannot grow through handles"), DataSource->ValidateEvaluatedConfig(UE::MovieGraph::Private::Tests::EvaluateViewportTestGraph(Graph), Error));
	CaptureSettings.bStill = false;
	DataSource->Configure(CaptureSettings);
	TestTrue(TEXT("Sequence ranges support handles"), DataSource->ValidateEvaluatedConfig(UE::MovieGraph::Private::Tests::EvaluateViewportTestGraph(Graph), Error));
	Output->bOverride_bFlushDiskWritesPerShot = true;
	Output->bFlushDiskWritesPerShot = true;
	TestFalse(TEXT("Blocking per-shot flush rejected"), DataSource->ValidateEvaluatedConfig(UE::MovieGraph::Private::Tests::EvaluateViewportTestGraph(Graph), Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldSequenceValidationTest, "MovieGraph.EditorWorldRender.SequenceValidation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieGraphEditorWorldSequenceValidationTest::RunTest(const FString& Parameters)
{
	FText Error;
	TestFalse(TEXT("Missing sequence rejected"), UMovieGraphEditorDataSource::ValidateSequence(nullptr, Error));
	ULevelSequence* Sequence = NewObject<ULevelSequence>();
	Sequence->Initialize();
	TestTrue(TEXT("Empty sequence supported"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	UMovieSceneAudioTrack* AudioTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneAudioTrack>();
	UMovieSceneAudioSection* Audio = CastChecked<UMovieSceneAudioSection>(AudioTrack->CreateNewSection());
	AudioTrack->AddSection(*Audio);
	TestTrue(TEXT("Sequence audio supported"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	MovieSceneToolHelpers::CreateCameraCutSectionForCamera(Sequence->GetMovieScene(), FGuid::NewGuid(), 0);
	UMovieSceneCameraCutSection* Cut = CastChecked<UMovieSceneCameraCutSection>(Sequence->GetMovieScene()->GetCameraCutTrack()->GetAllSections()[0]);
	Cut->SetCameraBindingID(UE::MovieScene::FRelativeObjectBindingID(FGuid::NewGuid(), FMovieSceneSequenceID(123)));
	TestTrue(TEXT("Cross-sequence camera binding supported"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	Cut->SetCameraBindingID(UE::MovieScene::FFixedObjectBindingID(FGuid::NewGuid(), FMovieSceneSequenceID(123)));
	TestTrue(TEXT("Fixed camera binding supported"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	Cut->SetCameraBindingID(UE::MovieScene::FRelativeObjectBindingID(FGuid::NewGuid()));
	TestTrue(TEXT("Local camera binding supported"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	UMovieSceneSubTrack* SubTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneSubTrack>();
	UMovieSceneSubSection* SubSection = CastChecked<UMovieSceneSubSection>(SubTrack->CreateNewSection());
	SubTrack->AddSection(*SubSection);
	SubSection->SetSequence(Sequence);
	TestFalse(TEXT("Cyclic hierarchy rejected"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	SubTrack->SetEvalDisabled(true);
	TestTrue(TEXT("Deactivated subsequence track is not validated"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	SubTrack->SetEvalDisabled(false);
	SubTrack->SetLocalEvalDisabled(true);
	TestTrue(TEXT("Muted subsequence track is not validated"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	SubTrack->SetLocalEvalDisabled(false);
	SubSection->SetLocalEvalDisabled(true);
	TestTrue(TEXT("Muted subsequence section is not validated"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	SubSection->SetLocalEvalDisabled(false);
	SubSection->SetSequence(nullptr);

	UMovieScene* MovieScene = Sequence->GetMovieScene();

	// ULevelSequence hides the mutable accessor behind its const override.
	FMovieSceneBindingReferences* BindingReferences = static_cast<UMovieSceneSequence*>(Sequence)->GetBindingReferences();
	const FGuid ReplaceableGuid = MovieScene->AddPossessable(TEXT("ReplaceableActor"), AActor::StaticClass());
	UMovieSceneReplaceableActorBinding* Replaceable = NewObject<UMovieSceneReplaceableActorBinding>(MovieScene);
	Replaceable->PreviewSpawnable = NewObject<UMovieSceneSpawnableActorBinding>(MovieScene);
	BindingReferences->AddOrReplaceBinding(ReplaceableGuid, Replaceable, 0);
	TestTrue(TEXT("Replaceable actor binding with an actor preview supported"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	Replaceable->PreviewSpawnable = NewObject<UMovieSceneSpawnableDirectorBlueprintBinding>(MovieScene);
	TestTrue(TEXT("Replaceable binding with a Director Blueprint preview supported"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	Replaceable->PreviewSpawnable = nullptr;
	TestTrue(TEXT("Replaceable binding without a preview supported"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	const FGuid DirectorGuid = MovieScene->AddPossessable(TEXT("DirectorSpawnable"), AActor::StaticClass());
	BindingReferences->AddOrReplaceBinding(DirectorGuid, NewObject<UMovieSceneSpawnableDirectorBlueprintBinding>(MovieScene), 0);
	TestTrue(TEXT("Director Blueprint spawnable supported"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldDirectorPinBindingTest, "MovieGraph.EditorWorldRender.DirectorPinBinding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieGraphEditorWorldDirectorPinBindingTest::RunTest(const FString& Parameters)
{
	ULevelSequence* Sequence = NewObject<ULevelSequence>();
	Sequence->Initialize();
	FMovieSceneSequenceEditor* SequenceEditor = FMovieSceneSequenceEditor::Find(Sequence);
	UBlueprint* DirectorBlueprint = SequenceEditor ? SequenceEditor->GetOrCreateDirectorBlueprint(Sequence) : nullptr;
	if (!DirectorBlueprint)
	{
		AddError(TEXT("Sequence has no Director Blueprint"));
		return false;
	}
	if (!TestFalse(TEXT("Director Blueprint has an event graph"), DirectorBlueprint->UbergraphPages.IsEmpty()))
	{
		return false;
	}

	// Binding IDs reach a Director Blueprint as pin defaults, which are strings on pins rather than struct properties.
	FGraphNodeCreator<UK2Node_CallFunction> NodeCreator(*DirectorBlueprint->UbergraphPages[0]);
	UK2Node_CallFunction* Call = NodeCreator.CreateNode();
	Call->SetFromFunction(ULevelSequenceDirector::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(ULevelSequenceDirector, GetBoundObjects)));
	NodeCreator.Finalize();
	UEdGraphPin* BindingPin = Call->FindPinChecked(FName("ObjectBinding"), EGPD_Input);

	// Exported as the Blueprint editor exports a pin literal, which omits fields equal to zero.
	auto SetPinBinding = [BindingPin](const FMovieSceneObjectBindingID& Binding)
	{
		BindingPin->DefaultValue.Reset();
		FMovieSceneObjectBindingID::StaticStruct()->ExportText(BindingPin->DefaultValue, &Binding, nullptr, nullptr, PPF_SerializedAsImportText, nullptr);
	};

	FText Error;
	SetPinBinding(UE::MovieScene::FRelativeObjectBindingID(FGuid::NewGuid()));
	TestTrue(TEXT("Local Director Blueprint pin binding supported"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	SetPinBinding(UE::MovieScene::FFixedObjectBindingID(FGuid::NewGuid(), MovieSceneSequenceID::Root));
	TestTrue(TEXT("Director Blueprint pin binding fixed to the root supported"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	SetPinBinding(UE::MovieScene::FRelativeObjectBindingID(FGuid::NewGuid(), MovieSceneSequenceID::Root, 1));
	TestTrue(TEXT("Director Blueprint pin binding through a parent index supported"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	SetPinBinding(UE::MovieScene::FFixedObjectBindingID(FGuid::NewGuid(), FMovieSceneSequenceID(123)));
	TestFalse(TEXT("Director Blueprint pin binding into a subsequence rejected"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	SetPinBinding(UE::MovieScene::FRelativeObjectBindingID(FGuid::NewGuid(), FMovieSceneSequenceID(123)));
	TestFalse(TEXT("Director Blueprint pin binding relative to a subsequence rejected"), UMovieGraphEditorDataSource::ValidateSequence(Sequence, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldEarlyCancelTest, "MovieGraph.EditorWorldRender.CancelBeforeFirstFrame", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieGraphEditorWorldEarlyCancelTest::RunTest(const FString& Parameters)
{
	UWorld* World = UE::MovieGraph::Private::Tests::GetIdleEditorWorldForTest(this, false);
	if (!World)
	{
		return false;
	}

	UMovieGraphRenderLayerSubsystem* Layers = World->GetSubsystem<UMovieGraphRenderLayerSubsystem>();
	const TArray<UMovieGraphRenderLayer*> OriginalLayers = Layers->GetRenderLayers();
	const bool bWasDirty = World->GetPackage()->IsDirty();
	UEngineCustomTimeStep* OriginalTimeStep = GEngine->GetCustomTimeStep();
	TArray<TSharedRef<SWindow>> EnabledWindows;
	for (const TSharedRef<SWindow>& Window : FSlateApplication::Get().GetTopLevelWindows())
	{
		if (Window->IsEnabled())
		{
			EnabledWindows.Add(Window);
		}
	}

	UMovieGraphConfig* Graph;
	UMovieGraphGlobalOutputSettingNode* Output = UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphGlobalOutputSettingNode>(Graph);
	Output->bOverride_OutputFrameRate = true;
	Output->OutputFrameRate = FFrameRate(48, 1);
	ULevelSequence* Sequence = NewObject<ULevelSequence>();
	Sequence->Initialize();
	Sequence->GetMovieScene()->SetDisplayRate(FFrameRate(24, 1));
	Sequence->GetMovieScene()->SetPlaybackRange(0, 24000);
	const TRange<FFrameNumber> OriginalRange = Sequence->GetMovieScene()->GetPlaybackRange();

	UMoviePipelineQueue* Queue = NewObject<UMoviePipelineQueue>();
	UMoviePipelineExecutorJob* Job = Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
	Job->SetGraphPreset(Graph);
	Job->Sequence = FSoftObjectPath(Sequence);

	UMovieGraphPipeline* Pipeline = NewObject<UMovieGraphPipeline>(World);
	UMovieGraphEditorDataSource* DataSource = NewObject<UMovieGraphEditorDataSource>(Pipeline);
	FMovieGraphEditorRenderSettings Settings;
	Settings.SourceSequence = Sequence;
	Settings.Cameras.SetNum(2);
	Settings.CameraNames = { TEXT("CameraA"), TEXT("CameraB") };
	DataSource->Configure(Settings);
	FMovieGraphInitConfig Init;
	Init.bRenderEditorWorld = true;
	Init.DataSourceInstance = DataSource;
	Pipeline->Initialize(Job, Init);

	TestEqual(TEXT("Capture is ready without PIE"), Pipeline->GetPipelineState(), EMovieRenderPipelineState::ProducingFrames);
	TestNull(TEXT("No PIE world was created"), GEditor->PlayWorld);
	TestEqual(TEXT("One shot per selected camera"), Pipeline->GetActiveShotList().Num(), 2);
	for (const TObjectPtr<UMoviePipelineExecutorShot>& Shot : Pipeline->GetActiveShotList())
	{
		TestEqual(TEXT("One frame at overridden output rate"), Shot->ShotInfo.TotalOutputRangeRoot.Size<FFrameNumber>().Value, 500);
	}

	Pipeline->Shutdown(true);
	DataSource->OnCaptureFinished();
	TestEqual(TEXT("Capture fully shut down"), Pipeline->GetPipelineState(), EMovieRenderPipelineState::Finished);
	TestTrue(TEXT("Render layers restored"), OriginalLayers == Layers->GetRenderLayers());
	TestEqual(TEXT("World dirty state restored"), World->GetPackage()->IsDirty(), bWasDirty);
	TestTrue(TEXT("Source range unchanged"), Sequence->GetMovieScene()->GetPlaybackRange() == OriginalRange);
	TestTrue(TEXT("Original engine time step preserved"), GEngine->GetCustomTimeStep() == OriginalTimeStep);
	for (const TSharedRef<SWindow>& Window : EnabledWindows)
	{
		TestTrue(TEXT("Editor window re-enabled"), Window->IsEnabled());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldStartInTransactionTest, "MovieGraph.EditorWorldRender.StartInsideTransaction", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FMovieGraphEditorWorldStartInTransactionTest::RunTest(const FString& Parameters)
{
	UWorld* World = UE::MovieGraph::Private::Tests::GetIdleEditorWorldForTest(this, true);
	if (!World)
	{
		return !HasAnyErrors();
	}

	UMovieGraphConfig* Graph;
	UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphGlobalOutputSettingNode>(Graph);
	ULevelSequence* Sequence = NewObject<ULevelSequence>();
	Sequence->Initialize();

	UMoviePipelineQueue* Queue = NewObject<UMoviePipelineQueue>();
	UMoviePipelineExecutorJob* Job = Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
	Job->SetGraphPreset(Graph);
	Job->Sequence = FSoftObjectPath(Sequence);
	FMovieGraphEditorRenderSettings Settings;
	Settings.SourceSequence = Sequence;
	Settings.Cameras.SetNum(1);
	Settings.CameraNames = { TEXT("Camera") };
	Settings.Cameras[0].bUseCameraManagerPostProcess = false;

	UMovieGraphEditorExecutor* Executor = NewObject<UMovieGraphEditorExecutor>();
	Executor->Configure(Settings);
	TSharedRef<bool> bFinished = MakeShared<bool>(false);
	Executor->OnExecutorFinished().AddLambda([bFinished](UMoviePipelineExecutorBase*, bool)
	{
		*bFinished = true;
	});

	const int32 TransactionIndex = GEditor->BeginTransaction(FText::FromString(TEXT("Editor World render test")));
	const FTransaction* Transaction = GEditor->Trans->GetTransaction(GEditor->Trans->GetQueueLength() - 1);
	Executor->Execute(Queue);
	TestTrue(TEXT("Render started inside the caller's transaction"), Executor->IsRendering());
	TestEqual(TEXT("Render setup recorded nothing in the caller's transaction"), Transaction ? Transaction->GetRecordCount() : INDEX_NONE, 0);
	GEditor->CancelTransaction(TransactionIndex);
	Executor->CancelAllJobs();

	TStrongObjectPtr<UMovieGraphEditorExecutor> KeepExecutor(Executor);
	const double StartTime = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, KeepExecutor, bFinished, StartTime]()
	{
		if (!*bFinished && FPlatformTime::Seconds() - StartTime < 60.0)
		{
			return false;
		}

		TestTrue(TEXT("Canceled render finished"), *bFinished);
		return true;
	}));
	return true;
}

namespace UE::MovieGraph::Private::Tests
{
	struct FEditorWorldRenderTestResult
	{
		bool bFinished = false;
		bool bSuccess = false;
		TArray<FString> Files;
	};

	class FWaitForEditorWorldRender final : public IAutomationLatentCommand
	{
	public:
		FWaitForEditorWorldRender(FAutomationTestBase* InTest, UMovieGraphPipeline* InPipeline, TSharedRef<FEditorWorldRenderTestResult> InResult, const FString& InOutputDirectory)
			: Test(InTest), Pipeline(InPipeline), Result(InResult), OutputDirectory(InOutputDirectory), StartTime(FPlatformTime::Seconds())
		{
		}

		virtual bool Update() override
		{
			if (!Result->bFinished && FPlatformTime::Seconds() - StartTime < 120.0)
			{
				return false;
			}

			if (!Result->bFinished)
			{
				Test->AddError(TEXT("Editor-world capture did not complete within 120 seconds."));
				Pipeline->Shutdown(true);
				return true;
			}

			Test->TestTrue(TEXT("Capture completed successfully"), Result->bSuccess);
			Test->TestNull(TEXT("Frame production never started PIE"), GEditor->PlayWorld);
			Test->TestEqual(TEXT("Two cameras produced two stills"), Result->Files.Num(), 2);
			for (const FString& File : Result->Files)
			{
				Test->TestTrue(TEXT("Rendered image exists and contains data"), IFileManager::Get().FileSize(*File) > 0);
			}

			IFileManager::Get().DeleteDirectory(*OutputDirectory, false, true);
			return true;
		}

	private:
		FAutomationTestBase* Test;
		TStrongObjectPtr<UMovieGraphPipeline> Pipeline;
		TSharedRef<FEditorWorldRenderTestResult> Result;
		FString OutputDirectory;
		double StartTime;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldCaptureTest, "MovieGraph.EditorWorldRender.ProduceStills", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FMovieGraphEditorWorldCaptureTest::RunTest(const FString& Parameters)
{
	UWorld* World = UE::MovieGraph::Private::Tests::GetIdleEditorWorldForTest(this, true);
	if (!World)
	{
		return !HasAnyErrors();
	}

	UMovieGraphConfig* Graph;
	UMovieGraphGlobalOutputSettingNode* Output = UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphGlobalOutputSettingNode>(Graph);
	Output->bOverride_OutputResolution = true;
	Output->OutputResolution = FMovieGraphNamedResolution(FMovieGraphNamedResolution::CustomEntryName, FIntPoint(64, 64), FString());
	Output->bOverride_OutputDirectory = true;
	Output->OutputDirectory.Path = UE::MovieGraph::Private::Tests::MakeViewportTestOutputDirectory();
	UMovieGraphWarmUpSettingNode* WarmUp = Graph->ConstructRuntimeNode<UMovieGraphWarmUpSettingNode>(UMovieGraphWarmUpSettingNode::StaticClass());
	WarmUp->bOverride_NumWarmUpFrames = true;
	WarmUp->NumWarmUpFrames = 0;
	WarmUp->bOverride_bEmulateMotionBlur = true;
	WarmUp->bEmulateMotionBlur = false;
	UMovieGraphSamplingMethodNode* Sampling = Graph->ConstructRuntimeNode<UMovieGraphSamplingMethodNode>(UMovieGraphSamplingMethodNode::StaticClass());
	Sampling->bOverride_TemporalSampleCount = true;
	Sampling->TemporalSampleCount = 2;
	Graph->AddLabeledEdge(WarmUp, NAME_None, Sampling, NAME_None);
	Graph->AddLabeledEdge(Sampling, NAME_None, Output, NAME_None);
	ULevelSequence* Sequence = NewObject<ULevelSequence>();
	Sequence->Initialize();

	UMoviePipelineQueue* Queue = NewObject<UMoviePipelineQueue>();
	UMoviePipelineExecutorJob* Job = Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
	Job->SetGraphPreset(Graph);
	Job->Sequence = FSoftObjectPath(Sequence);

	UMovieGraphPipeline* Pipeline = NewObject<UMovieGraphPipeline>(World);
	UMovieGraphEditorDataSource* DataSource = NewObject<UMovieGraphEditorDataSource>(Pipeline);
	FMovieGraphEditorRenderSettings Settings;
	Settings.SourceSequence = Sequence;
	Settings.Cameras.SetNum(2);
	Settings.CameraNames = { TEXT("CameraA"), TEXT("CameraB") };
	for (UE::MovieGraph::FMinimalCameraInfo& Camera : Settings.Cameras)
	{
		Camera.bUseCameraManagerPostProcess = false;
		Camera.ViewInfo.Location = FVector(0.0, 0.0, 100.0);
	}

	DataSource->Configure(Settings);
	TSharedRef<UE::MovieGraph::Private::Tests::FEditorWorldRenderTestResult> Result = MakeShared<UE::MovieGraph::Private::Tests::FEditorWorldRenderTestResult>();
	Pipeline->OnMoviePipelineWorkFinished().AddLambda([Result](FMoviePipelineOutputData Data)
	{
		Result->bFinished = true;
		Result->bSuccess = Data.bSuccess;
		for (const FMovieGraphRenderOutputData& Shot : Data.GraphData)
		{
			for (const TPair<FMovieGraphRenderDataIdentifier, FMovieGraphRenderLayerOutputData>& Layer : Shot.RenderLayerData)
			{
				Result->Files.Append(Layer.Value.FilePaths);
			}
		}
	});
	FMovieGraphInitConfig Init;
	Init.bRenderEditorWorld = true;
	Init.DataSourceInstance = DataSource;
	Pipeline->Initialize(Job, Init);

	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<UE::MovieGraph::Private::Tests::FWaitForEditorWorldRender>(this, Pipeline, Result, Output->OutputDirectory.Path));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldSequenceRestoreTest, "MovieGraph.EditorWorldRender.SequenceEvaluationAndRestore", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieGraphEditorWorldSequenceRestoreTest::RunTest(const FString& Parameters)
{
	UWorld* World = UE::MovieGraph::Private::Tests::GetIdleEditorWorldForTest(this, false);
	if (!World)
	{
		return false;
	}

	const bool bWasDirty = World->GetPackage()->IsDirty();
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags = RF_Transient;
	ACameraActor* Camera = World->SpawnActor<ACameraActor>(SpawnParameters);
	ON_SCOPE_EXIT
	{
		World->DestroyActor(Camera);
		World->GetPackage()->SetDirtyFlag(bWasDirty);
	};

	const FVector OriginalLocation(11.0, 22.0, 33.0);
	Camera->SetActorLocation(OriginalLocation);
	ULevelSequence* Sequence = NewObject<ULevelSequence>();
	Sequence->Initialize();
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	MovieScene->SetPlaybackRange(0, 24000);
	const FGuid CameraGuid = MovieScene->AddPossessable(TEXT("TestCamera"), ACameraActor::StaticClass());
	Sequence->BindPossessableObject(CameraGuid, *Camera, World);
	UMovieScene3DTransformTrack* Transform = MovieScene->AddTrack<UMovieScene3DTransformTrack>(CameraGuid);
	UMovieScene3DTransformSection* Section = CastChecked<UMovieScene3DTransformSection>(Transform->CreateNewSection());
	Transform->AddSection(*Section);
	Section->SetRange(TRange<FFrameNumber>::All());
	Section->SetCompletionMode(EMovieSceneCompletionMode::KeepState);
	TArrayView<FMovieSceneDoubleChannel*> Channels = Section->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
	Channels[0]->SetDefault(123.0);
	Channels[1]->SetDefault(234.0);
	Channels[2]->SetDefault(345.0);
	MovieSceneToolHelpers::CreateCameraCutSectionForCamera(MovieScene, CameraGuid, 0);

	UMovieGraphConfig* Graph;
	UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphGlobalOutputSettingNode>(Graph);

	UMoviePipelineQueue* Queue = NewObject<UMoviePipelineQueue>();
	UMoviePipelineExecutorJob* Job = Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
	Job->SetGraphPreset(Graph);
	Job->Sequence = FSoftObjectPath(Sequence);

	UMovieGraphPipeline* Pipeline = NewObject<UMovieGraphPipeline>(World);
	UMovieGraphEditorDataSource* DataSource = NewObject<UMovieGraphEditorDataSource>(Pipeline);
	FMovieGraphEditorRenderSettings Settings;
	Settings.SourceSequence = Sequence;
	Settings.bEvaluateSequence = true;
	Settings.bUseFixedCamera = false;
	Settings.bStill = false;
	DataSource->Configure(Settings);
	FMovieGraphInitConfig Init;
	Init.bRenderEditorWorld = true;
	Init.DataSourceInstance = DataSource;
	Pipeline->Initialize(Job, Init);

	if (TestEqual(TEXT("One camera cut"), Pipeline->GetActiveShotList().Num(), 1))
	{
		UMoviePipelineExecutorShot* Shot = Pipeline->GetActiveShotList()[0];
		DataSource->UnmuteShot(Shot);
		DataSource->SyncDataSourceTime(FFrameTime(1000));
		TestTrue(TEXT("Possessable is evaluated in the editor world"), Camera->GetActorLocation().Equals(FVector(123.0, 234.0, 345.0)));
		const TArray<UE::MovieGraph::FMinimalCameraInfo> Cameras = DataSource->GetCameraInformation(Shot, false);
		if (TestEqual(TEXT("Camera cut resolves without a player controller"), Cameras.Num(), 1))
		{
			TestTrue(TEXT("Editor camera is the render camera"), Cameras[0].ViewActor == Camera);
			TestFalse(TEXT("No gameplay post processing"), Cameras[0].bUseCameraManagerPostProcess);
		}
	}

	Pipeline->Shutdown(true);
	TestTrue(TEXT("Keep State animation is restored after capture"), Camera->GetActorLocation().Equals(OriginalLocation));
	TestEqual(TEXT("Source playback range was not expanded"), MovieScene->GetPlaybackRange().GetUpperBoundValue().Value, 24000);
	TestNull(TEXT("No PIE world created"), GEditor->PlayWorld);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldDirectorBindingTest, "MovieGraph.EditorWorldRender.DirectorBindingEndpoint", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieGraphEditorWorldDirectorBindingTest::RunTest(const FString& Parameters)
{
	UWorld* World = UE::MovieGraph::Private::Tests::GetIdleEditorWorldForTest(this, false);
	if (!World)
	{
		return false;
	}

	ULevelSequence* Sequence = NewObject<ULevelSequence>();
	Sequence->Initialize();
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	MovieScene->SetPlaybackRange(0, 24000);

	// Any function outside the capture's package stands in for a Director Blueprint endpoint; the binding is never spawned.
	UFunction* Endpoint = AActor::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(AActor, K2_DestroyActor));
	const FGuid SpawnableGuid = MovieScene->AddPossessable(TEXT("DirectorSpawnable"), AActor::StaticClass());
	UMovieSceneSpawnableDirectorBlueprintBinding* Spawnable = NewObject<UMovieSceneSpawnableDirectorBlueprintBinding>(MovieScene);
	Spawnable->DynamicBinding.Function = Endpoint;
	static_cast<UMovieSceneSequence*>(Sequence)->GetBindingReferences()->AddOrReplaceBinding(SpawnableGuid, Spawnable, 0);

	UMovieGraphConfig* Graph;
	UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphGlobalOutputSettingNode>(Graph);

	UMoviePipelineQueue* Queue = NewObject<UMoviePipelineQueue>();
	UMoviePipelineExecutorJob* Job = Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
	Job->SetGraphPreset(Graph);
	Job->Sequence = FSoftObjectPath(Sequence);

	UMovieGraphPipeline* Pipeline = NewObject<UMovieGraphPipeline>(World);
	UMovieGraphEditorDataSource* DataSource = NewObject<UMovieGraphEditorDataSource>(Pipeline);
	FMovieGraphEditorRenderSettings Settings;
	Settings.SourceSequence = Sequence;
	Settings.bEvaluateSequence = true;
	Settings.bUseFixedCamera = false;
	Settings.bStill = false;
	DataSource->Configure(Settings);
	FMovieGraphInitConfig Init;
	Init.bRenderEditorWorld = true;
	Init.DataSourceInstance = DataSource;
	Pipeline->Initialize(Job, Init);

	const ULevelSequence* Capture = Cast<ULevelSequence>(Pipeline->GetCurrentJob()->Sequence.ResolveObject());
	if (TestNotNull(TEXT("Capture resolves a sequence"), Capture) && TestTrue(TEXT("Capture evaluates a copy of the sequence"), Capture != Sequence))
	{
		const FMovieSceneBindingReference* Reference = Capture->GetBindingReferences()->GetReference(SpawnableGuid, 0);
		const UMovieSceneSpawnableDirectorBlueprintBinding* CaptureSpawnable = Reference ? Cast<UMovieSceneSpawnableDirectorBlueprintBinding>(Reference->CustomBinding) : nullptr;
		TestNotNull(TEXT("Copy has the Director Blueprint spawnable"), CaptureSpawnable);
		if (CaptureSpawnable)
		{
			TestTrue(TEXT("Copy is a distinct binding"), CaptureSpawnable != Spawnable);
			TestTrue(TEXT("Copy keeps the shared Director Blueprint endpoint"), CaptureSpawnable->DynamicBinding.Function == Endpoint);
		}
	}

	Pipeline->Shutdown(true);
	TestTrue(TEXT("Source endpoint is unchanged"), Spawnable->DynamicBinding.Function == Endpoint);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldSharedSubsequenceTest, "MovieGraph.EditorWorldRender.SharedSubsequence", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieGraphEditorWorldSharedSubsequenceTest::RunTest(const FString& Parameters)
{
	UWorld* World = UE::MovieGraph::Private::Tests::GetIdleEditorWorldForTest(this, false);
	if (!World)
	{
		return false;
	}

	// Any sequence type other than a Level Sequence is evaluated in place. A Widget Animation is the one this module can
	// create without new dependencies; validation and remapping don't depend on the type.
	UClass* SharedClass = FindObject<UClass>(nullptr, TEXT("/Script/UMG.WidgetAnimation"));
	const FObjectProperty* MovieSceneProperty = SharedClass ? CastField<FObjectProperty>(SharedClass->FindPropertyByName("MovieScene")) : nullptr;
	TestNotNull(TEXT("Widget Animation stands in for a shared sequence type"), MovieSceneProperty);
	if (!MovieSceneProperty)
	{
		return false;
	}

	UMovieSceneSequence* Shared = NewObject<UMovieSceneSequence>(GetTransientPackage(), SharedClass);
	UMovieScene* SharedMovieScene = NewObject<UMovieScene>(Shared);
	MovieSceneProperty->SetObjectPropertyValue_InContainer(Shared, SharedMovieScene);
	SharedMovieScene->SetPlaybackRange(0, 24000);
	const FGuid SharedGuid = SharedMovieScene->AddPossessable(TEXT("SharedObject"), AActor::StaticClass());

	auto MakeSequence = []()
	{
		ULevelSequence* Sequence = NewObject<ULevelSequence>();
		Sequence->Initialize();
		Sequence->GetMovieScene()->SetPlaybackRange(0, 24000);
		return Sequence;
	};

	ULevelSequence* Middle = MakeSequence();
	UMovieSceneSubSection* SharedSection = Middle->GetMovieScene()->AddTrack<UMovieSceneSubTrack>()->AddSequence(Shared, 0, 24000);
	ULevelSequence* Root = MakeSequence();
	UMovieSceneSubSection* MiddleSection = Root->GetMovieScene()->AddTrack<UMovieSceneSubTrack>()->AddSequence(Middle, 0, 24000);
	const FMovieSceneSequenceID SharedID = SharedSection->GetSequenceID().AccumulateParentID(MiddleSection->GetSequenceID());
	MovieSceneToolHelpers::CreateCameraCutSectionForCamera(Root->GetMovieScene(), SharedGuid, 0);
	UMovieSceneCameraCutSection* RootCut = CastChecked<UMovieSceneCameraCutSection>(Root->GetMovieScene()->GetCameraCutTrack()->GetAllSections()[0]);
	RootCut->SetCameraBindingID(UE::MovieScene::FRelativeObjectBindingID(SharedGuid, SharedID));

	FText Error;
	TestTrue(TEXT("Non-Level Sequence subsequence supported"), UMovieGraphEditorDataSource::ValidateSequence(Root, Error));
	MovieSceneToolHelpers::CreateCameraCutSectionForCamera(SharedMovieScene, SharedGuid, 0);
	UMovieSceneCameraCutSection* SharedCut = CastChecked<UMovieSceneCameraCutSection>(SharedMovieScene->GetCameraCutTrack()->GetAllSections()[0]);
	SharedCut->SetCameraBindingID(UE::MovieScene::FFixedObjectBindingID(SharedGuid, SharedID));
	TestFalse(TEXT("Shared subsequence binding fixed to the root rejected"), UMovieGraphEditorDataSource::ValidateSequence(Root, Error));
	SharedCut->SetCameraBindingID(UE::MovieScene::FRelativeObjectBindingID(SharedGuid, MovieSceneSequenceID::Root, 1));
	TestFalse(TEXT("Shared subsequence binding to its parent rejected"), UMovieGraphEditorDataSource::ValidateSequence(Root, Error));
	SharedCut->SetCameraBindingID(UE::MovieScene::FRelativeObjectBindingID(SharedGuid));
	if (!TestTrue(TEXT("Shared subsequence local binding supported"), UMovieGraphEditorDataSource::ValidateSequence(Root, Error)))
	{
		return false;
	}

	UMovieGraphConfig* Graph;
	UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphGlobalOutputSettingNode>(Graph);

	UMoviePipelineQueue* Queue = NewObject<UMoviePipelineQueue>();
	UMoviePipelineExecutorJob* Job = Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
	Job->SetGraphPreset(Graph);
	Job->Sequence = FSoftObjectPath(Root);

	UMovieGraphPipeline* Pipeline = NewObject<UMovieGraphPipeline>(World);
	UMovieGraphEditorDataSource* DataSource = NewObject<UMovieGraphEditorDataSource>(Pipeline);
	FMovieGraphEditorRenderSettings Settings;
	Settings.SourceSequence = Root;
	Settings.bEvaluateSequence = true;
	Settings.bUseFixedCamera = false;
	Settings.bStill = false;
	DataSource->Configure(Settings);
	FMovieGraphInitConfig Init;
	Init.bRenderEditorWorld = true;
	Init.DataSourceInstance = DataSource;
	Pipeline->Initialize(Job, Init);

	const ULevelSequence* CaptureRoot = Cast<ULevelSequence>(Pipeline->GetCurrentJob()->Sequence.ResolveObject());
	const UMovieSceneSubTrack* CaptureRootTrack = CaptureRoot ? CaptureRoot->GetMovieScene()->FindTrack<UMovieSceneSubTrack>() : nullptr;
	const UMovieSceneSubSection* CaptureMiddleSection = CaptureRootTrack ? Cast<UMovieSceneSubSection>(CaptureRootTrack->GetAllSections()[0]) : nullptr;
	const ULevelSequence* CaptureMiddle = CaptureMiddleSection ? Cast<ULevelSequence>(CaptureMiddleSection->GetSequence()) : nullptr;
	TestNotNull(TEXT("Capture resolves the Level Sequence subsequence"), CaptureMiddle);
	if (CaptureRoot && CaptureMiddleSection && CaptureMiddle && TestTrue(TEXT("Level Sequence subsequence is duplicated"), CaptureMiddle != Middle))
	{
		const UMovieSceneSubSection* CaptureSharedSection = Cast<UMovieSceneSubSection>(CaptureMiddle->GetMovieScene()->FindTrack<UMovieSceneSubTrack>()->GetAllSections()[0]);
		TestTrue(TEXT("Shared subsequence is evaluated in place"), CaptureSharedSection->GetSequence() == Shared);
		const FMovieSceneSequenceID CaptureSharedID = CaptureSharedSection->GetSequenceID().AccumulateParentID(CaptureMiddleSection->GetSequenceID());
		TestTrue(TEXT("Path through the duplicate has a new sequence ID"), CaptureSharedID != SharedID);
		const UMovieSceneCameraCutSection* CaptureCut = CastChecked<UMovieSceneCameraCutSection>(CaptureRoot->GetMovieScene()->GetCameraCutTrack()->GetAllSections()[0]);
		TestTrue(TEXT("Binding into the shared subsequence is remapped"), CaptureCut->GetCameraBindingID() == FMovieSceneObjectBindingID(UE::MovieScene::FRelativeObjectBindingID(SharedGuid, CaptureSharedID)));
	}

	Pipeline->Shutdown(true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldCrossSequenceBindingTest, "MovieGraph.EditorWorldRender.CrossSequenceBinding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieGraphEditorWorldCrossSequenceBindingTest::RunTest(const FString& Parameters)
{
	UWorld* World = UE::MovieGraph::Private::Tests::GetIdleEditorWorldForTest(this, false);
	if (!World)
	{
		return false;
	}

	const bool bWasDirty = World->GetPackage()->IsDirty();
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags = RF_Transient;
	ACameraActor* Camera = World->SpawnActor<ACameraActor>(SpawnParameters);
	ON_SCOPE_EXIT
	{
		World->DestroyActor(Camera);
		World->GetPackage()->SetDirtyFlag(bWasDirty);
	};

	auto MakeSequence = []()
	{
		ULevelSequence* Sequence = NewObject<ULevelSequence>();
		Sequence->Initialize();
		Sequence->GetMovieScene()->SetPlaybackRange(0, 24000);
		return Sequence;
	};

	// The camera is two levels below the camera cut that references it, so its binding ID accumulates two subsequence IDs.
	ULevelSequence* Shot = MakeSequence();
	const FGuid CameraGuid = Shot->GetMovieScene()->AddPossessable(TEXT("TestCamera"), ACameraActor::StaticClass());
	Shot->BindPossessableObject(CameraGuid, *Camera, World);
	UMovieScene3DTransformTrack* Transform = Shot->GetMovieScene()->AddTrack<UMovieScene3DTransformTrack>(CameraGuid);
	UMovieScene3DTransformSection* Section = CastChecked<UMovieScene3DTransformSection>(Transform->CreateNewSection());
	Transform->AddSection(*Section);
	Section->SetRange(TRange<FFrameNumber>::All());
	TArrayView<FMovieSceneDoubleChannel*> Channels = Section->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
	Channels[0]->SetDefault(123.0);
	Channels[1]->SetDefault(234.0);
	Channels[2]->SetDefault(345.0);
	ULevelSequence* Middle = MakeSequence();
	UMovieSceneSubSection* ShotSection = Middle->GetMovieScene()->AddTrack<UMovieSceneSubTrack>()->AddSequence(Shot, 0, 24000);
	ULevelSequence* Root = MakeSequence();
	UMovieSceneSubSection* MiddleSection = Root->GetMovieScene()->AddTrack<UMovieSceneSubTrack>()->AddSequence(Middle, 0, 24000);
	const FMovieSceneSequenceID ShotID = ShotSection->GetSequenceID().AccumulateParentID(MiddleSection->GetSequenceID());
	MovieSceneToolHelpers::CreateCameraCutSectionForCamera(Root->GetMovieScene(), CameraGuid, 0);
	UMovieSceneCameraCutSection* Cut = CastChecked<UMovieSceneCameraCutSection>(Root->GetMovieScene()->GetCameraCutTrack()->GetAllSections()[0]);

	const TPair<const TCHAR*, FMovieSceneObjectBindingID> Bindings[] =
	{
		{ TEXT("Relative"), UE::MovieScene::FRelativeObjectBindingID(CameraGuid, ShotID) },
		{ TEXT("Fixed"), UE::MovieScene::FFixedObjectBindingID(CameraGuid, ShotID) },
	};

	for (const TPair<const TCHAR*, FMovieSceneObjectBindingID>& Binding : Bindings)
	{
		Cut->SetCameraBindingID(Binding.Value);
		FText Error;
		if (!TestTrue(FString::Printf(TEXT("%s binding passes validation"), Binding.Key), UMovieGraphEditorDataSource::ValidateSequence(Root, Error)))
		{
			continue;
		}

		UMovieGraphConfig* Graph;
		UE::MovieGraph::Private::Tests::MakeViewportTestGraph<UMovieGraphGlobalOutputSettingNode>(Graph);

		UMoviePipelineQueue* Queue = NewObject<UMoviePipelineQueue>();
		UMoviePipelineExecutorJob* Job = Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
		Job->SetGraphPreset(Graph);
		Job->Sequence = FSoftObjectPath(Root);

		UMovieGraphPipeline* Pipeline = NewObject<UMovieGraphPipeline>(World);
		UMovieGraphEditorDataSource* DataSource = NewObject<UMovieGraphEditorDataSource>(Pipeline);
		FMovieGraphEditorRenderSettings Settings;
		Settings.SourceSequence = Root;
		Settings.bEvaluateSequence = true;
		Settings.bUseFixedCamera = false;
		Settings.bStill = false;
		DataSource->Configure(Settings);
		FMovieGraphInitConfig Init;
		Init.bRenderEditorWorld = true;
		Init.DataSourceInstance = DataSource;
		Pipeline->Initialize(Job, Init);

		if (TestEqual(FString::Printf(TEXT("%s binding: one camera cut"), Binding.Key), Pipeline->GetActiveShotList().Num(), 1))
		{
			UMoviePipelineExecutorShot* ActiveShot = Pipeline->GetActiveShotList()[0];
			DataSource->UnmuteShot(ActiveShot);
			DataSource->SyncDataSourceTime(FFrameTime(1000));
			TestTrue(FString::Printf(TEXT("%s binding: nested possessable is evaluated"), Binding.Key), Camera->GetActorLocation().Equals(FVector(123.0, 234.0, 345.0)));
			const TArray<UE::MovieGraph::FMinimalCameraInfo> Cameras = DataSource->GetCameraInformation(ActiveShot, false);
			if (TestEqual(FString::Printf(TEXT("%s binding: camera cut resolves into the subsequence"), Binding.Key), Cameras.Num(), 1))
			{
				TestTrue(FString::Printf(TEXT("%s binding: nested camera is the render camera"), Binding.Key), Cameras[0].ViewActor == Camera);
			}
		}

		Pipeline->Shutdown(true);
		TestTrue(FString::Printf(TEXT("%s binding: source binding is unchanged"), Binding.Key), Cut->GetCameraBindingID() == Binding.Value);
	}

	TestNull(TEXT("No PIE world created"), GEditor->PlayWorld);
	return true;
}

namespace UE::MovieGraph::Private::Tests
{
	enum class ESequenceCaptureTestMode : uint8
	{
		Complete,
		Cancel,
		MissingCamera,
		Audio
	};

	class FWaitForSequenceCapture final : public IAutomationLatentCommand
	{
	public:
		FWaitForSequenceCapture(
			FAutomationTestBase* InTest,
			UMovieGraphPipeline* InPipeline,
			TSharedRef<FEditorWorldRenderTestResult> InResult,
			TWeakObjectPtr<AActor> InSpawnedCamera,
			ESequenceCaptureTestMode InMode,
			const FString& InOutputDirectory)
			: Test(InTest)
			, Pipeline(InPipeline)
			, Result(InResult)
			, SpawnedCamera(InSpawnedCamera)
			, OutputDirectory(InOutputDirectory)
			, bCancel(InMode == ESequenceCaptureTestMode::Cancel)
			, bExpectSuccess(InMode == ESequenceCaptureTestMode::Complete || InMode == ESequenceCaptureTestMode::Audio)
			, bCheckAudio(InMode == ESequenceCaptureTestMode::Audio)
			, StartTime(FPlatformTime::Seconds())
		{
		}

		virtual bool Update() override
		{
			if (bCheckAudio && !Result->bFinished)
			{
				UWorld* World = GEditor->GetEditorWorldContext().World();
				if (FAudioDevice* AudioDevice = World ? World->GetAudioDeviceRaw() : nullptr)
				{
					bSawNonRealtimeDevice |= AudioDevice->IsNonRealtime();
					MaxActiveSounds = FMath::Max(MaxActiveSounds, AudioDevice->GetActiveSounds().Num());
				}
			}

			if (bCheckAudio && Result->bFinished && !bCheckedAudio)
			{
				bCheckedAudio = true;
				float Peak = 0.f;
				int32 SampleCount = 0;
				const ::MoviePipeline::FAudioState& AudioState = Pipeline->GetAudioRendererInstance()->GetAudioState();
				for (const ::MoviePipeline::FAudioState::FAudioSegment& Segment : AudioState.FinishedSegments)
				{
					SampleCount += Segment.SegmentData.Num();
					for (const float Sample : Segment.SegmentData)
					{
						Peak = FMath::Max(Peak, FMath::Abs(Sample));
					}
				}

				Test->AddInfo(FString::Printf(TEXT("Audio: NonRealtimeDevice=%d MaxActiveSounds=%d Segments=%d Samples=%d Peak=%f"),
					static_cast<int32>(bSawNonRealtimeDevice), MaxActiveSounds, AudioState.FinishedSegments.Num(), SampleCount, Peak));
				Test->TestTrue(TEXT("Capture used a non-realtime audio device"), bSawNonRealtimeDevice);
				Test->TestTrue(TEXT("Sequence audio was recorded"), SampleCount > 0);
				Test->TestTrue(TEXT("Recorded sequence audio is audible"), Peak > 0.001f);
			}

			if (!Result->bFinished && SpawnedCamera.IsValid())
			{
				const FStreamingManagerCollection& StreamingManager = IStreamingManager::Get();
				for (int32 ViewIndex = 0; ViewIndex < StreamingManager.GetNumViews(); ++ViewIndex)
				{
					bSawCameraStreamingView |= StreamingManager.GetViewInformation(ViewIndex).ViewOrigin.Equals(SpawnedCamera->GetActorLocation());
				}
			}

			if (!Result->bFinished)
			{
				UMovieGraphTimeStepBase* TimeStep = Pipeline->GetTimeStepInstance();
				if (bCancel && !bRequestedCancel && TimeStep && TimeStep->GetCalculatedTimeData().ShotOutputFrameNumber >= 1)
				{
					bRequestedCancel = true;
					Pipeline->RequestShutdown(true);
				}

				if (FPlatformTime::Seconds() - StartTime < 120.0)
				{
					return false;
				}

				Test->AddError(TEXT("Sequence capture timed out."));
				Pipeline->Shutdown(true);
			}

			Test->TestEqual(TEXT("Sequence completion status"), Result->bSuccess, bExpectSuccess);
			Test->TestNull(TEXT("Sequence capture never starts PIE"), GEditor->PlayWorld);
			Test->TestFalse(TEXT("Private externally owned spawnable removed"), SpawnedCamera.IsValid());
			if (bCancel)
			{
				Test->TestTrue(TEXT("Canceled after frame production started"), bRequestedCancel);
			}
			else if (bExpectSuccess)
			{
				Test->TestTrue(TEXT("Texture streaming views included the render camera"), bSawCameraStreamingView);
				Test->TestEqual(TEXT("All sequence frames written"), Result->Files.Num(), bCheckAudio ? 24 : 3);
				for (const FString& File : Result->Files)
				{
					Test->TestTrue(TEXT("Sequence image contains data"), IFileManager::Get().FileSize(*File) > 0);
				}
			}

			IFileManager::Get().DeleteDirectory(*OutputDirectory, false, true);
			return true;
		}

	private:
		FAutomationTestBase* Test;
		TStrongObjectPtr<UMovieGraphPipeline> Pipeline;
		TSharedRef<FEditorWorldRenderTestResult> Result;
		TWeakObjectPtr<AActor> SpawnedCamera;
		FString OutputDirectory;
		bool bCancel;
		bool bExpectSuccess;
		bool bCheckAudio;
		bool bRequestedCancel = false;
		bool bCheckedAudio = false;
		bool bSawNonRealtimeDevice = false;
		bool bSawCameraStreamingView = false;
		int32 MaxActiveSounds = 0;
		double StartTime;
	};

	bool StartSequenceCaptureTest(FAutomationTestBase* Test, ESequenceCaptureTestMode Mode)
	{
		const bool bCancel = Mode == ESequenceCaptureTestMode::Cancel;
		const bool bMissingCamera = Mode == ESequenceCaptureTestMode::MissingCamera;
		UWorld* World = GetIdleEditorWorldForTest(Test, true);
		if (!World)
		{
			return !Test->HasAnyErrors();
		}

		ULevelSequence* Sequence = NewObject<ULevelSequence>();
		Sequence->Initialize();
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		MovieScene->SetDisplayRate(FFrameRate(24, 1));
		MovieScene->SetTickResolutionDirectly(FFrameRate(24000, 1));

		// Audio needs enough frames for the sound to stream in before the cut between the two cameras.
		const int32 CutTick = Mode == ESequenceCaptureTestMode::Audio ? 12000 : 2000;
		const int32 EndTick = Mode == ESequenceCaptureTestMode::Audio ? 24000 : 3000;
		MovieScene->SetPlaybackRange(0, bCancel ? 120000 : EndTick);
		ACameraActor* Template = NewObject<ACameraActor>(MovieScene, NAME_None, RF_Transient);

		// Away from the origin, so the capture's streaming view can't be mistaken for an editor viewport's.
		Template->GetRootComponent()->SetRelativeLocation(FVector(1234.0, 5678.0, 910.0));
		const FGuid CameraGuid = MovieScene->AddSpawnable(TEXT("CaptureCamera"), *Template);
		MovieScene->FindSpawnable(CameraGuid)->SetSpawnOwnership(ESpawnOwnership::External);
		UMovieSceneSpawnTrack* SpawnTrack = MovieScene->AddTrack<UMovieSceneSpawnTrack>(CameraGuid);
		UMovieSceneSection* SpawnSection = SpawnTrack->CreateNewSection();
		SpawnSection->SetRange(TRange<FFrameNumber>::All());
		SpawnTrack->AddSection(*SpawnSection);
		MovieSceneToolHelpers::CreateCameraCutSectionForCamera(MovieScene, CameraGuid, 0);
		if (!bCancel)
		{
			SpawnSection->SetRange(TRange<FFrameNumber>(0, CutTick));
			ACameraActor* SecondTemplate = NewObject<ACameraActor>(MovieScene, NAME_None, RF_Transient);
			const FGuid SecondGuid = MovieScene->AddSpawnable(TEXT("SecondCamera"), *SecondTemplate);
			MovieScene->FindSpawnable(SecondGuid)->SetSpawnOwnership(ESpawnOwnership::External);
			UMovieSceneSpawnTrack* SecondSpawnTrack = MovieScene->AddTrack<UMovieSceneSpawnTrack>(SecondGuid);
			UMovieSceneSection* SecondSpawnSection = SecondSpawnTrack->CreateNewSection();
			SecondSpawnSection->SetRange(TRange<FFrameNumber>(CutTick, EndTick));
			SecondSpawnTrack->AddSection(*SecondSpawnSection);
			CastChecked<UMovieSceneCameraCutTrack>(MovieScene->GetCameraCutTrack())->AddNewCameraCut(UE::MovieScene::FRelativeObjectBindingID(SecondGuid), CutTick);
		}

		if (Mode == ESequenceCaptureTestMode::Audio)
		{
			UMovieSceneAudioTrack* AudioTrack = MovieScene->AddTrack<UMovieSceneAudioTrack>();
			UMovieSceneAudioSection* AudioSection = CastChecked<UMovieSceneAudioSection>(AudioTrack->CreateNewSection());
			AudioSection->SetSound(LoadObject<USoundBase>(nullptr, TEXT("/Engine/EngineSounds/WhiteNoise.WhiteNoise")));
			AudioSection->SetRange(TRange<FFrameNumber>(0, EndTick));
			AudioSection->SetLooping(true);
			AudioTrack->AddSection(*AudioSection);
		}

		UBlueprint* DirectorBlueprint = nullptr;
		if (Mode == ESequenceCaptureTestMode::Complete)
		{
			FMovieSceneSequenceEditor* SequenceEditor = FMovieSceneSequenceEditor::Find(Sequence);
			DirectorBlueprint = SequenceEditor ? SequenceEditor->GetOrCreateDirectorBlueprint(Sequence) : nullptr;
			Test->TestNotNull(TEXT("Source sequence has a Director Blueprint"), DirectorBlueprint);
		}

		UK2Node_CustomEvent* EventEndpoint = nullptr;
		if (DirectorBlueprint)
		{
			UMovieSceneEventTrack* EventTrack = MovieScene->AddTrack<UMovieSceneEventTrack>();
			UMovieSceneEventTriggerSection* EventSection = CastChecked<UMovieSceneEventTriggerSection>(EventTrack->CreateNewSection());
			EventSection->SetRange(TRange<FFrameNumber>::All());
			EventTrack->AddSection(*EventSection);
			EventSection->EventChannel.GetData().AddKey(FFrameNumber(0), FMovieSceneEvent());
			EventEndpoint = FMovieSceneEventUtils::BindNewUserFacingEvent(&EventSection->GetAllEntryPoints()[0], EventSection, DirectorBlueprint);
		}

		if (bMissingCamera)
		{
			UMovieSceneCameraCutSection* Cut = CastChecked<UMovieSceneCameraCutSection>(MovieScene->GetCameraCutTrack()->GetAllSections()[0]);
			Cut->SetCameraBindingID(UE::MovieScene::FRelativeObjectBindingID(FGuid::NewGuid()));
			Test->AddExpectedError(TEXT("Editor World render could not resolve camera"), EAutomationExpectedErrorFlags::Contains, 0);
		}

		UMovieGraphConfig* Graph;
		UMovieGraphGlobalOutputSettingNode* Output = MakeViewportTestGraph<UMovieGraphGlobalOutputSettingNode>(Graph);
		Output->bOverride_OutputResolution = true;
		Output->OutputResolution = FMovieGraphNamedResolution(FMovieGraphNamedResolution::CustomEntryName, FIntPoint(64, 64), FString());
		Output->bOverride_OutputDirectory = true;
		Output->OutputDirectory.Path = MakeViewportTestOutputDirectory();
		UMovieGraphWarmUpSettingNode* WarmUp = Graph->ConstructRuntimeNode<UMovieGraphWarmUpSettingNode>(UMovieGraphWarmUpSettingNode::StaticClass());
		WarmUp->bOverride_NumWarmUpFrames = true;
		WarmUp->NumWarmUpFrames = 0;
		WarmUp->bOverride_bEmulateMotionBlur = true;
		WarmUp->bEmulateMotionBlur = false;
		Graph->AddLabeledEdge(WarmUp, NAME_None, Output, NAME_None);

		UMoviePipelineQueue* Queue = NewObject<UMoviePipelineQueue>();
		UMoviePipelineExecutorJob* Job = Queue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
		Job->SetGraphPreset(Graph);
		Job->Sequence = FSoftObjectPath(Sequence);

		UMovieGraphPipeline* Pipeline = NewObject<UMovieGraphPipeline>(World);

		// Its outer doesn't keep it alive through a garbage collection before the latent command takes ownership.
		TStrongObjectPtr<UMovieGraphPipeline> PipelineRoot(Pipeline);
		UMovieGraphEditorDataSource* DataSource = NewObject<UMovieGraphEditorDataSource>(Pipeline);
		FMovieGraphEditorRenderSettings Settings;
		Settings.SourceSequence = Sequence;
		Settings.bEvaluateSequence = true;
		Settings.bUseFixedCamera = false;
		Settings.bStill = false;
		DataSource->Configure(Settings);
		TSharedRef<FEditorWorldRenderTestResult> Result = MakeShared<FEditorWorldRenderTestResult>();
		Pipeline->OnMoviePipelineWorkFinished().AddLambda([Result](FMoviePipelineOutputData Data)
		{
			Result->bFinished = true;
			Result->bSuccess = Data.bSuccess;
			for (const FMovieGraphRenderOutputData& Shot : Data.GraphData)
			{
				for (const TPair<FMovieGraphRenderDataIdentifier, FMovieGraphRenderLayerOutputData>& Layer : Shot.RenderLayerData)
				{
					Result->Files.Append(Layer.Value.FilePaths);
				}
			}
		});
		FMovieGraphInitConfig Init;
		Init.bRenderEditorWorld = true;
		Init.DataSourceInstance = DataSource;
		Pipeline->Initialize(Job, Init);

		if (DirectorBlueprint)
		{
			ULevelSequence* CaptureSequence = Cast<ULevelSequence>(Pipeline->GetCurrentJob()->Sequence.ResolveObject());
			Test->TestTrue(TEXT("Capture sequence is a duplicate"), CaptureSequence && CaptureSequence != Sequence);
			Test->TestTrue(TEXT("Capture shares the source Director Blueprint"), CaptureSequence && CaptureSequence->GetDirectorBlueprint() == DirectorBlueprint);
			UMovieSceneEventTriggerSection* CaptureEvents = nullptr;
			if (CaptureSequence)
			{
				for (UMovieSceneSection* Section : CaptureSequence->GetMovieScene()->GetAllSections())
				{
					if (UMovieSceneEventTriggerSection* EventSection = Cast<UMovieSceneEventTriggerSection>(Section))
					{
						CaptureEvents = EventSection;
						break;
					}
				}
			}

			const bool bHasCaptureEvent = EventEndpoint && CaptureEvents && CaptureEvents->GetAllEntryPoints().Num() == 1;
			Test->TestTrue(TEXT("Capture event keeps its Director Blueprint endpoint"), bHasCaptureEvent && CaptureEvents->GetAllEntryPoints()[0].WeakEndpoint.Get() == EventEndpoint);
			Test->TestTrue(TEXT("Capture event calls the compiled Director function"), bHasCaptureEvent && CaptureEvents->GetAllEntryPoints()[0].Ptrs.Function != nullptr);
		}

		TWeakObjectPtr<AActor> SpawnedCamera;
		if (!bMissingCamera && Test->TestEqual(TEXT("Spawnable camera cuts"), Pipeline->GetActiveShotList().Num(), bCancel ? 1 : 2))
		{
			UMoviePipelineExecutorShot* Shot = Pipeline->GetActiveShotList()[0];
			DataSource->UnmuteShot(Shot);
			DataSource->SyncDataSourceTime(FFrameTime(0));
			const TArray<FMinimalCameraInfo> Cameras = DataSource->GetCameraInformation(Shot, false);
			if (Test->TestEqual(TEXT("Private spawnable camera resolves"), Cameras.Num(), 1))
			{
				SpawnedCamera = Cameras[0].ViewActor;
				Test->TestTrue(TEXT("Spawned camera is alive during capture"), SpawnedCamera.IsValid());
			}
		}

		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FWaitForSequenceCapture>(Test, Pipeline, Result, SpawnedCamera, Mode, Output->OutputDirectory.Path));
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldSequenceCaptureTest, "MovieGraph.EditorWorldRender.ProduceSequence", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FMovieGraphEditorWorldSequenceCaptureTest::RunTest(const FString& Parameters)
{
	return UE::MovieGraph::Private::Tests::StartSequenceCaptureTest(this, UE::MovieGraph::Private::Tests::ESequenceCaptureTestMode::Complete);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldSequenceAudioTest, "MovieGraph.EditorWorldRender.ProduceSequenceAudio", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FMovieGraphEditorWorldSequenceAudioTest::RunTest(const FString& Parameters)
{
	return UE::MovieGraph::Private::Tests::StartSequenceCaptureTest(this, UE::MovieGraph::Private::Tests::ESequenceCaptureTestMode::Audio);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldMidRenderCancelTest, "MovieGraph.EditorWorldRender.CancelDuringSequence", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FMovieGraphEditorWorldMidRenderCancelTest::RunTest(const FString& Parameters)
{
	return UE::MovieGraph::Private::Tests::StartSequenceCaptureTest(this, UE::MovieGraph::Private::Tests::ESequenceCaptureTestMode::Cancel);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieGraphEditorWorldMissingCameraTest, "MovieGraph.EditorWorldRender.MissingCamera", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
bool FMovieGraphEditorWorldMissingCameraTest::RunTest(const FString& Parameters)
{
	return UE::MovieGraph::Private::Tests::StartSequenceCaptureTest(this, UE::MovieGraph::Private::Tests::ESequenceCaptureTestMode::MissingCamera);
}

#endif

