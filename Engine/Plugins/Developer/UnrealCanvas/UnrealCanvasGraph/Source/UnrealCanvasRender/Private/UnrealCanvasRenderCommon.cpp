// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasRenderCommon.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "CineCameraComponent.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/Brush.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphImageOperators.h"
#include "Graph/MovieGraphQuickRenderSettings.h"
#include "Graph/MovieGraphRenderLayerSubsystem.h"
#include "Graph/MovieGraphTraversalContext.h"
#include "Graph/Nodes/MovieGraphApplyViewportLookNode.h"
#include "Graph/Nodes/MovieGraphCollectionNode.h"
#include "Graph/Nodes/MovieGraphImagePassBaseNode.h"
#include "Graph/Nodes/MovieGraphModifierNode.h"
#include "Graph/Nodes/MovieGraphSubgraphNode.h"
#include "Materials/MaterialInterface.h"
#include "MoviePipelineBlueprintLibrary.h"
#include "MoviePipelineDeferredPasses.h"
#include "MoviePipelineQueue.h"
#include "MovieRenderPipelineDataTypes.h"
#include "Sections/MovieSceneSubSection.h"
#include "Graph/MovieGraphNode.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "Bindings/MovieSceneReplaceableBinding.h"
#include "Bindings/MovieSceneSpawnableBinding.h"
#include "LevelEditorViewport.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/ConfigCacheIni.h"
#include "MovieScene.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneCommonHelpers.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSpawnable.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "SequencerUtilities.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "UObject/SoftObjectPtr.h"

#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasRenderModule.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectHash.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneBoolChannel.h"
#include "Evaluation/Blending/MovieSceneBlendType.h"
#include "Components/SceneComponent.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Serialization/JsonSerializer.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneVisibilityTrack.h"
#include "Tracks/MovieSceneSpawnTrack.h"
#include "Sections/MovieSceneSpawnSection.h"
#include "UObject/Package.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

namespace UE::UnrealCanvasBridge::Render
{

namespace
{
	// Game-thread-only state. No mutex needed — EnqueueRender / NotifyRenderFinished
	// / the pump ticker all run on the game thread.
	struct FQueueState
	{
		TArray<TFunction<void()>> Queue;
		bool bRunning = false;
	};

	// Heap-leaked on first access: the state lives until process exit so an
	// FTSTicker pump that fires during static destruction (after this TU's
	// globals would otherwise be destroyed) still sees valid memory. The queued
	// closures capture FString / TSharedPtr<FJsonObject> / FResultCallback only
	// — no UObjects, no TStrongObjectPtr — so there's nothing meaningful to
	// "release" at exit, and the leak ends with the process anyway.
	FQueueState& Q()
	{
		static FQueueState* State = new FQueueState();
		return *State;
	}

	void PumpQueueDeferred()
	{
		// Always pump from a ticker so we never start the next render mid-callback
		// (e.g. inside a previous render's OnExecutorFinished broadcast or during
		// nested task processing inside FlushRenderingCommands).
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[](float) -> bool
		{
			FQueueState& State = Q();
			if (State.bRunning || State.Queue.IsEmpty())
			{
				return false;
			}
			State.bRunning = true;
			TFunction<void()> Next = MoveTemp(State.Queue[0]);
			State.Queue.RemoveAt(0);
			Next();
			return false;
		}));
	}
}

void EnqueueRender(TFunction<void()> Start)
{
	Q().Queue.Add(MoveTemp(Start));
	PumpQueueDeferred();
}

void NotifyRenderFinished()
{
	Q().bRunning = false;
	PumpQueueDeferred();
}

namespace
{
	/** Set once by whichever module owns the user-facing preset setting. See LoadMRGPreset step 2. */
	TFunction<TSoftObjectPtr<UMovieGraphConfig>()> GDefaultPresetProvider;
}

void SetDefaultPresetProvider(TFunction<TSoftObjectPtr<UMovieGraphConfig>()> Provider)
{
	GDefaultPresetProvider = MoveTemp(Provider);
}

const TFunction<TSoftObjectPtr<UMovieGraphConfig>()>& GetDefaultPresetProvider()
{
	return GDefaultPresetProvider;
}

UMovieGraphConfig* LoadMRGPreset(const FString& PresetPathOverride)
{
	// 1. Try explicit override path (from a tool's PresetPath param)
	if (!PresetPathOverride.IsEmpty())
	{
		TSoftObjectPtr<UMovieGraphConfig> SoftPreset{FSoftObjectPath{PresetPathOverride}};
		if (UMovieGraphConfig* Config = SoftPreset.LoadSynchronous())
		{
			return Config;
		}
	}

	/**
	 * 2. Ask the host which preset the user configured.
	 *
	 * This used to read `UUnrealCanvasBridgeSettings::MrgPreset` directly, and that one line is the whole
	 * reason this module could not simply be lifted out of UnrealCanvasBridge: a render module that reads
	 * UnrealCanvasBridge's settings depends on UnrealCanvasBridge, which is the dependency the split removes.
	 *
	 * Inverted rather than moved. Moving the property would have changed its config section from
	 * `[/Script/UnrealCanvasBridge.UnrealCanvasBridgeSettings]` and silently discarded the preset every existing
	 * user has already chosen -- and they would find out at the first render, as "no MRG preset
	 * configured" on a project where one plainly is. So the property stays exactly where it is and
	 * UnrealCanvasBridge hands its value over at startup instead.
	 */
	if (GetDefaultPresetProvider())
	{
		TSoftObjectPtr<UMovieGraphConfig> SoftPreset = GetDefaultPresetProvider()();
		if (UMovieGraphConfig* Config = SoftPreset.LoadSynchronous())
		{
			return Config;
		}
	}

	// 3. Fall back to Unreal Canvas's default MRG preset (matches UUnrealCanvasSettings UPROPERTY default)
	{
		TSoftObjectPtr<UMovieGraphConfig> SoftPreset{FSoftObjectPath{TEXT("/UnrealCanvasBridge/MRG/MrgNodePreset.MrgNodePreset")}};
		if (UMovieGraphConfig* Config = SoftPreset.LoadSynchronous())
		{
			return Config;
		}
	}

	return nullptr;
}


void ApplyVariableOverrides(UMovieGraphConfig* WorkingConfig, const TSharedPtr<FJsonObject>& Params)
{
	if (!WorkingConfig || !Params.IsValid())
	{
		return;
	}

	const TSharedPtr<FJsonObject>* VariablesObj = nullptr;
	if (!Params->TryGetObjectField(TEXT("Variables"), VariablesObj) || !VariablesObj)
	{
		return;
	}

	for (const auto& KV : (*VariablesObj)->Values)
	{
		FString SerializedValue;
		if (!KV.Value->TryGetString(SerializedValue))
		{
			continue;
		}
		if (UMovieGraphVariable* Var = WorkingConfig->GetVariableByName(FString(KV.Key)))
		{
			Var->SetValueSerializedString(SerializedValue);
		}
	}
}

UMovieGraphEvaluatedConfig* FlattenForIntrospection(UMovieGraphConfig* Config)
{
	FMovieGraphTraversalContext TraversalContext;
	TraversalContext.Job = NewObject<UMoviePipelineExecutorJob>();
	FString FlattenError;
	UMovieGraphEvaluatedConfig* Evaluated = Config->CreateFlattenedGraph(TraversalContext, FlattenError);
	if (!Evaluated)
	{
		UE_LOGF(LogUnrealCanvasRender, Warning,
			"[UnrealCanvasRender] Could not flatten MRG config for capture enumeration: %ls", *FlattenError);
	}
	return Evaluated;
}

FString CaptureKey(const FString& Branch, const FString& SubResource)
{
	return Branch + TEXT("|") + SubResource;
}

namespace
{
	/**
	 * The sub-resource name MRG gives a post-process pass's capture: its Name, else its material's name.
	 * Empty when the material does not load, as MRG then renders no capture for the pass.
	 */
	FString GetPostProcessPassName(const FMoviePipelinePostProcessPass& Pass)
	{
		const UMaterialInterface* Material = Pass.Material.LoadSynchronous();
		if (!Material)
		{
			return FString();
		}
		return Pass.Name.IsEmpty() ? Material->GetName() : Pass.Name;
	}

	/**
	 * Visit every post-process pass of every renderer node in the graph and its subgraphs. MRG declares the list
	 * on each renderer rather than on their base class, so it is found by name, and a renderer without it is
	 * skipped. Call on a duplicated config: DuplicateConfigRecursive points its subgraph nodes at duplicates too,
	 * so the preset's own subgraphs are left alone.
	 */
	void ForEachPostProcessPass(UMovieGraphConfig* Config, TFunctionRef<void(UMovieGraphNode& Node, FMoviePipelinePostProcessPass& Pass)> Visit)
	{
		static const FName PassesName("AdditionalPostProcessMaterials");
		static const FTopLevelAssetPath PassStructPath(TEXT("/Script/MovieRenderPipelineRenderPasses.MoviePipelinePostProcessPass"));

		TArray<UMovieGraphConfig*> Graphs = { Config };
		TSet<UMovieGraphConfig*> FoundGraphs = { Config };
		while (!Graphs.IsEmpty())
		{
			const UMovieGraphConfig* Graph = Graphs.Pop();
			for (const TObjectPtr<UMovieGraphNode>& Node : Graph->GetNodes())
			{
				if (!Node)
				{
					continue;
				}

				if (const UMovieGraphSubgraphNode* Subgraph = Cast<UMovieGraphSubgraphNode>(Node))
				{
					UMovieGraphConfig* SubgraphConfig = Subgraph->GetSubgraphAsset();
					if (SubgraphConfig && !FoundGraphs.Contains(SubgraphConfig))
					{
						FoundGraphs.Add(SubgraphConfig);
						Graphs.Add(SubgraphConfig);
					}
					continue;
				}

				const FArrayProperty* PassesProperty = FindFProperty<FArrayProperty>(Node->GetClass(), PassesName);
				const FStructProperty* PassProperty = PassesProperty ? CastField<FStructProperty>(PassesProperty->Inner) : nullptr;
				if (!PassProperty || PassProperty->Struct->GetStructPathName() != PassStructPath)
				{
					continue;
				}
				for (FMoviePipelinePostProcessPass& Pass : *PassesProperty->ContainerPtrToValuePtr<TArray<FMoviePipelinePostProcessPass>>(Node.Get()))
				{
					Visit(*Node, Pass);
				}
			}
		}
	}
}

void VisitExpectedCaptures(
	const UMovieGraphEvaluatedConfig* Evaluated,
	TFunctionRef<void(const FString& Branch, const FString& SubResource, bool bIsBeauty)> Visit)
{
	// De-dupe on the capture key, first-wins. A branch carrying several renderer node
	// instances (e.g. two instance-named renderers behind a variable Select) reports each
	// shared PPM once per instance, but the render only ever produces one capture per key;
	// enumerating duplicates made the collision-aware naming qualify pins that arrivals
	// compute as unique.
	TSet<FString> SeenCaptureKeys;
	for (const FName& BranchName : Evaluated->GetBranchNames())
	{
		if (BranchName == UMovieGraphNode::GlobalsPinName)
		{
			continue;
		}
		const FString Branch = BranchName.ToString();
		// Subclass match: deferred, path tracer, panoramic, and any future renderer
		// deriving from the image-pass base all expose the accessors used here.
		constexpr bool bIncludeCDOs = false;
		constexpr bool bExactMatch = false;
		for (const UMovieGraphImagePassBaseNode* PassNode :
			Evaluated->GetSettingsForBranch<UMovieGraphImagePassBaseNode>(BranchName, bIncludeCDOs, bExactMatch))
		{
			const auto VisitOnce = [&Visit, &SeenCaptureKeys, &Branch](const FString& SubResource, bool bIsBeauty)
			{
				bool bAlreadySeen = false;
				SeenCaptureKeys.Add(CaptureKey(Branch, SubResource), &bAlreadySeen);
				if (!bAlreadySeen)
				{
					Visit(Branch, SubResource, bIsBeauty);
				}
			};
			if (PassNode->GetWriteBeautyPassToDisk())
			{
				VisitOnce(PassNode->GetRendererSubName(), /*bIsBeauty=*/true);
			}
			for (const FMoviePipelinePostProcessPass& Ppm : PassNode->GetAdditionalPostProcessMaterials())
			{
				const FString PassName = Ppm.bEnabled ? GetPostProcessPassName(Ppm) : FString();
				if (!PassName.IsEmpty())
				{
					VisitOnce(PassName, /*bIsBeauty=*/false);
				}
			}
		}
	}
}

TMap<FString, FExpectedBranchCaptures> EnumerateExpectedCaptureMap(UMovieGraphConfig* WorkingConfig)
{
	TMap<FString, FExpectedBranchCaptures> ExpectedCaptures;
	if (const UMovieGraphEvaluatedConfig* Evaluated = FlattenForIntrospection(WorkingConfig))
	{
		VisitExpectedCaptures(Evaluated,
			[&ExpectedCaptures](const FString& Branch, const FString& SubResource, bool bIsBeauty)
		{
			FExpectedBranchCaptures& Captures = ExpectedCaptures.FindOrAdd(Branch);
			if (bIsBeauty)
			{
				Captures.BeautySub = SubResource;
			}
			else
			{
				Captures.PpmSubs.Add(SubResource);
			}
		});
	}
	return ExpectedCaptures;
}


FString DeriveFramePattern(const FString& Filename, int32* OutFrameNumber)
{
	if (OutFrameNumber)
	{
		*OutFrameNumber = 0;
	}

	// Find the last '.' (separates extension). Without one, nothing to do.
	int32 ExtDot = INDEX_NONE;
	if (!Filename.FindLastChar(TEXT('.'), ExtDot))
	{
		return Filename;
	}

	// Walk backward from the extension dot to count trailing digits.
	int32 DigitEnd = ExtDot;
	int32 DigitStart = DigitEnd;
	while (DigitStart > 0 && FChar::IsDigit(Filename[DigitStart - 1]))
	{
		--DigitStart;
	}
	if (DigitStart == DigitEnd)
	{
		return Filename;
	}

	if (OutFrameNumber)
	{
		*OutFrameNumber = FCString::Atoi(*Filename.Mid(DigitStart, DigitEnd - DigitStart));
	}

	const int32 Width = DigitEnd - DigitStart;
	return Filename.Left(DigitStart)
		+ FString::Printf(TEXT("%%0%dd"), Width)
		+ Filename.Mid(DigitEnd);
}


TArray<FName> ListRenderBranches(UMovieGraphConfig* Config)
{
	TArray<FName> Branches;
	if (Config == nullptr)
	{
		return Branches;
	}
	UMovieGraphNode* GraphOutputNode = Config->GetOutputNode();
	if (GraphOutputNode == nullptr)
	{
		return Branches;
	}

	// Same predicate as the splice: a branch pin, not Globals, with something actually feeding it. An
	// unconnected branch writes nothing, so a pin minted for it would be a permanently empty output.
	static const FName GlobalsPinName(TEXT("Globals"));
	for (UMovieGraphPin* InputPin : GraphOutputNode->GetInputPins())
	{
		if (InputPin == nullptr || !InputPin->Properties.bIsBranch
			|| InputPin->Properties.Label == GlobalsPinName || !InputPin->GetFirstConnectedPin())
		{
			continue;
		}
		Branches.Add(InputPin->Properties.Label);
	}
	return Branches;
}


int32 SpliceOutputNodePerBranch(
	UMovieGraphConfig* Config,
	TFunctionRef<UMovieGraphNode*(FName BranchLabel)> MakeNode,
	TArray<FString>* OutBranchNames)
{
	if (!Config)
	{
		return 0;
	}
	UMovieGraphNode* GraphOutputNode = Config->GetOutputNode();
	if (!GraphOutputNode)
	{
		return 0;
	}

	static const FName GlobalsPinName(TEXT("Globals"));
	int32 NumSpliced = 0;
	for (UMovieGraphPin* InputPin : GraphOutputNode->GetInputPins())
	{
		if (!InputPin->Properties.bIsBranch || InputPin->Properties.Label == GlobalsPinName)
		{
			continue;
		}
		UMovieGraphPin* UpstreamPin = InputPin->GetFirstConnectedPin();
		if (!UpstreamPin)
		{
			continue;
		}

		const FName BranchLabel = InputPin->Properties.Label;
		UMovieGraphNode* NewNode = MakeNode(BranchLabel);
		if (!NewNode)
		{
			continue;
		}

		UMovieGraphNode* UpstreamNode = UpstreamPin->Node;
		const FName UpstreamOutLabel = UpstreamPin->Properties.Label;

		Config->RemoveLabeledEdge(UpstreamNode, UpstreamOutLabel, GraphOutputNode, BranchLabel);
		Config->AddLabeledEdge(UpstreamNode, UpstreamOutLabel, NewNode, NAME_None);
		Config->AddLabeledEdge(NewNode, NAME_None, GraphOutputNode, BranchLabel);

		++NumSpliced;
		if (OutBranchNames)
		{
			OutBranchNames->Add(BranchLabel.ToString());
		}
	}
	return NumSpliced;
}

bool IsDepthCapture(FStringView BranchName, FStringView SubResourceName)
{
	return SubResourceName.IsEmpty()
		? BranchName.Equals(TEXT("Depth"), ESearchCase::IgnoreCase)
		: SubResourceName.Equals(TEXT("Depth"), ESearchCase::IgnoreCase);
}

void AddDepthNormalization(UMovieGraphConfig* Config)
{
	ForEachPostProcessPass(Config, [](UMovieGraphNode& Node, FMoviePipelinePostProcessPass& Pass)
	{
		if (!Pass.bEnabled)
		{
			return;
		}

		// A pass's capture always has a sub-resource name, so the branch does not matter.
		const FString PassName = GetPostProcessPassName(Pass);
		if (!IsDepthCapture(FStringView(), PassName))
		{
			return;
		}

		// Set rather than left at their defaults, so that a change to MRG's defaults leaves Unreal Canvas's depth alone.
		UMovieGraphImageOperator_ChannelToGray* Gray = NewObject<UMovieGraphImageOperator_ChannelToGray>(&Node);
		Gray->Channel = EMovieGraphImageChannel::Red;

		UMovieGraphImageOperator_Remap* Remap = NewObject<UMovieGraphImageOperator_Remap>(&Node);
		Remap->Range = EMovieGraphRemapRange::Percentiles;
		Remap->LowPercentile = 1.f;
		Remap->HighPercentile = 98.f;
		Remap->RangeChannel = EMovieGraphImageChannel::Red;
		Remap->CountedValues = EMovieGraphRemapCountedValues::AboveZero;

		Pass.Operators = { Gray, NewObject<UMovieGraphImageOperator_Reciprocal>(&Node), Remap };

		// Logged because the output cannot show it on a scene without depth variation.
		UE_LOGF(LogUnrealCanvasRender, Verbose, "[UnrealCanvasRender] Depth normalization on post-process pass '%ls' of %ls.",
			*PassName, *Node.GetName());
	});
}

void ForcePpmHighPrecision(UMovieGraphConfig* Config)
{
	ForEachPostProcessPass(Config, [](UMovieGraphNode& /*Node*/, FMoviePipelinePostProcessPass& Pass)
	{
		Pass.bHighPrecisionOutput = true;
	});
}


FJsonDomBuilder::FObject BuildPresetPathSchemaProp()
{
	FJsonDomBuilder::FObject Prop;
	Prop.Set(TEXT("type"), TEXT("string"));
	Prop.Set(TEXT("description"), TEXT("Optional Unreal asset path to a MovieGraphConfig preset. "
		"If empty, uses the preset configured in Editor Preferences > Plugins > Unreal Canvas > Movie Render Graph."));
	return Prop;
}


FJsonDomBuilder::FObject BuildVariablesSchemaProp()
{
	FJsonDomBuilder::FObject Prop;
	Prop.Set(TEXT("type"), TEXT("object"));
	Prop.Set(TEXT("description"), TEXT("Optional variable overrides. Keys are variable names, values are serialized strings "
		"(e.g. {\"MyFloat\": \"1.5\", \"MyBool\": \"True\"}). Use GetMRGVariables to see available variables and defaults."));
	Prop.Set(TEXT("additionalProperties"), FJsonDomBuilder::FObject().Set(TEXT("type"), TEXT("string")));
	return Prop;
}


// ---------------------------------------------------------------------------
// Output-resolution control
// ---------------------------------------------------------------------------

namespace Private
{
	// Round to even, mod-2, min 2. libx264 (yuv420p) rejects odd dimensions and
	// there is no downstream scale/pad guard (the server's ffmpeg.rs:168).
	static int32 RoundEven(int32 V)
	{
		return FMath::Max(2, (V / 2) * 2);
	}

	static UMovieGraphGlobalOutputSettingNode* FindGlobalOutputSettingNode(UMovieGraphConfig* WorkingConfig)
	{
		if (!WorkingConfig)
		{
			return nullptr;
		}
		static const FName GlobalsBranch(TEXT("Globals"));
		return Cast<UMovieGraphGlobalOutputSettingNode>(
			WorkingConfig->GetNodeForBranch(UMovieGraphGlobalOutputSettingNode::StaticClass(), GlobalsBranch));
	}

	// Aspect (width/height) of a camera component, the way QuickRender's
	// CurrentViewport duplication will see it: a cine camera's filmback aspect,
	// else a constrained plain-camera AspectRatio. Returns <= 0 when the component
	// carries no usable aspect (e.g. an unconstrained plain camera — the caller
	// then falls back to the viewport aspect, which is what the spawned camera gets).
	static float AspectFromCameraComponent(const UCameraComponent* CamComp)
	{
		if (!CamComp)
		{
			return 0.f;
		}
		if (const UCineCameraComponent* CineComp = Cast<UCineCameraComponent>(CamComp))
		{
			const float W = CineComp->Filmback.SensorWidth;
			const float H = CineComp->Filmback.SensorHeight;
			if (W > 0.f && H > 0.f)
			{
				return W / H;
			}
		}
		if (CamComp->bConstrainAspectRatio && CamComp->AspectRatio > 0.f)
		{
			return CamComp->AspectRatio;
		}
		return 0.f;
	}
}

bool ParseResolutionRequest(const TSharedPtr<FJsonObject>& Params, FUnrealCanvasResolutionRequest& Out)
{
	if (!Params.IsValid())
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* ResObj = nullptr;
	if (!Params->TryGetObjectField(TEXT("Resolution"), ResObj) || !ResObj)
	{
		return false;
	}

	// Default is match-aspect + preset unless the JSON overrides.
	bool bMatch = true;
	(*ResObj)->TryGetBoolField(TEXT("matchAspect"), bMatch);
	Out.bMatchCameraAspect = bMatch;

	FString SizeStr;
	(*ResObj)->TryGetStringField(TEXT("size"), SizeStr);
	if      (SizeStr.Equals(TEXT("custom"), ESearchCase::IgnoreCase)) { Out.Size = EUnrealCanvasResolutionSize::Custom; }
	else if (SizeStr.Equals(TEXT("1080p"),  ESearchCase::IgnoreCase)) { Out.Size = EUnrealCanvasResolutionSize::P1080; }
	else if (SizeStr.Equals(TEXT("1440p"),  ESearchCase::IgnoreCase)) { Out.Size = EUnrealCanvasResolutionSize::P1440; }
	else if (SizeStr.Equals(TEXT("2160p"),  ESearchCase::IgnoreCase)) { Out.Size = EUnrealCanvasResolutionSize::P2160; }
	else                                                             { Out.Size = EUnrealCanvasResolutionSize::Preset; }

	int32 W = 0, H = 0;
	(*ResObj)->TryGetNumberField(TEXT("width"), W);
	(*ResObj)->TryGetNumberField(TEXT("height"), H);
	Out.Custom = FIntPoint(FMath::Max(0, W), FMath::Max(0, H));

	return true;
}

FIntPoint ResolveConformedResolution(const FUnrealCanvasResolutionRequest& Req, float CameraAspect, FIntPoint ConfigResolution, bool* bOutAspectAdjusted)
{
	if (bOutAspectAdjusted)
	{
		*bOutAspectAdjusted = false;
	}

	// Resolve the size selection to a literal WxH.
	FIntPoint Literal;
	switch (Req.Size)
	{
	case EUnrealCanvasResolutionSize::P1080:  Literal = FIntPoint(1920, 1080); break;
	case EUnrealCanvasResolutionSize::P1440:  Literal = FIntPoint(2560, 1440); break;
	case EUnrealCanvasResolutionSize::P2160:  Literal = FIntPoint(3840, 2160); break;
	case EUnrealCanvasResolutionSize::Custom: Literal = Req.Custom; break;
	case EUnrealCanvasResolutionSize::Preset:
	default:                            Literal = ConfigResolution; break;
	}
	if (Literal.X <= 0 || Literal.Y <= 0)
	{
		Literal = FIntPoint(1920, 1080); // last-resort default (matches FMovieGraphNamedResolution)
	}

	// Match off, or no usable camera aspect to match (unreadable camera, transient
	// state, unconstrained FOV camera, or a multi-aspect sequence): use the size
	// literally. Never invent a square — an unreadable camera just yields the size.
	if (!Req.bMatchCameraAspect || CameraAspect <= 0.f)
	{
		return FIntPoint(Private::RoundEven(Literal.X), Private::RoundEven(Literal.Y));
	}

	// Match on. Flag when the camera aspect differs from the chosen size's own aspect,
	// so the preview can warn the output won't be that size's nominal shape (broadened
	// from Custom-only to every tier at PM request).
	if (bOutAspectAdjusted && Literal.Y > 0)
	{
		const float LiteralAspect = static_cast<float>(Literal.X) / static_cast<float>(Literal.Y);
		*bOutAspectAdjusted = !FMath::IsNearlyEqual(LiteralAspect, CameraAspect, 0.01f);
	}

	// Keep the literal's long edge as the magnitude, derive the short edge
	// from the camera aspect.
	const int32 LongEdge = FMath::Max(Literal.X, Literal.Y);
	FIntPoint Res;
	if (CameraAspect >= 1.f) // landscape: width is the long edge
	{
		Res.X = LongEdge;
		Res.Y = FMath::RoundToInt(LongEdge / CameraAspect);
	}
	else // portrait: height is the long edge
	{
		Res.Y = LongEdge;
		Res.X = FMath::RoundToInt(LongEdge * CameraAspect);
	}
	return FIntPoint(Private::RoundEven(Res.X), Private::RoundEven(Res.Y));
}

FIntPoint GetConfigResolution(UMovieGraphConfig* WorkingConfig)
{
	if (UMovieGraphGlobalOutputSettingNode* Node = Private::FindGlobalOutputSettingNode(WorkingConfig))
	{
		return Node->OutputResolution.Resolution;
	}
	return FIntPoint::ZeroValue;
}

bool ConformOutputResolution(UMovieGraphConfig* WorkingConfig, FIntPoint Resolution, FString& OutError)
{
	UMovieGraphGlobalOutputSettingNode* Node = Private::FindGlobalOutputSettingNode(WorkingConfig);
	if (!Node)
	{
		OutError = TEXT("The configured MRG preset has no Global Output Setting node on the Globals branch. "
			"Add one (right-click the Globals branch in the graph editor) and try again.");
		return false;
	}
	if (Resolution.X <= 0 || Resolution.Y <= 0)
	{
		OutError = TEXT("Computed output resolution was non-positive.");
		return false;
	}

	Node->bOverride_OutputResolution = true;
	Node->OutputResolution = FMovieGraphNamedResolution(
		FMovieGraphNamedResolution::CustomEntryName,
		Resolution,
		TEXT("Unreal Canvas: conformed to render camera aspect"));
	return true;
}

bool ConformRenderResolution(UMovieGraphConfig* WorkingConfig, const TSharedPtr<FJsonObject>& Params, float CameraAspect, FIntPoint& OutConformed, FString& OutError)
{
	FUnrealCanvasResolutionRequest ResReq;
	ParseResolutionRequest(Params, ResReq);
	const FIntPoint ConfigRes = GetConfigResolution(WorkingConfig);
	OutConformed = ResolveConformedResolution(ResReq, CameraAspect, ConfigRes);
	return ConformOutputResolution(WorkingConfig, OutConformed, OutError);
}

FLevelEditorViewportClient* FindActivePerspectiveViewportClient()
{
	// Prefer the editor's current viewport when it's a perspective view (what the user is
	// looking through); otherwise the first perspective level viewport. One policy for "the
	// viewport the render reads from" so the conform aspect and the Piloted-camera spawn agree.
	if (FLevelEditorViewportClient* Current = GCurrentLevelEditingViewportClient; Current && Current->IsPerspective())
	{
		return Current;
	}
	if (GEditor)
	{
		for (FLevelEditorViewportClient* Candidate : GEditor->GetLevelViewportClients())
		{
			if (Candidate && Candidate->IsPerspective())
			{
				return Candidate;
			}
		}
	}
	return nullptr;
}

float ReadActiveViewportCameraAspect()
{
	FLevelEditorViewportClient* VC = FindActivePerspectiveViewportClient();
	if (!VC)
	{
		return 0.f;
	}

	// Piloted camera: use the same component QuickRender duplicates for the view.
	if (const float Aspect = Private::AspectFromCameraComponent(VC->GetCameraComponentForView()); Aspect > 0.f)
	{
		return Aspect;
	}

	// Free perspective (no constrained camera): match the viewport, which is what
	// QuickRender bakes into the spawned ACameraActor (MovieGraphQuickRender.cpp:1358).
	return VC->AspectRatio > 0.f ? VC->AspectRatio : 0.f;
}

FJsonDomBuilder::FObject BuildResolutionSchemaProp()
{
	FJsonDomBuilder::FObject MatchProp;
	MatchProp.Set(TEXT("type"), TEXT("boolean"));
	MatchProp.Set(TEXT("description"), TEXT("When true (default), the output aspect follows the render camera (no bars) and 'size' supplies only the magnitude. When false, 'size' is used literally and an off-aspect camera is letter/pillarboxed."));

	FJsonDomBuilder::FObject SizeProp;
	SizeProp.Set(TEXT("type"), TEXT("string"));
	{
		FJsonDomBuilder::FArray Enum;
		Enum.Add(TEXT("preset"));
		Enum.Add(TEXT("1080p"));
		Enum.Add(TEXT("1440p"));
		Enum.Add(TEXT("2160p"));
		Enum.Add(TEXT("custom"));
		SizeProp.Set(TEXT("enum"), Enum);
	}
	SizeProp.Set(TEXT("description"), TEXT("Output size: 'preset' (the MRG config's resolution), a 16:9 tier ('1080p'/'1440p'/'2160p'), or 'custom' (width/height). Under matchAspect the size's long edge is the magnitude."));

	FJsonDomBuilder::FObject WProp;
	WProp.Set(TEXT("type"), TEXT("integer"));
	WProp.Set(TEXT("description"), TEXT("Custom only: output width in pixels."));
	FJsonDomBuilder::FObject HProp;
	HProp.Set(TEXT("type"), TEXT("integer"));
	HProp.Set(TEXT("description"), TEXT("Custom only: output height in pixels."));

	FJsonDomBuilder::FObject Props;
	Props.Set(TEXT("matchAspect"), MatchProp);
	Props.Set(TEXT("size"), SizeProp);
	Props.Set(TEXT("width"), WProp);
	Props.Set(TEXT("height"), HProp);

	FJsonDomBuilder::FObject Prop;
	Prop.Set(TEXT("type"), TEXT("object"));
	Prop.Set(TEXT("description"), TEXT("Optional output-resolution control. If omitted, the output aspect is matched to the render camera at the preset's resolution."));
	Prop.Set(TEXT("properties"), Props);
	return Prop;
}


// ---------------------------------------------------------------------------
// Camera source
// ---------------------------------------------------------------------------

bool ParseCameraSource(const TSharedPtr<FJsonObject>& Params, FUnrealCanvasCameraSource& Out)
{
	if (!Params.IsValid())
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* SourceObj = nullptr;
	if (!Params->TryGetObjectField(TEXT("CameraSource"), SourceObj) || !SourceObj)
	{
		return false;
	}

	FString ModeStr;
	(*SourceObj)->TryGetStringField(TEXT("mode"), ModeStr);
	(*SourceObj)->TryGetStringField(TEXT("actorId"), Out.ActorId);
	(*SourceObj)->TryGetStringField(TEXT("actorName"), Out.ActorName);

	// Map the mode string to one closed value. An unknown/empty mode stays Unspecified,
	// which each render path interprets as its own default (viewport for the still node,
	// sequence cuts for the sequence node) — matching the prior all-bools-false behaviour.
	// Whether Actor mode actually pilots a placed camera is gated by UsesSpecificActor()
	// (needs an identifier), so "actor" with no id/name degrades to the node default.
	if      (ModeStr.Equals(TEXT("actor"),    ESearchCase::IgnoreCase)) { Out.Mode = EUnrealCanvasCameraSourceMode::Actor; }
	else if (ModeStr.Equals(TEXT("sequence"), ESearchCase::IgnoreCase)) { Out.Mode = EUnrealCanvasCameraSourceMode::SequenceCuts; }
	else if (ModeStr.Equals(TEXT("viewport"), ESearchCase::IgnoreCase)) { Out.Mode = EUnrealCanvasCameraSourceMode::Viewport; }
	else                                                                { Out.Mode = EUnrealCanvasCameraSourceMode::Unspecified; }

	return true;
}

AActor* ResolveCameraActor(const FUnrealCanvasCameraSource& Source)
{
	if (!Source.UsesSpecificActor())
	{
		return nullptr;
	}

	// Only an actor that actually has a camera component qualifies — the source asked for
	// a *camera*, and a non-camera actor would be bound/piloted with a 0 aspect and a
	// meaningless vantage. A non-camera id therefore "fails to resolve", and the caller's
	// not-found error fires rather than silently rendering through it.
	auto AsCamera = [](AActor* Actor) -> AActor*
	{
		return (Actor && Actor->FindComponentByClass<UCameraComponent>()) ? Actor : nullptr;
	};

	// Preferred: object path (unique, stable). Mirrors the actorId convention the
	// stencil/pick tools use (FindObject by path name).
	if (!Source.ActorId.IsEmpty())
	{
		if (AActor* Found = AsCamera(FindObject<AActor>(nullptr, *Source.ActorId)))
		{
			return Found;
		}
	}

	// Fallback: display label (may be ambiguous; first camera match wins).
	if (!Source.ActorName.IsEmpty())
	{
		if (UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr)
		{
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (It->GetActorLabel() == Source.ActorName && It->FindComponentByClass<UCameraComponent>())
				{
					return *It;
				}
			}
		}
	}

	return nullptr;
}

float ReadCameraActorAspect(const AActor* CameraActor)
{
	if (!CameraActor)
	{
		return 0.f;
	}
	return Private::AspectFromCameraComponent(CameraActor->FindComponentByClass<UCameraComponent>());
}

bool ReadCameraActorView(const AActor* CameraActor, FVector& OutLocation, FRotator& OutRotation, float& OutFovH)
{
	if (!CameraActor)
	{
		return false;
	}
	if (UCameraComponent* CamComp = CameraActor->FindComponentByClass<UCameraComponent>())
	{
		// GetCameraView resolves the effective view (cine focal length + filmback,
		// or plain FieldOfView) into a horizontal FOV, matching how the Camera pin's
		// intrinsics are derived downstream.
		FMinimalViewInfo ViewInfo;
		CamComp->GetCameraView(0.f, ViewInfo);
		OutLocation = ViewInfo.Location;
		OutRotation = ViewInfo.Rotation;
		OutFovH     = ViewInfo.FOV;
		return true;
	}
	return false;
}

float ResolveRenderCameraAspect(const TSharedPtr<FJsonObject>& Params, bool* bOutFromCamera)
{
	if (bOutFromCamera)
	{
		*bOutFromCamera = false;
	}
	FUnrealCanvasCameraSource CamSource;
	ParseCameraSource(Params, CamSource);
	if (AActor* CameraActor = ResolveCameraActor(CamSource))
	{
		if (bOutFromCamera)
		{
			*bOutFromCamera = true;
		}
		return ReadCameraActorAspect(CameraActor);
	}
	// The sequence's own Camera Cuts have no single aspect to match — report
	// indeterminate so the size is used literally (matching the sequence render),
	// rather than guessing from the editor viewport.
	if (CamSource.UsesSequenceCuts())
	{
		return 0.f;
	}
	// Viewport / piloted camera (still node), or a specific camera that didn't
	// resolve — fall back to the viewport-based number.
	return ReadActiveViewportCameraAspect();
}

// If CameraActor is a SPAWNABLE camera (⚡) already bound in Sequence, return that binding's
// GUID; otherwise an invalid FGuid. A spawnable is the sequence's own preview-spawn — it has
// no persistent placed actor, so a fresh possessable to its editor GUID won't resolve in PIE
// (the cut renders from origin). Reusing the existing spawnable binding lets PIE spawn it
// exactly as the sequence's authored cuts do. Mirrors FUnrealCanvasGetCameraActorsTool's detection;
// resolution uses the open Sequencer context (where the spawnable's preview actor lives), so
// this only matches when SourceSequence is the open sequence — exactly the case a ⚡ camera was
// picked from. GUIDs survive DuplicateObject, so the returned GUID is valid in the duplicate.
static FGuid FindSpawnableCameraBinding(const ULevelSequence* Sequence, const AActor* CameraActor)
{
	UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (!MovieScene || !CameraActor)
	{
		return FGuid();
	}

	auto IsGuidSpawnable = [Sequence, MovieScene](const FGuid& Guid) -> bool
	{
		if (MovieScene->FindSpawnable(Guid))
		{
			return true;
		}
		if (const FMovieSceneBindingReferences* Refs = Sequence->GetBindingReferences())
		{
			for (const FMovieSceneBindingReference& Ref : Refs->GetReferences(Guid))
			{
				if (Ref.CustomBinding
					&& (Ref.CustomBinding->IsA<UMovieSceneSpawnableBindingBase>()
						|| Ref.CustomBinding->IsA<UMovieSceneReplaceableBindingBase>()))
				{
					return true;
				}
			}
		}
		return false;
	};
	auto BindsCameraActor = [CameraActor](const FGuid& Guid) -> bool
	{
		const TArray<UObject*> Bound = ULevelSequenceEditorBlueprintLibrary::GetBoundObjects(
			FMovieSceneObjectBindingID(UE::MovieScene::FRelativeObjectBindingID(Guid)));
		for (UObject* Obj : Bound)
		{
			if (const UCameraComponent* Cam = MovieSceneHelpers::CameraComponentFromRuntimeObject(Obj))
			{
				if (Cam->GetOwner() == CameraActor)
				{
					return true;
				}
			}
		}
		return false;
	};

	// New-system spawnables are possessables carrying a spawnable custom binding, so the
	// possessable loop (gated by IsGuidSpawnable) covers them; the legacy array covers old assets.
	for (int32 i = 0; i < MovieScene->GetPossessableCount(); ++i)
	{
		const FGuid Guid = MovieScene->GetPossessable(i).GetGuid();
		if (IsGuidSpawnable(Guid) && BindsCameraActor(Guid))
		{
			return Guid;
		}
	}
	for (int32 i = 0; i < MovieScene->GetSpawnableCount(); ++i)
	{
		const FGuid Guid = MovieScene->GetSpawnable(i).GetGuid();
		if (BindsCameraActor(Guid))
		{
			return Guid;
		}
	}
	return FGuid();
}

ULevelSequence* BuildCameraOverrideSequence(const ULevelSequence* SourceSequence, AActor* CameraActor)
{
	if (!SourceSequence || !CameraActor)
	{
		return nullptr;
	}

	// Resolve a spawnable camera's existing binding on the source (open) sequence BEFORE
	// duplicating; GUIDs are preserved by DuplicateObject so the result is valid in the copy.
	const FGuid SpawnableBinding = FindSpawnableCameraBinding(SourceSequence, CameraActor);

	// Duplicate into the transient package — we never touch the source asset.
	ULevelSequence* Dup = DuplicateObject<ULevelSequence>(SourceSequence, GetTransientPackage());
	UMovieScene* MovieScene = Dup ? Dup->GetMovieScene() : nullptr;
	if (!MovieScene)
	{
		return nullptr;
	}

	// Override the whole timeline with one camera: drop the authored Camera Cuts and add a
	// single full-range cut bound to the chosen camera. Removing only the cut track leaves the
	// camera's own binding + tracks intact, so a reused spawnable still spawns and animates.
	// Preserve the playback range so the frame count (rendered duration) is unchanged.
	const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
	MovieScene->RemoveCameraCutTrack();
	UMovieSceneCameraCutTrack* CutTrack = Cast<UMovieSceneCameraCutTrack>(
		MovieScene->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass()));
	if (!CutTrack)
	{
		return nullptr;
	}

	FGuid CameraBinding = SpawnableBinding;
	if (!CameraBinding.IsValid())
	{
		// Placed camera (scene, or a sequence possessable): bind it as a possessable by its
		// stable actor GUID, which survives editor→PIE and keeps real parenting/transform —
		// no transform-baking needed.
		CameraBinding = MovieScene->AddPossessable(CameraActor->GetActorLabel(), CameraActor->GetClass());
		if (!CameraBinding.IsValid())
		{
			return nullptr;
		}
		Dup->BindPossessableObject(CameraBinding, *CameraActor, CameraActor->GetWorld());
	}

	UMovieSceneCameraCutSection* Section =
		CutTrack->AddNewCameraCut(UE::MovieScene::FRelativeObjectBindingID(CameraBinding), PlaybackRange.GetLowerBoundValue());
	if (Section)
	{
		Section->SetRange(PlaybackRange);
	}

	return Dup;
}

ULevelSequence* BuildViewportCameraOverrideSequence(const ULevelSequence* SourceSequence)
{
	if (!SourceSequence)
	{
		return nullptr;
	}

	FLevelEditorViewportClient* VC = FindActivePerspectiveViewportClient();
	if (!VC)
	{
		return nullptr;
	}

	// Piloting a placed camera actor: possess it directly — stable GUID across editor→PIE,
	// all cine properties preserved. Exactly the placed-camera path, sourced from the lock.
	const FLevelViewportActorLock& Lock = VC->IsLockedToCinematic() ? VC->GetCinematicActorLock() : VC->GetActorLock();
	if (ACameraActor* PilotedCamera = Cast<ACameraActor>(Lock.GetLockedActor()))
	{
		return BuildCameraOverrideSequence(SourceSequence, PilotedCamera);
	}

	// Free perspective (or piloting a non-camera actor): bake the viewport's view into a
	// SPAWNABLE camera the sequence owns. A possessable can't be used — there is no placed
	// actor with a stable GUID to bind, and a transient spawn's GUID does NOT survive
	// editor→PIE duplication (the cut resolves to nothing → render from the origin). The
	// spawnable embeds a template copy and Sequencer instantiates it in the PIE world at
	// playback. Mirrors QuickRender's "Use Viewport Camera in Sequence".
	ULevelSequence* Dup = DuplicateObject<ULevelSequence>(SourceSequence, GetTransientPackage());
	UMovieScene* MovieScene = Dup ? Dup->GetMovieScene() : nullptr;
	if (!MovieScene)
	{
		return nullptr;
	}

	const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
	MovieScene->RemoveCameraCutTrack();
	UMovieSceneCameraCutTrack* CutTrack = Cast<UMovieSceneCameraCutTrack>(
		MovieScene->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass()));
	if (!CutTrack)
	{
		return nullptr;
	}

	// Build a throwaway template camera matching the viewport, create a spawnable binding from
	// it (which copies it into the sequence), then destroy the editor-world instance — the
	// spawnable owns its own template copy, so nothing needs to outlive this function.
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transient;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACameraActor* Template = World->SpawnActor<ACameraActor>(SpawnParams);
	if (!Template)
	{
		return nullptr;
	}
	Template->SetActorLabel(TEXT("UnrealCanvasViewportCamera"));
	Template->SetActorLocation(VC->GetViewLocation());
	Template->SetActorRotation(VC->GetViewRotation());
	if (UCameraComponent* Comp = Template->GetCameraComponent())
	{
		// ViewFOV is the viewport's horizontal FOV; the output resolution is conformed to the
		// viewport aspect (ReadActiveViewportCameraAspect) so the framing matches.
		Comp->SetFieldOfView(VC->ViewFOV);
	}

	UE::Sequencer::FCreateBindingParams BindingParams;
	BindingParams.bSpawnable = true;
	BindingParams.BindingNameOverride = Template->GetActorLabel();
	const FGuid CameraBinding = FSequencerUtilities::CreateOrReplaceBinding(nullptr, Dup, Template, BindingParams);

	// The spawnable has copied the template; the editor-world instance is no longer needed.
	// An unparented template's transform transfers on spawn — no transform track required
	// (MovieGraphQuickRender.cpp AddCameraTransformTrack is only for parented hierarchies).
	Template->Destroy();

	if (!CameraBinding.IsValid())
	{
		return nullptr;
	}

	UMovieSceneCameraCutSection* Section =
		CutTrack->AddNewCameraCut(UE::MovieScene::FRelativeObjectBindingID(CameraBinding), PlaybackRange.GetLowerBoundValue());
	if (Section)
	{
		Section->SetRange(PlaybackRange);
	}

	return Dup;
}

bool ParseCameraPose(const FString& CameraJson, FVector& OutLocation, FRotator& OutRotation, float& OutFovH)
{
	if (CameraJson.IsEmpty())
	{
		return false;
	}
	TSharedPtr<FJsonObject> CameraObj;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(CameraJson);
	if (!FJsonSerializer::Deserialize(Reader, CameraObj) || !CameraObj.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonObject>* TransformObj = nullptr;
	if (CameraObj->TryGetObjectField(TEXT("transform"), TransformObj) && TransformObj)
	{
		const TSharedPtr<FJsonObject>* LocationObj = nullptr;
		if ((*TransformObj)->TryGetObjectField(TEXT("location"), LocationObj) && LocationObj)
		{
			double X = OutLocation.X, Y = OutLocation.Y, Z = OutLocation.Z;
			(*LocationObj)->TryGetNumberField(TEXT("x"), X);
			(*LocationObj)->TryGetNumberField(TEXT("y"), Y);
			(*LocationObj)->TryGetNumberField(TEXT("z"), Z);
			OutLocation = FVector(X, Y, Z);
		}
		const TSharedPtr<FJsonObject>* RotationObj = nullptr;
		if ((*TransformObj)->TryGetObjectField(TEXT("rotation"), RotationObj) && RotationObj)
		{
			double Pitch = OutRotation.Pitch, Yaw = OutRotation.Yaw, Roll = OutRotation.Roll;
			(*RotationObj)->TryGetNumberField(TEXT("pitch"), Pitch);
			(*RotationObj)->TryGetNumberField(TEXT("yaw"),   Yaw);
			(*RotationObj)->TryGetNumberField(TEXT("roll"),  Roll);
			OutRotation = FRotator(Pitch, Yaw, Roll);
		}
	}

	const TSharedPtr<FJsonObject>* IntrinsicsObj = nullptr;
	if (CameraObj->TryGetObjectField(TEXT("intrinsics"), IntrinsicsObj) && IntrinsicsObj)
	{
		double FovH = OutFovH;
		if ((*IntrinsicsObj)->TryGetNumberField(TEXT("fov_h"), FovH) && FovH > 0.0)
		{
			OutFovH = static_cast<float>(FovH);
		}
	}
	return true;
}

// Author a 3D transform track on `Guid` keyed A (t=0) → B (t=end), all 9 channels
// linear (loc 0-2, rot 3-5 = Roll/Pitch/Yaw, scale 6-8). Absolute blend. Shared by
// moved actors (A→B), the re-spawned removed actor (A→A static, for reliable
// placement), and the camera (saved pose → current viewport pose). Rotation is keyed
// as euler, but each B angle is unwound relative to A (B' = A + UnwindDegrees(B-A)) so
// the interpolation always takes the SHORT way — no 340°-spin artifact when a delta
// crosses the ±180 wrap (e.g. the user swings the viewport camera). NOTE: the keys are
// the actor's RELATIVE transform applied as an Absolute section — correct for
// unparented actors (relative == world). An attached actor whose parent is NOT itself
// driven here can render at the wrong place; this feature targets unparented props.
FString SaveSequenceForInspection(ULevelSequence* Sequence)
{
	if (!Sequence)
	{
		return FString();
	}
	const FString AssetName = FString::Printf(
		TEXT("UnrealCanvasRepositionSeq_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
	const FString PackageName = FString::Printf(
		TEXT("%s/RepositionSequence/%s"), UE::UnrealCanvas::ExternalNames::GeneratedContentRoot, *AssetName);
	UPackage* Package = CreatePackage(*PackageName);
	if (!Package)
	{
		return FString();
	}
	Package->FullyLoad();
	ULevelSequence* AssetSeq = DuplicateObject<ULevelSequence>(Sequence, Package, FName(*AssetName));
	if (!AssetSeq)
	{
		return FString();
	}
	// The source sequence is created RF_Transient (it's built only to feed the render);
	// DuplicateObject copies that flag, and SavePackage SKIPS transient objects — which
	// is why the first cut serialized to an "Empty Package". Clear RF_Transient on the
	// asset AND every subobject (its MovieScene, sections, spawnable templates) so the
	// package actually has savable content.
	AssetSeq->ClearFlags(RF_Transient);
	ForEachObjectWithOuter(AssetSeq, [](UObject* Obj) { Obj->ClearFlags(RF_Transient); }, EGetObjectsFlags::IncludeNestedObjects);
	AssetSeq->SetFlags(RF_Public | RF_Standalone);
	FAssetRegistryModule::AssetCreated(AssetSeq);
	Package->MarkPackageDirty();

	const FString FileName = FPackageName::LongPackageNameToFilename(
		PackageName, FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	const bool bSaved = UPackage::SavePackage(Package, AssetSeq, *FileName, SaveArgs);

	const FString ObjectPath = FString::Printf(TEXT("%s.%s"), *PackageName, *AssetName);
	UE_LOGF(LogUnrealCanvasRender, Log,
		"[UnrealCanvasRender] Saved reposition sequence asset %ls (saved=%d) for inspection.",
		*ObjectPath, bSaved ? 1 : 0);
	return bSaved ? ObjectPath : FString();
}

FJsonDomBuilder::FObject BuildCameraSourceSchemaProp()
{
	FJsonDomBuilder::FObject ModeProp;
	ModeProp.Set(TEXT("type"), TEXT("string"));
	{
		FJsonDomBuilder::FArray Enum;
		Enum.Add(TEXT("viewport"));
		Enum.Add(TEXT("sequence"));
		Enum.Add(TEXT("actor"));
		ModeProp.Set(TEXT("enum"), Enum);
	}
	ModeProp.Set(TEXT("description"), TEXT("Where the render's camera comes from. "
		"'viewport': the editor viewport's current/piloted camera (the still render's default; on a "
		"sequence render this overrides the Camera Cuts with a camera matching the viewport). "
		"'sequence': the Level Sequence's own authored Camera Cuts (sequence render only; its default). "
		"'actor': a specific placed camera given by actorId/actorName."));

	FJsonDomBuilder::FObject IdProp;
	IdProp.Set(TEXT("type"), TEXT("string"));
	IdProp.Set(TEXT("description"), TEXT("actor mode: object path of the camera actor (preferred, unique). From GetActorsByType's actorId."));

	FJsonDomBuilder::FObject NameProp;
	NameProp.Set(TEXT("type"), TEXT("string"));
	NameProp.Set(TEXT("description"), TEXT("actor mode: display label fallback, used only when actorId fails to resolve."));

	FJsonDomBuilder::FObject Props;
	Props.Set(TEXT("mode"), ModeProp);
	Props.Set(TEXT("actorId"), IdProp);
	Props.Set(TEXT("actorName"), NameProp);

	FJsonDomBuilder::FObject Prop;
	Prop.Set(TEXT("type"), TEXT("object"));
	Prop.Set(TEXT("description"), TEXT("Optional camera source. If omitted, the node's default is used "
		"(the active editor viewport for still renders, the sequence's own Camera Cuts for sequence renders)."));
	Prop.Set(TEXT("properties"), Props);
	return Prop;
}

// ---------------------------------------------------------------------------
// Viewport look
// ---------------------------------------------------------------------------

namespace
{
	// Name of the Buffer Visualization mode the level viewport is in, or unset when
	// it is in any other view mode. Same lookup MRG's Apply Viewport Look node
	// performs at render time; it is null while the Unreal Canvas panel holds focus, so
	// fall back to the perspective-viewport policy the rest of the render path uses.
	TOptional<FString> ActiveBufferVisualizationMode()
	{
		const FLevelEditorViewportClient* Client = UMovieGraphApplyViewportLookNode::GetViewportClient();
		if (!Client)
		{
			Client = FindActivePerspectiveViewportClient();
		}
		if (!Client || Client->GetViewMode() != VMI_VisualizeBuffer)
		{
			return {};
		}
		return Client->CurrentBufferVisualizationMode.IsNone()
			? FString(TEXT("Overview"))
			: Client->CurrentBufferVisualizationMode.ToString();
	}

	// One autogen collection + modifier pair on Globals, mirroring Quick Render's
	// AddNewCollectionWithVisibilityModifier: the collection selects the actors the
	// caller adds to the returned query, the modifier forces their render visibility
	// to !bHide. Always fresh nodes (one pair per operation). nullptr on failure.
	UMovieGraphConditionGroupQuery_Actor* AddVisibilityCollection(
		UMovieGraphConfig* Config, UMovieGraphNode* OutputNode, const FString& Operation, bool bHide)
	{
		UMovieGraphCollectionNode* CollectionNode = Cast<UMovieGraphCollectionNode>(
			Config->InsertBefore(OutputNode, UMovieGraphCollectionNode::StaticClass(), UMovieGraphNode::GlobalsPinName));
		if (!CollectionNode || !CollectionNode->Collection)
		{
			return nullptr;
		}
		const FString CollectionName = TEXT("__UNREALCANVAS_COLLECTION_") + Operation;
		CollectionNode->Collection->SetCollectionName(CollectionName);
		UMovieGraphConditionGroup* Group = CollectionNode->Collection->AddConditionGroup();
		UMovieGraphConditionGroupQuery_Actor* Query = Group
			? Cast<UMovieGraphConditionGroupQuery_Actor>(Group->AddQuery(UMovieGraphConditionGroupQuery_Actor::StaticClass()))
			: nullptr;
		if (!Query)
		{
			return nullptr;
		}

		UMovieGraphModifierNode* ModifierNode = Cast<UMovieGraphModifierNode>(
			Config->InsertBefore(OutputNode, UMovieGraphModifierNode::StaticClass(), UMovieGraphNode::GlobalsPinName));
		if (!ModifierNode)
		{
			return nullptr;
		}
		ModifierNode->ModifierName = TEXT("__UNREALCANVAS_MODIFIER_") + Operation;
		ModifierNode->AddCollection(FName(*CollectionName));
		// A fresh modifier node already owns a render-property modifier: fetch it, never add a second.
		UMovieGraphRenderPropertyModifier* RenderProps = Cast<UMovieGraphRenderPropertyModifier>(
			ModifierNode->GetModifier(UMovieGraphRenderPropertyModifier::StaticClass()));
		if (!RenderProps)
		{
			return nullptr;
		}
		RenderProps->bOverride_bIsHidden = true;
		RenderProps->bIsHidden = bHide;
		return Query;
	}

	FJsonDomBuilder::FObject MakeProp(const TCHAR* Type, const TCHAR* Description)
	{
		FJsonDomBuilder::FObject Prop;
		Prop.Set(TEXT("type"), Type);
		Prop.Set(TEXT("description"), Description);
		return Prop;
	}
}

UMovieGraphNode* FindOrInsertGlobalsNode(UMovieGraphConfig* Config, TSubclassOf<UMovieGraphNode> InNodeClass)
{
	if (!Config || !InNodeClass)
	{
		return nullptr;
	}
	if (UMovieGraphNode* Existing = Config->GetNodeForBranch(InNodeClass, UMovieGraphNode::GlobalsPinName))
	{
		return Existing;
	}
	UMovieGraphNode* OutputNode = Config->GetOutputNode();
	if (!OutputNode || !OutputNode->GetInputPin(UMovieGraphNode::GlobalsPinName))
	{
		return nullptr;
	}
	return Config->InsertBefore(OutputNode, InNodeClass, UMovieGraphNode::GlobalsPinName);
}

bool ResolveViewportLook(const TSharedPtr<FJsonObject>& Params, FUnrealCanvasViewportLook& Out, FString& OutError)
{
	const TSharedPtr<FJsonObject>* LookObj = nullptr;
	if (Params.IsValid() && Params->TryGetObjectField(TEXT("ViewportLookFlags"), LookObj) && LookObj && LookObj->IsValid())
	{
		// TryGetBoolField leaves the out-param untouched when the key is absent or cannot be read as a bool.
		(*LookObj)->TryGetBoolField(TEXT("visibility"), Out.bVisibility);
		(*LookObj)->TryGetBoolField(TEXT("showFlags"), Out.bShowFlags);
		(*LookObj)->TryGetBoolField(TEXT("viewMode"), Out.bViewMode);
	}

	if (Out.bViewMode)
	{
		if (const TOptional<FString> BufferVizMode = ActiveBufferVisualizationMode())
		{
			OutError = FString::Printf(
				TEXT("The viewport is in Buffer Visualization mode ('%s'), which Movie Render Graph cannot apply as a "
				"view mode: the render's data passes (depth, normal, ...) would never be produced. Switch the viewport "
				"to Lit, Unlit, Lighting Only, or another view mode, or turn off the node's View Mode flag."),
				**BufferVizMode);
			return false;
		}
	}
	return true;
}

int32 ToQuickRenderViewportLookFlags(const FUnrealCanvasViewportLook& Look)
{
	EMovieGraphQuickRenderViewportLookFlags Flags = EMovieGraphQuickRenderViewportLookFlags::None;
	if (Look.bVisibility)
	{
		Flags |= EMovieGraphQuickRenderViewportLookFlags::Visibility;
	}
	if (Look.bShowFlags)
	{
		Flags |= EMovieGraphQuickRenderViewportLookFlags::ShowFlags;
	}
	if (Look.bViewMode)
	{
		Flags |= EMovieGraphQuickRenderViewportLookFlags::ViewMode;
	}
	return static_cast<int32>(Flags);
}

bool ApplyViewportLookToConfig(UMovieGraphConfig* Config, const FUnrealCanvasViewportLook& Look, FString& OutError)
{
	if (!Look.Any())
	{
		return true;
	}

	// Render-time half: the same node Quick Render injects, with the same flag mapping.
	UMovieGraphApplyViewportLookNode* LookNode = Cast<UMovieGraphApplyViewportLookNode>(
		FindOrInsertGlobalsNode(Config, UMovieGraphApplyViewportLookNode::StaticClass()));
	if (!LookNode)
	{
		OutError = TEXT("Could not add an Apply Viewport Look node to the MRG config's Globals branch.");
		return false;
	}
	if (Look.bShowFlags)
	{
		LookNode->bOverride_bShowFlags = true;
		LookNode->bShowFlags = true;
	}
	if (Look.bViewMode)
	{
		LookNode->bOverride_bViewMode = true;
		LookNode->bViewMode = true;
	}
	if (Look.bVisibility)
	{
		LookNode->bOverride_bVisibility = true;
		LookNode->bVisibility = true;
	}

	if (!Look.bVisibility)
	{
		return true;
	}

	// Submit-time half: partition the editor world by IsHiddenEd into two collections.
	// Visible actors are forced shown (so hidden-in-game actors the user can see still
	// render), hidden ones forced hidden. Mirrors Quick Render, including its skip of
	// exact ABrush actors (the builder brush's viewport visibility isn't queryable and
	// it is hidden in game by default).
	UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	UMovieGraphNode* OutputNode = Config->GetOutputNode();
	if (!EditorWorld || !OutputNode)
	{
		OutError = TEXT("No editor world to read actor visibility from.");
		return false;
	}
	UMovieGraphConditionGroupQuery_Actor* VisibleQuery =
		AddVisibilityCollection(Config, OutputNode, TEXT("VISIBLE_ACTORS"), /*bHide=*/false);
	UMovieGraphConditionGroupQuery_Actor* HiddenQuery =
		AddVisibilityCollection(Config, OutputNode, TEXT("HIDDEN_ACTORS"), /*bHide=*/true);
	if (!VisibleQuery || !HiddenQuery)
	{
		OutError = TEXT("Could not add the visibility collection/modifier nodes to the MRG config.");
		return false;
	}
	for (FActorIterator It(EditorWorld); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor || Actor->GetClass() == ABrush::StaticClass())
		{
			continue;
		}
		UMovieGraphConditionGroupQuery_Actor* Target = Actor->IsHiddenEd() ? HiddenQuery : VisibleQuery;
		Target->ActorsAndComponentsToMatch.AddDefaulted_GetRef().ActorToMatch = Actor;
	}

	UE_LOGF(LogUnrealCanvasRender, Log,
		"[UnrealCanvasRender] Viewport look: matching editor visibility (%d visible, %d hidden actors).",
		VisibleQuery->ActorsAndComponentsToMatch.Num(), HiddenQuery->ActorsAndComponentsToMatch.Num());
	return true;
}

FJsonDomBuilder::FObject BuildViewportLookSchemaProp()
{
	FJsonDomBuilder::FObject Props;
	Props.Set(TEXT("visibility"), MakeProp(TEXT("boolean"), TEXT("Match the editor's per-actor visibility: actors hidden "
		"in the editor (eye icon / H key) stay hidden in the render, and actors shown in the editor render even if "
		"hidden-in-game.")));
	Props.Set(TEXT("showFlags"), MakeProp(TEXT("boolean"), TEXT("Apply the active viewport's Show-menu flags (fog, "
		"landscape, particles, grid, ...) to the render.")));
	Props.Set(TEXT("viewMode"), MakeProp(TEXT("boolean"), TEXT("Apply the active viewport's view mode (Lit, Unlit, "
		"Lighting Only, Detail Lighting, Wireframe, ...). Rejected while the viewport is in a Buffer Visualization "
		"mode -- MRG produces those as data passes, not view modes.")));

	FJsonDomBuilder::FObject Prop = MakeProp(TEXT("object"), TEXT("Optional. Aspects of the editor viewport's look to "
		"apply to the render, mirroring MRG Quick Render's 'Apply Viewport Look'. Omit (or leave every flag false) to "
		"render the graph exactly as authored."));
	Prop.Set(TEXT("properties"), Props);
	return Prop;
}

// ---------------------------------------------------------------------------
// Sequencer focus
// ---------------------------------------------------------------------------

bool GetFocusedSubSection(UMovieSceneSubSection*& OutSubSection, FString& OutError)
{
	// The hierarchy is root-to-focused, so the last entry is the focused instance. The engine adds
	// whatever FindSubSection returns for each level, null included.
	const TArray<UMovieSceneSubSection*> FocusChain = ULevelSequenceEditorBlueprintLibrary::GetSubSequenceHierarchy();
	OutSubSection = FocusChain.Num() > 0 ? FocusChain.Last() : nullptr;
	if (FocusChain.Num() > 0 && !OutSubSection)
	{
		OutError = TEXT("Sequencer is focused into a shot or subsequence it cannot resolve, so the shot to render is "
			"unknown. Navigate back to the root sequence and into the shot again, or pass an explicit SequencePath.");
		return false;
	}
	return true;
}

bool ShotIsInsideSubSection(const UMoviePipelineExecutorShot* Shot, const UMovieSceneSubSection* InSubSection)
{
	// A root-level hierarchy node has a null Section, which a null InSubSection
	// would "match" -- every shot would count as inside a nonexistent focus.
	if (!InSubSection)
	{
		return false;
	}
	TSharedPtr<::MoviePipeline::FCameraCutSubSectionHierarchyNode> Node =
		Shot ? Shot->ShotInfo.SubSectionHierarchy : nullptr;
	while (Node)
	{
		if (Node->Section.Get() == InSubSection)
		{
			return true;
		}
		Node = Node->GetParent();
	}
	return false;
}

bool ComputeFocusedRootRange(ULevelSequence* InSequence, const UMovieSceneSubSection* InSubSection, TRange<FFrameNumber>& OutRootRange)
{
	UMoviePipelineQueue* ScratchQueue = NewObject<UMoviePipelineQueue>(GetTransientPackage());
	UMoviePipelineExecutorJob* ScratchJob = ScratchQueue->AllocateNewJob(UMoviePipelineExecutorJob::StaticClass());
	bool bShotsChanged = false;
	UMoviePipelineBlueprintLibrary::UpdateJobShotListFromSequence(InSequence, ScratchJob, bShotsChanged);

	bool bFoundAny = false;
	for (const UMoviePipelineExecutorShot* Shot : ScratchJob->ShotInfo)
	{
		if (ShotIsInsideSubSection(Shot, InSubSection))
		{
			OutRootRange = bFoundAny
				? TRange<FFrameNumber>::Hull(OutRootRange, Shot->ShotInfo.TotalOutputRangeRoot)
				: Shot->ShotInfo.TotalOutputRangeRoot;
			bFoundAny = true;
		}
	}
	return bFoundAny;
}

FString FocusedSequenceName(const UMovieSceneSubSection* InSubSection)
{
	const UMovieSceneSequence* Inner = InSubSection ? InSubSection->GetSequence() : nullptr;
	return Inner ? Inner->GetName() : TEXT("(unknown)");
}

FString NoFocusedShotsError(const UMovieSceneSubSection* FocusedSubSection, const FString& RootName)
{
	return FString::Printf(
		TEXT("Sequencer is focused into '%s' but none of '%s's renderable shots fall inside it "
		"(the focused shot may be muted, trimmed out of the parent's playback range, or superseded by a "
		"root-level Camera Cuts track). "
		"Navigate back to the root sequence to render everything, or pass an explicit SequencePath."),
		*FocusedSequenceName(FocusedSubSection), *RootName);
}

FViewportPilotSnapshot CaptureViewportPilot()
{
	FViewportPilotSnapshot Snapshot;
	FLevelEditorViewportClient* VC = GCurrentLevelEditingViewportClient;
	if (!VC)
	{
		return Snapshot;
	}

	// IsLockedToCinematic is the engine's tie-breaker: when both cinematic and
	// regular locks are set, cinematic takes precedence. Reading the matching
	// side and restoring on the same side preserves whichever one Sequencer or
	// the user actually had active.
	const bool bCinematic = VC->IsLockedToCinematic();
	const FLevelViewportActorLock& Lock = bCinematic ? VC->GetCinematicActorLock() : VC->GetActorLock();
	if (Lock.HasValidLockedActor())
	{
		Snapshot.Lock = Lock;
		Snapshot.bWasCinematic = bCinematic;
		Snapshot.bValid = true;
	}
	return Snapshot;
}


void RestoreViewportPilot(const FViewportPilotSnapshot& Snapshot)
{
	if (!Snapshot.bValid || !Snapshot.Lock.HasValidLockedActor())
	{
		// No prior pilot, or the locked item was destroyed mid-render. Sequencer
		// re-spawns its spawnables on the next playback, so this is benign.
		return;
	}

	FLevelEditorViewportClient* VC = GCurrentLevelEditingViewportClient;
	if (!VC && GEditor)
	{
		// Same fallback pattern FUnrealCanvasRenderTool uses when picking a viewport
		// at render kickoff — first perspective level viewport.
		for (FLevelEditorViewportClient* Candidate : GEditor->GetLevelViewportClients())
		{
			if (Candidate && Candidate->IsPerspective())
			{
				VC = Candidate;
				break;
			}
		}
	}
	if (!VC)
	{
		return;
	}

	// Restore via the struct overload so any aspect-ratio axis constraint that
	// was set on the original lock survives the round-trip.
	if (Snapshot.bWasCinematic)
	{
		VC->SetCinematicActorLock(Snapshot.Lock);
	}
	else
	{
		VC->SetActorLock(Snapshot.Lock);
	}
	VC->Invalidate();
}


} // namespace UE::UnrealCanvasBridge::Render
