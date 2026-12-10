// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Algo/AllOf.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphImageOperators.h"
#include "Graph/MovieGraphTraversalContext.h"
#include "Graph/Nodes/MovieGraphDeferredPassNode.h"
#include "Graph/Nodes/MovieGraphPathTracerPassNode.h"
#include "Graph/Nodes/MovieGraphRenderLayerNode.h"
#include "Graph/Nodes/MovieGraphSubgraphNode.h"
#include "ImagePixelData.h"
#include "Materials/MaterialInterface.h"
#include "UnrealCanvasRenderCommon.h"
#include "Misc/AutomationTest.h"
#include "MoviePipelineDeferredPasses.h"
#include "MoviePipelineQueue.h"
#include "MoviePipelineUtils.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const TCHAR* const WorldDepthMaterial = TEXT("/MovieRenderPipeline/Materials/MovieRenderQueue_WorldDepth.MovieRenderQueue_WorldDepth");

	FMoviePipelinePostProcessPass MakePass(const TCHAR* InName, const TCHAR* InMaterial, const bool bInEnabled = true)
	{
		FMoviePipelinePostProcessPass Pass;
		Pass.bEnabled = bInEnabled;
		Pass.Name = InName;
		Pass.Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(InMaterial));
		return Pass;
	}

	/** Whether the operators are Unreal Canvas's depth normalization, with its settings. */
	bool IsDepthNormalization(const TArray<TObjectPtr<UMovieGraphImageOperator>>& InOperators)
	{
		if (InOperators.Num() != 3)
		{
			return false;
		}
		const UMovieGraphImageOperator_ChannelToGray* Gray = Cast<UMovieGraphImageOperator_ChannelToGray>(InOperators[0]);
		const UMovieGraphImageOperator_Remap* Remap = Cast<UMovieGraphImageOperator_Remap>(InOperators[2]);
		return Gray && Gray->Channel == EMovieGraphImageChannel::Red
			&& Cast<UMovieGraphImageOperator_Reciprocal>(InOperators[1])
			&& Remap
			&& Remap->Range == EMovieGraphRemapRange::Percentiles
			&& Remap->LowPercentile == 1.f
			&& Remap->HighPercentile == 98.f
			&& Remap->RangeChannel == EMovieGraphImageChannel::Red
			&& Remap->CountedValues == EMovieGraphRemapCountedValues::AboveZero;
	}
}

/**
 * Which post-process passes get the depth normalization: enabled passes whose capture is named depth, on any
 * renderer that has the list. Renders nothing; the pass lists are what a render reads.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasRenderDepthNormalizationPassesTest,
	"UnrealCanvas.Render.DepthNormalization.Passes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRenderDepthNormalizationPassesTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Render;

	// A material that does not load would name every unnamed pass "", which proves nothing below.
	if (!TestNotNull(TEXT("MRG's world depth material loads"), TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(WorldDepthMaterial)).LoadSynchronous()))
	{
		return false;
	}

	TStrongObjectPtr<UMovieGraphConfig> Config(NewObject<UMovieGraphConfig>(GetTransientPackage()));
	UMovieGraphDeferredRenderPassNode* Deferred = Config->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>();
	UMovieGraphPathTracerRenderPassNode* PathTracer = Config->ConstructRuntimeNode<UMovieGraphPathTracerRenderPassNode>();
	if (!TestNotNull(TEXT("a deferred renderer"), Deferred) || !TestNotNull(TEXT("a path tracer"), PathTracer))
	{
		return false;
	}

	const TPair<UMovieGraphNode*, TArray<FMoviePipelinePostProcessPass>*> Renderers[] = {
		{ Deferred, &Deferred->AdditionalPostProcessMaterials },
		{ PathTracer, &PathTracer->AdditionalPostProcessMaterials },
	};
	for (const TPair<UMovieGraphNode*, TArray<FMoviePipelinePostProcessPass>*>& Renderer : Renderers)
	{
		TArray<FMoviePipelinePostProcessPass>& Passes = *Renderer.Value;
		Passes.Reset();
		Passes.Add(MakePass(TEXT("depth"), WorldDepthMaterial));
		Passes.Add(MakePass(TEXT("Depth"), WorldDepthMaterial));
		Passes.Add(MakePass(TEXT("depth"), WorldDepthMaterial, /*bInEnabled=*/false));
		Passes.Add(MakePass(TEXT("normal"), WorldDepthMaterial));
		Passes.Add(MakePass(TEXT(""), WorldDepthMaterial));
		Passes.Add(MakePass(TEXT("depth"), TEXT("")));
		Passes[1].Operators.Add(NewObject<UMovieGraphImageOperator_Reciprocal>(Renderer.Key));
	}

	AddDepthNormalization(Config.Get());

	for (const TPair<UMovieGraphNode*, TArray<FMoviePipelinePostProcessPass>*>& Renderer : Renderers)
	{
		const TArray<FMoviePipelinePostProcessPass>& Passes = *Renderer.Value;
		const FString Name = Renderer.Key->GetClass()->GetName();
		TestTrue(*FString::Printf(TEXT("%s: a pass named depth gets the normalization"), *Name), IsDepthNormalization(Passes[0].Operators));
		TestTrue(*FString::Printf(TEXT("%s: so does Depth, and its own operator is replaced"), *Name), IsDepthNormalization(Passes[1].Operators));
		TestTrue(*FString::Printf(TEXT("%s: a disabled depth pass is left alone"), *Name), Passes[2].Operators.IsEmpty());
		TestTrue(*FString::Printf(TEXT("%s: another pass is left alone"), *Name), Passes[3].Operators.IsEmpty());
		TestTrue(*FString::Printf(TEXT("%s: an unnamed pass takes its material's name, which is not depth"), *Name), Passes[4].Operators.IsEmpty());
		TestTrue(*FString::Printf(TEXT("%s: a pass without a material renders nothing, so it is left alone"), *Name), Passes[5].Operators.IsEmpty());

		// Instanced in the renderer, so that duplicating the graph for a render duplicates them with it.
		for (const TObjectPtr<UMovieGraphImageOperator>& Operator : Passes[0].Operators)
		{
			TestTrue(*FString::Printf(TEXT("%s: the operators are made in the renderer"), *Name), Operator && Operator->GetOuter() == Renderer.Key);
		}
	}

	ForcePpmHighPrecision(Config.Get());
	for (const TPair<UMovieGraphNode*, TArray<FMoviePipelinePostProcessPass>*>& Renderer : Renderers)
	{
		TestTrue(*FString::Printf(TEXT("%s: every pass is set to high precision"), *Renderer.Key->GetClass()->GetName()),
			Algo::AllOf(*Renderer.Value, [](const FMoviePipelinePostProcessPass& Pass) { return Pass.bHighPrecisionOutput; }));
	}

	return true;
}

/**
 * The normalization reaches a renderer in a subgraph, edits the duplicate a render works on and not the preset,
 * and is still on the pass after MRG flattens the graph, which is what the render reads.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasRenderDepthNormalizationGraphsTest,
	"UnrealCanvas.Render.DepthNormalization.Graphs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRenderDepthNormalizationGraphsTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Render;

	// A preset whose render layer has a renderer with a depth pass; its pass list is overridden, as flattening
	// copies only overridden properties.
	TStrongObjectPtr<UMovieGraphConfig> Preset(NewObject<UMovieGraphConfig>(GetTransientPackage()));
	const UMovieGraphInput* LayerInput = Preset->AddInput();
	const UMovieGraphOutput* LayerOutput = Preset->AddOutput();
	UMovieGraphRenderLayerNode* Layer = Preset->ConstructRuntimeNode<UMovieGraphRenderLayerNode>();
	UMovieGraphDeferredRenderPassNode* Renderer = Preset->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>();
	if (!TestNotNull(TEXT("a layer input"), LayerInput) || !TestNotNull(TEXT("a layer output"), LayerOutput)
		|| !TestNotNull(TEXT("a render layer"), Layer) || !TestNotNull(TEXT("a deferred renderer"), Renderer))
	{
		return false;
	}
	Renderer->bOverride_AdditionalPostProcessMaterials = true;
	Renderer->AdditionalPostProcessMaterials = { MakePass(TEXT("depth"), WorldDepthMaterial) };
	const FName LayerBranch(LayerOutput->GetMemberName());
	Preset->AddLabeledEdge(Preset->GetInputNode(), FName(LayerInput->GetMemberName()), Layer, NAME_None);
	Preset->AddLabeledEdge(Layer, NAME_None, Renderer, NAME_None);
	Preset->AddLabeledEdge(Renderer, NAME_None, Preset->GetOutputNode(), LayerBranch);

	// And a subgraph with a renderer of its own, which the preset's graph references.
	TStrongObjectPtr<UMovieGraphConfig> Subgraph(NewObject<UMovieGraphConfig>(GetTransientPackage()));
	UMovieGraphDeferredRenderPassNode* SubgraphRenderer = Subgraph->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>();
	UMovieGraphSubgraphNode* SubgraphNode = Preset->ConstructRuntimeNode<UMovieGraphSubgraphNode>();
	if (!TestNotNull(TEXT("a subgraph renderer"), SubgraphRenderer) || !TestNotNull(TEXT("a subgraph node"), SubgraphNode))
	{
		return false;
	}
	SubgraphRenderer->AdditionalPostProcessMaterials = { MakePass(TEXT("depth"), WorldDepthMaterial) };
	SubgraphNode->SetSubGraphAsset(TSoftObjectPtr<UMovieGraphConfig>(Subgraph.Get()));

	// As a render does: duplicate, subgraphs included, then edit the duplicate.
	TMap<TObjectPtr<UMovieGraphConfig>, TObjectPtr<UMovieGraphConfig>> DuplicatedGraphs;
	TStrongObjectPtr<UMovieGraphConfig> Working(::MoviePipeline::DuplicateConfigRecursive(Preset.Get(), DuplicatedGraphs));
	if (!TestNotNull(TEXT("the preset duplicates"), Working.Get()))
	{
		return false;
	}
	AddDepthNormalization(Working.Get());

	TestTrue(TEXT("the preset's renderer is left alone"), Renderer->AdditionalPostProcessMaterials[0].Operators.IsEmpty());
	TestTrue(TEXT("and so is the preset's subgraph"), SubgraphRenderer->AdditionalPostProcessMaterials[0].Operators.IsEmpty());

	// A duplicate keeps its nodes' names.
	const TObjectPtr<UMovieGraphConfig>* WorkingSubgraph = DuplicatedGraphs.Find(Subgraph.Get());
	const UMovieGraphDeferredRenderPassNode* WorkingSubgraphRenderer = WorkingSubgraph
		? FindObject<UMovieGraphDeferredRenderPassNode>(WorkingSubgraph->Get(), *SubgraphRenderer->GetName())
		: nullptr;
	if (TestNotNull(TEXT("the subgraph is duplicated with its renderer"), WorkingSubgraphRenderer) && WorkingSubgraphRenderer != nullptr)
	{
		TestTrue(TEXT("a depth pass in a subgraph gets the normalization"), IsDepthNormalization(WorkingSubgraphRenderer->AdditionalPostProcessMaterials[0].Operators));
	}

	FMovieGraphTraversalContext TraversalContext;
	TraversalContext.Job = NewObject<UMoviePipelineExecutorJob>();
	TraversalContext.RootGraph = Working.Get();
	FString FlattenError;
	const UMovieGraphEvaluatedConfig* Evaluated = Working->CreateFlattenedGraph(TraversalContext, FlattenError);
	if (!TestNotNull(*FString::Printf(TEXT("the duplicate flattens (%s)"), *FlattenError), Evaluated))
	{
		return false;
	}

	constexpr bool bIncludeCDOs = false;
	constexpr bool bExactMatch = true;
	const UMovieGraphDeferredRenderPassNode* EvaluatedRenderer =
		Evaluated->GetSettingForBranch<UMovieGraphDeferredRenderPassNode>(LayerBranch, bIncludeCDOs, bExactMatch);
	if (TestNotNull(TEXT("the flattened layer has the renderer"), EvaluatedRenderer))
	{
		const TArray<FMoviePipelinePostProcessPass>& Passes = EvaluatedRenderer->AdditionalPostProcessMaterials;
		TestTrue(TEXT("and its depth pass keeps the normalization"), Passes.Num() == 1 && IsDepthNormalization(Passes[0].Operators));
	}

	return true;
}

/**
 * What the operators do to depth, as every output that stores integers runs them: near white, far black, the
 * nearest 2% and the farthest 1% clipped, and black where there is no depth.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasRenderDepthNormalizationMappingTest,
	"UnrealCanvas.Render.DepthNormalization.Mapping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRenderDepthNormalizationMappingTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Render;

	TStrongObjectPtr<UMovieGraphConfig> Config(NewObject<UMovieGraphConfig>(GetTransientPackage()));
	UMovieGraphDeferredRenderPassNode* Renderer = Config->ConstructRuntimeNode<UMovieGraphDeferredRenderPassNode>();
	if (!TestNotNull(TEXT("a deferred renderer"), Renderer))
	{
		return false;
	}
	Renderer->AdditionalPostProcessMaterials = { MakePass(TEXT("depth"), WorldDepthMaterial) };
	AddDepthNormalization(Config.Get());

	// Depths of 100 to 300 cm, one per pixel, then a pixel without depth. Of 201 counted values, the 1st percentile
	// is the 3rd farthest (298 cm) and the 98th the 5th nearest (104 cm). Green and blue are overwritten.
	constexpr int32 NumDepths = 201;
	TArray64<FLinearColor> Pixels;
	for (int32 Index = 0; Index < NumDepths; ++Index)
	{
		Pixels.Add(FLinearColor(100.f + Index, 7.f, -3.f, 1.f));
	}
	Pixels.Add(FLinearColor(0.f, 7.f, -3.f, 1.f));
	TImagePixelData<FLinearColor> Depth(FIntPoint(NumDepths + 1, 1), MoveTemp(Pixels));
	for (const FMovieGraphImageOperation& Operation : UE::MovieGraph::MakeImageOperations(Renderer->AdditionalPostProcessMaterials[0].Operators))
	{
		Operation(&Depth);
	}

	const auto Value = [&Depth](const int32 InDepth)
	{
		return Depth.Pixels[InDepth == 0 ? NumDepths : InDepth - 100].R;
	};
	constexpr float Tolerance = 1.e-5f;
	TestEqual(TEXT("the nearest pixel is white"), Value(100), 1.f, Tolerance);
	TestEqual(TEXT("the 98th percentile is white"), Value(104), 1.f, Tolerance);
	TestTrue(TEXT("just past it is not"), Value(105) < 1.f && Value(105) > 0.98f);
	TestTrue(TEXT("just before the 1st percentile is not black"), Value(297) > 0.f);
	TestEqual(TEXT("the 1st percentile is black"), Value(298), 0.f, Tolerance);
	TestEqual(TEXT("the farthest pixel is black"), Value(300), 0.f, Tolerance);
	TestEqual(TEXT("a pixel without depth is black"), Value(0), 0.f, Tolerance);
	TestTrue(TEXT("every pixel is gray and opaque"), Algo::AllOf(Depth.Pixels, [](const FLinearColor& Pixel)
	{
		return Pixel.G == Pixel.R && Pixel.B == Pixel.R && Pixel.A == 1.f;
	}));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
