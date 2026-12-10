// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBridgeTools.h"

#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "Materials/MaterialInterface.h"
#include "Engine/Texture.h"
#include "Misc/MessageDialog.h"
#include "CoreMinimal.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasBridgeMRGMemoryOutputNode.h"
#include "UnrealCanvasRenderCommon.h"
#include "UnrealCanvasSceneSnapshot.h"
#include "UnrealCanvasViewportStreamer.h"
#include "UnrealCanvasGBufferCapture.h"
#include "SceneCaptureService.h"
#include "RenderingThread.h"
#include "RHICommandList.h"

#include "ModelContextProtocolToolResults.h"
#include "IModelContextProtocolModule.h"

// AskAssistant tool → in-editor AI Assistant (EDA) plugin.
#include "AIAssistantInstance.h"
#include "UnrealCanvasAskAssistantWatcher.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "UObject/StrongObjectPtr.h"
#include "Containers/Ticker.h"
#include "Misc/ScopeExit.h"
#include "HAL/IConsoleManager.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/ReferencerFinder.h"
#include "UObject/UObjectGlobals.h"
#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "TimerManager.h"

#include "Editor.h"
#include "LevelEditorViewport.h"
#include "LevelEditor.h"
#include "HitProxies.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Data/LevelSnapshot.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphDataTypes.h"
#include "Graph/MovieGraphImageOperators.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/MovieGraphTraversalContext.h"
#include "Graph/Nodes/MovieGraphImagePassBaseNode.h"
#include "Materials/MaterialInterface.h"
#include "Graph/MovieGraphQuickRender.h"
#include "Graph/MovieGraphQuickRenderSettings.h"
#include "Graph/MovieGraphRenderDataIdentifier.h"
#include "Graph/Nodes/MovieGraphFileOutputNode.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "Graph/Nodes/MovieGraphWarmUpSettingNode.h"
#include "Graph/MovieGraphNode.h"
#include "MoviePipelineExecutor.h"
#include "MoviePipelineQueue.h"
#include "MoviePipelineQueueSubsystem.h"
#include "MoviePipelinePIEExecutor.h"
#include "MoviePipelineUtils.h"
#include "ImagePixelData.h"
#include "Graph/MovieGraphValueContainer.h"
#include "Graph/MovieGraphCommon.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSpawnable.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieSceneCommonHelpers.h"
#include "Bindings/MovieSceneCustomBinding.h"
#include "Bindings/MovieSceneSpawnableBinding.h"
#include "Bindings/MovieSceneReplaceableBinding.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/PackageName.h"

#include "IImageWrapperModule.h"
#include "IImageWrapper.h"
#include "Modules/ModuleManager.h"
#include "Misc/ConfigCacheIni.h"

#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "ObjectTools.h"
#include "AssetImportTask.h"
#include "InterchangeManager.h"
#include "InterchangeGenericAssetsPipeline.h"
#include "InterchangeGenericAssetsPipelineSharedSettings.h"
#include "InterchangeGenericTexturePipeline.h"
#include "UnrealCanvasAssetProvenance.h"
#include "UnrealCanvasAsyncImports.h"
#include "Exporters/GLTFExporter.h"
#include "UnrealCanvasGltfExport.h"
#include "Options/GLTFExportOptions.h"
#include "AssetSelection.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "FileHelpers.h"
#include "IContentBrowserSingleton.h"
#include "JsonDomBuilder.h"
#include "Dom/JsonObject.h"
#include "Misc/Base64.h"
#include "Math/Float16Color.h"
#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/SoftObjectPtr.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "EngineUtils.h"
#include "EditorViewportClient.h"
#include "Components/SkyLightComponent.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureCube.h"
#include "Factories/MaterialFactoryNew.h"
#include "Factories/TextureFactory.h"
#include "MaterialDomain.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureSample.h"

#include <cmath>

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

static FString ValueTypeToString(EMovieGraphValueType Type)
{
	switch (Type)
	{
	case EMovieGraphValueType::Bool:   return TEXT("Bool");
	case EMovieGraphValueType::Byte:   return TEXT("Byte");
	case EMovieGraphValueType::Int32:  return TEXT("Int32");
	case EMovieGraphValueType::Int64:  return TEXT("Int64");
	case EMovieGraphValueType::Float:  return TEXT("Float");
	case EMovieGraphValueType::Double: return TEXT("Double");
	case EMovieGraphValueType::Name:   return TEXT("Name");
	case EMovieGraphValueType::String: return TEXT("String");
	case EMovieGraphValueType::Text:   return TEXT("Text");
	default:                           return TEXT("String");
	}
}

// Writes raw depth data as a numpy .npy file (float32, shape HxW, depth in UE cm).
// Readable in Python with: depth_cm = np.load(path)   — no extra dependencies.
// The source pixel data R channel is UE world-space depth in centimetres (Float16 or Float32).
static bool WriteDepthAsNpy(FImagePixelData* PixelData, TArray<uint8>& OutNpyBytes)
{
	if (!PixelData)
	{
		return false;
	}

	const FIntPoint Size = PixelData->GetSize();
	const int32 W = Size.X;
	const int32 H = Size.Y;
	const int32 NumPixels = W * H;

	const void* RawData = nullptr;
	int64 SizeBytes = 0;
	if (!PixelData->GetRawData(RawData, SizeBytes) || !RawData || SizeBytes <= 0)
	{
		return false;
	}

	// Extract R channel as float32 (depth in cm, as-is).
	TArray<float> DepthData;
	DepthData.SetNumUninitialized(NumPixels);

	switch (PixelData->GetType())
	{
	case EImagePixelType::Float16:
	{
		const FFloat16Color* Src = static_cast<const FFloat16Color*>(RawData);
		for (int32 i = 0; i < NumPixels; ++i)
		{
			DepthData[i] = static_cast<float>(Src[i].R);
		}
		break;
	}
	case EImagePixelType::Float32:
	{
		const FLinearColor* Src = static_cast<const FLinearColor*>(RawData);
		for (int32 i = 0; i < NumPixels; ++i)
		{
			DepthData[i] = Src[i].R;
		}
		break;
	}
	default:
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] WriteDepthAsNpy: unsupported pixel type %d.", static_cast<int32>(PixelData->GetType()));
		return false;
	}

	// Build numpy v1.0 .npy binary format.
	// Layout: [magic:6][major:1][minor:1][header_len:u16-LE][header_ascii][float32_data_row_major]
	// Header string must be padded with spaces so (10 + len(header)) % 64 == 0, ending with '\n'.
	FString Header = FString::Printf(
		TEXT("{'descr': '<f4', 'fortran_order': False, 'shape': (%d, %d), }"), H, W);
	const int32 TargetHdrLen = ((10 + Header.Len() + 1 + 63) / 64) * 64 - 10;
	while (Header.Len() + 1 < TargetHdrLen)
	{
		Header.AppendChar(TEXT(' '));
	}
	Header.AppendChar(TEXT('\n'));

	TArray<uint8> HeaderBytes;
	HeaderBytes.Reserve(Header.Len());
	for (TCHAR C : Header)
	{
		HeaderBytes.Add(static_cast<uint8>(C));
	}

	const uint16 HdrLen = static_cast<uint16>(HeaderBytes.Num());

	OutNpyBytes.Reset();
	OutNpyBytes.Reserve(10 + HdrLen + NumPixels * 4);

	const uint8 Magic[] = { 0x93, 'N', 'U', 'M', 'P', 'Y', 0x01, 0x00 };
	OutNpyBytes.Append(Magic, 8);
	OutNpyBytes.Add(static_cast<uint8>(HdrLen & 0xFF));
	OutNpyBytes.Add(static_cast<uint8>((HdrLen >> 8) & 0xFF));
	OutNpyBytes.Append(HeaderBytes);
	OutNpyBytes.Append(reinterpret_cast<const uint8*>(DepthData.GetData()), DepthData.Num() * sizeof(float));

	return OutNpyBytes.Num() > 0;
}

static bool ConvertPixelDataToPng(FImagePixelData* PixelData, TArray<uint8>& OutPngBytes)
{
	if (!PixelData)
	{
		return false;
	}

	const FIntPoint Size = PixelData->GetSize();

	// Read raw bytes from pixel data
	const void* RawData = nullptr;
	int64 SizeBytes = 0;
	if (!PixelData->GetRawData(RawData, SizeBytes) || !RawData || SizeBytes <= 0)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Failed to read raw pixel data for PNG conversion.");
		return false;
	}

	// Determine source format and convert to BGRA8 for PNG encoding
	ERawImageFormat::Type SrcFormat;
	switch (PixelData->GetType())
	{
	case EImagePixelType::Color:   SrcFormat = ERawImageFormat::BGRA8;  break;
	case EImagePixelType::Float16: SrcFormat = ERawImageFormat::RGBA16F; break;
	case EImagePixelType::Float32: SrcFormat = ERawImageFormat::RGBA32F; break;
	default:
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Unknown pixel type %d.", static_cast<int32>(PixelData->GetType()));
		return false;
	}

	FImage SrcImage(Size.X, Size.Y, SrcFormat);
	if (SizeBytes != SrcImage.RawData.Num())
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Pixel data size mismatch: got %lld bytes, expected %lld.",
			SizeBytes, SrcImage.RawData.Num());
		return false;
	}
	FMemory::Memcpy(SrcImage.RawData.GetData(), RawData, SizeBytes);

	// Force alpha to 255 — post-process passes can't write alpha, leaving it at 0
	// which would make the image appear transparent when viewed with alpha-blending.
	switch (SrcFormat)
	{
	case ERawImageFormat::BGRA8:
		for (FColor& Pixel : SrcImage.AsBGRA8())
		{
			Pixel.A = 255;
		}
		break;
	case ERawImageFormat::RGBA16F:
		{
			FFloat16Color* Pixels = reinterpret_cast<FFloat16Color*>(SrcImage.RawData.GetData());
			const int64 NumPixels = SrcImage.GetNumPixels();
			const FFloat16 One(1.0f);
			for (int64 i = 0; i < NumPixels; i++)
			{
				Pixels[i].A = One;
			}
		}
		break;
	case ERawImageFormat::RGBA32F:
		{
			FLinearColor* Pixels = reinterpret_cast<FLinearColor*>(SrcImage.RawData.GetData());
			const int64 NumPixels = SrcImage.GetNumPixels();
			for (int64 i = 0; i < NumPixels; i++)
			{
				Pixels[i].A = 1.0f;
			}
		}
		break;
	default:
		break;
	}

	// Convert to BGRA8 if needed (PNG encoder expects BGRA8)
	FImage DestImage;
	if (SrcFormat != ERawImageFormat::BGRA8)
	{
		SrcImage.CopyTo(DestImage, ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	}
	else
	{
		DestImage = MoveTemp(SrcImage);
	}

	// Encode to PNG
	IImageWrapperModule& WrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
	TSharedPtr<IImageWrapper> PngWrapper = WrapperModule.CreateImageWrapper(EImageFormat::PNG);
	if (!PngWrapper.IsValid())
	{
		return false;
	}

	PngWrapper->SetRaw(DestImage.RawData.GetData(), DestImage.RawData.Num(), Size.X, Size.Y, ERGBFormat::BGRA, 8);
	const TArray64<uint8>& Compressed = PngWrapper->GetCompressed();
	OutPngBytes.Reset(Compressed.Num());
	OutPngBytes.Append(Compressed.GetData(), Compressed.Num());
	return OutPngBytes.Num() > 0;
}

// ---------------------------------------------------------------------------
// FUnrealCanvasStatusTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasStatusTool::GetDescription() const
{
	return TEXT("Returns the status of the Unreal Canvas Bridge MCP server and whether an MRG preset is configured.");
}

FModelContextProtocolToolResult FUnrealCanvasStatusTool::Run(const TSharedPtr<FJsonObject>& /*Params*/)
{
	using UE::UnrealCanvasBridge::Render::LoadMRGPreset;

	const bool bPresetConfigured = (LoadMRGPreset(FString()) != nullptr);

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("ready"), true);
	Result.Set(TEXT("presetConfigured"), bPresetConfigured);

	// Include passes list when preset is available
	if (bPresetConfigured)
	{
		UMovieGraphConfig* Config = LoadMRGPreset(FString());
		TArray<FString> Passes;
		if (Config)
		{
			UMovieGraphNode* OutputNode = Config->GetOutputNode();
			if (OutputNode)
			{
				static const FName GlobalsPinName(TEXT("Globals"));
				for (UMovieGraphPin* InputPin : OutputNode->GetInputPins())
				{
					if (!InputPin->Properties.bIsBranch || InputPin->Properties.Label == GlobalsPinName)
					{
						continue;
					}
					// Use branch label as the pass name (e.g. "DefaultLayer")
					// The actual sub-resource names will be detected at render time.
					Passes.Add(InputPin->Properties.Label.ToString());
				}
			}
		}

		// If no branches found, report the standard three passes as defaults
		if (Passes.IsEmpty())
		{
			Passes = { TEXT("Beauty"), TEXT("Depth"), TEXT("Normal") };
		}

		FJsonDomBuilder::FArray PassesArray;
		for (const FString& Pass : Passes)
		{
			PassesArray.Add(Pass);
		}
		Result.Set(TEXT("passes"), PassesArray);
	}

	FJsonDomBuilder::FArray ContentArray;
	FJsonDomBuilder::FObject TextObj;
	TextObj.Set(TEXT("type"), TEXT("text"));

	FString ResultText;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ResultText);
	FJsonSerializer::Serialize(Result.AsJsonObject(), Writer);
	TextObj.Set(TEXT("text"), ResultText);
	ContentArray.Add(TextObj);

	FJsonDomBuilder::FObject FinalResult;
	FinalResult.Set(TEXT("content"), ContentArray);
	return FModelContextProtocolToolResult(FinalResult.AsJsonObject().ToSharedPtr());
}

// ---------------------------------------------------------------------------
// FUnrealCanvasPassesTool
// ---------------------------------------------------------------------------

namespace UE::UnrealCanvasBridge::Private
{
	using UE::UnrealCanvasBridge::Render::FExpectedBranchCaptures;


	// GetMRGPasses wrapper: duplicate the preset (so variable application can't dirty
	// the asset), apply the caller's Variables, flatten, and emit {branch, subResource}
	// JSON objects. Returns false when the graph cannot be duplicated or flattened;
	// the caller omits the field so older-style consumers and broken presets degrade
	// to today's passes-only response.
	static bool EnumerateExpectedCaptures(
		UMovieGraphConfig* PresetConfig,
		const TSharedPtr<FJsonObject>& Params,
		FJsonDomBuilder::FArray& OutCaptures)
	{
		TMap<TObjectPtr<UMovieGraphConfig>, TObjectPtr<UMovieGraphConfig>> DuplicatedGraphs;
		// Global ::MoviePipeline — inside namespace UE::UnrealCanvasBridge::Private an
		// unqualified MoviePipeline:: would bind to UE::MoviePipeline (no such symbol).
		UMovieGraphConfig* WorkingConfig = ::MoviePipeline::DuplicateConfigRecursive(PresetConfig, DuplicatedGraphs);
		if (!WorkingConfig)
		{
			return false;
		}
		UE::UnrealCanvasBridge::Render::ApplyVariableOverrides(WorkingConfig, Params);

		const UMovieGraphEvaluatedConfig* Evaluated = UE::UnrealCanvasBridge::Render::FlattenForIntrospection(WorkingConfig);
		if (!Evaluated)
		{
			return false;
		}

		UE::UnrealCanvasBridge::Render::VisitExpectedCaptures(Evaluated,
			[&OutCaptures](const FString& Branch, const FString& SubResource, bool /*bIsBeauty*/)
		{
			FJsonDomBuilder::FObject Capture;
			Capture.Set(TEXT("branch"), Branch);
			Capture.Set(TEXT("subResource"), SubResource);
			OutCaptures.Add(Capture);
		});
		return true;
	}

}

FString FUnrealCanvasPassesTool::GetDescription() const
{
	return TEXT("Returns the render pass names from the MRG preset's output node branches. Accepts an optional "
		"PresetPath to introspect a specific preset asset (defaults to the preset configured in Editor "
		"Preferences) and optional Variables applied before enumeration, mirroring TriggerMRGRender. "
		"These match the 'passName' annotations on images returned by TriggerMRGRender. "
		"Use these as output pin names on the Unreal Render node in UnrealCanvasproto. "
		"Also returns 'captures': the statically-expected outputs per branch as {branch, subResource} "
		"pairs — the render-layer output (subResource = the renderer's Renderer Sub Name, 'beauty' by "
		"default) only when the pass node has 'Include Beauty Render in Output' set, plus one entry per "
		"enabled post-process material (subResource = the pass's Name, else the material name).");
}

TSharedPtr<FJsonObject> FUnrealCanvasPassesTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("PresetPath"), UE::UnrealCanvasBridge::Render::BuildPresetPathSchemaProp());
	Properties.Set(TEXT("Variables"), UE::UnrealCanvasBridge::Render::BuildVariablesSchemaProp());
	Schema.Set(TEXT("properties"), Properties);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasPassesTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	FString PresetPathOverride;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("PresetPath"), PresetPathOverride);
	}

	UMovieGraphConfig* Config = UE::UnrealCanvasBridge::Render::LoadMRGPreset(PresetPathOverride);
	if (!Config)
	{
		return UE::ModelContextProtocol::MakeErrorResult(
			TEXT("No MRG preset configured. Set one in Editor Preferences > Plugins > Unreal Canvas > Movie Render Graph."));
	}

	// Introspect the output node's branch pins — these are the user-configured passes.
	TArray<FString> Passes;
	if (UMovieGraphNode* OutputNode = Config->GetOutputNode())
	{
		static const FName GlobalsPinName(TEXT("Globals"));
		for (UMovieGraphPin* InputPin : OutputNode->GetInputPins())
		{
			if (!InputPin->Properties.bIsBranch || InputPin->Properties.Label == GlobalsPinName)
			{
				continue;
			}
			Passes.Add(InputPin->Properties.Label.ToString());
		}
	}

	if (Passes.IsEmpty())
	{
		Passes = { TEXT("Beauty"), TEXT("Depth"), TEXT("Normal") };
	}

	FJsonDomBuilder::FArray PassesArray;
	for (const FString& Pass : Passes)
	{
		PassesArray.Add(Pass);
	}
	FJsonDomBuilder::FObject ResultObj;
	ResultObj.Set(TEXT("passes"), PassesArray);

	// Additive capture enumeration for capture-level pins. Old frontends
	// ignore the field; enumeration failure omits it rather than failing the tool,
	// so the passes list keeps flowing exactly as before.
	{
		FJsonDomBuilder::FArray CapturesArray;
		if (UE::UnrealCanvasBridge::Private::EnumerateExpectedCaptures(Config, Params, CapturesArray))
		{
			ResultObj.Set(TEXT("captures"), CapturesArray);
		}
	}

	FString ResultText;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ResultText);
	FJsonSerializer::Serialize(ResultObj.AsJsonObject(), Writer);

	return UE::ModelContextProtocol::MakeTextResult(ResultText);
}

// ---------------------------------------------------------------------------
// FUnrealCanvasVariablesTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasVariablesTool::GetDescription() const
{
	return TEXT("Returns the variables defined in the configured MRG preset with their names, "
		"types (Bool/Int32/Float/Double/String/etc.) and current default values as serialized strings. "
		"Pass overrides to TriggerMRGRender as the Variables object to change values at render time.");
}

FModelContextProtocolToolResult FUnrealCanvasVariablesTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	FString PresetPathOverride;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("PresetPath"), PresetPathOverride);
	}

	UMovieGraphConfig* Config = UE::UnrealCanvasBridge::Render::LoadMRGPreset(PresetPathOverride);
	if (!Config)
	{
		return UE::ModelContextProtocol::MakeErrorResult(
			TEXT("No MRG preset configured. Set one in Editor Preferences > Plugins > Unreal Canvas > Movie Render Graph."));
	}

	FJsonDomBuilder::FArray VarsArray;
	for (UMovieGraphVariable* Var : Config->GetVariables())
	{
		if (!Var)
		{
			continue;
		}
		FJsonDomBuilder::FObject VarObj;
		VarObj.Set(TEXT("name"),  Var->GetMemberName());
		VarObj.Set(TEXT("type"),  ValueTypeToString(Var->GetValueType()));
		VarObj.Set(TEXT("value"), Var->GetValueSerializedString());
		VarsArray.Add(VarObj);
	}

	FJsonDomBuilder::FObject ResultObj;
	ResultObj.Set(TEXT("variables"), VarsArray);

	FString ResultText;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ResultText);
	FJsonSerializer::Serialize(ResultObj.AsJsonObject(), Writer);
	return UE::ModelContextProtocol::MakeTextResult(ResultText);
}

// ---------------------------------------------------------------------------
// FUnrealCanvasRenderTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasRenderTool::GetDescription() const
{
	return TEXT("Triggers a Movie Render Graph (MRG) render from the current Unreal Editor viewport. "
		"Returns one PNG image per capture (render layer and/or post-process material). Each image's "
		"annotations include 'passName' (the sub-resource name, falling back to the branch label), "
		"'branchName' (matching GetMRGPasses output), and 'subResourceName' — (branchName, "
		"subResourceName) identifies the capture, matching GetMRGPasses' 'captures' entries. "
		"This call is asynchronous and may take 30-120 seconds; with ExecutionMode 'EditorWorld' it starts at once.");
}

TSharedPtr<FJsonObject> FUnrealCanvasRenderTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("PresetPath"), UE::UnrealCanvasBridge::Render::BuildPresetPathSchemaProp());
	Properties.Set(TEXT("Variables"), UE::UnrealCanvasBridge::Render::BuildVariablesSchemaProp());
	Properties.Set(TEXT("Resolution"), UE::UnrealCanvasBridge::Render::BuildResolutionSchemaProp());
	Properties.Set(TEXT("CameraSource"), UE::UnrealCanvasBridge::Render::BuildCameraSourceSchemaProp());
	Properties.Set(TEXT("ViewportLookFlags"), UE::UnrealCanvasBridge::Render::BuildViewportLookSchemaProp());

	FJsonDomBuilder::FObject ExecutionModeProp;
	ExecutionModeProp.Set(TEXT("type"), TEXT("string"));
	{
		FJsonDomBuilder::FArray Enum;
		Enum.Add(TEXT("PlayInEditor"));
		Enum.Add(TEXT("EditorWorld"));
		ExecutionModeProp.Set(TEXT("enum"), Enum);
	}
	ExecutionModeProp.Set(TEXT("description"), TEXT("Where Quick Render renders. 'PlayInEditor' (the default) starts a "
		"Play In Editor session, so physics, Blueprint logic and sequence events run. 'EditorWorld' renders the loaded "
		"editor world as the editor shows it, with no PIE: it starts at once, as a draft."));
	Properties.Set(TEXT("ExecutionMode"), ExecutionModeProp);

	FJsonDomBuilder::FObject CaptureSceneStateProp;
	CaptureSceneStateProp.Set(TEXT("type"), TEXT("boolean"));
	CaptureSceneStateProp.Set(TEXT("description"), TEXT("Take a whole-world Level Snapshot before rendering and return its "
		"blob path as each capture's 'sceneStateBlobPath' annotation, for repositioning objects against it later. "
		"Default false: on a large level it takes tens of seconds and hundreds of MB, and the annotation is then empty."));
	Properties.Set(TEXT("CaptureSceneState"), CaptureSceneStateProp);
	Schema.Set(TEXT("properties"), Properties);

	return Schema.AsJsonObject().ToSharedPtr();
}

// Undo the editor-viewport piloting the still render does for a specific camera: restore a
// prior pilot if there was one, else clear our lock and put the captured free view back.
// Called both on normal completion and on the early error returns after the pilot was set,
// so the viewport is never left framed through the render camera.
static void RestoreStillRenderViewportPilot(
	const UE::UnrealCanvasBridge::Render::FViewportPilotSnapshot& Snapshot,
	bool bDidPilotForRender,
	const FVector& PrePilotLocation, const FRotator& PrePilotRotation, float PrePilotFov)
{
	UE::UnrealCanvasBridge::Render::RestoreViewportPilot(Snapshot);
	if (bDidPilotForRender && !Snapshot.bValid)
	{
		if (FLevelEditorViewportClient* VC = GCurrentLevelEditingViewportClient)
		{
			VC->SetActorLock(nullptr);
			VC->SetViewLocation(PrePilotLocation);
			VC->SetViewRotation(PrePilotRotation);
			VC->ViewFOV = PrePilotFov;
			VC->Invalidate();
		}
	}
}

void FUnrealCanvasRenderTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	FString PresetPathOverride;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("PresetPath"), PresetPathOverride);
	}

	// Hand the work to the shared serial render queue. The pump fires the closure
	// from a ticker (never re-entered mid-callback). FRenderTicket below ensures
	// the queue is released no matter how the closure exits.
	UE::UnrealCanvasBridge::Render::EnqueueRender(
		[PresetPathOverride, Params, OnComplete]()
	{
		// RAII queue release: when this TSharedPtr's last reference dies,
		// NotifyRenderFinished fires automatically. Every early-return below
		// releases via the local destructor; the success path moves the ticket
		// into the OnExecutorFinished lambda.
		TSharedPtr<UE::UnrealCanvasBridge::Render::FRenderTicket> Ticket =
			MakeShared<UE::UnrealCanvasBridge::Render::FRenderTicket>();

		// -- Viewport look: see FUnrealCanvasViewportLook. Refused before any
		// graph is loaded or any viewport/pilot state is touched. --
		UE::UnrealCanvasBridge::Render::FUnrealCanvasViewportLook ViewportLook;
		{
			FString LookErr;
			if (!UE::UnrealCanvasBridge::Render::ResolveViewportLook(Params, ViewportLook, LookErr))
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(LookErr));
				return;
			}
		}

		bool bCaptureSceneState = false;
		if (Params.IsValid())
		{
			Params->TryGetBoolField(TEXT("CaptureSceneState"), bCaptureSceneState);
		}

		EMovieGraphQuickRenderExecutionMode ExecutionMode = EMovieGraphQuickRenderExecutionMode::PlayInEditor;
		{
			FString ModeName;
			if (Params.IsValid() && Params->TryGetStringField(TEXT("ExecutionMode"), ModeName) && !ModeName.IsEmpty())
			{
				if (ModeName == TEXT("EditorWorld"))
				{
					ExecutionMode = EMovieGraphQuickRenderExecutionMode::EditorWorld;
				}
				else if (ModeName != TEXT("PlayInEditor"))
				{
					OnComplete(UE::ModelContextProtocol::MakeErrorResult(FString::Printf(
						TEXT("Unknown ExecutionMode '%s': use PlayInEditor or EditorWorld."), *ModeName)));
					return;
				}
			}
		}

		// -- Load preset --
		UMovieGraphConfig* PresetConfig = UE::UnrealCanvasBridge::Render::LoadMRGPreset(PresetPathOverride);
		if (!PresetConfig)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(
				TEXT("No MRG preset configured. Set one in Editor Preferences > Plugins > Unreal Canvas > Movie Render Graph.")));
			return;
		}

		// -- Duplicate config (so we don't modify the original) --
		TMap<TObjectPtr<UMovieGraphConfig>, TObjectPtr<UMovieGraphConfig>> DuplicatedGraphs;
		UMovieGraphConfig* WorkingConfigRaw = MoviePipeline::DuplicateConfigRecursive(PresetConfig, DuplicatedGraphs);
		if (!WorkingConfigRaw)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Failed to duplicate MRG config.")));
			return;
		}

		// Use a shared state struct to keep strong refs alive across the async callback
		struct FRenderState
		{
			TStrongObjectPtr<UMovieGraphConfig> WorkingConfig;
			TStrongObjectPtr<UUnrealCanvasBridgeMRGCaptureBuffer> CaptureBuffer;
			// Rank of each expected capture ("branch|subResource"; FString map keys
			// fold case) in static enumeration order — branch by branch, beauty
			// first, then PPMs. Orders the result's content entries; arrivals not
			// in the map (drift) sort last in arrival order.
			TMap<FString, int32> CaptureOrder;
			IModelContextProtocolTool::FResultCallback OnComplete;
			bool bCompleted = false;
			bool bOfflineRefHeld = false;
			FRenderState() = default;
			~FRenderState()
			{
				if (bOfflineRefHeld)
				{
					FUnrealCanvasGBufferCapture::SetOfflineCaptureEnabled(false);
					FSceneCaptureService::Get().ReleaseCaptureRef(FSceneCaptureService::ECaptureClient::Offline);
				}
				if (!bCompleted && OnComplete)
				{
					OnComplete(UE::ModelContextProtocol::MakeErrorResult(
						TEXT("Render did not complete: the render executor finished before completion could be bound, or was torn down. Try again.")));
				}
			}
			FRenderState(const FRenderState&) = delete;
			FRenderState& operator=(const FRenderState&) = delete;
			FVector  CameraLocation = FVector::ZeroVector;
			FRotator CameraRotation = FRotator::ZeroRotator;
			float    CameraFovH     = 90.f;
			TArray<uint8> AnnotationJson;

			// Absolute path to the serialized Level Snapshot blob captured at render
			// time; surfaced as the render result's sceneStateBlobPath
			// annotation. The frontend caches the blob with the result for later
			// object repositioning.
			FString  SceneStateBlobPath;

			// Editor viewport pilot state captured before BeginQuickRender; restored
			// in OnExecutorFinished so a sequencer-piloted camera survives the render
			// (engine's RestorePreRenderState forgets to re-apply the lock).
			UE::UnrealCanvasBridge::Render::FViewportPilotSnapshot PilotSnapshot;

			// True when CameraSource pointed at a specific actor and we piloted the
			// viewport to it for this render. If there was no prior pilot to restore,
			// OnExecutorFinished clears the lock and restores the pre-pilot free view
			// below so the viewport isn't left framed through the render camera.
			bool bDidPilotForRender = false;
			
			// The editor viewport's free-view transform captured before we piloted a
			// chosen camera, so OnExecutorFinished can put the exact prior framing back.
			FVector  PrePilotViewLocation = FVector::ZeroVector;
			FRotator PrePilotViewRotation = FRotator::ZeroRotator;
			float    PrePilotViewFov      = 90.f;
		};
		TSharedPtr<FRenderState> State = MakeShared<FRenderState>();
		State->WorkingConfig.Reset(WorkingConfigRaw);
		// State->OnComplete is assigned LATE (just before binding OnExecutorFinished). The early-return
		// error paths below call the OnComplete param directly; leaving the member null until then keeps
		// the FRenderState dtor's "did not complete" fallback from double-invoking the callback on those paths.

		// -- Apply variable overrides from Params --
		UE::UnrealCanvasBridge::Render::ApplyVariableOverrides(WorkingConfigRaw, Params);

		// Data passes (depth, normals) must reach the capture buffer as float
		// pixels: the raw-depth .npy below reads real values.
		UE::UnrealCanvasBridge::Render::ForcePpmHighPrecision(WorkingConfigRaw);
		UE::UnrealCanvasBridge::Render::AddDepthNormalization(WorkingConfigRaw);

		// -- Create capture buffer and store as graph variable --
		UUnrealCanvasBridgeMRGCaptureBuffer* CaptureBufferRaw = NewObject<UUnrealCanvasBridgeMRGCaptureBuffer>();
		State->CaptureBuffer.Reset(CaptureBufferRaw);
		{
			UMovieGraphVariable* BufferVar = WorkingConfigRaw->AddVariable(
				UUnrealCanvasBridgeMRGMemoryOutputNode::CaptureBufferVariableName);
			if (!BufferVar)
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(
					TEXT("Failed to register capture buffer variable on MRG config.")));
				return;
			}
			BufferVar->SetValueType(EMovieGraphValueType::Object, UUnrealCanvasBridgeMRGCaptureBuffer::StaticClass());
			BufferVar->SetValueObject(CaptureBufferRaw);
		}

		// -- Splice UUnrealCanvasBridgeMRGMemoryOutputNode into each render-layer branch --
		const int32 NumSpliced = UE::UnrealCanvasBridge::Render::SpliceOutputNodePerBranch(
			WorkingConfigRaw,
			[&](FName BranchLabel) -> UMovieGraphNode*
			{
				return WorkingConfigRaw->ConstructRuntimeNode<UUnrealCanvasBridgeMRGMemoryOutputNode>();
			});

		if (NumSpliced == 0)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(
				TEXT("Could not wire capture node into any MRG graph branch. Check the MRG config.")));
			return;
		}

		// -- Statically enumerate expected captures for result ordering --
		// Content order is user-visible: the frontend's pass switcher follows it and
		// defaults to the first entry, so beauty must lead its branch rather than
		// land wherever the capture map happens to iterate. Same rule as
		// BuildSequenceRenderResult's emit order, for the same reason. Soft-fail:
		// an empty map degrades to arrival order, not the render.
		if (const UMovieGraphEvaluatedConfig* Evaluated =
			UE::UnrealCanvasBridge::Render::FlattenForIntrospection(WorkingConfigRaw))
		{
			UE::UnrealCanvasBridge::Render::VisitExpectedCaptures(Evaluated,
				[&State](const FString& Branch, const FString& SubResource, bool /*bIsBeauty*/)
			{
				State->CaptureOrder.Add(
					UE::UnrealCanvasBridge::Render::CaptureKey(Branch, SubResource), State->CaptureOrder.Num());
			});
		}

		// -- Start render --
		
		UMovieGraphQuickRenderModeSettings* Settings = NewObject<UMovieGraphQuickRenderModeSettings>();
		
		// Drive the render from our GraphPreset, not the Basic config
		Settings->SetConfigurationType(EMovieGraphQuickRenderConfigurationType::Graph);
		Settings->GraphPreset = WorkingConfigRaw;
		Settings->PostRenderBehavior = EMoviePipelinePostRenderActionType::DoNothing;
		Settings->ExecutionMode = ExecutionMode;
		if (ViewportLook.Any())
		{
			// Quick Render performs the graph mutation itself from these bits.
			Settings->ViewportLookFlags = UE::UnrealCanvasBridge::Render::ToQuickRenderViewportLookFlags(ViewportLook);
			UE_LOGF(LogUnrealCanvasBridge, Log,
				"[UnrealCanvasBridge] Viewport look forwarded to Quick Render: visibility=%d showFlags=%d viewMode=%d.",
				ViewportLook.bVisibility ? 1 : 0, ViewportLook.bShowFlags ? 1 : 0, ViewportLook.bViewMode ? 1 : 0);
		}

		UMovieGraphQuickRenderSubsystem* QuickRenderSub =
			GEditor->GetEditorSubsystem<UMovieGraphQuickRenderSubsystem>();
		if (!QuickRenderSub)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("QuickRender subsystem not available.")));
			return;
		}

		// Ensure a level viewport is active — QuickRender reads the camera from
		// the "active viewport" which requires the viewport tab to be visible
		// and in the foreground.  When Unreal Canvas panel has focus the viewport tab
		// is behind it, so GetActiveViewport() returns null.
		// Workaround: use the level editor's tab manager to bring the viewport
		// tab to the foreground, which makes IsVisible()/IsInForegroundTab() true.
		bool bStolenFocus = false;
		if (!GEditor->GetActiveViewport())
		{
			FLevelEditorModule& LevelEditor = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor");
			TSharedPtr<FTabManager> LevelEditorTabManager = LevelEditor.GetLevelEditorTabManager();
			if (LevelEditorTabManager.IsValid())
			{
				LevelEditorTabManager->TryInvokeTab(FName("LevelEditorViewport"));
				bStolenFocus = true;
			}

			if (!GCurrentLevelEditingViewportClient)
			{
				for (FLevelEditorViewportClient* VC : GEditor->GetLevelViewportClients())
				{
					if (VC && VC->IsPerspective())
					{
						GCurrentLevelEditingViewportClient = VC;
						break;
					}
				}
			}
		}

		UMoviePipelineQueueSubsystem* QueueSub =
			GEditor->GetEditorSubsystem<UMoviePipelineQueueSubsystem>();
		if (!QueueSub)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("MoviePipelineQueueSubsystem not available.")));
			return;
		}

		// Capture the render camera so the result can carry intrinsics/transform pins.
		// Resolve the viewport through the shared "which viewport" policy rather than
		// raw GCurrentLevelEditingViewportClient: the current client can be an
		// orthographic viewport, whose view location is parked at world-extent
		// magnitudes (~HALF_WORLD_MAX) along its view axis — that poisoned the Camera
		// annotation and any consumer that translates by it (a Point Cloud mesh offset
		// by 10^12 cm degenerates FindOverlappingCorners on static-mesh import into an
		// editor soft-lock).
		if (FLevelEditorViewportClient* CameraClient = UE::UnrealCanvasBridge::Render::FindActivePerspectiveViewportClient())
		{
			State->CameraLocation = CameraClient->GetViewLocation();
			State->CameraRotation = CameraClient->GetViewRotation();
			State->CameraFovH     = CameraClient->ViewFOV;
		}

		FUnrealCanvasViewportStreamer::Get().GetAnnotationJson(State->AnnotationJson);

		// Snapshot any active actor-pilot/lock on the editor viewport (sequencer
		// piloting included) so we can put it back after the render.
		State->PilotSnapshot = UE::UnrealCanvasBridge::Render::CaptureViewportPilot();

		// -- Camera source --
		// If the node chose a specific placed camera, pilot the viewport to it now —
		// after the snapshot above, before BeginQuickRender — so QuickRender's
		// CurrentViewport mode duplicates that camera. RestoreViewportPilot puts the
		// user's prior pilot back; if there was none, OnExecutorFinished clears the
		// lock (bDidPilotForRender) so the viewport isn't left looking through it.
		AActor* RenderCameraActor = nullptr;
		{
			UE::UnrealCanvasBridge::Render::FUnrealCanvasCameraSource CamSource;
			UE::UnrealCanvasBridge::Render::ParseCameraSource(Params, CamSource);
			RenderCameraActor = UE::UnrealCanvasBridge::Render::ResolveCameraActor(CamSource);
			if (CamSource.UsesSpecificActor() && !RenderCameraActor)
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(FString::Printf(
					TEXT("CameraSource named a camera that isn't in the level (actorId='%ls', actorName='%ls'). "
					"Re-pick it from the node, or use the active viewport."),
					*CamSource.ActorId, *CamSource.ActorName)));
				return;
			}
			if (RenderCameraActor && GCurrentLevelEditingViewportClient)
			{
				// Remember the current free view so OnExecutorFinished can restore the
				// exact prior framing (State->Camera* still holds the pre-pilot viewport,
				// captured just above).
				State->PrePilotViewLocation = State->CameraLocation;
				State->PrePilotViewRotation = State->CameraRotation;
				State->PrePilotViewFov      = State->CameraFovH;

				// The Camera output pin should describe the camera we actually render
				// from, not the viewport we transiently pilot. Overwrite the captured
				// viewport intrinsics/transform with the chosen camera's own view.
				UE::UnrealCanvasBridge::Render::ReadCameraActorView(
					RenderCameraActor, State->CameraLocation, State->CameraRotation, State->CameraFovH);

				GCurrentLevelEditingViewportClient->SetActorLock(RenderCameraActor);
				GCurrentLevelEditingViewportClient->Invalidate();
				State->bDidPilotForRender = true;
			}
		}

		// -- Capture scene state for object repositioning --
		// Take a whole-world Level Snapshot of the scene we're about to render,
		// serialize it to a portable blob written under Saved/, and stamp the blob's
		// path on the result (sceneStateBlobPath annotation). The frontend caches the
		// blob with the render result; after the user edits the scene,
		// create_object_reposition_subgraph hands the cached blob back so we diff this
		// snapshot against the live scene. Synchronous; game thread, before BeginQuickRender.
		// Only when asked: on a large level it takes tens of seconds and hundreds of MB.
		UWorld* SnapshotWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (bCaptureSceneState && SnapshotWorld)
		{
			UE::UnrealCanvasBridge::Render::CaptureSceneSnapshotToFile(SnapshotWorld, State->SceneStateBlobPath);
		}

		// -- Conform the output resolution to the render camera's aspect --
		// Without this, a camera whose aspect differs from the preset's OutputResolution
		// gets pillar/letterboxed (the deferred pass insets the constrained camera aspect
		// inside the output). Auto matches the camera aspect at a chosen magnitude; Custom
		// uses the node's explicit W x H.
		{
			// Aspect source: the chosen camera (deterministic) when one was selected,
			// else the active viewport — its piloted camera, or the free-perspective aspect.
			const float CamAspect = RenderCameraActor
				? UE::UnrealCanvasBridge::Render::ReadCameraActorAspect(RenderCameraActor)
				: UE::UnrealCanvasBridge::Render::ReadActiveViewportCameraAspect();

			FIntPoint Conformed;
			FString ConformErr;
			if (UE::UnrealCanvasBridge::Render::ConformRenderResolution(WorkingConfigRaw, Params, CamAspect, Conformed, ConformErr))
			{
				UE_LOGF(LogUnrealCanvasBridge, Log,
					"[UnrealCanvasBridge] Conformed MRG output resolution to %dx%d (camera aspect %.4f).",
					Conformed.X, Conformed.Y, CamAspect);
			}
			else
			{
				// Non-fatal: a preset without a Global Output Setting node renders at the
				// pipeline default (1920x1080) as it did before — possibly with bars, but no
				// regression. The standard Unreal Canvas presets ship the node, so this is the
				// exceptional path.
				UE_LOGF(LogUnrealCanvasBridge, Warning,
					"[UnrealCanvasBridge] Skipped output-resolution conform: %ls", *ConformErr);
			}
		}

		FUnrealCanvasGBufferCapture::SetOfflineCaptureEnabled(true);
		FSceneCaptureService::Get().AddCaptureRef(FSceneCaptureService::ECaptureClient::Offline);
		State->bOfflineRefHeld = true;

		QuickRenderSub->BeginQuickRender(EMovieGraphQuickRenderMode::CurrentViewport, Settings);

		// Restore focus to the Unreal Canvas tab if we had to steal it for the viewport
		if (bStolenFocus)
		{
			FGlobalTabmanager::Get()->TryInvokeTab(FUnrealCanvasBridgeModule::UnrealCanvasTabId);
		}

		UMoviePipelineExecutorBase* Executor = QueueSub->GetActiveExecutor();

		if (!Executor)
		{
			FUnrealCanvasGBufferCapture::SetOfflineCaptureEnabled(false);
			FSceneCaptureService::Get().ReleaseCaptureRef(FSceneCaptureService::ECaptureClient::Offline);
			State->bOfflineRefHeld = false;
			// OnExecutorFinished never binds on this path, so undo the camera pilot here —
			// otherwise the viewport stays framed through the render camera.
			RestoreStillRenderViewportPilot(State->PilotSnapshot, State->bDidPilotForRender,
				State->PrePilotViewLocation, State->PrePilotViewRotation, State->PrePilotViewFov);
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] No active executor after BeginQuickRender — render may be orphaned.");
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("No active render executor found after BeginQuickRender.")));
			return;
		}

		// -- Bind completion callback; lambda captures State + render-queue ticket --
		// From here the dtor fallback becomes the sole owner of the callback if the executor never fires;
		// no earlier early-return can double-call it (member was null until now).
		State->OnComplete = OnComplete;
		Executor->OnExecutorFinished().AddLambda(
			[State, Ticket = MoveTemp(Ticket)](UMoviePipelineExecutorBase* /*Executor*/, bool /*bSuccess*/) mutable
		{
			// Prevent double-invocation if the delegate fires more than once
			if (State->bCompleted)
			{
				return;
			}
			State->bCompleted = true;

			FUnrealCanvasGBufferCapture::SetOfflineCaptureEnabled(false);
			FSceneCaptureService::Get().ReleaseCaptureRef(FSceneCaptureService::ECaptureClient::Offline);
			State->bOfflineRefHeld = false;

			// Re-apply the editor viewport's pilot before any other post-render work so a
			// piloted sequencer camera resumes immediately when the user looks at the
			// viewport again; if we piloted a chosen camera with no prior pilot, clear our
			// lock and restore the captured free view. Shared with the executor-null path.
			RestoreStillRenderViewportPilot(State->PilotSnapshot, State->bDidPilotForRender,
				State->PrePilotViewLocation, State->PrePilotViewRotation, State->PrePilotViewFov);

			// Collect captured data and release strong refs
			auto CapturedData = State->CaptureBuffer->TakeAll();
			State->WorkingConfig.Reset();
			State->CaptureBuffer.Reset();

			// Release the render queue now — PNG encoding below can run in parallel
			// with the next queued render (it touches no MRG / MoviePipeline state).
			Ticket.Reset();

			if (CapturedData.IsEmpty())
			{
				State->OnComplete(UE::ModelContextProtocol::MakeErrorResult(
					TEXT("Render completed but no image data was captured. Check the MRG preset and render pass configuration.")));
				return;
			}

			{
				TArray<FColor> AnnotationPixels;
				FIntPoint      AnnotationSize(0, 0);
				bool           bGotAnnotation = false;
				TArray<FColor> MattePixels;
				FIntPoint      MatteSize(0, 0);
				bool           bGotMatte = false;
				// Both surfaces drain under the same GPU sync; a second block would stall for resident data.
				ENQUEUE_RENDER_COMMAND(UnrealCanvasConsumeOfflineAnnotation)(
					[&AnnotationPixels, &AnnotationSize, &bGotAnnotation,
					 &MattePixels, &MatteSize, &bGotMatte](FRHICommandListImmediate& RHICmdList)
					{
						RHICmdList.SubmitAndBlockUntilGPUIdle();
						bGotAnnotation = FUnrealCanvasGBufferCapture::TryConsumeOfflineAnnotation(AnnotationPixels, AnnotationSize);
						bGotMatte      = FUnrealCanvasGBufferCapture::TryConsumeOfflineMatte(MattePixels, MatteSize);
					});
				FlushRenderingCommands();

				auto AddOfflineBranch = [&CapturedData](
					bool bGot, const TArray<FColor>& Pixels, FIntPoint Size, const TCHAR* BranchName)
				{
					if (!bGot || Size.X <= 0 || Size.Y <= 0
						|| Pixels.Num() != static_cast<int64>(Size.X) * Size.Y)
					{
						return;
					}
					TUniquePtr<TImagePixelData<FColor>> Data = MakeUnique<TImagePixelData<FColor>>(Size);
					Data->Pixels.SetNumUninitialized(Pixels.Num());
					FMemory::Memcpy(Data->Pixels.GetData(), Pixels.GetData(),
						static_cast<SIZE_T>(Pixels.Num()) * sizeof(FColor));

					FMovieGraphRenderDataIdentifier Id;
					Id.RootBranchName = FName(BranchName);
					CapturedData.Add(Id, MoveTemp(Data));
				};

				AddOfflineBranch(bGotAnnotation, AnnotationPixels, AnnotationSize, TEXT("Annotations"));
				AddOfflineBranch(bGotMatte, MattePixels, MatteSize, TEXT("Matte"));
			}

			// Move PNG encoding to a background thread to avoid blocking the game thread.
			// Write PNGs to temp files and return file paths via MCP (avoids base64 overhead).
			AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask,
				[State, CapturedData = MoveTemp(CapturedData)]() mutable
			{
				const FString TmpDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasBridgeRender"));
				IFileManager::Get().MakeDirectory(*TmpDir, true);

				FJsonDomBuilder::FArray ContentArray;
				TSet<FString> SeenKeys;

				// Camera transform JSON (resolution-independent — build once before the loop).
				const FVector&  CamLoc = State->CameraLocation;
				const FRotator& CamRot = State->CameraRotation;
				const FString CameraTransformJson = FString::Printf(
					TEXT("{\"location\":{\"x\":%.6f,\"y\":%.6f,\"z\":%.6f},"
					     "\"rotation\":{\"pitch\":%.6f,\"yaw\":%.6f,\"roll\":%.6f}}"),
					CamLoc.X, CamLoc.Y, CamLoc.Z,
					CamRot.Pitch, CamRot.Yaw, CamRot.Roll);
				// Intrinsics need render resolution — filled on the first image in the loop.
				FString CameraIntrinsicsJson;

				FString SpatialAnnotationsJson;
				if (State->AnnotationJson.Num() > 0)
				{
					const FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(State->AnnotationJson.GetData()), State->AnnotationJson.Num());
					SpatialAnnotationsJson = FString::ConstructFromPtrSize(Converter.Get(), Converter.Length());
				}

				// Emit in the statically-enumerated capture order (beauty leads its
				// branch), mirroring BuildSequenceRenderResult; unexpected arrivals
				// keep their arrival order at the end.
				using FCapturePair = TPair<FMovieGraphRenderDataIdentifier, TUniquePtr<FImagePixelData>>;
				TArray<FCapturePair*> OrderedCaptures;
				OrderedCaptures.Reserve(CapturedData.Num());
				for (FCapturePair& Pair : CapturedData)
				{
					OrderedCaptures.Add(&Pair);
				}
				const auto CaptureRank = [&State](const FCapturePair& Pair) -> int32
				{
					const int32* Rank = State->CaptureOrder.Find(UE::UnrealCanvasBridge::Render::CaptureKey(
						Pair.Key.RootBranchName.ToString(), Pair.Key.SubResourceName));
					return Rank ? *Rank : MAX_int32;
				};
				OrderedCaptures.StableSort([&CaptureRank](const FCapturePair& A, const FCapturePair& B)
				{
					return CaptureRank(A) < CaptureRank(B);
				});

				for (FCapturePair* PairPtr : OrderedCaptures)
				{
					FCapturePair& Pair = *PairPtr;
					const FString BranchName = Pair.Key.RootBranchName.ToString();

					const FString SubName   = Pair.Key.SubResourceName.IsEmpty() ? FString() : Pair.Key.SubResourceName;
					const FString PassLabel = SubName.IsEmpty() ? BranchName : SubName;
					const FString SeenKey   = BranchName + TEXT("|") + PassLabel;

					if (SeenKeys.Contains(SeenKey))
					{
						continue;
					}
					SeenKeys.Add(SeenKey);

					// Build intrinsics JSON once we have image dimensions (same formula as ViewportCaptureAdapter).
					if (CameraIntrinsicsJson.IsEmpty())
					{
						const FIntPoint Sz      = Pair.Value->GetSize();
						const double    W       = Sz.X;
						const double    H       = Sz.Y;
						const double    FovH    = State->CameraFovH;
						const double    FovHRad = FovH * UE_PI / 180.0;
						const double    Aspect  = W / H;
						const double    FovVRad = 2.0 * FMath::Atan(FMath::Tan(FovHRad / 2.0) / Aspect);
						const double    Fx      = W / (2.0 * FMath::Tan(FovHRad / 2.0));
						const double    Fy      = H / (2.0 * FMath::Tan(FovVRad / 2.0));
						CameraIntrinsicsJson = FString::Printf(
							TEXT("{\"fov_h\":%.6f,\"fov_v\":%.6f,\"fx\":%.6f,\"fy\":%.6f,"
							     "\"cx\":%.6f,\"cy\":%.6f,\"width\":%d,\"height\":%d}"),
							FovH, FovVRad * (180.0 / UE_PI),
							Fx, Fy, (W - 1) / 2.0, (H - 1) / 2.0, Sz.X, Sz.Y);
					}
					const FString CameraJson = FString::Printf(
						TEXT("{\"transform\":%s,\"intrinsics\":%s}"),
						*CameraTransformJson, *CameraIntrinsicsJson);

					if (UE::UnrealCanvasBridge::Render::IsDepthCapture(BranchName, Pair.Key.SubResourceName))
					{
						// Write raw float depth (cm) as numpy .npy before the pass's image operators map it to 0-1.
						// Readable in Python with: depth_cm = np.load(path)
						TArray<uint8> NpyBytes;
						if (WriteDepthAsNpy(Pair.Value.Get(), NpyBytes))
						{
							const FString NpyFilePath = FPaths::Combine(TmpDir, TEXT("RawDepth.npy"));
							if (FFileHelper::SaveArrayToFile(NpyBytes, *NpyFilePath))
							{
								const FString AbsNpyPath = IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(*NpyFilePath);

								FJsonDomBuilder::FObject NpyAnnotations;
								NpyAnnotations.Set(TEXT("passName"), TEXT("RawDepth"));
								NpyAnnotations.Set(TEXT("subResourceName"), FString());
								NpyAnnotations.Set(TEXT("Camera"), CameraJson);

								FJsonDomBuilder::FObject NpyContent;
								NpyContent.Set(TEXT("type"), TEXT("text"));
								NpyContent.Set(TEXT("text"), AbsNpyPath);
								NpyContent.Set(TEXT("annotations"), NpyAnnotations);
								ContentArray.Add(NpyContent);
							}
						}
					}

					// The memory output node keeps the pass's pixels as rendered, so apply its image operators here,
					// as MRG's PNG output would. The offline branches carry no sample state.
					if (const UE::MovieGraph::FMovieGraphSampleState* SampleState = Pair.Value->GetPayload<UE::MovieGraph::FMovieGraphSampleState>())
					{
						TArray<FPixelPreProcessor> Operations;
						constexpr bool bPngStoresFloats = false;
						UE::MovieGraph::AddImageOperations(*SampleState, bPngStoresFloats, Operations);
						for (const FPixelPreProcessor& Operation : Operations)
						{
							Operation(Pair.Value.Get());
						}
					}

					TArray<uint8> PngBytes;
					if (!ConvertPixelDataToPng(Pair.Value.Get(), PngBytes))
					{
						UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Failed to convert pass %ls to PNG.", *PassLabel);
						continue;
					}

					const FString FilePath = FPaths::Combine(TmpDir, PassLabel + TEXT(".png"));
					if (!FFileHelper::SaveArrayToFile(PngBytes, *FilePath))
					{
						UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Failed to write %ls", *FilePath);
						continue;
					}

					const FString AbsPath = IFileManager::Get().ConvertToAbsolutePathForExternalAppForRead(*FilePath);

					FJsonDomBuilder::FObject Annotations;
					Annotations.Set(TEXT("passName"), PassLabel);
					// (branchName, subResourceName) is the capture's identity key for the
					// frontend's pin binding. Deliberately NOT set on the
					// RawDepth npy above: that synthesized pseudo-pass binds by exact pin
					// name, and stamping it with the depth capture's identity would
					// collide with the depth PNG's key.
					Annotations.Set(TEXT("branchName"), BranchName);
					Annotations.Set(TEXT("subResourceName"), Pair.Key.SubResourceName);
					Annotations.Set(TEXT("Camera"), CameraJson);
					if (!SpatialAnnotationsJson.IsEmpty())
					{
						Annotations.Set(TEXT("spatial_annotations"), SpatialAnnotationsJson);
					}
					// Scene-state blob path for object repositioning. Empty
					// when capture failed; the frontend treats "" as "no captured state".
					Annotations.Set(TEXT("sceneStateBlobPath"), State->SceneStateBlobPath);

					FJsonDomBuilder::FObject TextContent;
					TextContent.Set(TEXT("type"), TEXT("text"));
					TextContent.Set(TEXT("text"), AbsPath);
					TextContent.Set(TEXT("annotations"), Annotations);
					ContentArray.Add(TextContent);
				}

				if (ContentArray.Num() == 0)
				{
					State->OnComplete(UE::ModelContextProtocol::MakeErrorResult(
						TEXT("Render captured data but all passes failed PNG conversion.")));
					return;
				}

				FJsonDomBuilder::FObject FinalResult;
				FinalResult.Set(TEXT("content"), ContentArray);
				State->OnComplete(FModelContextProtocolToolResult(FinalResult.AsJsonObject().ToSharedPtr()));
			});
		});
	});
}

// ---------------------------------------------------------------------------
// FUnrealCanvasSequenceRenderTool helpers
// ---------------------------------------------------------------------------

namespace UE::UnrealCanvasBridge::Private
{
	/**
	 * Resolve the target Level Sequence. If SequencePath is non-empty, load it
	 * from the asset registry; otherwise fall back to whatever is open in the
	 * Sequencer tab — matches MRG Quick Render's CurrentSequence mode (see
	 * MovieGraphQuickRender.cpp GetCurrentLevelSequenceOrWarn). On failure,
	 * returns nullptr and populates OutError with a user-facing message.
	 */
	static ULevelSequence* ResolveLevelSequence(const FString& SequencePath, FString& OutError)
	{
		if (!SequencePath.IsEmpty())
		{
			TSoftObjectPtr<ULevelSequence> SoftSeq{FSoftObjectPath{SequencePath}};
			ULevelSequence* Loaded = SoftSeq.LoadSynchronous();
			if (!Loaded)
			{
				OutError = FString::Printf(TEXT("Could not load Level Sequence at '%s'."), *SequencePath);
			}
			return Loaded;
		}

		ULevelSequence* Current = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence();
		if (!Current)
		{
			OutError = TEXT("No SequencePath was supplied and no Level Sequence is currently open in Sequencer. "
				"Either pass a SequencePath parameter or open the sequence you want to render in Sequencer first.");
		}
		return Current;
	}


	/** One on-disk frame stream: everything sharing a filename pattern in a branch dir. */
	struct FFrameStream
	{
		FString Pattern;
		int32 FrameCount = 0;
		// Lowest frame number observed in the stream's filenames. Sequences don't have
		// to start at 0, and ffmpeg's image2 demuxer only
		// auto-detects starts in the 0-4 range, so the consumer must be told.
		int32 StartFrame = 0;
	};

	/**
	 * Enumerate rendered branch directories and build the MCP tool result.
	 *
	 * Each branch directory contains the PNG frames written by the spliced
	 * PNG output node -- the render-layer (beauty) stream and/or one stream
	 * per post-process material, distinguished only by filename (MRG resolves
	 * {layer_name} to a value we can't predict from this side, so we observe rather
	 * than guess). Frames are grouped into streams by their derived printf-style
	 * pattern, and each stream is emitted as its own content entry with a correct
	 * per-stream frameCount/filePattern/startFrame, so a multi-capture branch never
	 * collapses into one entry with an arbitrary stream's pattern and a summed frame count.
	 *
	 * Streams are attributed to captures via `ExpectedCaptures` (the static enumeration
	 * the config was rendered with): a PPM stream's pattern embeds its sub-resource as
	 * a dot-delimited segment ({renderer_sub_name} in SteerPpmOutputToPerBranchDirs'
	 * format), the leftover stream is the beauty output. Attributed entries carry the
	 * (branchName, subResourceName) identity pair. passName equals the capture's pin
	 * name under the collision-aware rule (see PinNameForCapture in the body): bare
	 * branch for beauty and single-capture branches (exactly today's value, so
	 * existing pins keep binding), bare sub-resource for a multi-capture branch's
	 * PPMs unless the sub collides across the set, `<branch>.<subResource>` then.
	 * A stream matching no expected capture is emitted without the identity pair
	 * (the frontend surfaces it as drift).
	 *
	 * No Camera annotation on sequence output: MRG renders the Level Sequence's bound
	 * camera (Camera Cuts track, CineCamera bindings, etc.), not the editor viewport,
	 * so any single pose we sampled here would be misleading for non-trivial sequences.
	 * A real implementation would need to return a per-frame camera curve; revisit when
	 * a consumer actually needs it.
	 *
	 * Returns an error result if no branch directory contained any frames.
	 */
	static FModelContextProtocolToolResult BuildSequenceRenderResult(
		const TArray<FString>& BranchNames,
		const FString& OutputDir,
		float Fps,
		const FString& SequenceName,
		const TMap<FString, FExpectedBranchCaptures>& ExpectedCaptures)
	{
		// Collision-aware pin naming (spec Decision 5 rev 3), mirroring the
		// frontend's capturePinName over the SAME enumeration — passName must
		// equal the pin name Sync derives, or name-keyed binding breaks:
		// beauty (empty sub) and single-capture branches are the bare branch;
		// a multi-capture branch's PPM takes its bare sub-resource name unless
		// that sub appears on more than one capture anywhere in the set or
		// shadows a branch name, in which case it is branch-qualified.
		// (TSet/TMap<FString> fold case, matching the frontend's deliberately
		// case-insensitive uniqueness rule.)
		TSet<FString> NamingBranches(BranchNames);
		TMap<FString, int32> NamingSubCounts;
		TMap<FString, int32> NamingCaptureCounts;
		for (const TPair<FString, FExpectedBranchCaptures>& ExpectedPair : ExpectedCaptures)
		{
			NamingBranches.Add(ExpectedPair.Key);
			NamingCaptureCounts.Add(ExpectedPair.Key,
				ExpectedPair.Value.PpmSubs.Num() + (ExpectedPair.Value.BeautySub.IsSet() ? 1 : 0));
			if (ExpectedPair.Value.BeautySub.IsSet() && !ExpectedPair.Value.BeautySub->IsEmpty())
			{
				++NamingSubCounts.FindOrAdd(*ExpectedPair.Value.BeautySub);
			}
			for (const FString& Sub : ExpectedPair.Value.PpmSubs)
			{
				if (!Sub.IsEmpty())
				{
					++NamingSubCounts.FindOrAdd(Sub);
				}
			}
		}
		const auto PinNameForCapture = [&NamingBranches, &NamingSubCounts, &NamingCaptureCounts](
			const FString& InBranch, const FString& InSub) -> FString
		{
			if (InSub.IsEmpty() || NamingCaptureCounts.FindRef(InBranch) <= 1)
			{
				return InBranch;
			}
			const bool bUnique = NamingSubCounts.FindRef(InSub) == 1 && !NamingBranches.Contains(InSub);
			return bUnique ? InSub : InBranch + TEXT(".") + InSub;
		};

		FJsonDomBuilder::FArray ContentArray;
		for (const FString& Branch : BranchNames)
		{
			const FString BranchDir = FPaths::Combine(OutputDir, Branch);
			if (!IFileManager::Get().DirectoryExists(*BranchDir))
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Expected branch directory missing: %ls", *BranchDir);
				continue;
			}

			// -- Group the directory's PNGs into streams by derived pattern --
			TMap<FString, FFrameStream> Streams;
			IFileManager::Get().IterateDirectory(*BranchDir,
				[&Streams](const TCHAR* Filename, bool bIsDirectory) -> bool
			{
				const FString Clean = FPaths::GetCleanFilename(Filename);
				if (bIsDirectory || !Clean.EndsWith(TEXT(".png"), ESearchCase::IgnoreCase))
				{
					return true;
				}
				// One walk yields both: the pattern (digit run → %0Nd) and the frame
				// number (that digit run's value), agreeing by construction.
				int32 FrameNumber = 0;
				const FString Pattern = UE::UnrealCanvasBridge::Render::DeriveFramePattern(Clean, &FrameNumber);
				FFrameStream& Stream = Streams.FindOrAdd(Pattern);
				if (Stream.FrameCount == 0)
				{
					Stream.Pattern = Pattern;
					Stream.StartFrame = FrameNumber;
				}
				else
				{
					Stream.StartFrame = FMath::Min(Stream.StartFrame, FrameNumber);
				}
				++Stream.FrameCount;
				return true;
			});

			if (Streams.IsEmpty())
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] Branch '%ls' produced no PNG frames.", *Branch);
				continue;
			}

			// -- Attribute streams to expected captures --
			const FExpectedBranchCaptures* Expected = ExpectedCaptures.Find(Branch);
			const bool bBranchHasOneStream = Streams.Num() == 1;

			const auto EmitStream = [&](const FFrameStream& Stream, const FString* SubResource)
			{
				FJsonDomBuilder::FObject Annotations;
				// Attributed streams take the capture's pin name (PinNameForCapture
				// above). An unattributed stream in a MULTI-stream branch is
				// qualified by its pattern stem instead — sharing the bare name
				// with the beauty entry would collide in the frontend's
				// passName-keyed video map.
				FString PassName;
				if (SubResource)
				{
					PassName = PinNameForCapture(Branch, *SubResource);
				}
				else if (bBranchHasOneStream)
				{
					PassName = Branch;
				}
				else
				{
					FString Stem = Stream.Pattern;
					const int32 TokenIdx = Stem.Find(TEXT("%0"));
					if (TokenIdx != INDEX_NONE)
					{
						Stem.LeftInline(TokenIdx);
					}
					Stem.RemoveFromEnd(TEXT("."));
					PassName = Branch + TEXT(".") + Stem;
				}
				Annotations.Set(TEXT("passName"), PassName);
				if (SubResource)
				{
					Annotations.Set(TEXT("branchName"), Branch);
					Annotations.Set(TEXT("subResourceName"), *SubResource);
				}
				Annotations.Set(TEXT("frameCount"), Stream.FrameCount);
				Annotations.Set(TEXT("fps"), Fps);
				Annotations.Set(TEXT("filePattern"), Stream.Pattern);
				Annotations.Set(TEXT("startFrame"), Stream.StartFrame);
				Annotations.Set(TEXT("sequenceName"), SequenceName);

				FJsonDomBuilder::FObject TextContent;
				TextContent.Set(TEXT("type"), TEXT("text"));
				TextContent.Set(TEXT("text"), BranchDir);
				TextContent.Set(TEXT("annotations"), Annotations);
				ContentArray.Add(TextContent);
			};

			// PPM streams match their sub-resource as a dot-delimited pattern
			// segment; expected order keeps the emit order stable across renders.
			// Attribution is decoupled from emission because emit order is
			// user-visible: the frontend's pass switcher follows content order and
			// defaults to the first entry, so beauty must lead the branch — but
			// beauty is attributed LAST, as the stream nothing else claimed.
			TArray<const FFrameStream*> Unmatched;
			for (TPair<FString, FFrameStream>& Pair : Streams)
			{
				Unmatched.Add(&Pair.Value);
			}
			TArray<TPair<const FFrameStream*, const FString*>> PpmMatches;
			if (Expected)
			{
				for (const FString& SubResource : Expected->PpmSubs)
				{
					if (SubResource.IsEmpty())
					{
						continue;
					}
					const FString Segment = TEXT(".") + SubResource + TEXT(".");
					const int32 Idx = Unmatched.IndexOfByPredicate(
						[&Segment](const FFrameStream* S) { return S->Pattern.Contains(Segment); });
					if (Idx != INDEX_NONE)
					{
						PpmMatches.Emplace(Unmatched[Idx], &SubResource);
						Unmatched.RemoveAt(Idx);
					}
				}
			}
			// The leftover stream is the beauty output when the enumeration expects one —
			// its sub-resource (the renderer's RendererSubName, default "beauty") names
			// the capture but never appears in its filenames, so it can only be the
			// stream nothing else claimed. Failing that, a single-stream branch with a
			// single expected PPM is that capture (identity survives even when the
			// sub-resource never made it into the filename).
			const FFrameStream* BeautyStream = nullptr;
			if (Unmatched.Num() == 1 && Expected)
			{
				if (Expected->BeautySub.IsSet())
				{
					BeautyStream = Unmatched[0];
					Unmatched.Empty();
				}
				else if (bBranchHasOneStream && Expected->PpmSubs.Num() == 1)
				{
					PpmMatches.Emplace(Unmatched[0], &Expected->PpmSubs[0]);
					Unmatched.Empty();
				}
			}
			if (BeautyStream)
			{
				EmitStream(*BeautyStream, &Expected->BeautySub.GetValue());
			}
			for (const TPair<const FFrameStream*, const FString*>& Match : PpmMatches)
			{
				EmitStream(*Match.Key, Match.Value);
			}
			// Anything still unmatched is drift between the enumeration and the render:
			// emit it without the identity pair so no wire data is lost, and let the
			// frontend surface it.
			for (const FFrameStream* Stream : Unmatched)
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning,
					"[UnrealCanvasBridge] Branch '%ls': frame stream '%ls' matches no expected capture.",
					*Branch, *Stream->Pattern);
				EmitStream(*Stream, nullptr);
			}
		}

		if (ContentArray.Num() == 0)
		{
			return UE::ModelContextProtocol::MakeErrorResult(
				TEXT("Sequence render finished but no branch directories contained PNG frames. Check the Output Log."));
		}

		FJsonDomBuilder::FObject FinalResult;
		FinalResult.Set(TEXT("content"), ContentArray);
		return FModelContextProtocolToolResult(FinalResult.AsJsonObject().ToSharedPtr());
	}

	/**
	 * Shared render half, now `UE::UnrealCanvasBridge::Render::RenderSequenceAsync` in the UnrealCanvasRender module.
	 *
	 * It moved because the Canvas node editor needs the identical render and could not have it: every
	 * exit built an MCP tool result, so the only thing able to render a sequence was an MCP tool. The
	 * render now reports an `FSequenceRenderOutcome` -- where the frames landed -- and this stays behind
	 * as the MCP host's own way of describing that.
	 */
	static void RunGraphSequenceRender(
		ULevelSequence* SequenceToRender,
		TStrongObjectPtr<ULevelSequence> TransientKeepAlive,
		const FString& SequenceName,
		float CameraAspect,
		const TSharedPtr<FJsonObject>& Params,
		TSharedPtr<UE::UnrealCanvasBridge::Render::FRenderTicket> Ticket,
		const IModelContextProtocolTool::FResultCallback& OnComplete,
		int32 WarmUpFrames = 0,
		TStrongObjectPtr<ULevelSnapshot> SnapshotKeepAlive = TStrongObjectPtr<ULevelSnapshot>(),
		// Optional: the sub-section Sequencer is drilled into when rendering "the open
		// sequence". Only shots inside it render; the rest are masked off the job. Must
		// be a section of SequenceToRender's own hierarchy (pointer identity).
		UMovieSceneSubSection* FocusedSubSection = nullptr)
	{
		UE::UnrealCanvasBridge::Render::RenderSequenceAsync(
			SequenceToRender,
			MoveTemp(TransientKeepAlive),
			SequenceName,
			CameraAspect,
			Params,
			MoveTemp(Ticket),
			[OnComplete](const UE::UnrealCanvasBridge::Render::FSequenceRenderOutcome& Outcome)
			{
				if (!Outcome.bSucceeded)
				{
					OnComplete(UE::ModelContextProtocol::MakeErrorResult(Outcome.Error));
					return;
				}
				OnComplete(BuildSequenceRenderResult(
					Outcome.BranchNames, Outcome.OutputDir, Outcome.Fps, Outcome.SequenceName,
					Outcome.ExpectedCaptures));
			},
			// PNG frames: what both MCP tools have always produced, and what their JSON result
			// describes. The format only becomes a choice for callers that ask for one.
			UE::UnrealCanvasBridge::Render::ESequenceRenderFormat::PngFrames,
			WarmUpFrames,
			MoveTemp(SnapshotKeepAlive),
			FocusedSubSection);
	}
}

// ---------------------------------------------------------------------------
// FUnrealCanvasSequenceRenderTool
// ---------------------------------------------------------------------------
FString FUnrealCanvasSequenceRenderTool::GetDescription() const
{
	return TEXT("Renders a Level Sequence via Movie Render Graph and returns one directory path per capture (render layer and/or post-process material; single-capture branches return exactly one, as before). "
		"Annotations on each result include 'passName' (the capture's pin name: the branch label for beauty and single-capture branches, the sub-resource name for a multi-capture branch's "
		"materials, branch-qualified as '<branch>.<subResource>' only when the sub-resource collides across the preset), 'branchName' and 'subResourceName' "
		"(the capture identity, matching GetMRGPasses' 'captures'), 'frameCount', 'fps', 'filePattern' (printf-style, e.g. 'frame.%04d.png'), 'startFrame' (first frame number on disk — sequences "
		"need not start at 0), and 'sequenceName' (the resolved Level Sequence asset name; when Sequencer focus narrowed the render to one shot it is decorated as '<root> (<shot sequence>)', so do not parse it as a bare asset name). "
		"The configured MRG preset supplies the branch list, pass nodes (Deferred/Path Tracer/etc.), Render Layers, Post Process Materials, and variables. "
		"File placement is controlled by this tool: a PNG output node is spliced into every branch at runtime, the output directory is set per render, and both FileNameFormat and PPMFileNameFormat on each pass node are overridden so every PNG (beauty and PPM alike) lands in the branch's own subdirectory. "
		"Presets should therefore not depend on their own output-directory or filename conventions for branches intended to be consumed by Unreal Canvas. "
		"This call is asynchronous and may take minutes for long sequences.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSequenceRenderTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject SequencePathProp;
	SequencePathProp.Set(TEXT("type"), TEXT("string"));
	SequencePathProp.Set(TEXT("description"), TEXT("Optional. Unreal asset path to a ULevelSequence (e.g. '/Game/Sequences/MyShot.MyShot'). "
		"If omitted, the Level Sequence currently open in Sequencer is rendered; if the Sequencer view is drilled into a "
		"subsequence/shot, only that shot renders (evaluated in root context, so the parent's frame-range trim applies). "
		"An explicit SequencePath always renders the whole sequence, ignoring Sequencer focus."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("SequencePath"), SequencePathProp);
	Properties.Set(TEXT("PresetPath"), UE::UnrealCanvasBridge::Render::BuildPresetPathSchemaProp());
	Properties.Set(TEXT("Variables"), UE::UnrealCanvasBridge::Render::BuildVariablesSchemaProp());
	Properties.Set(TEXT("Resolution"), UE::UnrealCanvasBridge::Render::BuildResolutionSchemaProp());
	Properties.Set(TEXT("CameraSource"), UE::UnrealCanvasBridge::Render::BuildCameraSourceSchemaProp());
	Properties.Set(TEXT("ViewportLookFlags"), UE::UnrealCanvasBridge::Render::BuildViewportLookSchemaProp());
	Schema.Set(TEXT("properties"), Properties);

	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasSequenceRenderTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	FString SequencePath;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("SequencePath"), SequencePath);
	}

	// Hand the work to the shared serial render queue. The pump fires the closure
	// from a ticker (never re-entered mid-callback). FRenderTicket ensures the queue
	// is released no matter how the closure exits. The resolve + camera-override are
	// sequence-specific; everything past "render this final sequence" is shared with
	// the reposition tool via RunGraphSequenceRender.
	UE::UnrealCanvasBridge::Render::EnqueueRender(
		[SequencePath, Params, OnComplete]()
	{
		TSharedPtr<UE::UnrealCanvasBridge::Render::FRenderTicket> Ticket =
			MakeShared<UE::UnrealCanvasBridge::Render::FRenderTicket>();

		// -- Resolve the Level Sequence --
		FString ResolveError;
		ULevelSequence* LevelSequence = UE::UnrealCanvasBridge::Private::ResolveLevelSequence(SequencePath, ResolveError);
		if (!LevelSequence)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(ResolveError));
			return;
		}

		// -- Sequencer focus --
		// No explicit SequencePath means "render what's open in Sequencer" -- and when
		// the artist has drilled into a shot, that means the shot, not the whole root sequence.
		// The shot still renders in root context so the root sequence's frame-range trim on it
		// applies (opening the shot asset directly would lose that). An explicit
		// SequencePath is explicit intent: render all of it, ignore focus.
		UMovieSceneSubSection* FocusedSubSection = nullptr;
		FString FocusError;
		if (SequencePath.IsEmpty() && !UE::UnrealCanvasBridge::Render::GetFocusedSubSection(FocusedSubSection, FocusError))
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(FocusError));
			return;
		}

		// The user-facing source name is always the originally resolved Level Sequence
		// (never a transient camera-override clone), plus the focused shot's sequence
		// when focus narrows the render.
		FString SourceName = LevelSequence->GetName();
		if (FocusedSubSection)
		{
			SourceName = FString::Printf(TEXT("%s (%s)"),
				*LevelSequence->GetName(), *UE::UnrealCanvasBridge::Render::FocusedSequenceName(FocusedSubSection));
		}

		// -- Camera source --
		// "actor": a specific placed camera overrides the Camera Cuts (one aspect).
		// "Piloted" (viewport): render the whole timeline through the viewport's camera.
		// sequence cuts (default): render the authored cuts (mixed aspects → no conform).
		AActor* OverrideCameraActor = nullptr;
		bool bViewportPilot = false;
		UE::UnrealCanvasBridge::Render::FUnrealCanvasCameraSource CamSource;
		UE::UnrealCanvasBridge::Render::ParseCameraSource(Params, CamSource);
		bViewportPilot = CamSource.UsesViewportPilot();
		if (CamSource.UsesSpecificActor())
		{
			OverrideCameraActor = UE::UnrealCanvasBridge::Render::ResolveCameraActor(CamSource);
			if (!OverrideCameraActor)
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(FString::Printf(
					TEXT("CameraSource named a camera that isn't in the level (actorId='%ls', actorName='%ls'). "
					"Re-pick it from the node, or use the sequence's own cameras."),
					*CamSource.ActorId, *CamSource.ActorName)));
				return;
			}
		}

		// A single chosen camera (actor) or the viewport (Piloted) gives one aspect to
		// match; the sequence's own cuts may mix aspects, so leave it indeterminate.
		float CamAspect = 0.f;
		if (OverrideCameraActor)
		{
			CamAspect = UE::UnrealCanvasBridge::Render::ReadCameraActorAspect(OverrideCameraActor);
		}
		else if (bViewportPilot)
		{
			CamAspect = UE::UnrealCanvasBridge::Render::ReadActiveViewportCameraAspect();
		}

		// Build the transient override sequence whose Camera Cuts render the whole
		// timeline through one camera, when a camera source is chosen. Otherwise render
		// the sequence's authored cuts. The override clone is kept alive across the
		// render by OverrideKeepAlive (the Job's soft path resolves to it).
		ULevelSequence* SequenceToRender = LevelSequence;
		TStrongObjectPtr<ULevelSequence> OverrideKeepAlive;
		if (OverrideCameraActor || bViewportPilot)
		{
			ULevelSequence* OverrideSeq = OverrideCameraActor
				? UE::UnrealCanvasBridge::Render::BuildCameraOverrideSequence(LevelSequence, OverrideCameraActor)
				: UE::UnrealCanvasBridge::Render::BuildViewportCameraOverrideSequence(LevelSequence);
			if (!OverrideSeq)
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(bViewportPilot
					? TEXT("Could not build a viewport-camera override for the Piloted source. "
					  "Make sure a perspective level viewport is open, or pick a specific camera.")
					: TEXT("Failed to build a camera-override sequence for the chosen camera.")));
				return;
			}
			OverrideKeepAlive.Reset(OverrideSeq);
			SequenceToRender = OverrideSeq;

			// The clone replaced the authored Camera Cuts, so the per-shot focus mask
			// can't identify the focused shot in it (and its sections aren't the open
			// sequence's instances anyway). Same intent, different mechanism: trim the
			// clone's playback range to the focused shot's root-space range, computed
			// from the SOURCE sequence. Timeline geometry is preserved by the clone,
			// so root-space frames line up.
			if (FocusedSubSection)
			{
				TRange<FFrameNumber> FocusRange;
				if (!UE::UnrealCanvasBridge::Render::ComputeFocusedRootRange(LevelSequence, FocusedSubSection, FocusRange))
				{
					OnComplete(UE::ModelContextProtocol::MakeErrorResult(
						UE::UnrealCanvasBridge::Render::NoFocusedShotsError(FocusedSubSection, LevelSequence->GetName())));
					return;
				}
				UMovieScene* CloneScene = OverrideSeq->GetMovieScene();
				CloneScene->SetPlaybackRange(
					TRange<FFrameNumber>::Intersection(CloneScene->GetPlaybackRange(), FocusRange));
				// Focus is honored via the trim; skip the shot mask.
				FocusedSubSection = nullptr;
			}
		}

		UE::UnrealCanvasBridge::Private::RunGraphSequenceRender(
			SequenceToRender, MoveTemp(OverrideKeepAlive), SourceName,
			CamAspect, Params, MoveTemp(Ticket), OnComplete,
			/*WarmUpFrames=*/0, /*SnapshotKeepAlive=*/TStrongObjectPtr<ULevelSnapshot>(), FocusedSubSection);
	});
}

// ---------------------------------------------------------------------------
// FUnrealCanvasBuildAndRenderRepositionSequenceTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasBuildAndRenderRepositionSequenceTool::GetDescription() const
{
	return TEXT("Object repositioning: builds and renders a transient Level Sequence that moves each "
		"changed object from its ORIGINAL pose (captured as a serialized Level Snapshot blob at an earlier "
		"Viewport Render, supplied here as sceneStateBlobPath) to its CURRENT pose in the edited scene, while "
		"animating the camera from the saved render pose to the CURRENT viewport pose (so the clip can also "
		"re-frame the same scene from a new angle). Moved objects get an A→B transform track; added objects "
		"appear and removed objects disappear at the midpoint (re-spawned from the snapshot). A camera-only "
		"change (no object edits) is valid. The result is the same per-branch PNG frame-directory shape as "
		"TriggerSequenceRender. The Unreal Canvas object-reposition pipeline feeds the RGB clip + the previously-styled "
		"frame into a video generator and extracts the last frame as the updated styled frame. Asynchronous. "
		"Errors if the scene-state blob is missing/unreadable (re-run the Viewport Render to recapture).");
}

TSharedPtr<FJsonObject> FUnrealCanvasBuildAndRenderRepositionSequenceTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject SceneStateBlobPathProp;
	SceneStateBlobPathProp.Set(TEXT("type"), TEXT("string"));
	SceneStateBlobPathProp.Set(TEXT("description"), TEXT("Absolute path to the serialized Level Snapshot blob "
		"captured at the originating Viewport Render (the frontend caches it with the render result and supplies "
		"its path here). Required."));

	FJsonDomBuilder::FObject CameraPoseProp;
	CameraPoseProp.Set(TEXT("type"), TEXT("string"));
	CameraPoseProp.Set(TEXT("description"), TEXT("The Camera JSON from the originating render "
		"({ transform: { location, rotation }, intrinsics: { fov_h, width, height } }). This is the SAVED (start) "
		"pose: the reposition camera animates from it to the current editor-viewport pose, so the clip opens "
		"matching the styled frame and ends as if a fresh Viewport Render were taken from the camera's current "
		"spot. If the viewport hasn't moved, the camera stays put."));

	FJsonDomBuilder::FObject DurationProp;
	DurationProp.Set(TEXT("type"), TEXT("number"));
	DurationProp.Set(TEXT("description"), TEXT("Clip length in seconds. Default 4 (Seedance's minimum)."));

	FJsonDomBuilder::FObject FpsProp;
	FpsProp.Set(TEXT("type"), TEXT("number"));
	FpsProp.Set(TEXT("description"), TEXT("Frames per second. Default 24."));

	FJsonDomBuilder::FObject SaveSequenceProp;
	SaveSequenceProp.Set(TEXT("type"), TEXT("boolean"));
	SaveSequenceProp.Set(TEXT("description"), FString::Printf(TEXT("Persist the authored transient sequence under "
		"%s/RepositionSequence so it can be opened in Sequencer for inspection. Default false."), UE::UnrealCanvas::ExternalNames::GeneratedContentRoot));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("sceneStateBlobPath"), SceneStateBlobPathProp);
	Properties.Set(TEXT("cameraPose"), CameraPoseProp);
	Properties.Set(TEXT("durationSeconds"), DurationProp);
	Properties.Set(TEXT("fps"), FpsProp);
	Properties.Set(TEXT("saveSequence"), SaveSequenceProp);
	Properties.Set(TEXT("PresetPath"), UE::UnrealCanvasBridge::Render::BuildPresetPathSchemaProp());
	Properties.Set(TEXT("Variables"), UE::UnrealCanvasBridge::Render::BuildVariablesSchemaProp());
	Properties.Set(TEXT("Resolution"), UE::UnrealCanvasBridge::Render::BuildResolutionSchemaProp());
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("sceneStateBlobPath"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasBuildAndRenderRepositionSequenceTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	FString SceneStateBlobPath;
	FString CameraPose;
	double DurationSeconds = 4.0;
	double FpsD = 24.0;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("sceneStateBlobPath"), SceneStateBlobPath);
		Params->TryGetStringField(TEXT("cameraPose"), CameraPose);
		Params->TryGetNumberField(TEXT("durationSeconds"), DurationSeconds);
		Params->TryGetNumberField(TEXT("fps"), FpsD);
	}
	if (SceneStateBlobPath.IsEmpty())
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(
			TEXT("sceneStateBlobPath is required. It is the cached scene-state blob from the originating Viewport Render's result.")));
		return;
	}
	const int32 Fps = FMath::Clamp(FMath::RoundToInt(FpsD), 1, 240);
	if (DurationSeconds <= 0.0) { DurationSeconds = 4.0; }

	UE::UnrealCanvasBridge::Render::EnqueueRender(
		[SceneStateBlobPath, CameraPose, DurationSeconds, Fps, Params, OnComplete]()
	{
		TSharedPtr<UE::UnrealCanvasBridge::Render::FRenderTicket> Ticket =
			MakeShared<UE::UnrealCanvasBridge::Render::FRenderTicket>();

		// -- Deserialize the captured snapshot from the cached blob --
		ULevelSnapshot* Snapshot = UE::UnrealCanvasBridge::Render::LoadSceneSnapshotFromFile(SceneStateBlobPath);
		if (!Snapshot)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(
				TEXT("Could not load the captured scene state from the supplied blob. The cached scene-state file "
				"may be missing or unreadable. Re-run the Viewport Render that produced the styled frame, then retry.")));
			return;
		}
		// Root the freshly-deserialized snapshot across the diff + sequence authoring —
		// it's a NewObject with no other reference and would otherwise be GC-eligible.
		// After authoring it's MoveTemp'd into RunGraphSequenceRender so it stays rooted
		// for the whole async render too (the FSnapshotHold ring is a backstop, not the
		// guarantee — see SnapshotKeepAlive).
		TStrongObjectPtr<ULevelSnapshot> SnapshotHold(Snapshot);

		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("No editor world to diff against.")));
			return;
		}

		// -- Camera poses: A = the SAVED render pose (from the styled frame); B = the
		// CURRENT editor-viewport pose. The reposition camera animates A→B so the user
		// can re-aim the camera and the last frame matches a fresh viewport render. With
		// no live viewport, B falls back to A (frozen camera). --
		FVector  CamLoc = FVector::ZeroVector;
		FRotator CamRot = FRotator::ZeroRotator;
		float    CamFovH = 90.f;
		UE::UnrealCanvasBridge::Render::ParseCameraPose(CameraPose, CamLoc, CamRot, CamFovH);
		FVector  CamLocB = CamLoc;
		FRotator CamRotB = CamRot;
		if (GCurrentLevelEditingViewportClient)
		{
			CamLocB = GCurrentLevelEditingViewportClient->GetViewLocation();
			CamRotB = GCurrentLevelEditingViewportClient->GetViewRotation();
		}
		float CamAspect = 0.f;
		{
			TSharedPtr<FJsonObject> CamObj;
			TSharedRef<TJsonReader<>> R = TJsonReaderFactory<>::Create(CameraPose);
			if (FJsonSerializer::Deserialize(R, CamObj) && CamObj.IsValid())
			{
				const TSharedPtr<FJsonObject>* Intrinsics = nullptr;
				if (CamObj->TryGetObjectField(TEXT("intrinsics"), Intrinsics) && Intrinsics)
				{
					double W = 0.0, H = 0.0;
					(*Intrinsics)->TryGetNumberField(TEXT("width"), W);
					(*Intrinsics)->TryGetNumberField(TEXT("height"), H);
					if (W > 0.0 && H > 0.0) { CamAspect = static_cast<float>(W / H); }
				}
			}
		}

		// -- Author the transient A→B reposition sequence from the snapshot diff --
		int32 MovedCount = 0, AddedCount = 0, RemovedCount = 0;
		ULevelSequence* RepoSeq = UE::UnrealCanvasBridge::Render::BuildRepositionSequence(
			Snapshot, World, DurationSeconds, Fps, CamLoc, CamRot, CamFovH, CamLocB, CamRotB,
			MovedCount, AddedCount, RemovedCount);
		if (!RepoSeq)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult((MovedCount == 0 && AddedCount == 0 && RemovedCount == 0)
				? TEXT("Nothing to reposition: no objects were moved/added/removed AND the camera is still at the "
				  "saved pose. Either edit an object, or re-aim the viewport camera (to re-frame the same scene "
				  "from a new angle), then retry.")
				: TEXT("Failed to author the reposition sequence.")));
			return;
		}

		const FString SequenceName = FString::Printf(
			TEXT("Reposition (%d moved, %d added, %d removed)"), MovedCount, AddedCount, RemovedCount);
		UE_LOGF(LogUnrealCanvasBridge, Log,
			"[UnrealCanvasBridge] Reposition sequence: %d moved, %d added, %d removed.",
			MovedCount, AddedCount, RemovedCount);

		// Opt-in PER NODE (the repositionRender node's "Save sequence" toggle → the
		// saveSequence arg): persist the authored sequence to <GeneratedContentRoot>/RepositionSequence
		// so it can be opened in Sequencer and inspected (tracks, spawnables, keys). Off by
		// default; contained to this functionality, not a global setting. Best-effort; never
		// blocks the render.
		bool bSaveSequence = false;
		if (Params.IsValid()) { Params->TryGetBoolField(TEXT("saveSequence"), bSaveSequence); }
		if (bSaveSequence)
		{
			UE::UnrealCanvasBridge::Render::SaveSequenceForInspection(RepoSeq);
		}

		TStrongObjectPtr<ULevelSequence> KeepAlive(RepoSeq);
		UE::UnrealCanvasBridge::Private::RunGraphSequenceRender(
			RepoSeq, MoveTemp(KeepAlive), SequenceName, CamAspect, Params, MoveTemp(Ticket), OnComplete,
			// Settle the A→B possessables at their start (A) pose before frame 0 is
			// written, so the clip doesn't open with the live end-state ghosted in.
			/*WarmUpFrames=*/16,
			// Keep the snapshot (and its transient WP world) rooted for the whole render.
			MoveTemp(SnapshotHold));
	});
}

// ---------------------------------------------------------------------------
// FUnrealCanvasSaveSceneSnapshotTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasSaveSceneSnapshotTool::GetDescription() const
{
	return FString::Printf(TEXT("Save a captured scene-state Level Snapshot into the content browser. Pass the "
		"sceneStateBlobPath that an object-reposition-capable Viewport Render stamped on its result; "
		"the snapshot is loaded from that cached blob and saved as a Level Snapshot asset under "
		"%s/SceneState, where it can be inspected or APPLIED to recover the captured scene "
		"state (object positions). Returns the saved asset's object path."), UE::UnrealCanvas::ExternalNames::GeneratedContentRoot);
}

TSharedPtr<FJsonObject> FUnrealCanvasSaveSceneSnapshotTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject BlobProp;
	BlobProp.Set(TEXT("type"), TEXT("string"));
	BlobProp.Set(TEXT("description"), TEXT("Path to the cached scene-state blob (the sceneStateBlobPath "
		"from a Viewport Render's result that captured a Level Snapshot)."));

	FJsonDomBuilder::FObject DestProp;
	DestProp.Set(TEXT("type"), TEXT("string"));
	DestProp.Set(TEXT("description"), FString::Printf(TEXT("Optional default destination folder (long package path) for "
		"the save-as dialog. Default \"%s/SceneState\"."), UE::UnrealCanvas::ExternalNames::GeneratedContentRoot));

	FJsonDomBuilder::FObject NameProp;
	NameProp.Set(TEXT("type"), TEXT("string"));
	NameProp.Set(TEXT("description"), TEXT("Optional default asset name for the save-as dialog."));

	FJsonDomBuilder::FObject SkipProp;
	SkipProp.Set(TEXT("type"), TEXT("boolean"));
	SkipProp.Set(TEXT("description"), TEXT("If true, skip the save-as dialog and save straight to "
		"DestinationPath/AssetName (for automation). Default false — the user picks folder + name."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("sceneStateBlobPath"), BlobProp);
	Properties.Set(TEXT("DestinationPath"), DestProp);
	Properties.Set(TEXT("AssetName"), NameProp);
	Properties.Set(TEXT("SkipDialog"), SkipProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("sceneStateBlobPath"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasSaveSceneSnapshotTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	FString BlobPath;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("sceneStateBlobPath"), BlobPath) || BlobPath.IsEmpty())
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("sceneStateBlobPath is required.")));
		return;
	}
	// Seed the dialog defaults (overridable from params); a fresh GUID name avoids clobbering.
	FString DefaultPath = FString(UE::UnrealCanvas::ExternalNames::GeneratedContentRoot) / TEXT("SceneState");
	FString DefaultName = FString::Printf(TEXT("SceneState_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
	bool bSkipDialog = false;
	{
		FString P; if (Params->TryGetStringField(TEXT("DestinationPath"), P) && !P.IsEmpty()) { DefaultPath = P; }
		FString N; if (Params->TryGetStringField(TEXT("AssetName"), N) && !N.IsEmpty()) { DefaultName = N; }
		Params->TryGetBoolField(TEXT("SkipDialog"), bSkipDialog);
	}

	// The save-as dialog + SavePackage must run on the game thread.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[BlobPath, DefaultPath, DefaultName, bSkipDialog, OnComplete](float) -> bool
	{
		FString Folder = DefaultPath;
		FString Name = DefaultName;
		if (!bSkipDialog)
		{
			// Let the user pick the destination folder + asset name, exactly like ImportAsset.
			FSaveAssetDialogConfig SaveConfig;
			SaveConfig.DialogTitleOverride = FText::FromString(TEXT("Save Level Snapshot — Choose Destination"));
			SaveConfig.DefaultPath = DefaultPath;
			SaveConfig.DefaultAssetName = DefaultName;
			SaveConfig.ExistingAssetPolicy = ESaveAssetDialogExistingAssetPolicy::AllowButWarn;

			const FString ChosenObjectPath = IContentBrowserSingleton::Get().CreateModalSaveAssetDialog(SaveConfig);
			if (ChosenObjectPath.IsEmpty())
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Save cancelled by user.")));
				return false;
			}
			// CreateModalSaveAssetDialog returns an object path ("/Game/Foo/Bar.Bar"); split it.
			const FString PackageName = FPackageName::ObjectPathToPackageName(ChosenObjectPath);
			Folder = FPackageName::GetLongPackagePath(PackageName);
			Name = FPaths::GetBaseFilename(PackageName);
		}

		const FString ObjectPath = UE::UnrealCanvasBridge::Render::SaveSceneSnapshotAssetFromBlob(BlobPath, Folder, Name);
		if (ObjectPath.IsEmpty())
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(
				TEXT("Could not load or save the scene-state snapshot. The cached scene-state blob may be "
				"missing/unreadable, or the destination was invalid.")));
			return false;
		}
		OnComplete(UE::ModelContextProtocol::MakeTextResult(ObjectPath));
		return false;
	}));
}

// ---------------------------------------------------------------------------
// FUnrealCanvasStartViewportStreamTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasStartViewportStreamTool::GetDescription() const
{
	return TEXT("Starts streaming the Unreal Editor viewport over TCP. Frames are raw 8-bit "
		"RGBA bytes (W*H*4, tightly packed, row-major) — no codec on the realtime path. "
		"Each response starts with [proto:u8=0x02][proto_version:u8=2][frame_id:u32], "
		"then the color RGBA block [W:u32][H:u32][len:u32][rgba_bytes], then a flags byte "
		"signaling optional depth/normal/matte/annotations passes (same per-pass layout), "
		"the annotation JSON and, for a client that sent the hello byte 0xC1 after connecting, the camera block. "
		"Depth and world-space normals are enabled by default via enable_depth/enable_normal.");
}

TSharedPtr<FJsonObject> FUnrealCanvasStartViewportStreamTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject PortProp;
	PortProp.Set(TEXT("type"), TEXT("integer"));
	PortProp.Set(TEXT("description"), TEXT("TCP server port. Omit to use this editor instance's assigned viewport port (falls back to 9880)."));

	FJsonDomBuilder::FObject WidthProp;
	WidthProp.Set(TEXT("type"), TEXT("integer"));
	WidthProp.Set(TEXT("description"), TEXT("Output width in pixels: frames are the viewport's size, scaled down to fit when it is larger (default 512)"));

	FJsonDomBuilder::FObject HeightProp;
	HeightProp.Set(TEXT("type"), TEXT("integer"));
	HeightProp.Set(TEXT("description"), TEXT("Output height in pixels: frames are the viewport's size, scaled down to fit when it is larger (default 512)"));

	FJsonDomBuilder::FObject FpsProp;
	FpsProp.Set(TEXT("type"), TEXT("integer"));
	FpsProp.Set(TEXT("description"), TEXT("Target frames per second (default 30)"));

	FJsonDomBuilder::FObject ColorProp;
	ColorProp.Set(TEXT("type"), TEXT("boolean"));
	ColorProp.Set(TEXT("description"), TEXT("Capture color pass (default true)"));

	FJsonDomBuilder::FObject DepthProp;
	DepthProp.Set(TEXT("type"), TEXT("boolean"));
	DepthProp.Set(TEXT("description"), TEXT("Capture depth pass (default true)"));

	FJsonDomBuilder::FObject NormalProp;
	NormalProp.Set(TEXT("type"), TEXT("boolean"));
	NormalProp.Set(TEXT("description"), TEXT("Capture world-normal pass (default true)"));

	FJsonDomBuilder::FObject StencilProp;
	StencilProp.Set(TEXT("type"), TEXT("boolean"));
	StencilProp.Set(TEXT("description"), TEXT("Capture stencil matte pass (default false)"));

	FJsonDomBuilder::FObject SharedMemoryProp;
	SharedMemoryProp.Set(TEXT("type"), TEXT("boolean"));
	SharedMemoryProp.Set(TEXT("description"), TEXT("Also publish the color frames as SharedMemoryMedia GPU textures, "
		"for an Unreal process on the same machine. The result names them in 'shared_memory_name' (default false)"));

	FJsonDomBuilder::FObject ExactSizeProp;
	ExactSizeProp.Set(TEXT("type"), TEXT("boolean"));
	ExactSizeProp.Set(TEXT("description"), TEXT("In an editor that renders offscreen, also resize its window until the streamed viewport "
		"is exactly width x height, so frames need no scaling. A window someone can see is never resized. The result says "
		"whether it applies in 'exact_size' (default false)"));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("port"), PortProp);
	Properties.Set(TEXT("width"), WidthProp);
	Properties.Set(TEXT("height"), HeightProp);
	Properties.Set(TEXT("fps"), FpsProp);
	Properties.Set(TEXT("enable_color"), ColorProp);
	Properties.Set(TEXT("enable_depth"), DepthProp);
	Properties.Set(TEXT("enable_normal"), NormalProp);
	Properties.Set(TEXT("enable_stencil"), StencilProp);
	Properties.Set(TEXT("shared_memory"), SharedMemoryProp);
	Properties.Set(TEXT("exact_size"), ExactSizeProp);
	Schema.Set(TEXT("properties"), Properties);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasStartViewportStreamTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	// Default to this editor's per-instance viewport port (handed to the sidecar as
	// --viewport-port); 0/unassigned falls back to 9880. A valid explicit "port" (1-65535)
	// overrides.
	int32 Port = 9880;
	if (FUnrealCanvasBridgeModule* Mod = FModuleManager::GetModulePtr<FUnrealCanvasBridgeModule>(TEXT("UnrealCanvasBridge")))
	{
		if (const uint16 ModulePort = Mod->GetViewportStreamPort())
		{
			Port = static_cast<int32>(ModulePort);
		}
	}
	int32 Width = 512;
	int32 Height = 512;
	int32 Fps = 30;
	bool bEnableColor = true;
	bool bEnableDepth = true;
	bool bEnableNormal = true;
	bool bEnableStencil = false;
	bool bSharedMemory = false;
	bool bExactSize = false;

	if (Params.IsValid())
	{
		int32 Val;
		if (Params->TryGetNumberField(TEXT("port"),    Val) && Val > 0 && Val <= 65535)
		{
			Port    = Val;
		}
		if (Params->TryGetNumberField(TEXT("width"),   Val))
		{
			Width   = Val;
		}
		if (Params->TryGetNumberField(TEXT("height"),  Val))
		{
			Height  = Val;
		}
		if (Params->TryGetNumberField(TEXT("fps"),     Val))
		{
			Fps     = Val;
		}
		Params->TryGetBoolField(TEXT("enable_color"),   bEnableColor);
		Params->TryGetBoolField(TEXT("enable_depth"),   bEnableDepth);
		Params->TryGetBoolField(TEXT("enable_normal"),  bEnableNormal);
		Params->TryGetBoolField(TEXT("enable_stencil"), bEnableStencil);
		Params->TryGetBoolField(TEXT("shared_memory"),  bSharedMemory);
		Params->TryGetBoolField(TEXT("exact_size"),     bExactSize);
	}

	FUnrealCanvasViewportStreamer& Streamer = FUnrealCanvasViewportStreamer::Get();
	if (!Streamer.Start(Port, Width, Height, Fps, bEnableColor, bEnableDepth, bEnableNormal, bEnableStencil, bSharedMemory, bExactSize))
	{
		return UE::ModelContextProtocol::MakeErrorResult(
			FString::Printf(TEXT("Failed to start viewport stream on port %d: %s"), Port, *Streamer.GetStartError()));
	}

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("streaming"), true);
	Result.Set(TEXT("port"), Port);
	Result.Set(TEXT("width"), Width);
	Result.Set(TEXT("height"), Height);
	Result.Set(TEXT("fps"), Fps);
	Result.Set(TEXT("format"), TEXT("rgba"));
	Result.Set(TEXT("proto_version"), 1);
	Result.Set(TEXT("exact_size"), Streamer.SizesViewport());
	const FString SharedMemoryName = Streamer.GetSharedMemoryName();
	if (!SharedMemoryName.IsEmpty())
	{
		Result.Set(TEXT("shared_memory_name"), SharedMemoryName);
	}

	FString ResultText;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ResultText);
	FJsonSerializer::Serialize(Result.AsJsonObject(), Writer);
	return UE::ModelContextProtocol::MakeTextResult(ResultText);
}

// ---------------------------------------------------------------------------
// FUnrealCanvasSetViewportStreamFpsTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasSetViewportStreamFpsTool::GetDescription() const
{
	return TEXT("Changes how many frames a second the running viewport stream captures and sends, without restarting it: "
		"a client that needs fewer frames for a while (its picture shown from the shared GPU frames) asks for fewer, and the "
		"editor does less work. The shared frames ('shared_memory') stay at the editor's own rate. Refused when no stream "
		"runs. Returns {fps}, the rate now captured.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetViewportStreamFpsTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject FpsProp;
	FpsProp.Set(TEXT("type"), TEXT("integer"));
	FpsProp.Set(TEXT("description"), TEXT("Frames a second, 1 to 120."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("fps"), FpsProp);
	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("fps"));

	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	Schema.Set(TEXT("required"), Required);
	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSetViewportStreamFpsTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	int32 Fps = 0;
	if (!Params.IsValid() || !Params->TryGetNumberField(TEXT("fps"), Fps) || Fps < 1)
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("fps is required: frames a second, 1 to 120."));
	}
	FUnrealCanvasViewportStreamer& Streamer = FUnrealCanvasViewportStreamer::Get();
	if (!Streamer.SetFrameRate(Fps))
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("No viewport stream is running; StartViewportStream starts one."));
	}
	return UE::ModelContextProtocol::MakeTextResult(FString::Printf(TEXT("{\"fps\":%d}"), Streamer.GetFrameRate()));
}

// ---------------------------------------------------------------------------
// FUnrealCanvasStopViewportStreamTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasStopViewportStreamTool::GetDescription() const
{
	return TEXT("Stops the viewport streaming TCP server and disconnects all clients.");
}

FModelContextProtocolToolResult FUnrealCanvasStopViewportStreamTool::Run(const TSharedPtr<FJsonObject>& /*Params*/)
{
	FUnrealCanvasViewportStreamer& Streamer = FUnrealCanvasViewportStreamer::Get();
	const bool bWasStreaming = Streamer.IsStreaming();
	Streamer.Stop();

	FString ResultText = FString::Printf(TEXT("{\"streaming\":false,\"wasStopped\":%s}"),
		bWasStreaming ? TEXT("true") : TEXT("false"));
	return UE::ModelContextProtocol::MakeTextResult(ResultText);
}

// ---------------------------------------------------------------------------
// FUnrealCanvasPrintToLogTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasPrintToLogTool::GetDescription() const
{
	return TEXT("Prints a message to the Unreal Output Log. "
		"Optional 'verbosity' field accepts \"Log\" (default), \"Warning\", or \"Error\" "
		"to control the severity and color of the log entry.");
}

TSharedPtr<FJsonObject> FUnrealCanvasPrintToLogTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject MessageProp;
	MessageProp.Set(TEXT("type"), TEXT("string"));
	MessageProp.Set(TEXT("description"), TEXT("The message to print"));

	FJsonDomBuilder::FObject VerbosityProp;
	VerbosityProp.Set(TEXT("type"), TEXT("string"));
	VerbosityProp.Set(TEXT("description"), TEXT("Log severity: \"Log\" (default), \"Warning\", or \"Error\""));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("message"), MessageProp);
	Properties.Set(TEXT("verbosity"), VerbosityProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("message"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasPrintToLogTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	FString Message;
	FString Verbosity = TEXT("Log");

	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("message"), Message);
		Params->TryGetStringField(TEXT("verbosity"), Verbosity);
	}

	if (Verbosity == TEXT("Warning"))
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvas] %ls", *Message);
	}
	else if (Verbosity == TEXT("Error"))
	{
		UE_LOGF(LogUnrealCanvasBridge, Error, "[UnrealCanvas] %ls", *Message);
	}
	else
	{
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvas] %ls", *Message);
	}

	return UE::ModelContextProtocol::MakeTextResult(FString::Printf(TEXT("{\"ok\":true}")));
}

// ---------------------------------------------------------------------------
// Async imports
// ---------------------------------------------------------------------------

namespace UE::UnrealCanvasBridge::Import
{
	static bool AllImported(const TArray<TStrongObjectPtr<UAssetImportTask>>& Tasks)
	{
		return Algo::AllOf(Tasks, [](const TStrongObjectPtr<UAssetImportTask>& Task) { return Task->IsAsyncImportComplete(); });
	}

	/** Runs Tasks on Interchange's async path, then Then once every task's
	 *  import has run, so the editor keeps ticking through the import (a sync
	 *  Interchange import waits on the game thread). An import Interchange cannot
	 *  take, or one with a legacy factory, still runs synchronously, and Then
	 *  runs before this returns. Otherwise Then waits on the core ticker, so it
	 *  must hold whatever the import still reads (its source file). */
	static void RunImportTasks(const TArray<TStrongObjectPtr<UAssetImportTask>>& Tasks, TFunction<void()> Then)
	{
		TArray<UAssetImportTask*> RawTasks;
		for (const TStrongObjectPtr<UAssetImportTask>& Task : Tasks)
		{
			Task->bAsync = true;
			RawTasks.Add(Task.Get());
		}
		FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().ImportAssetTasks(RawTasks);
		if (AllImported(Tasks))
		{
			Then();
			return;
		}

		UE_LOGF(LogUnrealCanvasBridge, Verbose, "[UnrealCanvasImport] %ls imports in the background; finishing when it has run.", *Tasks[0]->Filename);
		// AssetTools' completion callback reads each task through a raw pointer,
		// and at exit the import still runs (the editor waits for it before
		// PreExit) after the core ticker and this continuation are gone: keep the
		// tasks rooted until their imports have run.
		for (const TStrongObjectPtr<UAssetImportTask>& Task : Tasks)
		{
			Task->AddToRoot();
			TrackAsyncImport(Task.Get());
		}
		struct FWait
		{
			double StartTime = FPlatformTime::Seconds();
			bool bWarned = false;
		};
		const TSharedRef<FWait> Wait = MakeShared<FWait>();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Tasks, Wait, Then = MoveTemp(Then)](float) -> bool
		{
			if (!AllImported(Tasks))
			{
				if (!Wait->bWarned && FPlatformTime::Seconds() - Wait->StartTime > 600.0)
				{
					Wait->bWarned = true;
					UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasImport] %ls has been importing for 10 minutes.", *Tasks[0]->Filename);
				}
				return true;
			}
			for (const TStrongObjectPtr<UAssetImportTask>& Task : Tasks)
			{
				Task->RemoveFromRoot();
			}
			Then();
			return false;
		}), 0.05f);
	}
}

// ---------------------------------------------------------------------------
// FUnrealCanvasImportAssetTool
// ---------------------------------------------------------------------------

namespace UE::UnrealCanvasBridge::Import
{
	/** ImportAsset destinations (folder/name) with imports that have not run
	 *  yet, and how many, so a second call that may not overwrite sees them as
	 *  taken. */
	static TMap<FString, int32> GDestinationsInFlight;

	/** Names the folder a Replace moves the prior import's materials and textures into. */
	static const TCHAR* MovedAsideFolderPrefix = TEXT("_UnrealCanvasReplaced_");

	/** A replaced import's materials and textures, moved out of the way of the import replacing it. */
	struct FMovedAside
	{
		struct FMovedAsset
		{
			TWeakObjectPtr<UObject> Asset;
			FString PackagePath;
			FString Name;

			/** Where the asset was before it moved. */
			FString ObjectPath() const
			{
				return FString::Printf(TEXT("%s/%s.%s"), *PackagePath, *Name, *Name);
			}
		};

		FString Root;
		TArray<FMovedAsset> Assets;
	};

	/** Whether nothing is at ObjectPath, not even a redirector a rename left there. */
	static bool IsObjectPathFree(const FString& ObjectPath)
	{
		const IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		return !StaticFindObject(UObject::StaticClass(), nullptr, *ObjectPath) && !Registry.GetAssetByObjectPath(FSoftObjectPath(ObjectPath)).IsValid();
	}

	/**
	 * Renames assets in and out of the moved-aside folder without leaving redirectors.
	 *
	 * A redirector at an old path would block the import there (the asset in a collection, a
	 * referencer that could not be saved), and a reference the rename could not update should
	 * find whatever takes the asset's place.
	 */
	static void RenameWithoutRedirectors(const TArray<FAssetRenameData>& Renames)
	{
		IConsoleVariable* CreateRedirectors = IConsoleManager::Get().FindConsoleVariable(TEXT("AssetTools.CreateRedirectors"));
		const int32 PreviousValue = CreateRedirectors ? CreateRedirectors->GetInt() : 1;
		if (CreateRedirectors)
		{
			CreateRedirectors->Set(0, ECVF_SetByCode);
		}
		ON_SCOPE_EXIT
		{
			if (CreateRedirectors)
			{
				CreateRedirectors->Set(PreviousValue, ECVF_SetByCode);
			}
		};
		FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().RenameAssets(Renames);
	}

	static TArray<UObject*> FindDirectReferences(UObject* Object)
	{
		TArray<UObject*> References;
		FReferenceFinder Finder(References, /*InOuter*/ nullptr, /*bInRequireDirectOuter*/ true, /*bInShouldIgnoreArchetype*/ true);
		Finder.FindReferences(Object);
		return References;
	}

	/**
	 * The moved-aside assets something outside them still uses, and what those use in turn.
	 *
	 * A use is a saved hard one in a package that is not loaded and a saved soft one anywhere
	 * (the asset registry), or anything that holds the asset in memory, which covers loaded
	 * packages whether saved or not. One scan of memory serves every asset.
	 */
	static TSet<UObject*> FindStillUsed(const TArray<UObject*>& MovedObjects)
	{
		const TSet<UObject*> MovedSet(MovedObjects);
		TSet<const UPackage*> MovedPackages;
		TSet<FName> MovedPackageNames;
		for (const UObject* Object : MovedObjects)
		{
			MovedPackages.Add(Object->GetPackage());
			MovedPackageNames.Add(Object->GetPackage()->GetFName());
		}

		TSet<UObject*> Used;
		const IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		for (UObject* Object : MovedObjects)
		{
			// The scan of memory below sees a loaded package's hard references but no soft ones.
			TArray<FName> HardReferencers;
			TArray<FName> SoftReferencers;
			Registry.GetReferencers(Object->GetPackage()->GetFName(), HardReferencers, UE::AssetRegistry::EDependencyCategory::Package, UE::AssetRegistry::EDependencyQuery::Hard);
			Registry.GetReferencers(Object->GetPackage()->GetFName(), SoftReferencers, UE::AssetRegistry::EDependencyCategory::Package, UE::AssetRegistry::EDependencyQuery::Soft);
			const bool bUsedUnloaded = Algo::AnyOf(HardReferencers, [](const FName Referencer)
			{
				return !FindPackage(nullptr, *Referencer.ToString());
			});
			const bool bUsedSoftly = Algo::AnyOf(SoftReferencers, [&MovedPackageNames](const FName Referencer)
			{
				return !MovedPackageNames.Contains(Referencer);
			});
			if (bUsedUnloaded || bUsedSoftly)
			{
				Used.Add(Object);
			}
		}

		const auto AddDirectUses = [&MovedSet, &Used](UObject* Referencer)
		{
			for (UObject* Referenced : FindDirectReferences(Referencer))
			{
				if (MovedSet.Contains(Referenced))
				{
					Used.Add(Referenced);
				}
			}
		};
		TSet<UObject*> TransientReferencers;
		for (UObject* Referencer : FReferencerFinder::GetAllReferencers(MovedObjects, &MovedSet, EReferencerFinderFlags::SkipWeakReferences))
		{
			const UPackage* Package = Referencer->GetPackage();
			if (!Package || MovedPackages.Contains(Package))
			{
				continue;
			}
			if (Package == GetTransientPackage())
			{
				TransientReferencers.Add(Referencer);
			}
			else
			{
				AddDirectUses(Referencer);
			}
		}
		// A transient object counts when something outside holds it (a dynamic material
		// instance on a placed component), not when only other transient objects do (caches).
		if (!TransientReferencers.IsEmpty())
		{
			TSet<UObject*> Ignored = TransientReferencers;
			Ignored.Append(MovedSet);
			TSet<UObject*> HeldOutside;
			for (UObject* Holder : FReferencerFinder::GetAllReferencers(TransientReferencers, &Ignored, EReferencerFinderFlags::SkipWeakReferences))
			{
				const UPackage* Package = Holder->GetPackage();
				if (Package && Package != GetTransientPackage() && !MovedPackages.Contains(Package))
				{
					for (UObject* Held : FindDirectReferences(Holder))
					{
						if (TransientReferencers.Contains(Held))
						{
							HeldOutside.Add(Held);
						}
					}
				}
			}
			for (UObject* Referencer : HeldOutside)
			{
				AddDirectUses(Referencer);
			}
		}

		// What a used one uses stays too: a material's textures.
		TArray<UObject*> Pending = Used.Array();
		while (!Pending.IsEmpty())
		{
			for (UObject* Referenced : FindDirectReferences(Pending.Pop()))
			{
				if (MovedSet.Contains(Referenced) && !Used.Contains(Referenced))
				{
					Used.Add(Referenced);
					Pending.Add(Referenced);
				}
			}
		}
		return Used;
	}

	/** Deletes the moved-aside assets nothing else uses once the import succeeded, else moves back those whose names are still free. */
	static void SettleMovedAside(const FMovedAside& Moved, bool bImported)
	{
		UEditorAssetSubsystem* EditorAssets = GEditor ? GEditor->GetEditorSubsystem<UEditorAssetSubsystem>() : nullptr;
		if (!EditorAssets)
		{
			return;
		}
		if (!bImported)
		{
			// A failed import left the names free, unless it got as far as making some. A
			// redirector to the asset itself does not count.
			TArray<FAssetRenameData> Renames;
			for (const FMovedAside::FMovedAsset& Entry : Moved.Assets)
			{
				const UObjectRedirector* Redirector = FindObject<UObjectRedirector>(nullptr, *Entry.ObjectPath());
				if (Entry.Asset.IsValid() && (IsObjectPathFree(Entry.ObjectPath()) || (Redirector && Redirector->DestinationObject == Entry.Asset.Get())))
				{
					FAssetRenameData RenameData;
					RenameData.Asset = Entry.Asset;
					RenameData.NewPackagePath = Entry.PackagePath;
					RenameData.NewName = Entry.Name;
					Renames.Add(MoveTemp(RenameData));
				}
			}
			if (!Renames.IsEmpty())
			{
				RenameWithoutRedirectors(Renames);
			}
		}
		else
		{
			// One that something outside the folder still uses stays (an actor's override
			// material, another material's texture), and so does what it uses: deleting it
			// would clear those references.
			TArray<UObject*> MovedObjects;
			for (const FMovedAside::FMovedAsset& Entry : Moved.Assets)
			{
				if (Entry.Asset.IsValid())
				{
					MovedObjects.Add(Entry.Asset.Get());
				}
			}
			const TSet<UObject*> StillUsed = FindStillUsed(MovedObjects);
			const TArray<UObject*> Unused = MovedObjects.FilterByPredicate([&StillUsed](const UObject* Object)
			{
				return !StillUsed.Contains(Object);
			});
			if (!Unused.IsEmpty())
			{
				EditorAssets->DeleteLoadedAssets(Unused);
			}
			if (!StillUsed.IsEmpty())
			{
				UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasImport] Overwrite: %d replaced material(s) or texture(s) are still used elsewhere, so they stay in %ls.", StillUsed.Num(), *Moved.Root);
			}
		}
		if (!EditorAssets->DoesDirectoryContainAssets(Moved.Root, /*bRecursive*/ true))
		{
			EditorAssets->DeleteDirectory(Moved.Root);
		}
		else if (!bImported)
		{
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasImport] Overwrite: some of the prior import's materials or textures could not move back from %ls.", *Moved.Root);
		}
	}

	/**
	 * Moves the materials and textures among PriorAssets under a folder of their own.
	 *
	 * A mesh import keeps an existing material or texture of the same name (Interchange
	 * overwrites one only on its own reimport), so a different model would wear the replaced
	 * import's. Moved aside, the import makes new ones. SettleMovedAside deletes the old ones
	 * once the import succeeds (unless something else still uses them), or moves them back.
	 */
	static TSharedPtr<FMovedAside> MoveAside(const FString& PriorImportFolder, const TArray<FAssetData>& PriorAssets)
	{
		const TSharedRef<FMovedAside> Moved = MakeShared<FMovedAside>();
		Moved->Root = PriorImportFolder / (MovedAsideFolderPrefix + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8));
		TArray<FAssetRenameData> Renames;
		for (const FAssetData& Prior : PriorAssets)
		{
			// The class from the registry first: loading a stale asset would keep it from the
			// sweep of the prior import's unloaded leftovers.
			if (!Prior.IsInstanceOf(UMaterialInterface::StaticClass()) && !Prior.IsInstanceOf(UTexture::StaticClass()))
			{
				continue;
			}
			UObject* Asset = Prior.GetAsset();
			if (!Asset)
			{
				continue;
			}
			const FString PackagePath = Prior.PackagePath.ToString();
			FString RelativePath = PackagePath;
			RelativePath.RemoveFromStart(PriorImportFolder);
			Moved->Assets.Add({ Asset, PackagePath, Prior.AssetName.ToString() });

			FAssetRenameData RenameData;
			RenameData.Asset = Asset;
			RenameData.NewPackagePath = Moved->Root + RelativePath;
			RenameData.NewName = Prior.AssetName.ToString();
			Renames.Add(MoveTemp(RenameData));
		}
		if (Renames.IsEmpty())
		{
			return nullptr;
		}
		RenameWithoutRedirectors(Renames);

		const FString RootPrefix = Moved->Root + TEXT("/");
		const int32 NumToMove = Moved->Assets.Num();
		Moved->Assets.RemoveAll([&RootPrefix](const FMovedAside::FMovedAsset& Entry)
		{
			return !Entry.Asset.IsValid() || !Entry.Asset->GetPathName().StartsWith(RootPrefix);
		});
		// Still a redirector at an old path (the setting could not be changed) blocks the import there.
		const bool bPathsFree = Algo::AllOf(Moved->Assets, [](const FMovedAside::FMovedAsset& Entry)
		{
			return IsObjectPathFree(Entry.ObjectPath());
		});
		if (Moved->Assets.Num() < NumToMove || !bPathsFree)
		{
			// All or none: a material left in place still uses the textures that moved, and
			// deleting them would strip it. Put back what moved; the import reuses them as before.
			SettleMovedAside(*Moved, /*bImported*/ false);
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasImport] Overwrite: some materials or textures under %ls could not move, so the new import reuses them.", *PriorImportFolder);
			return nullptr;
		}
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasImport] Overwrite: moved %d material(s) and texture(s) of the prior import to %ls.", Moved->Assets.Num(), *Moved->Root);
		return Moved;
	}
}

FString FUnrealCanvasImportAssetTool::GetDescription() const
{
	return TEXT("Imports a file (e.g. a .glb or .fbx mesh) into the Unreal Engine content browser. "
		"By default the user picks a destination folder and asset name via a save-as dialog; "
		"pass SkipDialog=true to import non-interactively using the supplied DestinationPath and AssetName. "
		"Pass MeshType=\"Skeletal\" to import a rigged GLB or FBX as a USkeletalMesh (skeleton + skin weights) "
		"instead of the default UStaticMesh. "
		"Import options are applied automatically (no interactive configuration). "
		"Completes asynchronously after the user finishes or cancels the dialog.");
}

TSharedPtr<FJsonObject> FUnrealCanvasImportAssetTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject FilePathProp;
	FilePathProp.Set(TEXT("type"), TEXT("string"));
	FilePathProp.Set(TEXT("description"), TEXT("Absolute path to the file to import (e.g. a .glb or .fbx mesh on disk)."));

	FJsonDomBuilder::FObject DestPathProp;
	DestPathProp.Set(TEXT("type"), TEXT("string"));
	DestPathProp.Set(TEXT("description"), FString::Printf(TEXT("Content browser folder. When SkipDialog is false (default) this is the dialog's default folder; when SkipDialog is true the asset is created here directly. Default: %s."), UE::UnrealCanvas::ExternalNames::GeneratedContentRoot));

	FJsonDomBuilder::FObject AssetNameProp;
	AssetNameProp.Set(TEXT("type"), TEXT("string"));
	AssetNameProp.Set(TEXT("description"), TEXT("Asset name. When SkipDialog is false this seeds the dialog; when SkipDialog is true the asset is created with this name. Default: filename stem."));

	FJsonDomBuilder::FObject SkipDialogProp;
	SkipDialogProp.Set(TEXT("type"), TEXT("boolean"));
	SkipDialogProp.Set(TEXT("description"), TEXT("When true, import non-interactively using DestinationPath and AssetName without showing the save-as dialog. Default: false."));

	FJsonDomBuilder::FObject AllowOverwriteProp;
	AllowOverwriteProp.Set(TEXT("type"), TEXT("boolean"));
	AllowOverwriteProp.Set(TEXT("description"), TEXT("Only meaningful when SkipDialog is true. When false, the import fails if an asset already exists at DestinationPath/AssetName; when true, the existing asset is replaced. Default: false."));

	FJsonDomBuilder::FObject MeshTypeProp;
	MeshTypeProp.Set(TEXT("type"), TEXT("string"));
	MeshTypeProp.Set(TEXT("description"), TEXT("How to import a mesh file: \"Static\" (default) imports a UStaticMesh; \"Skeletal\" forces a USkeletalMesh (skeleton + skin weights) — pass this for rigged GLBs and FBXs. For non-mesh files this is ignored."));
	{
		FJsonDomBuilder::FArray MeshTypeEnum;
		MeshTypeEnum.Add(TEXT("Static"));
		MeshTypeEnum.Add(TEXT("Skeletal"));
		MeshTypeProp.Set(TEXT("enum"), MeshTypeEnum);
	}

	FJsonDomBuilder::FObject HashProp;
	HashProp.Set(TEXT("type"), TEXT("string"));
	HashProp.Set(TEXT("description"), TEXT("Optional SHA-256 of the file's content. When the Unreal Canvas conversion cache already holds this artifact, the import PROMOTES the cached assets (instant duplicate, byte-identical to the native preview) instead of re-importing."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("FilePath"), FilePathProp);
	Properties.Set(TEXT("DestinationPath"), DestPathProp);
	Properties.Set(TEXT("AssetName"), AssetNameProp);
	Properties.Set(TEXT("SkipDialog"), SkipDialogProp);
	Properties.Set(TEXT("AllowOverwrite"), AllowOverwriteProp);
	Properties.Set(TEXT("MeshType"), MeshTypeProp);
	Properties.Set(TEXT("Hash"), HashProp);
	FJsonDomBuilder::FObject ArtifactPathProp;
	ArtifactPathProp.Set(TEXT("type"), TEXT("string"));
	ArtifactPathProp.Set(TEXT("description"), TEXT("Optional: the ORIGINAL artifact path when FilePath points at a processed copy. Used to locate the conversion cache (the cache mounts beside the Unreal Canvas storage the artifact lives in). A processed copy is not centered again by CenterAtGround."));
	Properties.Set(TEXT("ArtifactPath"), ArtifactPathProp);
	FJsonDomBuilder::FObject CenterProp;
	CenterProp.Set(TEXT("type"), TEXT("boolean"));
	CenterProp.Set(TEXT("description"), TEXT("Center-mesh-at-ground: translate the imported static meshes' geometry by one offset so their combined bounds' bottom-center sits at the origin (level-placement pivot fix; the parts of a multi-object file keep their places), whether it promotes from the conversion cache or imports. Not applied to a processed copy (ArtifactPath set), which arrives centered. Ignored for skeletal meshes and splats."));
	Properties.Set(TEXT("CenterAtGround"), CenterProp);
	Properties.Set(TEXT("ProvenancePath"), UE::UnrealCanvasBridge::Provenance::MakeProvenancePathProperty(TEXT("FilePath")));
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("FilePath"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasImportAssetTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	FString FilePath;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("FilePath"), FilePath) || FilePath.IsEmpty())
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("FilePath is required.")));
		return;
	}

	FString DestinationPath = UE::UnrealCanvas::ExternalNames::GeneratedContentRoot;
	if (Params.IsValid())
	{
		FString Dest;
		if (Params->TryGetStringField(TEXT("DestinationPath"), Dest) && !Dest.IsEmpty())
		{
			DestinationPath = Dest;
		}
	}

	// Normalize and validate the destination as a UE long package path before
	// anything downstream consumes it. The MCP tool is reachable by anything on
	// localhost, so callers can pass a relative path, a filesystem path, or a
	// trailing slash; without validation, LongPackageNameToFilename returns
	// empty (so the folder is never materialized) and the FSoftObjectPath used
	// by the overwrite check is unresolvable (so AllowOverwrite=false silently
	// fails open and the import lands at /Game root). Reject up front instead.
	DestinationPath.TrimStartAndEndInline();
	DestinationPath.RemoveFromEnd(TEXT("/"));
	{
		FText InvalidReason;
		if (!FPackageName::IsValidLongPackageName(DestinationPath, /*bIncludeReadOnlyRoots=*/false, &InvalidReason))
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(
				FString::Printf(TEXT("DestinationPath '%s' is not a valid long package path: %s"),
					*DestinationPath, *InvalidReason.ToString())));
			return;
		}
	}

	// Default asset name: use AssetName param, or fall back to the file stem
	FString AssetName = FPaths::GetBaseFilename(FilePath);
	if (Params.IsValid())
	{
		FString Name;
		if (Params->TryGetStringField(TEXT("AssetName"), Name) && !Name.IsEmpty())
		{
			AssetName = Name;
		}
	}

	// Optional flags controlling whether to show the save-as dialog and how to
	// handle existing assets when the dialog is skipped.
	bool bSkipDialog = false;
	bool bAllowOverwrite = false;
	if (Params.IsValid())
	{
		Params->TryGetBoolField(TEXT("SkipDialog"), bSkipDialog);
		Params->TryGetBoolField(TEXT("AllowOverwrite"), bAllowOverwrite);
	}

	// Mesh import type. "Skeletal" forces a skinned glTF to import as a
	// USkeletalMesh (skeleton + skin weights) via an Interchange pipeline
	// override; anything else (incl. absent) keeps the default Static import.
	bool bSkeletal = false;
	if (Params.IsValid())
	{
		FString MeshType;
		if (Params->TryGetStringField(TEXT("MeshType"), MeshType))
		{
			bSkeletal = MeshType.Equals(TEXT("Skeletal"), ESearchCase::IgnoreCase);
		}
	}

	// Optional content hash: unlocks promotion from the conversion cache.
	FString Hash;
	FString ArtifactPath;
	bool bCenterAtGround = false;
	FString ProvenancePath;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("Hash"), Hash);
		Hash.ToLowerInline(); // cache keys are lowercase hex; accept either casing
		Params->TryGetStringField(TEXT("ArtifactPath"), ArtifactPath);
		Params->TryGetBoolField(TEXT("CenterAtGround"), bCenterAtGround);
		Params->TryGetStringField(TEXT("ProvenancePath"), ProvenancePath);
	}

	// Normalize path separators to the platform convention
	FPaths::NormalizeDirectoryName(FilePath);
	FPaths::MakePlatformFilename(FilePath);

	if (!IFileManager::Get().FileExists(*FilePath))
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(
			FString::Printf(TEXT("File not found: %s"), *FilePath)));
		return;
	}

	const FString FileExtension = FPaths::GetExtension(FilePath);
	// A copy the page processed (ArtifactPath names its original) is already centered by the page.
	const bool bProcessedCopy = !ArtifactPath.IsEmpty() && !FPaths::IsSamePath(ArtifactPath, FilePath);

	// Defer to the game thread tick (same pattern as FUnrealCanvasRenderTool) since
	// the save dialog and ImportAssets must run on the game thread.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[FilePath, DestinationPath, AssetName, FileExtension, bSkipDialog, bAllowOverwrite, bSkeletal, Hash, ArtifactPath, bCenterAtGround, bProcessedCopy, ProvenancePath, OnComplete](float) -> bool
	{
		FString ChosenFolder;
		FString ChosenName;

		if (bSkipDialog)
		{
			// Step 1a: Skip the dialog and use the supplied destination + name
			// directly. Refuse to overwrite an existing asset unless explicitly
			// allowed, so non-interactive callers can't silently clobber work.
			ChosenFolder = DestinationPath;
			ChosenName = AssetName;

			// Sanitize the asset name server-side so the existence check below
			// and the import below agree on the final name. The Unreal Canvas frontend
			// already sanitizes, but the MCP tool is reachable by anything on
			// localhost, so we belt-and-braces it here.
			ObjectTools::SanitizeInvalidCharsInline(ChosenName,
				INVALID_OBJECTNAME_CHARACTERS INVALID_LONGPACKAGE_CHARACTERS);

			IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

			if (!bAllowOverwrite)
			{
				const FString ExistingPackage = ChosenFolder / ChosenName;
				const FString ExistingObjectPath = FString::Printf(TEXT("%s.%s"), *ExistingPackage, *ChosenName);
				const FAssetData Existing = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ExistingObjectPath));
				// Both layouts count as "already exists": the flat path a regular
				// import produces AND the ChosenName/ subfolder an import or a
				// promotion produces. The folder counts ONLY when it holds an
				// asset NAMED ChosenName (the prior-import shape) — a folder that
				// merely shares the name (e.g. DestinationPath=/Game +
				// AssetName=UnrealCanvas over the default GeneratedContentRoot content dir)
				// is not a collision.
				bool bPromotedFolderOccupied = false;
				{
					TArray<FAssetData> FolderAssets;
					AssetRegistry.GetAssetsByPath(FName(*ExistingPackage), FolderAssets, /*bRecursive*/ true);
					for (const FAssetData& FolderAsset : FolderAssets)
					{
						if (FolderAsset.AssetName == FName(*ChosenName))
						{
							bPromotedFolderOccupied = true;
							break;
						}
					}
				}
				if (Existing.IsValid() || bPromotedFolderOccupied || UE::UnrealCanvasBridge::Import::GDestinationsInFlight.Contains(ExistingPackage))
				{
					OnComplete(UE::ModelContextProtocol::MakeErrorResult(
						FString::Printf(TEXT("Asset already exists (or is still being imported) at %s. Set AllowOverwrite=true to replace it."),
							*ExistingPackage)));
					return false;
				}
			}

			// Materialize the destination folder before ImportAssetTasks runs.
			// UE silently falls back to the deepest existing ancestor (typically
			// /Game root) when DestinationPath doesn't resolve, so without this
			// the asset lands somewhere other than the caller requested and
			// AllowOverwrite=false silently fails open. Only done in skip-dialog
			// mode: the interactive branch deliberately skips materialization so
			// a cancelled or redirected save-as dialog doesn't leave stray empty
			// folders behind. Same recipe as UEditorAssetSubsystem::MakeDirectory.
			if (!AssetRegistry.PathExists(DestinationPath))
			{
				const FString FolderDiskPath = FPaths::ConvertRelativePathToFull(
					FPackageName::LongPackageNameToFilename(DestinationPath + TEXT("/")));
				if (!FolderDiskPath.IsEmpty() && !IFileManager::Get().DirectoryExists(*FolderDiskPath))
				{
					IFileManager::Get().MakeDirectory(*FolderDiskPath, /*Tree=*/true);
				}
				AssetRegistry.AddPath(DestinationPath);
			}
		}
		else
		{
			// Step 1b: Show the content browser save dialog so the user can pick
			// both the destination folder and the asset name. We do not pre-create
			// DestinationPath here, even though the picker falls back to /Game
			// root when DefaultPath doesn't yet resolve: pre-creating would leave
			// a stray empty folder behind whenever the user navigates elsewhere
			// or cancels. The fallback is a one-click UX cost the user can
			// recover from; littering the project on every cancelled import is
			// not. Materialization for the non-interactive path is handled in
			// the skip-dialog branch above, immediately before ImportAssetTasks.
			FSaveAssetDialogConfig SaveConfig;
			SaveConfig.DialogTitleOverride = FText::FromString(TEXT("Import Asset — Choose Destination"));
			SaveConfig.DefaultPath = DestinationPath;
			SaveConfig.DefaultAssetName = AssetName;
			SaveConfig.ExistingAssetPolicy = ESaveAssetDialogExistingAssetPolicy::AllowButWarn;

			IContentBrowserSingleton& ContentBrowser = IContentBrowserSingleton::Get();
			const FString ChosenObjectPath = ContentBrowser.CreateModalSaveAssetDialog(SaveConfig);

			if (ChosenObjectPath.IsEmpty())
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Import cancelled by user.")));
				return false;
			}

			// Step 2: Parse the chosen path into folder + name.
			// CreateModalSaveAssetDialog returns an object path that may include a
			// dot-separated asset name, e.g. "<GeneratedContentRoot>/MyMesh.MyMesh".
			// Extract just the package path for the folder and a clean asset name.
			const FString PackagePath = FPackageName::ObjectPathToPackageName(ChosenObjectPath);
			ChosenFolder = FPackageName::GetLongPackagePath(PackagePath);
			ChosenName = FPaths::GetBaseFilename(PackagePath);

			// The save-as dialog's AllowButWarn only covers the FLAT object
			// path. Replacing a prior import/promotion also touches the
			// ChosenName/ SUBFOLDER (promotion clears it; the post-import
			// cleanup retires stale assets in it) — that needs its own
			// explicit consent, not silence.
			{
				IAssetRegistry& ConsentRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
				TArray<FAssetData> FolderAssets;
				ConsentRegistry.GetAssetsByPath(FName(*(ChosenFolder / ChosenName)), FolderAssets, /*bRecursive*/ true);
				bool bPriorImportShape = false;
				for (const FAssetData& FolderAsset : FolderAssets)
				{
					if (FolderAsset.AssetName == FName(*ChosenName))
					{
						bPriorImportShape = true;
						break;
					}
				}
				if (bPriorImportShape)
				{
					const EAppReturnType::Type Answer = FMessageDialog::Open(EAppMsgType::YesNo,
						FText::Format(NSLOCTEXT("UnrealCanvasImport", "ReplacePriorImport",
							"'{0}' contains a previous import of '{1}'.\n\nReplace it? Its current assets will be updated or removed."),
							FText::FromString(ChosenFolder / ChosenName), FText::FromString(ChosenName)));
					if (Answer != EAppReturnType::Yes)
					{
						OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Import cancelled by user.")));
						return false;
					}
				}
			}
		}

		// Step 2.5: Promotion from the conversion cache. If the punch already
		// imported these exact bytes, duplicating the cached entry is instant
		// and identical to the native preview. Any miss (no hash, no entry,
		// occupied destination, wrong primary class for the requested mesh
		// type) falls through to the regular import. On a hit, the promoted
		// assets flow into the SAME rename/save/result path as a real import,
		// so material/texture names and the response JSON cannot diverge.
		TArray<UObject*> PromotedAssets;
		bool bPromotedFromCache = false;
		if (!Hash.IsEmpty() && GEditor)
		{
			const FUnrealCanvasConversionKindDesc* KindDesc =
				UUnrealCanvasAssetConversionCache::FindConversionKindForExtension(FileExtension);
			const FString Kind = KindDesc ? KindDesc->Kind : FString();
			if (!Kind.IsEmpty())
			{
				if (UUnrealCanvasAssetConversionCache* Cache = GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>())
				{
					// The cache converts skinned GLBs to skeletal meshes and
					// plain ones to static automatically; the user's MeshType
					// choice must match what the entry actually holds, or the
					// real importer (which can FORCE the type) must run.
					FString RequiredClass;
					if (Kind == TEXT("mesh"))
					{
						RequiredClass = bSkeletal ? TEXT("SkeletalMesh") : TEXT("StaticMesh");
					}
					bPromotedFromCache = Cache->PromoteEntry(
						Kind, ArtifactPath.IsEmpty() ? FilePath : ArtifactPath, Hash,
						ChosenFolder, ChosenName, RequiredClass,
						bCenterAtGround && !bSkeletal,
						/*bReplaceExisting*/ bSkipDialog ? bAllowOverwrite : true, PromotedAssets);
				}
			}
		}

		if (bPromotedFromCache && (bSkipDialog ? bAllowOverwrite : true))
		{
			// The pre-promotion layout: a splat (or any flat) import placed the
			// primary at ChosenFolder/ChosenName.ChosenName. With overwrite
			// consented, remove it — the promoted copy in the ChosenName/
			// subfolder replaces it, and leaving both is exactly the divergent-
			// duplicates state the guards exist to prevent.
			const FString FlatObjectPath = FString::Printf(TEXT("%s/%s.%s"), *ChosenFolder, *ChosenName, *ChosenName);
			IAssetRegistry& FlatRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			if (FlatRegistry.GetAssetByObjectPath(FSoftObjectPath(FlatObjectPath)).IsValid())
			{
				UEditorAssetSubsystem* EditorAssets = GEditor ? GEditor->GetEditorSubsystem<UEditorAssetSubsystem>() : nullptr;
				if (!EditorAssets || !EditorAssets->DeleteAsset(FlatObjectPath))
				{
					// Say so — the whole point of this delete is preventing the
					// silent divergent-duplicates state (e.g. the old asset is
					// referenced by the open level and refuses deletion).
					UE_LOGF(LogUnrealCanvasBridge, Warning,
						"[UnrealCanvasImport] Overwrite: could not remove stale flat asset %ls — it remains BESIDE the promoted copy.", *FlatObjectPath);
				}
				else
				{
					UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasImport] Overwrite: removed stale flat asset %ls (replaced by promotion)", *FlatObjectPath);
				}
			}
		}

		// Step 6 on: rename, save and reply, once the assets exist. A regular
		// import gets there when its import has run, which can be after this
		// tick (RunImportTasks).
		auto Finish = [ChosenName, bPromotedFromCache, bCenterAtGround, bSkeletal, bProcessedCopy, FilePath, ProvenancePath, OnComplete](const TArray<UObject*>& ImportedAssets)
		{
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();

			// Promotion centered its copy already, and the page centered its processed copy: centering
			// that again by Unreal's bounds could shift it. A format the page cannot edit (FBX) arrives
			// as the artifact itself and is centered only here, every part together.
			if (bCenterAtGround && !bSkeletal && !bPromotedFromCache && !bProcessedCopy)
			{
				TArray<UStaticMesh*> StaticMeshes;
				for (UObject* Asset : ImportedAssets)
				{
					if (UStaticMesh* StaticMesh = Cast<UStaticMesh>(Asset))
					{
						StaticMeshes.Add(StaticMesh);
					}
				}
				UUnrealCanvasAssetConversionCache::RecenterStaticMeshesAtGround(StaticMeshes);
			}

			// Step 6: Rename materials and textures to match the user's chosen name.
			// The GLB internal names use the canvas node name, but the user may have
			// picked a different name in the save dialog.  The static mesh is already
			// renamed by Interchange (bUseSourceNameForAsset), but materials/textures
			// keep their GLB-baked names.  Fix them up here.
			TArray<FAssetRenameData> RenameOps;
			TSet<FString> UsedNames; // track to avoid collisions from duplicate roles
			for (UObject* Asset : ImportedAssets)
			{
				if (!Asset)
				{
					continue;
				}
				const FString OldName = Asset->GetName();
				// The asset named for the destination keeps the name picked: a picture imported on
				// its own is that texture, not one of a mesh's.
				if (OldName.Equals(ChosenName, ESearchCase::IgnoreCase))
				{
					continue;
				}
				FString NewName;

				// MI_{OldNodeName} → MI_{ChosenName}  (or MI_{OldNodeName}_{i})
				if (OldName.StartsWith(TEXT("MI_")))
				{
					// Check for multi-material suffix like _0, _1
					int32 LastUnderscore;
					FString Suffix;
					FString Core = OldName.Mid(3); // strip "MI_"
					if (Core.FindLastChar('_', LastUnderscore) && Core.Mid(LastUnderscore + 1).IsNumeric())
					{
						Suffix = Core.Mid(LastUnderscore); // e.g. "_0"
					}
					NewName = TEXT("MI_") + ChosenName + Suffix;
				}
				// T_{Role}_{OldNodeName} → T_{Role}_{ChosenName}
				else if (OldName.StartsWith(TEXT("T_")))
				{
					// Parse "T_{Role}_{rest}" — Role is the second segment
					FString WithoutPrefix = OldName.Mid(2); // strip "T_"
					int32 Sep;
					if (WithoutPrefix.FindChar('_', Sep))
					{
						FString Role = WithoutPrefix.Left(Sep); // e.g. "Color", "Normal", "ORM"
						NewName = FString::Printf(TEXT("T_%s_%s"), *Role, *ChosenName);
					}
				}
				// CLASS-gated fallback: names with neither shape. The shapes above
				// only ever come from the web exporter's transformed glb; assets
				// promoted from the conversion cache were imported from the RAW
				// artifact, whose generators bake their own names (Tripo:
				// "tripo_material_<uuid>", "Color_<uuid>", "NormalGL_<uuid>") —
				// those sailed through untouched and surfaced UUID soup in the
				// Content Browser. What the asset IS decides its name.
				else if (Asset->IsA<UMaterialInterface>())
				{
					NewName = TEXT("MI_") + ChosenName;
				}
				else if (Asset->IsA<UTexture>())
				{
					// Recover the role from the leading token when it looks like
					// one (short, alphanumeric, starts with a letter): "Color_908c…"
					// → Color. UUID-ish or absent tokens fall back to a generic
					// role rather than smuggling hash fragments into the name.
					FString Role;
					int32 Sep;
					if (OldName.FindChar('_', Sep) && Sep > 0)
					{
						Role = OldName.Left(Sep);
					}
					bool bRoleSane = !Role.IsEmpty() && Role.Len() <= 16 && FChar::IsAlpha(Role[0]);
					for (const TCHAR C : Role)
					{
						if (!FChar::IsAlnum(C))
						{
							bRoleSane = false;
							break;
						}
					}
					NewName = FString::Printf(TEXT("T_%s_%s"), bRoleSane ? *Role : TEXT("Tex"), *ChosenName);
				}

				// Deduplicate: append _1, _2, … if name already claimed
				if (!NewName.IsEmpty() && NewName != OldName)
				{
					FString UniqueName = NewName;
					int32 Idx = 1;
					while (UsedNames.Contains(UniqueName))
					{
						UniqueName = FString::Printf(TEXT("%s_%d"), *NewName, Idx++);
					}
					UsedNames.Add(UniqueName);
					NewName = UniqueName;

					UE_LOGF(LogUnrealCanvasBridge, Verbose, "[UnrealCanvasImport] Rename: %ls -> %ls", *OldName, *NewName);
					FAssetRenameData RenameData;
					RenameData.Asset = Asset;
					RenameData.NewPackagePath = FPackageName::GetLongPackagePath(Asset->GetPackage()->GetName());
					RenameData.NewName = NewName;
					RenameOps.Add(RenameData);
				}
			}
			if (RenameOps.Num() > 0)
			{
				AssetTools.RenameAssets(RenameOps);
			}

			// A promotion copies cached assets and a GLB embeds no manifest, so the import listener gives them none.
			// Attached before the save below, which writes it with the rest.
			UE::UnrealCanvasBridge::Provenance::AttachFromManifest(ProvenancePath, FilePath, ImportedAssets);

			// Save all imported packages with their final, post-rename references.
			TArray<UPackage*> PackagesToSave;
			for (UObject* Asset : ImportedAssets)
			{
				if (IsValid(Asset))
				{
					PackagesToSave.AddUnique(Asset->GetOutermost());
				}
			}
			if (PackagesToSave.Num() > 0)
			{
				UEditorLoadingAndSavingUtils::SavePackages(PackagesToSave, /*bOnlyDirty=*/false);
			}

			// Re-read paths after potential renames
			if (ImportedAssets.Num() > 0)
			{
				FString AssetPaths;
				for (const UObject* Asset : ImportedAssets)
				{
					if (!Asset)
					{
						continue;
					}
					if (!AssetPaths.IsEmpty())
					{
						AssetPaths += TEXT(", ");
					}
					AssetPaths += Asset->GetPathName();
				}
				OnComplete(UE::ModelContextProtocol::MakeTextResult(
					FString::Printf(TEXT("{\"success\":true,\"imported\":%d,\"promotedFromCache\":%s,\"assets\":\"%s\"}"),
						ImportedAssets.Num(), bPromotedFromCache ? TEXT("true") : TEXT("false"), *AssetPaths)));
			}
			else
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(
					TEXT("Import cancelled or failed. No assets were created.")));
			}
		};

		if (bPromotedFromCache)
		{
			Finish(PromotedAssets);
			return false; // one-shot ticker
		}

		// Step 3: Copy the source file to a temp directory with the chosen name
		// so that UE's importer uses the correct asset name.
		const FString TempDir = FPaths::CreateTempFilename(
			*FPaths::ProjectSavedDir(), TEXT("UnrealCanvasImport_"));
		IFileManager::Get().MakeDirectory(*TempDir, true);
		const FString TempFilePath = TempDir / (ChosenName + TEXT(".") + FileExtension);
		const uint32 CopyResult = IFileManager::Get().Copy(*TempFilePath, *FilePath);

		if (CopyResult != COPY_OK)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(
				FString::Printf(TEXT("Failed to prepare file for import (copy error %u)."), CopyResult)));
			IFileManager::Get().DeleteDirectory(*TempDir, false, true);
			return false;
		}
		UE::UnrealCanvasBridge::Provenance::CopySidecar(FilePath, TempFilePath);

		// A PREVIOUS import/promotion may occupy ChosenFolder/ChosenName while
		// THIS import couldn't promote (evicted entry, mesh-class change).
		// CAPTURE its assets now; the stale ones are deleted only AFTER the
		// replacement import SUCCEEDS — deleting first destroyed the previous
		// content whenever the import failed (corrupt source, cancelled task).
		TArray<FString> PriorImportAssetPaths;
		TSharedPtr<UE::UnrealCanvasBridge::Import::FMovedAside> MovedAside;
		if (bSkipDialog ? bAllowOverwrite : true)
		{
			const FString PriorImportFolder = ChosenFolder / ChosenName;
			IAssetRegistry& PriorRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			TArray<FAssetData> PriorAssets;
			PriorRegistry.GetAssetsByPath(FName(*PriorImportFolder), PriorAssets, /*bRecursive*/ true);
			// An earlier Replace's moved-aside folder holds only what something still uses:
			// neither moved again nor swept.
			const FString MovedAsideMarker = FString(TEXT("/")) + UE::UnrealCanvasBridge::Import::MovedAsideFolderPrefix;
			PriorAssets.RemoveAll([&MovedAsideMarker](const FAssetData& Prior)
			{
				return Prior.PackagePath.ToString().Contains(MovedAsideMarker);
			});
			bool bHasPrimaryNamed = false;
			for (const FAssetData& Prior : PriorAssets)
			{
				if (Prior.AssetName == FName(*ChosenName))
				{
					bHasPrimaryNamed = true;
					break;
				}
			}
			if (bHasPrimaryNamed)
			{
				for (const FAssetData& Prior : PriorAssets)
				{
					PriorImportAssetPaths.Add(Prior.GetObjectPathString());
				}
				MovedAside = UE::UnrealCanvasBridge::Import::MoveAside(PriorImportFolder, PriorAssets);
				if (MovedAside)
				{
					for (const UE::UnrealCanvasBridge::Import::FMovedAside::FMovedAsset& Entry : MovedAside->Assets)
					{
						PriorImportAssetPaths.Remove(Entry.ObjectPath());
					}
				}
			}
		}

		// Step 4: Import the renamed file into the chosen folder.
		// Use ImportAssetTasks with bAutomated=true to skip the Interchange
		// pipeline dialog (we already showed our own save-as dialog).

		UE_LOGF(LogUnrealCanvasBridge, Verbose, "[UnrealCanvasImport] ChosenFolder=%ls  ChosenName=%ls  TempFile=%ls",
			*ChosenFolder, *ChosenName, *TempFilePath);

		TStrongObjectPtr<UAssetImportTask> ImportTask(NewObject<UAssetImportTask>());
		ImportTask->Filename = TempFilePath;
		ImportTask->DestinationPath = ChosenFolder;
		ImportTask->DestinationName = ChosenName;
		ImportTask->bAutomated = true;
		// Always replace. Off, Interchange asks "override asset?" in a modal dialog
		// for each existing asset the import would write, automated or not, unless
		// the editor runs unattended: materials and textures named for the asset
		// that a deleted mesh left behind blocked the editor while Unreal Canvas waited.
		// The interactive path has the user's consent (AllowButWarn), and in
		// skip-dialog mode the existence check above refuses a taken asset name
		// unless AllowOverwrite. Even replacing, a mesh import never overwrites a
		// material or texture: see MoveAside.
		ImportTask->bReplaceExisting = true;

		// Save after the post-import material/texture renames below.
		// Saving here can lead to stale asset reference due to the immediate rename
		// and asset registry not being aware fast enough of the dependency of the asset
		// before the rename for redirector creation.
		ImportTask->bSave = false;

		// Skeletal import: a skinned glTF imports as a UStaticMesh under the
		// default pipeline. Override the import with a generic assets pipeline
		// that forces the skeletal mesh type, so the rig (skeleton + skin
		// weights) survives as a USkeletalMesh + auto-created USkeleton.
		// bUseSourceNameForAsset stays on (pipeline default) so the skeletal
		// mesh is still named after the temp file (ChosenName), matching the
		// static path. The override + pipeline are transient; Interchange
		// duplicates them when the import is submitted, queued or not. The frontend passes MeshType=Skeletal only when the GLB
		// actually carries a skin.
		TStrongObjectPtr<UInterchangePipelineStackOverride> PipelineOverride;
		TStrongObjectPtr<UInterchangeGenericAssetsPipeline> SkeletalPipeline;
		if (bSkeletal)
		{
			SkeletalPipeline.Reset(NewObject<UInterchangeGenericAssetsPipeline>());
			SkeletalPipeline->CommonMeshesProperties->ForceAllMeshAsType =
				EInterchangeForceMeshType::IFMT_SkeletalMesh;

			// Keep the file's normals, as the engine's glTF pipelines do. This pipeline
			// starts from the C++ defaults, which recompute them over a mesh that glTF
			// splits at every UV seam.
			SkeletalPipeline->CommonMeshesProperties->bRecomputeNormals = false;
			PipelineOverride.Reset(NewObject<UInterchangePipelineStackOverride>());
			PipelineOverride->AddPipeline(SkeletalPipeline.Get());
			ImportTask->Options = PipelineOverride.Get();
		}

		// The continuation holds the task and the temp file until the import has run.
		const FString DestinationKey = ChosenFolder / ChosenName;
		++UE::UnrealCanvasBridge::Import::GDestinationsInFlight.FindOrAdd(DestinationKey);
		UE::UnrealCanvasBridge::Import::RunImportTasks({ ImportTask },
			[ImportTask, DestinationKey, TempFilePath, TempDir, PriorImportAssetPaths, MovedAside, Finish]()
		{
			if (int32* InFlight = UE::UnrealCanvasBridge::Import::GDestinationsInFlight.Find(DestinationKey); InFlight && --*InFlight <= 0)
			{
				UE::UnrealCanvasBridge::Import::GDestinationsInFlight.Remove(DestinationKey);
			}
			const TArray<UObject*> ImportedAssets = ImportTask->GetObjects();

			// Log every imported asset for debugging name issues
			for (const UObject* Asset : ImportedAssets)
			{
				if (!Asset)
				{
					continue;
				}
				UE_LOGF(LogUnrealCanvasBridge, Verbose, "[UnrealCanvasImport] Imported: Class=%ls  Name=%ls  Path=%ls",
					*Asset->GetClass()->GetName(), *Asset->GetName(), *Asset->GetPathName());
			}

			// Step 5: Clean up temp file.
			IFileManager::Get().Delete(*TempFilePath);
			IFileManager::Get().DeleteDirectory(*TempDir, false, true);

			// Replacement SUCCEEDED: retire the prior import's leftovers. The
			// discriminator is RESIDENCY, not ImportTask->GetObjects(): replace-
			// in-place imports under-report there (the import cache code
			// documents it), and trusting the report would delete freshly
			// overwritten packages. A package the import just wrote (or that a
			// user has open) is resident — keep it; only unloaded stale priors go.
			if (ImportedAssets.Num() > 0 && PriorImportAssetPaths.Num() > 0)
			{
				if (UEditorAssetSubsystem* EditorAssets = GEditor ? GEditor->GetEditorSubsystem<UEditorAssetSubsystem>() : nullptr)
				{
					for (const FString& PriorPath : PriorImportAssetPaths)
					{
						const FString PriorPackage = FSoftObjectPath(PriorPath).GetLongPackageName();
						if (FindPackage(nullptr, *PriorPackage))
						{
							continue; // overwritten by this import, or in use — keep.
						}
						UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasImport] Overwrite: removing stale prior asset %ls", *PriorPath);
						EditorAssets->DeleteAsset(PriorPath);
					}
				}
			}
			if (MovedAside)
			{
				UE::UnrealCanvasBridge::Import::SettleMovedAside(*MovedAside, ImportedAssets.Num() > 0);
			}

			Finish(ImportedAssets);
		});
		return false; // one-shot ticker
	}));
}

// ---------------------------------------------------------------------------
// FUnrealCanvasSetCameraTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasSetCameraTool::GetDescription() const
{
	return TEXT("Sets the active Unreal Editor viewport camera to match a Unreal Canvas Camera pin value. "
		"Pass the raw JSON string from a Camera output pin. "
		"Applies location, rotation (pitch/yaw/roll), and horizontal FOV when present.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetCameraTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject CameraProp;
	CameraProp.Set(TEXT("type"), TEXT("string"));
	CameraProp.Set(TEXT("description"), TEXT("Camera JSON string from a Unreal Canvas Camera pin: "
		"{ \"transform\": { \"location\": {\"x\",\"y\",\"z\"}, \"rotation\": {\"pitch\",\"yaw\",\"roll\"} }, "
		"\"intrinsics\": { \"fov_h\": <degrees> } }"));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("Camera"), CameraProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("Camera"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasSetCameraTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	FString CameraJson;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("Camera"), CameraJson) || CameraJson.IsEmpty())
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Camera parameter is required.")));
		return;
	}

	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[CameraJson, OnComplete](float) -> bool
	{
		TSharedPtr<FJsonObject> CameraObj;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(CameraJson);
		if (!FJsonSerializer::Deserialize(Reader, CameraObj) || !CameraObj.IsValid())
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Failed to parse Camera JSON.")));
			return false;
		}

		FLevelEditorViewportClient* VC = GCurrentLevelEditingViewportClient;
		if (!VC)
		{
			// Fall back to the first perspective viewport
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
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("No active level editor viewport found.")));
			return false;
		}

		const TSharedPtr<FJsonObject>* TransformObj = nullptr;
		if (CameraObj->TryGetObjectField(TEXT("transform"), TransformObj) && TransformObj)
		{
			const TSharedPtr<FJsonObject>* LocationObj = nullptr;
			if ((*TransformObj)->TryGetObjectField(TEXT("location"), LocationObj) && LocationObj)
			{
				double X = 0.0, Y = 0.0, Z = 0.0;
				(*LocationObj)->TryGetNumberField(TEXT("x"), X);
				(*LocationObj)->TryGetNumberField(TEXT("y"), Y);
				(*LocationObj)->TryGetNumberField(TEXT("z"), Z);
				VC->SetViewLocation(FVector(X, Y, Z));
			}

			const TSharedPtr<FJsonObject>* RotationObj = nullptr;
			if ((*TransformObj)->TryGetObjectField(TEXT("rotation"), RotationObj) && RotationObj)
			{
				double Pitch = 0.0, Yaw = 0.0, Roll = 0.0;
				(*RotationObj)->TryGetNumberField(TEXT("pitch"), Pitch);
				(*RotationObj)->TryGetNumberField(TEXT("yaw"),   Yaw);
				(*RotationObj)->TryGetNumberField(TEXT("roll"),  Roll);
				VC->SetViewRotation(FRotator(Pitch, Yaw, Roll));
			}
		}

		const TSharedPtr<FJsonObject>* IntrinsicsObj = nullptr;
		if (CameraObj->TryGetObjectField(TEXT("intrinsics"), IntrinsicsObj) && IntrinsicsObj)
		{
			double FovH = 0.0;
			if ((*IntrinsicsObj)->TryGetNumberField(TEXT("fov_h"), FovH) && FovH > 0.0)
			{
				VC->ViewFOV = static_cast<float>(FovH);
			}
		}

		VC->Invalidate();

		OnComplete(UE::ModelContextProtocol::MakeTextResult(TEXT("{\"ok\":true}")));
		return false; // one-shot ticker
	}));
}

// ---------------------------------------------------------------------------
// FUnrealCanvasSpawnMeshAtTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasSpawnMeshAtTool::GetDescription() const
{
	return TEXT("Imports a mesh file (e.g. .glb) into the Unreal content browser if it has not "
		"already been imported, then spawns a StaticMeshActor using that mesh at the given "
		"world-space location and rotation (Unreal centimeter units). "
		"If MeshPath is omitted, falls back to the engine built-in sphere mesh.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSpawnMeshAtTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	auto FloatProp = [](const TCHAR* Desc) -> FJsonDomBuilder::FObject
	{
		FJsonDomBuilder::FObject Prop;
		Prop.Set(TEXT("type"), TEXT("number"));
		Prop.Set(TEXT("description"), Desc);
		return Prop;
	};

	FJsonDomBuilder::FObject ActorTagProp;
	ActorTagProp.Set(TEXT("type"), TEXT("string"));
	ActorTagProp.Set(TEXT("description"), TEXT("Unique tag identifying the actor in the level. "
		"If an actor with this tag already exists it is moved and its mesh updated rather than spawning a new one."));

	FJsonDomBuilder::FObject MeshPathProp;
	MeshPathProp.Set(TEXT("type"), TEXT("string"));
	MeshPathProp.Set(TEXT("description"), FString::Printf(TEXT("Absolute path to a mesh file (.glb) on disk. "
		"Imported into %s/ automatically if not already present. "
		"Omit to fall back to the engine built-in sphere."), UE::UnrealCanvas::ExternalNames::GeneratedContentRoot));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("ActorTag"),      ActorTagProp);
	Properties.Set(TEXT("MeshPath"),      MeshPathProp);
	Properties.Set(TEXT("ProvenancePath"), UE::UnrealCanvasBridge::Provenance::MakeProvenancePathProperty(TEXT("MeshPath")));
	Properties.Set(TEXT("LocationX"),     FloatProp(TEXT("World X location in centimeters (default 0)")));
	Properties.Set(TEXT("LocationY"),     FloatProp(TEXT("World Y location in centimeters (default 0)")));
	Properties.Set(TEXT("LocationZ"),     FloatProp(TEXT("World Z location in centimeters (default 0)")));
	Properties.Set(TEXT("RotationPitch"), FloatProp(TEXT("Pitch rotation in degrees (default 0)")));
	Properties.Set(TEXT("RotationYaw"),   FloatProp(TEXT("Yaw rotation in degrees (default 0)")));
	Properties.Set(TEXT("RotationRoll"),  FloatProp(TEXT("Roll rotation in degrees (default 0)")));
	Properties.Set(TEXT("ScaleX"),        FloatProp(TEXT("X scale factor (default 1)")));
	Properties.Set(TEXT("ScaleY"),        FloatProp(TEXT("Y scale factor (default 1)")));
	Properties.Set(TEXT("ScaleZ"),        FloatProp(TEXT("Z scale factor (default 1)")));
	Schema.Set(TEXT("properties"), Properties);

	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasSpawnMeshAtTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	double LocX = 0.0, LocY = 0.0, LocZ = 0.0;
	double Pitch = 0.0, Yaw = 0.0, Roll = 0.0;
	double ScaleX = 1.0, ScaleY = 1.0, ScaleZ = 1.0;
	FString MeshPath;
	FString ActorTag;
	FString ProvenancePath;

	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("ActorTag"),      ActorTag);
		Params->TryGetStringField(TEXT("MeshPath"),      MeshPath);
		Params->TryGetStringField(TEXT("ProvenancePath"), ProvenancePath);
		Params->TryGetNumberField(TEXT("LocationX"),     LocX);
		Params->TryGetNumberField(TEXT("LocationY"),     LocY);
		Params->TryGetNumberField(TEXT("LocationZ"),     LocZ);
		Params->TryGetNumberField(TEXT("RotationPitch"), Pitch);
		Params->TryGetNumberField(TEXT("RotationYaw"),   Yaw);
		Params->TryGetNumberField(TEXT("RotationRoll"),  Roll);
		Params->TryGetNumberField(TEXT("ScaleX"),        ScaleX);
		Params->TryGetNumberField(TEXT("ScaleY"),        ScaleY);
		Params->TryGetNumberField(TEXT("ScaleZ"),        ScaleZ);
	}

	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[LocX, LocY, LocZ, Pitch, Yaw, Roll, ScaleX, ScaleY, ScaleZ, MeshPath, ActorTag, ProvenancePath, OnComplete](float) -> bool
	{
		if (!GEditor || !GEditor->GetEditorWorldContext().World())
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("No editor world available.")));
			return false;
		}

		// Places the actor once the mesh is known. An imported mesh gets here
		// when its import has run, which can be after this tick (RunImportTasks).
		auto PlaceMesh = [LocX, LocY, LocZ, Pitch, Yaw, Roll, ScaleX, ScaleY, ScaleZ, ActorTag, OnComplete](UStaticMesh* MeshAsset)
		{
			UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			if (!World)
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("No editor world available.")));
				return;
			}

			const FTransform Transform(FRotator(Pitch, Yaw, Roll), FVector(LocX, LocY, LocZ), FVector(ScaleX, ScaleY, ScaleZ));
			const FName TagName(*ActorTag);

			// Find an existing actor with this tag; update it rather than spawning a duplicate.
			AStaticMeshActor* Actor = nullptr;
			if (!ActorTag.IsEmpty())
			{
				for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
				{
					if (It->ActorHasTag(TagName))
					{
						Actor = *It;
						break;
					}
				}
			}

			if (Actor)
			{
				Actor->SetActorTransform(Transform);
				if (MeshAsset)
				{
					Actor->GetStaticMeshComponent()->SetStaticMesh(MeshAsset);
				}
			}
			else
			{
				FActorSpawnParameters SpawnParams;
				SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

				Actor = World->SpawnActor<AStaticMeshActor>(
					AStaticMeshActor::StaticClass(), Transform, SpawnParams);

				if (!Actor)
				{
					OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Failed to spawn actor.")));
					return;
				}

				if (MeshAsset)
				{
					Actor->GetStaticMeshComponent()->SetStaticMesh(MeshAsset);
				}

				if (!ActorTag.IsEmpty())
				{
					Actor->Tags.Add(TagName);
				}

				const FString Label = MeshAsset ? FPaths::GetBaseFilename(MeshAsset->GetName()) : TEXT("UnrealCanvasActor");
				Actor->SetActorLabel(Label);
			}

			GEditor->NoteSelectionChange();

			const FString ResultText = FString::Printf(
				TEXT("{\"success\":true,\"actor\":\"%s\"}"), *Actor->GetActorLabel());
			OnComplete(UE::ModelContextProtocol::MakeTextResult(ResultText));
		};

		UStaticMesh* FoundMesh = nullptr;

		if (!MeshPath.IsEmpty())
		{
			// The cache path is: .../<server cache dir>/{canvasId}/{nodeId}/{resultId}/output.glb
			// The parent directory name (resultId UUID) gives us a deterministic, unique asset name.
			FString AssetName = FPaths::GetCleanFilename(FPaths::GetPath(MeshPath));
			AssetName.ReplaceInline(TEXT("-"), TEXT("_")); // hyphens are not valid in UE identifiers

			const FString DestinationPath = UE::UnrealCanvas::ExternalNames::GeneratedContentRoot;

			// Search the Asset Registry for any UStaticMesh under the expected package
			// folder. Interchange imports GLBs into a subdirectory of DestinationPath
			// (e.g. <GeneratedContentRoot>/{assetName}/SM_Foo), so a flat StaticLoadObject on
			// the package path is unreliable — a recursive folder scan is not.
			{
				IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
				TArray<FAssetData> Found;
				FARFilter Filter;
				Filter.ClassPaths.Add(UStaticMesh::StaticClass()->GetClassPathName());
				Filter.PackagePaths.Add(FName(*(DestinationPath + TEXT("/") + AssetName)));
				Filter.bRecursivePaths = true;
				AssetRegistry.GetAssets(Filter, Found);
				if (Found.Num() > 0)
				{
					FoundMesh = Cast<UStaticMesh>(Found[0].GetAsset());
				}
			}

			if (!FoundMesh)
			{
				// Normalize path separators for the local platform
				FString NormalizedPath = MeshPath;
				FPaths::NormalizeFilename(NormalizedPath);

				if (!IFileManager::Get().FileExists(*NormalizedPath))
				{
					OnComplete(UE::ModelContextProtocol::MakeErrorResult(
						FString::Printf(TEXT("Mesh file not found: %s"), *MeshPath)));
					return false;
				}

				// Copy to a temp location with the asset name so UE imports it with the right name.
				// A folder of its own: another call for the same mesh may run while this import waits.
				const FString FileExtension = FPaths::GetExtension(NormalizedPath);
				const FString TempDir = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("UnrealCanvasSpawnImport_"));
				IFileManager::Get().MakeDirectory(*TempDir, true);
				const FString TempFilePath = TempDir / (AssetName + TEXT(".") + FileExtension);
				IFileManager::Get().Copy(*TempFilePath, *NormalizedPath);
				UE::UnrealCanvasBridge::Provenance::CopySidecar(NormalizedPath, TempFilePath);

				TStrongObjectPtr<UAssetImportTask> ImportTask(NewObject<UAssetImportTask>());
				ImportTask->Filename        = TempFilePath;
				ImportTask->DestinationPath = DestinationPath;
				ImportTask->DestinationName = AssetName;
				ImportTask->bAutomated       = true;  // silent — no Interchange dialog
				ImportTask->bReplaceExisting = true;  // suppress replace prompt for in-memory unsaved assets
				ImportTask->bSave            = true;

				// The continuation holds the task and the temp file until the
				// import has run.
				UE::UnrealCanvasBridge::Import::RunImportTasks({ ImportTask }, [ImportTask, TempDir, MeshPath, ProvenancePath, PlaceMesh, OnComplete]()
				{
					IFileManager::Get().DeleteDirectory(*TempDir, /*RequireExists*/ false, /*Tree*/ true);
					// The task saved its assets already, so the provenance saves them again.
					UE::UnrealCanvasBridge::Provenance::AttachFromManifest(
						ProvenancePath, MeshPath, ImportTask->GetObjects(), UE::AssetProvenance::EProvenanceSaveFlags::SavePackage);
					UStaticMesh* ImportedMesh = nullptr;
					for (UObject* Asset : ImportTask->GetObjects())
					{
						if (UStaticMesh* Sm = Cast<UStaticMesh>(Asset))
						{
							ImportedMesh = Sm;
							break;
						}
					}
					if (!ImportedMesh)
					{
						OnComplete(UE::ModelContextProtocol::MakeErrorResult(
							FString::Printf(TEXT("Failed to import mesh from: %s"), *MeshPath)));
						return;
					}
					PlaceMesh(ImportedMesh);
				});
				return false; // one-shot ticker
			}
		}
		else
		{
			// No mesh connected — fall back to the engine built-in sphere
			TSoftObjectPtr<UStaticMesh> SphereSoft(FSoftObjectPath(TEXT("/Engine/BasicShapes/Sphere.Sphere")));
			FoundMesh = SphereSoft.LoadSynchronous();
		}

		PlaceMesh(FoundMesh);
		return false; // one-shot ticker
	}));
}

// ---------------------------------------------------------------------------
// FUnrealCanvasSetSkyboxTool
// ---------------------------------------------------------------------------

namespace UE { namespace UnrealCanvasBridge { namespace Skybox {

static const FString DestPackagePath = FString(UE::UnrealCanvas::ExternalNames::GeneratedContentRoot) / TEXT("Skyboxes");
constexpr const TCHAR* SphereMeshPath  = TEXT("/Engine/BasicShapes/Sphere.Sphere");

/** Sanitize an arbitrary filename stem so it works as a UE asset name.
 *  Mirrors the rules in src/lib/unreal/importToUnreal.ts on the Unreal Canvas side. */
static FString MakeAssetSafeName(const FString& InName)
{
	FString S = FPaths::GetBaseFilename(InName);
	for (TCHAR& C : S)
	{
		if (!FChar::IsAlnum(C) && C != TEXT('_'))
		{
			C = TEXT('_');
		}
	}
	while (S.StartsWith(TEXT("_"))) S.RightChopInline(1, EAllowShrinking::No);
	while (S.EndsWith(TEXT("_")))   S.LeftChopInline(1,  EAllowShrinking::No);
	if (S.Len() > 0 && FChar::IsDigit(S[0])) S = TEXT("_") + S;
	if (S.IsEmpty()) S = TEXT("Skybox");
	if (S.Len() > 60) S = S.Left(60);
	return S;
}

/** Look up an asset of class T in DestPackagePath by name. Returns null if absent. */
template <typename T>
static T* FindExistingAsset(const FString& AssetName)
{
	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	TArray<FAssetData> Found;
	FARFilter Filter;
	Filter.ClassPaths.Add(T::StaticClass()->GetClassPathName());
	Filter.PackagePaths.Add(FName(DestPackagePath));
	Filter.bRecursivePaths = false;
	AR.GetAssets(Filter, Found);
	for (const FAssetData& Data : Found)
	{
		if (Data.AssetName.ToString() == AssetName)
		{
			return Cast<T>(Data.GetAsset());
		}
	}
	return nullptr;
}

/** Bundle of normalized temp files produced from an arbitrary equirect source. */
struct FEquirectTempFiles
{
	FString Dir;      // a folder of its own per call: another call may run while this one's import waits
	FString PngPath;  // sRGB RGBA8 PNG — drives the visible-sphere UTexture2D
	FString HdrPath;  // linear-RGB Radiance HDR — drives the IBL UTextureCube
	int32   Width  = 0;
	int32   Height = 0;
};

/** Decode the source equirect (any IImageWrapper-supported format) once, then
 *  re-encode to two normalized temp files: a well-formed PNG for the visible
 *  sphere texture, and a linear HDR for the IBL cubemap. Source JPEGs in
 *  particular were failing UE's import path (progressive scan / metadata
 *  oddities); routing through these formats sidesteps the issue. The HDR step
 *  also gives UE the trigger it needs to treat the 2:1 image as a longlat
 *  cubemap on import.
 *
 *  Returns false with `OutError` populated with the specific step that failed,
 *  so the MCP response identifies which stage broke instead of giving a single
 *  opaque "decode failed" message. */
static bool MakeEquirectTempFiles(const FString& SourcePath, const FString& AssetName, FEquirectTempFiles& Out, FString& OutError)
{
	FString NormalizedPath = SourcePath;
	FPaths::NormalizeFilename(NormalizedPath);
	if (!IFileManager::Get().FileExists(*NormalizedPath))
	{
		OutError = FString::Printf(TEXT("source file does not exist: %s"), *NormalizedPath);
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] MakeEquirectTempFiles: %ls", *OutError);
		return false;
	}

	TArray<uint8> SourceBytes;
	if (!FFileHelper::LoadFileToArray(SourceBytes, *NormalizedPath))
	{
		OutError = FString::Printf(TEXT("LoadFileToArray failed for: %s"), *NormalizedPath);
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] MakeEquirectTempFiles: %ls", *OutError);
		return false;
	}
	const int64 SourceByteCount = SourceBytes.Num();

	IImageWrapperModule& ImgMod = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
	const EImageFormat SourceFormat = ImgMod.DetectImageFormat(SourceBytes.GetData(), SourceByteCount);
	if (SourceFormat == EImageFormat::Invalid)
	{
		OutError = FString::Printf(TEXT("DetectImageFormat returned Invalid (%lld bytes loaded from %s)"),
			SourceByteCount, *NormalizedPath);
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] MakeEquirectTempFiles: %ls", *OutError);
		return false;
	}
	TSharedPtr<IImageWrapper> Decoder = ImgMod.CreateImageWrapper(SourceFormat);
	if (!Decoder.IsValid())
	{
		OutError = FString::Printf(TEXT("CreateImageWrapper returned null for format %d"),
			static_cast<int32>(SourceFormat));
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] MakeEquirectTempFiles: %ls", *OutError);
		return false;
	}
	if (!Decoder->SetCompressed(SourceBytes.GetData(), SourceByteCount))
	{
		OutError = FString::Printf(TEXT("SetCompressed failed for format %d (%lld bytes)"),
			static_cast<int32>(SourceFormat), SourceByteCount);
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] MakeEquirectTempFiles: %ls", *OutError);
		return false;
	}
	TArray64<uint8> RGBA8;
	if (!Decoder->GetRaw(ERGBFormat::RGBA, 8, RGBA8))
	{
		// Some wrappers (notably some JPEG paths) refuse RGBA and only emit BGRA.
		// Retry as BGRA and swap channels before continuing.
		if (!Decoder->GetRaw(ERGBFormat::BGRA, 8, RGBA8))
		{
			OutError = FString::Printf(TEXT("GetRaw failed (RGBA and BGRA, 8-bit) for format %d, %lldx%lld"),
				static_cast<int32>(SourceFormat),
				static_cast<int64>(Decoder->GetWidth()), static_cast<int64>(Decoder->GetHeight()));
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] MakeEquirectTempFiles: %ls", *OutError);
			return false;
		}
		for (int64 i = 0; i + 3 < RGBA8.Num(); i += 4)
		{
			Swap(RGBA8[i + 0], RGBA8[i + 2]);
		}
	}
	const int32 W = Decoder->GetWidth();
	const int32 H = Decoder->GetHeight();
	if (W <= 0 || H <= 0)
	{
		OutError = FString::Printf(TEXT("decoder returned invalid dimensions %dx%d"), W, H);
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] MakeEquirectTempFiles: %ls", *OutError);
		return false;
	}

	const FString TempDir = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("UnrealCanvasSkyboxImport_"));
	IFileManager::Get().MakeDirectory(*TempDir, true);
	Out.Dir     = TempDir;
	Out.PngPath = TempDir / (AssetName + TEXT(".png"));
	Out.HdrPath = TempDir / (AssetName + TEXT("_cube.hdr"));
	Out.Width   = W;
	Out.Height  = H;

	// PNG re-encode — produces a UE-friendly file regardless of source format.
	{
		TSharedPtr<IImageWrapper> PngEnc = ImgMod.CreateImageWrapper(EImageFormat::PNG);
		if (!PngEnc.IsValid())
		{
			OutError = TEXT("CreateImageWrapper(PNG) returned null");
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] MakeEquirectTempFiles: %ls", *OutError);
			return false;
		}
		if (!PngEnc->SetRaw(RGBA8.GetData(), RGBA8.Num(), W, H, ERGBFormat::RGBA, 8))
		{
			OutError = FString::Printf(TEXT("PNG SetRaw failed (%dx%d RGBA8)"), W, H);
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] MakeEquirectTempFiles: %ls", *OutError);
			return false;
		}
		const TArray64<uint8> PngBytes = PngEnc->GetCompressed();
		if (PngBytes.Num() == 0)
		{
			OutError = TEXT("PNG GetCompressed returned 0 bytes");
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] MakeEquirectTempFiles: %ls", *OutError);
			return false;
		}
		FArchive* Writer = IFileManager::Get().CreateFileWriter(*Out.PngPath);
		if (!Writer)
		{
			OutError = FString::Printf(TEXT("CreateFileWriter failed for: %s"), *Out.PngPath);
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] MakeEquirectTempFiles: %ls", *OutError);
			return false;
		}
		Writer->Serialize(const_cast<uint8*>(PngBytes.GetData()), PngBytes.Num());
		Writer->Close();
		delete Writer;
	}

	// HDR re-encode — sRGB-decoded to linear, written as Radiance RGBE directly.
	// We bypass IImageWrapper(HDR) here because its SetRaw input-format support
	// is inconsistent across UE versions; RGBE packing is a few lines and
	// avoids that fragility entirely. UE's UTextureFactory still reads a
	// standard Radiance file with the `#?RADIANCE` header from the temp .hdr,
	// which is what triggers the 2:1 longlat-cubemap path.
	{
		FArchive* Writer = IFileManager::Get().CreateFileWriter(*Out.HdrPath);
		if (!Writer)
		{
			OutError = FString::Printf(TEXT("CreateFileWriter(HDR) failed for: %s"), *Out.HdrPath);
			UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasBridge] MakeEquirectTempFiles: %ls", *OutError);
			return false;
		}

		// Radiance ASCII header. -Y H +X W = top-down row order (matches our buffer).
		const FString Header = FString::Printf(
			TEXT("#?RADIANCE\nFORMAT=32-bit_rle_rgbe\nEXPOSURE=1.0000000000000\n\n-Y %d +X %d\n"), H, W);
		const FTCHARToUTF8 HeaderUtf8(*Header);
		Writer->Serialize(const_cast<ANSICHAR*>(HeaderUtf8.Get()), HeaderUtf8.Length());

		// Uncompressed RGBE pixels — one 4-byte tuple per pixel, row-major.
		// (We skip Radiance run-length encoding; UE's loader handles flat RGBE.)
		TArray<uint8> RGBE;
		RGBE.SetNumUninitialized(W * 4);
		for (int32 y = 0; y < H; ++y)
		{
			for (int32 x = 0; x < W; ++x)
			{
				const int64 SrcIdx = ((int64)y * W + x) * 4;
				const FColor C(RGBA8[SrcIdx + 0], RGBA8[SrcIdx + 1], RGBA8[SrcIdx + 2], 255);
				const FLinearColor L = FLinearColor::FromSRGBColor(C);
				const float MaxC = FMath::Max3(L.R, L.G, L.B);
				uint8 R, G, B, E;
				if (MaxC < 1e-32f)
				{
					R = G = B = E = 0;
				}
				else
				{
					// std::frexp(MaxC, &Exp): MaxC = Mantissa * 2^Exp, with 0.5 <= Mantissa < 1.
					// (UE's FMath has no Frexp wrapper in this branch — go through cmath.)
					int Exp = 0;
					const float Mantissa = std::frexp(MaxC, &Exp);
					const float Scale = Mantissa * 256.0f / MaxC;
					R = (uint8)FMath::Clamp((int32)(L.R * Scale), 0, 255);
					G = (uint8)FMath::Clamp((int32)(L.G * Scale), 0, 255);
					B = (uint8)FMath::Clamp((int32)(L.B * Scale), 0, 255);
					E = (uint8)FMath::Clamp(Exp + 128, 0, 255);
				}
				RGBE[x * 4 + 0] = R;
				RGBE[x * 4 + 1] = G;
				RGBE[x * 4 + 2] = B;
				RGBE[x * 4 + 3] = E;
			}
			Writer->Serialize(RGBE.GetData(), RGBE.Num());
		}

		Writer->Close();
		delete Writer;
	}

	return true;
}

/** Import a pre-converted equirect PNG (from MakeEquirectTempFiles) as a
 *  UTexture2D under DestPackagePath. Always re-imports (bReplaceExisting=true)
 *  so a regenerated source PNG actually replaces the asset — reusing existing
 *  assets wholesale led to silent staleness in practice. Then gets the texture
 *  (null on failure) once the import has run, which can be after this tick
 *  (RunImportTasks). */
static void ImportEquirectTexture(const FString& TempPngPath, const FString& AssetName, TFunction<void(UTexture2D*)> Then)
{
	TStrongObjectPtr<UAssetImportTask> Task(NewObject<UAssetImportTask>());
	Task->Filename        = TempPngPath;
	Task->DestinationPath = DestPackagePath;
	Task->DestinationName = AssetName;
	Task->bAutomated       = true;
	Task->bReplaceExisting = true;
	Task->bSave            = true;

	UE::UnrealCanvasBridge::Import::RunImportTasks({ Task }, [Task, Then = MoveTemp(Then)]()
	{
		UTexture2D* Tex = nullptr;
		for (UObject* Asset : Task->GetObjects())
		{
			Tex = Cast<UTexture2D>(Asset);
			if (Tex) break;
		}
		if (!Tex)
		{
			Then(nullptr);
			return;
		}

		// Equirect-specific texture settings:
		// - AddressX=Wrap so seam continues across the wraparound.
		// - AddressY=Clamp so pole pixels don't bleed into the opposite hemisphere.
		// - MipGenSettings=NoMipmaps to avoid blur at the seam from mip downsampling.
		// - sRGB=true matches Unreal Canvas's PNG output, which is sRGB.
		Tex->AddressX            = TextureAddress::TA_Wrap;
		Tex->AddressY            = TextureAddress::TA_Clamp;
		Tex->MipGenSettings      = TextureMipGenSettings::TMGS_NoMipmaps;
		Tex->SRGB                = true;
		Tex->CompressionSettings = TextureCompressionSettings::TC_Default;
		Tex->UpdateResource();
		Tex->PostEditChange();
		Tex->MarkPackageDirty();
		Then(Tex);
	});
}

/** Get-or-create the unlit two-sided material that emits the equirect texture.
 *  One material per texture (not parent + MIC) — simpler asset story; user can
 *  open the material in editor to swap the sampled texture if they want. */
static UMaterial* EnsureSkyboxMaterial(UTexture2D* EquirectTex, const FString& AssetName)
{
	const FString MaterialName = TEXT("M_Skybox_") + AssetName;

	if (UMaterial* Existing = FindExistingAsset<UMaterial>(MaterialName))
	{
		return Existing;
	}

	FAssetToolsModule& AssetToolsModule = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools");
	UMaterialFactoryNew* Factory = NewObject<UMaterialFactoryNew>();
	UObject* NewAsset = AssetToolsModule.Get().CreateAsset(
		MaterialName, DestPackagePath, UMaterial::StaticClass(), Factory);
	UMaterial* Material = Cast<UMaterial>(NewAsset);
	if (!Material) return nullptr;

	Material->MaterialDomain = MD_Surface;
	Material->SetShadingModel(MSM_Unlit);
	Material->TwoSided = true;

	// Texture sample node wired straight to Emissive. We use the non-parameter
	// variant because each skybox gets its own material — there's no reuse
	// path that would benefit from runtime parameterization.
	UMaterialExpressionTextureSample* TexNode = NewObject<UMaterialExpressionTextureSample>(Material);
	TexNode->Texture                   = EquirectTex;
	TexNode->SamplerType               = SAMPLERTYPE_Color;
	TexNode->MaterialExpressionEditorX = -300;
	TexNode->MaterialExpressionEditorY = 0;

	UMaterialEditorOnlyData* EditorData = Material->GetEditorOnlyData();
	EditorData->ExpressionCollection.Expressions.Add(TexNode);
	EditorData->EmissiveColor.Expression = TexNode;

	Material->PostEditChange();
	Material->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(Material);

	return Material;
}

/** Import a pre-converted equirect HDR (from MakeEquirectTempFiles) as a
 *  UTextureCube (longlat) for IBL. Then gets the cubemap (null on failure) once
 *  the import has run (RunImportTasks). Interchange's texture pipeline and UE's
 *  legacy texture factory (with HDRImportShouldBeLongLatCubeMap = YesAll) both
 *  treat a 2:1 HDR as a longlat cubemap. The .hdr extension is what gates the
 *  longlat path, which is why we go via the HDR temp file rather than passing
 *  the raw PNG/JPG. Only the Interchange import runs off the game thread, so the
 *  legacy factory is the fallback for editors whose Interchange cannot read .hdr. */
static void ImportEquirectAsCubemap(const FString& TempHdrPath, const FString& AssetName, TFunction<void(UTextureCube*)> Then)
{
	const FString CubeAssetName = AssetName + TEXT("_cube");

	TStrongObjectPtr<UAssetImportTask> Task(NewObject<UAssetImportTask>());
	Task->Filename        = TempHdrPath;
	Task->DestinationPath = DestPackagePath;
	Task->DestinationName = CubeAssetName;
	Task->bAutomated       = true;
	Task->bReplaceExisting = true;
	Task->bSave            = true;

	// The pipeline is transient; Interchange duplicates it when the import is
	// submitted (as for the skeletal ImportAsset override).
	TStrongObjectPtr<UInterchangeGenericTexturePipeline> TexturePipeline;
	const UE::Interchange::FScopedSourceData SourceData(TempHdrPath);
	if (UInterchangeManager::IsInterchangeImportEnabled()
		&& UInterchangeManager::GetInterchangeManager().CanTranslateSourceData(SourceData.GetSourceData()))
	{
		// Our own pipeline, so a project texture pipeline that no longer lists
		// .hdr as longlat cannot turn the cubemap into a 2D texture.
		TexturePipeline.Reset(NewObject<UInterchangeGenericTexturePipeline>());
		TexturePipeline->bDetectLongLatCubemap = false;
		TexturePipeline->FileExtensionsToImportAsLongLatCubemap = { TEXT("hdr") };
		UInterchangePipelineStackOverride* PipelineOverride = NewObject<UInterchangePipelineStackOverride>();
		PipelineOverride->AddPipeline(TexturePipeline.Get());
		Task->Options = PipelineOverride;
	}
	else
	{
		UTextureFactory* TexFactory = NewObject<UTextureFactory>();
		TexFactory->HDRImportShouldBeLongLatCubeMap = EAppReturnType::YesAll;
		TexFactory->SuppressImportOverwriteDialog();
		Task->Factory = TexFactory;
	}

	UE::UnrealCanvasBridge::Import::RunImportTasks({ Task }, [Task, CubeAssetName, Then = MoveTemp(Then)]()
	{
		UTextureCube* Cube = nullptr;
		for (UObject* Asset : Task->GetObjects())
		{
			Cube = Cast<UTextureCube>(Asset);
			if (Cube)
			{
				break;
			}
		}
		if (!Cube)
		{
			// Fallback: asset-registry lookup. ImportAssetTasks sometimes reports
			// the existing asset on replace rather than re-emitting it in GetObjects().
			Cube = FindExistingAsset<UTextureCube>(CubeAssetName);
		}
		if (!Cube)
		{
			Then(nullptr);
			return;
		}

		// Cube->SRGB = false: the source RGBE .hdr we just imported is a linear
		// Radiance file. MakeEquirectTempFiles already decoded the source PNG's
		// sRGB pixels to linear (FLinearColor::FromSRGBColor) before packing as
		// RGBE, so the texels already live in linear space. Tagging the cubemap
		// SRGB=true would apply a *second* sRGB->linear transform at sample
		// time, darkening the IBL contribution and shifting hue (double-gamma).
		// No mips: IBL convolution generates its own filtered mips on capture.
		Cube->SRGB                = false;
		Cube->MipGenSettings      = TextureMipGenSettings::TMGS_NoMipmaps;
		Cube->UpdateResource();
		Cube->PostEditChange();
		Cube->MarkPackageDirty();
		Then(Cube);
	});
}

/** Import the equirect PNG, then (with bWithCubemap) the HDR as a cubemap, and
 *  call Then with both once the imports have run (null for a failed or skipped
 *  one). The cubemap import still reads the temp HDR after this returns. */
static void ImportEquirectTextures(const FEquirectTempFiles& TempFiles, const FString& AssetName, bool bWithCubemap,
	TFunction<void(UTexture2D*, UTextureCube*)> Then)
{
	ImportEquirectTexture(TempFiles.PngPath, AssetName,
		[HdrPath = TempFiles.HdrPath, AssetName, bWithCubemap, Then = MoveTemp(Then)](UTexture2D* Tex) mutable
	{
		if (!Tex || !bWithCubemap)
		{
			Then(Tex, nullptr);
			return;
		}
		ImportEquirectAsCubemap(HdrPath, AssetName,
			[StrongTex = TStrongObjectPtr<UTexture2D>(Tex), Then = MoveTemp(Then)](UTextureCube* Cube)
		{
			Then(StrongTex.Get(), Cube);
		});
	});
}

/** Spawn or update a tagged ASkyLight that uses Cubemap as SLS_SpecifiedCubemap.
 *  Returns null on World/Cubemap null or actor spawn failure. The unlit sphere
 *  alone doesn't light the scene — without this helper, meshes go black. */
static ASkyLight* EnsureSkylight(UWorld* World, UTextureCube* Cubemap, const FString& ActorTag, float Intensity)
{
	if (!World || !Cubemap) return nullptr;
	const FName TagName(*ActorTag);

	ASkyLight* SkyLight = nullptr;
	if (!ActorTag.IsEmpty())
	{
		for (TActorIterator<ASkyLight> It(World); It; ++It)
		{
			if (It->ActorHasTag(TagName))
			{
				SkyLight = *It;
				break;
			}
		}
	}

	if (!SkyLight)
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SkyLight = World->SpawnActor<ASkyLight>(ASkyLight::StaticClass(), FTransform::Identity, SpawnParams);
		if (!SkyLight) return nullptr;
		if (!ActorTag.IsEmpty()) SkyLight->Tags.Add(TagName);
		SkyLight->SetActorLabel(FString::Printf(TEXT("UnrealCanvasSkylight_%s"), *Cubemap->GetName()));
	}

	USkyLightComponent* Comp = SkyLight->GetLightComponent();
	if (!Comp) return SkyLight;

	// Movable so the cubemap swap on re-runs doesn't require a full rebuild.
	Comp->SetMobility(EComponentMobility::Movable);
	Comp->SourceType              = SLS_SpecifiedCubemap;
	Comp->Cubemap                 = Cubemap;
	Comp->Intensity               = Intensity;
	Comp->bLowerHemisphereIsBlack = false;
	Comp->SetVisibility(true);
	Comp->SetCaptureIsDirty();
	Comp->MarkRenderStateDirty();
	Comp->RecaptureSky();
	// Component-level MarkRenderStateDirty triggers a re-render but doesn't
	// flip the level package's dirty flag — without this, a SkyLight spawned
	// or re-cubemapped here gets silently dropped on save+close.
	SkyLight->MarkPackageDirty();
	return SkyLight;
}

}}} // namespace UE::UnrealCanvasBridge::Skybox

FString FUnrealCanvasSetSkyboxTool::GetDescription() const
{
	return TEXT("Imports a 2:1 equirectangular PNG into the content browser as a UTexture2D "
		"(wrap-U / clamp-V, no mips, sRGB), creates a matching unlit two-sided material that "
		"emits the texture, and spawns or updates a tagged AStaticMeshActor in the current "
		"level using the engine sphere as a large visible skybox. By default also imports the "
		"same equirect as a UTextureCube (longlat) and spawns or updates a tagged ASkyLight "
		"with SourceType=SLS_SpecifiedCubemap so the scene actually lights from the equirect — "
		"the unlit sphere alone does not light the level. Default ActorTag is \"UnrealCanvasSkybox\" "
		"so subsequent calls replace the previous skybox; pass a unique tag to keep multiple "
		"skyboxes in one level. Default Radius is 50000 cm (500 m). Re-imports stomp the "
		"existing asset so iterating on the source PNG actually updates the scene.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetSkyboxTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject TexturePathProp;
	TexturePathProp.Set(TEXT("type"), TEXT("string"));
	TexturePathProp.Set(TEXT("description"), FString::Printf(TEXT("Absolute path to a 2:1 equirect PNG on disk. "
		"Imported into %s/Skyboxes/ as a UTexture2D if not already present."), UE::UnrealCanvas::ExternalNames::GeneratedContentRoot));

	FJsonDomBuilder::FObject ActorTagProp;
	ActorTagProp.Set(TEXT("type"), TEXT("string"));
	ActorTagProp.Set(TEXT("description"), TEXT("Unique tag identifying the skybox actor in the "
		"level. Existing actors with this tag are updated rather than duplicated. Default: "
		"\"UnrealCanvasSkybox\"."));

	FJsonDomBuilder::FObject RadiusProp;
	RadiusProp.Set(TEXT("type"), TEXT("number"));
	RadiusProp.Set(TEXT("description"), TEXT("Sphere radius in centimeters. Default 50000 "
		"(500 m). The engine sphere mesh is ~100 cm diameter; the actor is scaled to reach "
		"this radius."));

	FJsonDomBuilder::FObject RotationYawProp;
	RotationYawProp.Set(TEXT("type"), TEXT("number"));
	RotationYawProp.Set(TEXT("description"), TEXT("Yaw rotation in degrees applied to the "
		"skybox actor (default 0). Use to align the equirect's yaw=0 column with a specific "
		"world direction."));

	FJsonDomBuilder::FObject SetupSkylightProp;
	SetupSkylightProp.Set(TEXT("type"), TEXT("boolean"));
	SetupSkylightProp.Set(TEXT("description"), TEXT("If true (default), also import the equirect "
		"as a UTextureCube and spawn or update a tagged ASkyLight using it as "
		"SLS_SpecifiedCubemap. This is what makes the scene actually light from the equirect — "
		"the visible sphere is unlit and contributes no IBL on its own. Set to false to skip "
		"the SkyLight when the user already has one wired manually."));

	FJsonDomBuilder::FObject SkylightIntensityProp;
	SkylightIntensityProp.Set(TEXT("type"), TEXT("number"));
	SkylightIntensityProp.Set(TEXT("description"), TEXT("Intensity scale applied to the SkyLight "
		"(default 1.0). Typical range 0.5 - 4.0 depending on equirect brightness. Ignored when "
		"SetupSkylight is false."));

	FJsonDomBuilder::FObject SkylightActorTagProp;
	SkylightActorTagProp.Set(TEXT("type"), TEXT("string"));
	SkylightActorTagProp.Set(TEXT("description"), TEXT("Unique tag identifying the SkyLight actor. "
		"Existing SkyLights with this tag are updated rather than duplicated. Default "
		"\"UnrealCanvasSkylight\". Ignored when SetupSkylight is false."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("TexturePath"),       TexturePathProp);
	Properties.Set(TEXT("ProvenancePath"),    UE::UnrealCanvasBridge::Provenance::MakeProvenancePathProperty(TEXT("TexturePath")));
	Properties.Set(TEXT("ActorTag"),          ActorTagProp);
	Properties.Set(TEXT("Radius"),            RadiusProp);
	Properties.Set(TEXT("RotationYaw"),       RotationYawProp);
	Properties.Set(TEXT("SetupSkylight"),     SetupSkylightProp);
	Properties.Set(TEXT("SkylightIntensity"), SkylightIntensityProp);
	Properties.Set(TEXT("SkylightActorTag"),  SkylightActorTagProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("TexturePath"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasSetSkyboxTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	FString TexturePath;
	FString ActorTag         = TEXT("UnrealCanvasSkybox");
	double  Radius           = 50000.0;
	double  RotationYaw      = 0.0;
	bool    SetupSkylight    = true;
	double  SkylightIntensity = 1.0;
	FString SkylightActorTag = TEXT("UnrealCanvasSkylight");
	FString ProvenancePath;

	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("TexturePath"),       TexturePath);
		Params->TryGetStringField(TEXT("ProvenancePath"),    ProvenancePath);
		Params->TryGetStringField(TEXT("ActorTag"),          ActorTag);
		Params->TryGetNumberField(TEXT("Radius"),            Radius);
		Params->TryGetNumberField(TEXT("RotationYaw"),       RotationYaw);
		Params->TryGetBoolField(  TEXT("SetupSkylight"),     SetupSkylight);
		Params->TryGetNumberField(TEXT("SkylightIntensity"), SkylightIntensity);
		Params->TryGetStringField(TEXT("SkylightActorTag"),  SkylightActorTag);
	}

	if (TexturePath.IsEmpty())
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("SetSkybox requires TexturePath.")));
		return;
	}

	// Defer to the game-thread ticker so all UObject / UWorld access happens
	// on the right thread, same pattern as the other tools in this file.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[TexturePath, ActorTag, Radius, RotationYaw, SetupSkylight, SkylightIntensity, SkylightActorTag, ProvenancePath, OnComplete](float) -> bool
	{
		if (!GEditor || !GEditor->GetEditorWorldContext().World())
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("No editor world available.")));
			return false;
		}

		const FString AssetName = UE::UnrealCanvasBridge::Skybox::MakeAssetSafeName(TexturePath);

		// One decode pass → normalized PNG + linear HDR temp files. Both UE
		// importers downstream see well-formed inputs regardless of the source
		// being JPG / progressive PNG / etc., and the HDR extension is what
		// triggers UE's 2:1 → longlat cubemap detection.
		UE::UnrealCanvasBridge::Skybox::FEquirectTempFiles TempFiles;
		FString TempFilesError;
		if (!UE::UnrealCanvasBridge::Skybox::MakeEquirectTempFiles(TexturePath, AssetName, TempFiles, TempFilesError))
		{
			if (!TempFiles.Dir.IsEmpty())
			{
				IFileManager::Get().DeleteDirectory(*TempFiles.Dir, /*RequireExists*/ false, /*Tree*/ true);
			}
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(
				FString::Printf(TEXT("Failed to prepare equirect temp files (%s): %s"),
					*TempFilesError, *TexturePath)));
			return false;
		}

		// The rest runs once the texture imports have run, which can be after
		// this tick (RunImportTasks).
		UE::UnrealCanvasBridge::Skybox::ImportEquirectTextures(TempFiles, AssetName, SetupSkylight,
			[TempFiles, AssetName, TexturePath, ActorTag, Radius, RotationYaw, SetupSkylight, SkylightIntensity, SkylightActorTag, ProvenancePath, OnComplete](UTexture2D* Tex, UTextureCube* Cube)
		{
			ON_SCOPE_EXIT
			{
				IFileManager::Get().DeleteDirectory(*TempFiles.Dir, /*RequireExists*/ false, /*Tree*/ true);
			};
			UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			if (!World)
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("No editor world available.")));
				return;
			}
			if (!Tex)
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(
					FString::Printf(TEXT("Failed to import equirect texture: %s"), *TexturePath)));
				return;
			}

			UMaterial* Material = UE::UnrealCanvasBridge::Skybox::EnsureSkyboxMaterial(Tex, AssetName);
			if (!Material)
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(
					TEXT("Failed to create or load skybox material.")));
				return;
			}

			// The textures came from re-encoded copies, so only the original's manifest describes them. Left dirty with
			// the rest of what the tool made.
			UE::UnrealCanvasBridge::Provenance::AttachFromManifest(ProvenancePath, TexturePath, { Tex, Cube, Material });

			TSoftObjectPtr<UStaticMesh> SphereSoft{FSoftObjectPath(UE::UnrealCanvasBridge::Skybox::SphereMeshPath)};
			UStaticMesh* Sphere = SphereSoft.LoadSynchronous();
			if (!Sphere)
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(
					TEXT("Failed to load engine sphere mesh /Engine/BasicShapes/Sphere.")));
				return;
			}

			// Engine sphere is ~100 cm diameter (50 cm radius) at scale 1.
			// For a target radius R (cm), scale = R / 50.
			const double UniformScale = FMath::Max(1.0, Radius / 50.0);
			const FTransform Transform(
				FRotator(0.0, RotationYaw, 0.0),
				FVector::ZeroVector,
				FVector(UniformScale, UniformScale, UniformScale));

			const FName TagName(*ActorTag);
			AStaticMeshActor* Actor = nullptr;
			if (!ActorTag.IsEmpty())
			{
				for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
				{
					if (It->ActorHasTag(TagName))
					{
						Actor = *It;
						break;
					}
				}
			}

			auto ApplySkybox = [Sphere, Material](AStaticMeshActor* InActor)
			{
				UStaticMeshComponent* Comp = InActor->GetStaticMeshComponent();
				Comp->SetStaticMesh(Sphere);
				Comp->SetMaterial(0, Material);
				// Skyboxes shouldn't block raycasts, navmesh, or player movement.
				Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				// Mobility=Movable lets the actor be re-transformed cheaply on re-runs.
				Comp->SetMobility(EComponentMobility::Movable);
				// Skyboxes don't need to cast shadows; they're emissive and surround the scene.
				Comp->SetCastShadow(false);
			};

			if (Actor)
			{
				Actor->SetActorTransform(Transform);
				ApplySkybox(Actor);
			}
			else
			{
				FActorSpawnParameters SpawnParams;
				SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				Actor = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Transform, SpawnParams);
				if (!Actor)
				{
					OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("Failed to spawn skybox actor.")));
					return;
				}
				Actor->SetMobility(EComponentMobility::Movable);
				ApplySkybox(Actor);
				if (!ActorTag.IsEmpty())
				{
					Actor->Tags.Add(TagName);
				}
				Actor->SetActorLabel(FString::Printf(TEXT("UnrealCanvasSkybox_%s"), *AssetName));
			}
			// Mark the level dirty so the spawn / re-texture lands in the next save.
			// SpawnActor + SetActorTransform on their own don't reliably flip the
			// level package's dirty flag, so a save-and-close would silently drop
			// the skybox actor without this.
			Actor->MarkPackageDirty();

			// Optional: spawn/update a tagged SkyLight from the equirect cubemap so
			// the scene actually lights from it. The visible sphere above is unlit
			// and contributes no IBL on its own; without this, meshes go dark even
			// with the skybox right behind them.
			FString SkylightFragment;
			if (SetupSkylight)
			{
				if (Cube)
				{
					ASkyLight* SkyLight = UE::UnrealCanvasBridge::Skybox::EnsureSkylight(
						World, Cube, SkylightActorTag, static_cast<float>(SkylightIntensity));
					if (SkyLight)
					{
						SkylightFragment = FString::Printf(
							TEXT(",\"skylight\":\"%s\",\"cubemap\":\"%s\",\"skylight_intensity\":%.3f"),
							*SkyLight->GetActorLabel(), *Cube->GetName(), SkylightIntensity);
					}
					else
					{
						SkylightFragment = TEXT(",\"skylight_error\":\"failed to spawn SkyLight actor\"");
					}
				}
				else
				{
					SkylightFragment = TEXT(",\"skylight_error\":\"failed to import equirect as UTextureCube\"");
				}
			}

			GEditor->NoteSelectionChange();

			const FString ResultText = FString::Printf(
				TEXT("{\"success\":true,\"actor\":\"%s\",\"material\":\"%s\",\"texture\":\"%s\",\"radius\":%.0f%s}"),
				*Actor->GetActorLabel(), *Material->GetName(), *Tex->GetName(), Radius, *SkylightFragment);
			OnComplete(UE::ModelContextProtocol::MakeTextResult(ResultText));
		});
		return false; // one-shot ticker
	}));
}

// ---------------------------------------------------------------------------
// FUnrealCanvasGetAssetsByTypeTool
// ---------------------------------------------------------------------------
FString FUnrealCanvasGetAssetsByTypeTool::GetDescription() const
{
	return TEXT("Queries the Unreal Asset Registry for assets of a given class. "
		"Returns an array of { ObjectPath, PackageName, AssetName } records. "
		"Used by the Unreal Canvas frontend to populate asset pickers (e.g. MRG preset, Level Sequence).");
}

TSharedPtr<FJsonObject> FUnrealCanvasGetAssetsByTypeTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	auto Prop = [](const TCHAR* Type, const TCHAR* Desc) -> FJsonDomBuilder::FObject
	{
		FJsonDomBuilder::FObject P;
		P.Set(TEXT("type"), Type);
		P.Set(TEXT("description"), Desc);
		return P;
	};

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("ClassPath"), Prop(TEXT("string"),
		TEXT("Top-level class path of the asset type, e.g. \"/Script/MovieRenderPipelineCore.MovieGraphConfig\" "
			"or \"/Script/LevelSequence.LevelSequence\".")));
	Properties.Set(TEXT("PackagePath"), Prop(TEXT("string"),
		TEXT("Optional content folder to scan, e.g. \"/Game\". Empty (default) = no path filter (whole registry).")));
	Properties.Set(TEXT("Recursive"), Prop(TEXT("boolean"),
		TEXT("If true (default), match subclasses and walk subdirectories of PackagePath.")));
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("ClassPath"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasGetAssetsByTypeTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	FString ClassPathStr;
	FString PackagePath;
	bool bRecursive = true;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("ClassPath"), ClassPathStr);
		Params->TryGetStringField(TEXT("PackagePath"), PackagePath);
		Params->TryGetBoolField(TEXT("Recursive"), bRecursive);
	}

	if (ClassPathStr.IsEmpty())
	{
		return UE::ModelContextProtocol::MakeErrorResult(
			TEXT("GetAssetsByType requires a non-empty ClassPath (e.g. \"/Script/MovieRenderPipelineCore.MovieGraphConfig\")."));
	}

	const FTopLevelAssetPath ClassPath(ClassPathStr);
	if (ClassPath.IsNull())
	{
		return UE::ModelContextProtocol::MakeErrorResult(
			FString::Printf(TEXT("ClassPath '%s' could not be parsed; expected the form '/Script/Module.ClassName'."), *ClassPathStr));
	}

	IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

	FARFilter Filter;
	Filter.ClassPaths.Add(ClassPath);
	Filter.bRecursiveClasses = bRecursive;
	if (!PackagePath.IsEmpty())
	{
		Filter.PackagePaths.Add(FName(*PackagePath));
		Filter.bRecursivePaths = bRecursive;
	}

	TArray<FAssetData> Found;
	AssetRegistry.GetAssets(Filter, Found);

	FJsonDomBuilder::FArray AssetsArray;
	for (const FAssetData& Asset : Found)
	{
		FJsonDomBuilder::FObject AssetObj;
		AssetObj.Set(TEXT("ObjectPath"),  Asset.GetSoftObjectPath().ToString());
		AssetObj.Set(TEXT("PackageName"), Asset.PackageName.ToString());
		AssetObj.Set(TEXT("AssetName"),   Asset.AssetName.ToString());
		AssetsArray.Add(AssetObj);
	}

	FJsonDomBuilder::FObject ResultObj;
	ResultObj.Set(TEXT("assets"), AssetsArray);

	FString ResultText;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ResultText);
	FJsonSerializer::Serialize(ResultObj.AsJsonObject(), Writer);

	return UE::ModelContextProtocol::MakeTextResult(ResultText);
}

// ---------------------------------------------------------------------------
// FUnrealCanvasExportAssetTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasExportAssetTool::GetDescription() const
{
	return TEXT("Exports a Static or Skeletal mesh asset from the content browser to a .glb file on disk and "
		"returns the file path. Used by the Unreal Canvas Mesh Input node to bring an existing Unreal mesh into the "
		"canvas (e.g. to feed the Auto-Rig node). Skeletal meshes export with skeleton + skin weights embedded. "
		"The asset's provenance, if it has any, may be written beside the file as a .c2pa sidecar with the same name, "
		"when the editor's export provenance is on and signing is set up. "
		"Runs on the game thread; completes asynchronously.");
}

TSharedPtr<FJsonObject> FUnrealCanvasExportAssetTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject AssetPathProp;
	AssetPathProp.Set(TEXT("type"), TEXT("string"));
	AssetPathProp.Set(TEXT("description"), TEXT("Content-browser path to the mesh asset, e.g. /Game/Meshes/Chair.Chair or /Game/Meshes/Chair."));

	FJsonDomBuilder::FObject DestDirProp;
	DestDirProp.Set(TEXT("type"), TEXT("string"));
	DestDirProp.Set(TEXT("description"), TEXT("Optional absolute directory to write the .glb into. Default: <ProjectSaved>/UnrealCanvasExport."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("AssetPath"), AssetPathProp);
	Properties.Set(TEXT("DestinationDir"), DestDirProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("AssetPath"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasExportAssetTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	FString AssetPath;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("AssetPath"), AssetPath) || AssetPath.IsEmpty())
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(TEXT("AssetPath is required.")));
		return;
	}

	FString DestinationDir;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("DestinationDir"), DestinationDir);
	}

	// The glTF exporter must not run inside FTSTicker::Tick; see RunOnEditorTimer.
	UE::UnrealCanvasBridge::RunOnEditorTimer([AssetPath, DestinationDir, OnComplete]()
	{
		// Load the asset. Accept both object paths (/Game/Foo.Foo) and package
		// paths (/Game/Foo) — append the asset name to the latter so LoadObject
		// resolves it.
		FString ObjectPath = AssetPath;
		if (!ObjectPath.Contains(TEXT(".")))
		{
			FString AssetName;
			ObjectPath.Split(TEXT("/"), nullptr, &AssetName, ESearchCase::IgnoreCase, ESearchDir::FromEnd);
			ObjectPath = AssetPath + TEXT(".") + AssetName;
		}

		UObject* Asset = StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath);
		if (!Asset)
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(
				FString::Printf(TEXT("Could not load asset at '%s'."), *AssetPath)));
			return;
		}

		// Resolve output directory + a sanitized .glb filename. ProjectSavedDir()
		// is relative to the editor binary's CWD — convert to a full path so
		// the server (a separate process with a different CWD) can read the
		// returned file. Applies to a user-supplied DestinationDir too.
		FString OutDir = DestinationDir.IsEmpty()
			? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasExport"))
			: DestinationDir;
		OutDir = FPaths::ConvertRelativePathToFull(OutDir);
		FPaths::NormalizeDirectoryName(OutDir);
		IFileManager::Get().MakeDirectory(*OutDir, /*Tree=*/true);

		FString BaseName = ObjectTools::SanitizeObjectName(Asset->GetName());
		const FString OutPath = FPaths::Combine(OutDir, BaseName + TEXT(".glb"));

		FString ErrText;
		if (!UE::UnrealCanvasBridge::ExportAssetToGlb(*Asset, OutPath, ErrText))
		{
			// Plain-text error — the WebUI's parseExportResponse falls back to the
			// raw text when the result isn't the success JSON, so no escaping needed.
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(
				FString::Printf(TEXT("glTF export failed for '%s': %s"), *AssetPath, *ErrText)));
			return;
		}

		// Mixed-slash JSON path is fine — the WebUI reads it via fs.readFile.
		FString JsonPath = OutPath;
		JsonPath.ReplaceInline(TEXT("\\"), TEXT("/"));
		OnComplete(UE::ModelContextProtocol::MakeTextResult(
			FString::Printf(TEXT("{\"success\":true,\"path\":\"%s\"}"), *JsonPath)));
	},
	[OnComplete]()
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(
			TEXT("glTF export requires a running editor (GEditor is null).")));
	});
}

// ---------------------------------------------------------------------------
// FUnrealCanvasGetSelectedAssetsTool
// ---------------------------------------------------------------------------
FString FUnrealCanvasGetSelectedAssetsTool::GetDescription() const
{
	return TEXT("Returns the assets currently selected in the Unreal content browser as a JSON array of "
		"{ path, name, class } (path is the full object path, e.g. /Game/Meshes/Chair.Chair; class is e.g. "
		"/Script/Engine.StaticMesh). Lets Unreal Canvas act on the user's selection — e.g. 'rig the selected mesh' "
		"creates a Mesh Input node pointed at the selected asset and wires it to Auto-Rig. Returns [] when "
		"nothing is selected. Runs on the game thread; completes asynchronously.");
}

TSharedPtr<FJsonObject> FUnrealCanvasGetSelectedAssetsTool::GetInputJsonSchema() const
{
	// No inputs — reads the live content-browser selection.
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	FJsonDomBuilder::FObject Properties;
	Schema.Set(TEXT("properties"), Properties);
	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasGetSelectedAssetsTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& /*Params*/,
	const FResultCallback& OnComplete)
{
	// Content-browser selection is Slate state — must be read on the game thread.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[OnComplete](float) -> bool
	{
		TArray<FAssetData> SelectedAssets;
		AssetSelectionUtils::GetSelectedAssets(SelectedAssets);

		FJsonDomBuilder::FArray AssetsArray;
		for (const FAssetData& Asset : SelectedAssets)
		{
			FJsonDomBuilder::FObject AssetObj;
			AssetObj.Set(TEXT("path"),  Asset.GetSoftObjectPath().ToString());
			AssetObj.Set(TEXT("name"),  Asset.AssetName.ToString());
			AssetObj.Set(TEXT("class"), Asset.AssetClassPath.ToString());
			AssetsArray.Add(AssetObj);
		}

		// Top-level JSON array — matches the frontend get_unreal_selection parser.
		OnComplete(UE::ModelContextProtocol::MakeTextResult(AssetsArray.ToString()));
		return false; // one-shot ticker
	}));
}

// ---------------------------------------------------------------------------
// FUnrealCanvasGetActorsByTypeTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasGetActorsByTypeTool::GetDescription() const
{
	return TEXT("Enumerates placed actors of a given class in the active editor world. "
		"Returns an array of { actorId, actorName, className } records (actorId is the "
		"unique object path; actorName is the display label, which may collide). "
		"Subclasses are included. Generic actor counterpart to GetAssetsByType — used by "
		"the Unreal Canvas frontend to populate actor pickers (e.g. the Viewport Render camera source).");
}

TSharedPtr<FJsonObject> FUnrealCanvasGetActorsByTypeTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject ClassProp;
	ClassProp.Set(TEXT("type"), TEXT("string"));
	ClassProp.Set(TEXT("description"), TEXT("Top-level class path of the actor type, e.g. "
		"\"/Script/Engine.CameraActor\" or \"/Script/CinematicCamera.CineCameraActor\". "
		"Blueprint subclasses (\"/Game/.../BP_Foo.BP_Foo_C\") are also accepted. Subclasses are included."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("ClassPath"), ClassProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("ClassPath"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasGetActorsByTypeTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	FString ClassPathStr;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("ClassPath"), ClassPathStr);
	}
	if (ClassPathStr.IsEmpty())
	{
		return UE::ModelContextProtocol::MakeErrorResult(
			TEXT("GetActorsByType requires a non-empty ClassPath (e.g. \"/Script/Engine.CameraActor\")."));
	}

	// Resolve to a concrete UClass. FindObject handles loaded /Script classes; the
	// FSoftClassPath fallback covers /Game Blueprint classes that aren't loaded yet.
	UClass* FilterClass = FindObject<UClass>(nullptr, *ClassPathStr);
	if (!FilterClass)
	{
		FilterClass = FSoftClassPath(ClassPathStr).TryLoadClass<AActor>();
	}
	if (!FilterClass || !FilterClass->IsChildOf(AActor::StaticClass()))
	{
		return UE::ModelContextProtocol::MakeErrorResult(
			FString::Printf(TEXT("ClassPath '%s' did not resolve to an Actor class."), *ClassPathStr));
	}

	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("No active editor world."));
	}

	FJsonDomBuilder::FArray ActorsArray;
	for (TActorIterator<AActor> It(World, FilterClass); It; ++It)
	{
		AActor* Actor = *It;
		if (!Actor)
		{
			continue;
		}
		FJsonDomBuilder::FObject ActorObj;
		ActorObj.Set(TEXT("actorId"),   Actor->GetPathName());
		ActorObj.Set(TEXT("actorName"), Actor->GetActorLabel());
		ActorObj.Set(TEXT("className"), Actor->GetClass()->GetName());
		ActorsArray.Add(ActorObj);
	}

	FJsonDomBuilder::FObject ResultObj;
	ResultObj.Set(TEXT("actors"), ActorsArray);

	FString ResultText;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ResultText);
	FJsonSerializer::Serialize(ResultObj.AsJsonObject(), Writer);

	return UE::ModelContextProtocol::MakeTextResult(ResultText);
}

// ---------------------------------------------------------------------------
// FUnrealCanvasGetCameraActorsTool
// ---------------------------------------------------------------------------

namespace UE::UnrealCanvasBridge::Private
{
	/** Short, human-friendly name of the level that owns an actor (for the picker's source hint). */
	FString UnrealCanvasActorLevelName(const AActor* Actor)
	{
		if (Actor)
		{
			if (const ULevel* Level = Actor->GetLevel())
			{
				if (const UPackage* Package = Level->GetOutermost())
				{
					return FPackageName::GetShortName(Package->GetName());
				}
			}
		}
		return TEXT("Level");
	}
}

FString FUnrealCanvasGetCameraActorsTool::GetDescription() const
{
	return TEXT("Enumerates placed camera actors for the render node camera picker. Camera-aware "
		"counterpart to GetActorsByType: each entry is flagged isSequenceBound (bound in the "
		"currently-open Level Sequence) and isSpawnable, with a 'source' (the sequence name when "
		"bound, else the owning level). Lets the picker group Sequence Cameras above Scene "
		"Cameras, mark spawnables, and show the source rather than the class. Returns "
		"{ cameras: [{ actorId, actorName, isSequenceBound, isSpawnable, source }] }.");
}

TSharedPtr<FJsonObject> FUnrealCanvasGetCameraActorsTool::GetInputJsonSchema() const
{
	// No inputs: the camera set + open-sequence context come from the editor.
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), FJsonDomBuilder::FObject());
	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasGetCameraActorsTool::Run(const TSharedPtr<FJsonObject>& /*Params*/)
{
	namespace Private = UE::UnrealCanvasBridge::Private;

	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("No active editor world."));
	}

	// Cameras bound in the currently-open Level Sequence get sorted to the top and
	// marked (spawnable). Scope is intentionally the open sequence only — resolving
	// bindings (esp. spawnables, which only exist while the sequence is loaded) needs
	// the live Sequencer context; unloaded sequences are out of scope.
	TMap<const AActor*, bool> SeqBoundCameras; // actor -> bIsSpawnable
	FString SequenceName;
	if (ULevelSequence* Sequence = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence())
	{
		SequenceName = Sequence->GetName();
		if (UMovieScene* MovieScene = Sequence->GetMovieScene())
		{
			// "Spawned by the sequence" spans both systems: the legacy
			// FMovieSceneSpawnable array (pre-5.5 sequences) and the current binding
			// system, where it's a possessable carrying a spawnable custom binding —
			// either a true UMovieSceneSpawnableBindingBase or a
			// UMovieSceneReplaceableBindingBase (which preview-spawns in the editor,
			// matching how the Outliner marks it). Mirrors SpawnTrackEditor /
			// SequencerUtilities.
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

			auto CollectBoundCameras = [&SeqBoundCameras](const FGuid& Guid, bool bSpawnable)
			{
				const TArray<UObject*> Bound = ULevelSequenceEditorBlueprintLibrary::GetBoundObjects(
					FMovieSceneObjectBindingID(UE::MovieScene::FRelativeObjectBindingID(Guid)));
				for (UObject* Obj : Bound)
				{
					if (const UCameraComponent* Cam = MovieSceneHelpers::CameraComponentFromRuntimeObject(Obj))
					{
						if (const AActor* Owner = Cam->GetOwner())
						{
							SeqBoundCameras.FindOrAdd(Owner) = bSpawnable;
						}
					}
				}
			};

			// New-system spawnables are possessables, so the possessable loop covers
			// them; per-guid IsGuidSpawnable tags which are spawnable. The legacy
			// spawnable loop handles old-format sequences.
			for (int32 i = 0; i < MovieScene->GetPossessableCount(); ++i)
			{
				const FGuid Guid = MovieScene->GetPossessable(i).GetGuid();
				CollectBoundCameras(Guid, IsGuidSpawnable(Guid));
			}
			for (int32 i = 0; i < MovieScene->GetSpawnableCount(); ++i)
			{
				CollectBoundCameras(MovieScene->GetSpawnable(i).GetGuid(), /*bSpawnable=*/true);
			}
		}
	}

	FJsonDomBuilder::FArray CamerasArray;
	for (TActorIterator<ACameraActor> It(World); It; ++It)
	{
		ACameraActor* Actor = *It;
		if (!Actor)
		{
			continue;
		}
		const bool* SpawnablePtr = SeqBoundCameras.Find(Actor);
		const bool bSequenceBound = (SpawnablePtr != nullptr);
		const bool bSpawnable = bSequenceBound && *SpawnablePtr;

		FJsonDomBuilder::FObject CamObj;
		CamObj.Set(TEXT("actorId"),         Actor->GetPathName());
		CamObj.Set(TEXT("actorName"),       Actor->GetActorLabel());
		CamObj.Set(TEXT("isSequenceBound"), bSequenceBound);
		CamObj.Set(TEXT("isSpawnable"),     bSpawnable);
		CamObj.Set(TEXT("source"),          bSequenceBound ? SequenceName : Private::UnrealCanvasActorLevelName(Actor));
		CamerasArray.Add(CamObj);
	}

	FJsonDomBuilder::FObject ResultObj;
	ResultObj.Set(TEXT("cameras"), CamerasArray);

	FString ResultText;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ResultText);
	FJsonSerializer::Serialize(ResultObj.AsJsonObject(), Writer);

	return UE::ModelContextProtocol::MakeTextResult(ResultText);
}

// ---------------------------------------------------------------------------
// FUnrealCanvasResolveRenderResolutionTool
// ---------------------------------------------------------------------------

FString FUnrealCanvasResolveRenderResolutionTool::GetDescription() const
{
	return TEXT("Computes the output resolution a Viewport Render would produce for the given "
		"PresetPath + Resolution + CameraSource, without rendering. Reuses the same conform "
		"helpers as the render, so the result is exactly what would be rendered. Returns "
		"{ width, height, cameraAspect, source } (source is \"camera\" or \"viewport\"). "
		"Used by the frontend to preview what Auto/Match resolves to.");
}

TSharedPtr<FJsonObject> FUnrealCanvasResolveRenderResolutionTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("PresetPath"), UE::UnrealCanvasBridge::Render::BuildPresetPathSchemaProp());
	Properties.Set(TEXT("Resolution"), UE::UnrealCanvasBridge::Render::BuildResolutionSchemaProp());
	Properties.Set(TEXT("CameraSource"), UE::UnrealCanvasBridge::Render::BuildCameraSourceSchemaProp());
	Schema.Set(TEXT("properties"), Properties);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasResolveRenderResolutionTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	FString PresetPathOverride;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("PresetPath"), PresetPathOverride);
	}

	// Load (not duplicate) the preset just to read its current OutputResolution.
	UMovieGraphConfig* Preset = UE::UnrealCanvasBridge::Render::LoadMRGPreset(PresetPathOverride);
	if (!Preset)
	{
		return UE::ModelContextProtocol::MakeErrorResult(
			TEXT("No MRG preset configured. Set one in Editor Preferences > Plugins > Unreal Canvas > Movie Render Graph."));
	}

	UE::UnrealCanvasBridge::Render::FUnrealCanvasResolutionRequest ResReq;
	UE::UnrealCanvasBridge::Render::ParseResolutionRequest(Params, ResReq);
	// One parse/resolve of the camera source yields both the aspect and whether it came from
	// a specific camera (for the source label), so the actor isn't resolved twice.
	bool bFromCamera = false;
	const float CamAspect = UE::UnrealCanvasBridge::Render::ResolveRenderCameraAspect(Params, &bFromCamera);
	const FIntPoint ConfigRes = UE::UnrealCanvasBridge::Render::GetConfigResolution(Preset);
	bool bAspectAdjusted = false;
	const FIntPoint Res = UE::UnrealCanvasBridge::Render::ResolveConformedResolution(ResReq, CamAspect, ConfigRes, &bAspectAdjusted);

	FJsonDomBuilder::FObject ResultObj;
	ResultObj.Set(TEXT("width"), Res.X);
	ResultObj.Set(TEXT("height"), Res.Y);
	ResultObj.Set(TEXT("cameraAspect"), CamAspect);
	ResultObj.Set(TEXT("source"), bFromCamera ? TEXT("camera") : TEXT("viewport"));
	ResultObj.Set(TEXT("aspectAdjusted"), bAspectAdjusted);

	FString ResultText;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ResultText);
	FJsonSerializer::Serialize(ResultObj.AsJsonObject(), Writer);

	return UE::ModelContextProtocol::MakeTextResult(ResultText);
}

static FLevelEditorViewportClient* FindPickerViewportClient()
{
	if (!GEditor)
	{
		return nullptr;
	}
	for (FLevelEditorViewportClient* Client : GEditor->GetLevelViewportClients())
	{
		if (Client && Client->IsPerspective() && Client->Viewport)
		{
			return Client;
		}
	}
	return nullptr;
}

static UWorld* GetPickerViewportWorld()
{
	FLevelEditorViewportClient* VC = FindPickerViewportClient();
	return VC ? VC->GetWorld() : nullptr;
}

FString FUnrealCanvasPickActorTool::GetDescription() const
{
	return TEXT("Resolves the actor rendered at a normalized screen UV (u=0 left, "
		"u=1 right; v=0 top, v=1 bottom) via the editor viewport's hit-proxy map. "
		"Returns {actorId, actorName} when an actor was hit (both null otherwise). "
		"actorId is the unique UE path name — pass it to AssignStencilID / "
		"ClearStencilID for the round-trip. actorName is the display label and may "
		"collide with other actors. Note: while in PIE, actorId carries a "
		"session-scoped prefix (UEDPIE_<N>_...) and will not resolve after the "
		"PIE session ends — re-pick the actor after restarting PIE.");
}

TSharedPtr<FJsonObject> FUnrealCanvasPickActorTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject UProp;
	UProp.Set(TEXT("type"), TEXT("number"));
	UProp.Set(TEXT("description"), TEXT("Normalized screen X (0=left, 1=right)"));

	FJsonDomBuilder::FObject VProp;
	VProp.Set(TEXT("type"), TEXT("number"));
	VProp.Set(TEXT("description"), TEXT("Normalized screen Y (0=top, 1=bottom)"));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("u"), UProp);
	Properties.Set(TEXT("v"), VProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("u"));
	Required.Add(TEXT("v"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasPickActorTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	double U = 0.5, V = 0.5;
	if (Params.IsValid())
	{
		Params->TryGetNumberField(TEXT("u"), U);
		Params->TryGetNumberField(TEXT("v"), V);
	}
	U = FMath::Clamp(U, 0.0, 1.0);
	V = FMath::Clamp(V, 0.0, 1.0);

	if (!GEditor)
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("GEditor not available."));
	}

	FLevelEditorViewportClient* VC = FindPickerViewportClient();
	if (!VC)
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("No perspective viewport found."));
	}

	// HHitProxy maps a rendered pixel back to its actor. Independent of physics
	// collision setup, so meshes with no collision (backdrops, blockouts) still
	// pick correctly. Matches the editor's built-in click-to-select behaviour.
	const FIntPoint VPSize = VC->Viewport->GetSizeXY();
	if (VPSize.X <= 0 || VPSize.Y <= 0)
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("Viewport size is zero — viewport has not rendered yet."));
	}
	const int32 PX = FMath::Clamp(FMath::RoundToInt(U * VPSize.X), 0, VPSize.X - 1);
	const int32 PY = FMath::Clamp(FMath::RoundToInt(V * VPSize.Y), 0, VPSize.Y - 1);

	// Force the proxy buffer to refresh — in realtime mode UE doesn't repaint the
	// hit-proxy pass each tick, so a ClearAllStencils render-state storm leaves it stale.
	VC->Viewport->InvalidateHitProxy();

	AActor* PickedActor = nullptr;
	if (HHitProxy* HitProxy = VC->Viewport->GetHitProxy(PX, PY))
	{
		if (HitProxy->IsA(HActor::StaticGetType()))
		{
			PickedActor = static_cast<HActor*>(HitProxy)->Actor;
		}
		else if (HitProxy->IsA(HInstancedStaticMeshInstance::StaticGetType()))
		{
			// ISMC / HISM instances expose a Component pointer; the owner actor
			// is the stencil-targetable thing the user clicked on.
			HInstancedStaticMeshInstance* HInst = static_cast<HInstancedStaticMeshInstance*>(HitProxy);
			PickedActor = HInst->Component ? HInst->Component->GetOwner() : nullptr;
		}
	}

	TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
	if (PickedActor)
	{
		// actorId is the unique handle for Assign/Clear round-trip (path name,
		// stable across sessions). actorName is the display label and may collide.
		Out->SetStringField(TEXT("actorId"),   PickedActor->GetPathName());
		Out->SetStringField(TEXT("actorName"), PickedActor->GetActorLabel());
	}
	else
	{
		Out->SetField(TEXT("actorId"),   MakeShared<FJsonValueNull>());
		Out->SetField(TEXT("actorName"), MakeShared<FJsonValueNull>());
	}
	FString OutText;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutText);
	FJsonSerializer::Serialize(Out, Writer);
	return UE::ModelContextProtocol::MakeTextResult(OutText);
}

// Resolve an actor by its path name (O(1) global object lookup, then constrained
// to the picker's viewport world so PIE / editor actors don't cross-resolve) or,
// when actorId wasn't supplied at all, by iterating the world matching the
// display label (O(N) and ambiguous when labels collide — first match).
static AActor* ResolveActor(UWorld* World, const FString& ActorId, const FString& ActorName)
{
	if (!ActorId.IsEmpty())
	{
		AActor* Found = FindObject<AActor>(nullptr, *ActorId);
		return (Found && Found->GetWorld() == World) ? Found : nullptr;
	}
	if (!ActorName.IsEmpty())
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->GetActorLabel() == ActorName)
			{
				return *It;
			}
		}
	}
	return nullptr;
}

static void ApplyStencilToActor(AActor* Actor, bool bEnable, int32 StencilId)
{
	for (UActorComponent* Comp : Actor->GetComponents())
	{
		if (UPrimitiveComponent* PC = Cast<UPrimitiveComponent>(Comp))
		{
			PC->SetRenderCustomDepth(bEnable);
			PC->SetCustomDepthStencilValue(StencilId);
		}
	}
}

FString FUnrealCanvasAssignStencilTool::GetDescription() const
{
	return TEXT("Enables CustomDepth rendering on an actor's primitive components and sets the "
		"stencil value (1-254) so the stencil matte shader can isolate it. "
		"When actorId is provided it is the sole identifier — a failed lookup returns "
		"\"Actor not found\" rather than retrying by actorName, so the caller learns its "
		"bookkeeping is stale instead of silently stenciling a same-labeled duplicate. "
		"actorName is consulted ONLY when actorId is absent (legacy callers, or actors the "
		"WebUI doesn't yet have an id for). At least one must be provided.");
}

TSharedPtr<FJsonObject> FUnrealCanvasAssignStencilTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject IdProp;
	IdProp.Set(TEXT("type"), TEXT("string"));
	IdProp.Set(TEXT("description"), TEXT("Unique actor path name (preferred). Returned by PickActorAtViewportUV as actorId."));

	FJsonDomBuilder::FObject NameProp;
	NameProp.Set(TEXT("type"), TEXT("string"));
	NameProp.Set(TEXT("description"), TEXT("Actor display label (fallback; ambiguous when duplicates exist)."));

	FJsonDomBuilder::FObject StencilProp;
	StencilProp.Set(TEXT("type"), TEXT("integer"));
	StencilProp.Set(TEXT("description"), TEXT("Stencil ID (1-254)"));
	StencilProp.Set(TEXT("minimum"), 1);
	StencilProp.Set(TEXT("maximum"), 254);

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("actorId"),   IdProp);
	Properties.Set(TEXT("actorName"), NameProp);
	Properties.Set(TEXT("stencilId"), StencilProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("stencilId"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasAssignStencilTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	FString ActorId, ActorName;
	int32 StencilId = 0;
	bool bHasStencilId = false;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("actorId"),   ActorId);
		Params->TryGetStringField(TEXT("actorName"), ActorName);
		bHasStencilId = Params->TryGetNumberField(TEXT("stencilId"), StencilId);
	}

	if (ActorId.IsEmpty() && ActorName.IsEmpty())
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("actorId or actorName is required."));
	}
	// Reject out-of-range explicitly rather than silently clamping.
	if (!bHasStencilId || StencilId < 1 || StencilId > 254)
	{
		return UE::ModelContextProtocol::MakeErrorResult(
			FString::Printf(TEXT("stencilId must be in [1, 254]; got %d."), StencilId));
	}

	UWorld* World = GetPickerViewportWorld();
	if (!World)
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("No perspective viewport world."));
	}

	AActor* Actor = ResolveActor(World, ActorId, ActorName);
	if (!Actor)
	{
		return UE::ModelContextProtocol::MakeErrorResult(
			FString::Printf(TEXT("Actor not found (actorId='%s', actorName='%s')."), *ActorId, *ActorName));
	}
	ApplyStencilToActor(Actor, /*bEnable=*/true, StencilId);
	return UE::ModelContextProtocol::MakeTextResult(TEXT("{\"success\":true}"));
}

FString FUnrealCanvasClearStencilTool::GetDescription() const
{
	return TEXT("Disables CustomDepth rendering on an actor's primitive components and resets "
		"its stencil value to 0. When actorId is provided it is the sole identifier — a "
		"failed lookup returns \"Actor not found\" rather than retrying by actorName, so "
		"the caller hears about stale bookkeeping instead of clearing the wrong duplicate. "
		"actorName is consulted ONLY when actorId is absent. At least one must be provided.");
}

TSharedPtr<FJsonObject> FUnrealCanvasClearStencilTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject IdProp;
	IdProp.Set(TEXT("type"), TEXT("string"));
	IdProp.Set(TEXT("description"), TEXT("Unique actor path name (preferred). Returned by PickActorAtViewportUV as actorId."));

	FJsonDomBuilder::FObject NameProp;
	NameProp.Set(TEXT("type"), TEXT("string"));
	NameProp.Set(TEXT("description"), TEXT("Actor display label (fallback; ambiguous when duplicates exist)."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("actorId"),   IdProp);
	Properties.Set(TEXT("actorName"), NameProp);
	Schema.Set(TEXT("properties"), Properties);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasClearStencilTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	FString ActorId, ActorName;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("actorId"),   ActorId);
		Params->TryGetStringField(TEXT("actorName"), ActorName);
	}

	if (ActorId.IsEmpty() && ActorName.IsEmpty())
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("actorId or actorName is required."));
	}

	UWorld* World = GetPickerViewportWorld();
	if (!World)
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("No perspective viewport world."));
	}

	AActor* Actor = ResolveActor(World, ActorId, ActorName);
	if (!Actor)
	{
		return UE::ModelContextProtocol::MakeErrorResult(
			FString::Printf(TEXT("Actor not found (actorId='%s', actorName='%s')."), *ActorId, *ActorName));
	}
	ApplyStencilToActor(Actor, /*bEnable=*/false, /*StencilId=*/0);
	return UE::ModelContextProtocol::MakeTextResult(TEXT("{\"success\":true}"));
}

FString FUnrealCanvasClearAllStencilsTool::GetDescription() const
{
	return TEXT("Disables CustomDepth rendering and resets the stencil value. "
		"Pass actorIds (preferred — unique path names from PickActorAtViewportUV) and/or "
		"actorNames (fallback — display labels) to scope the clear; the two lists are "
		"unioned. Pass an empty array to scope to nothing (no-op). Omit both arrays "
		"to clear every actor in the picker's viewport world with bRenderCustomDepth=true. "
		"Returns clearedActorCount (comparable to the requested length to detect stale "
		"entries) and clearedComponentCount (per-primitive total).");
}

TSharedPtr<FJsonObject> FUnrealCanvasClearAllStencilsTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject StrItem;
	StrItem.Set(TEXT("type"), TEXT("string"));

	FJsonDomBuilder::FObject IdsProp;
	IdsProp.Set(TEXT("type"), TEXT("array"));
	IdsProp.Set(TEXT("items"), StrItem);
	IdsProp.Set(TEXT("description"), TEXT("Optional. Actor path names (preferred — unique). Union'd with actorNames if both provided."));

	FJsonDomBuilder::FObject NamesProp;
	NamesProp.Set(TEXT("type"), TEXT("array"));
	NamesProp.Set(TEXT("items"), StrItem);
	NamesProp.Set(TEXT("description"), TEXT("Optional. Actor labels (legacy; ambiguous when duplicates exist). When neither actorIds nor actorNames is provided, clears every actor in the picker's viewport world (the same world targeted by AssignStencilID / ClearStencilID)."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("actorIds"),   IdsProp);
	Properties.Set(TEXT("actorNames"), NamesProp);
	Schema.Set(TEXT("properties"), Properties);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasClearAllStencilsTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	UWorld* World = GetPickerViewportWorld();
	if (!World)
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("No perspective viewport world."));
	}

	// Scoped clear: filter activation is by KEY PRESENCE (an empty array means
	// "match nothing", not "clear all"). The two sets are unioned, not zipped.
	TSet<FString> IdFilter, NameFilter;
	bool bHasIdFilter = false, bHasNameFilter = false;
	if (Params.IsValid())
	{
		const TArray<TSharedPtr<FJsonValue>>* IdsArray = nullptr;
		if (Params->TryGetArrayField(TEXT("actorIds"), IdsArray) && IdsArray)
		{
			bHasIdFilter = true;
			for (const TSharedPtr<FJsonValue>& Val : *IdsArray)
			{
				FString S;
				if (Val.IsValid() && Val->TryGetString(S) && !S.IsEmpty())
				{
					IdFilter.Add(S);
				}
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* NamesArray = nullptr;
		if (Params->TryGetArrayField(TEXT("actorNames"), NamesArray) && NamesArray)
		{
			bHasNameFilter = true;
			for (const TSharedPtr<FJsonValue>& Val : *NamesArray)
			{
				FString S;
				if (Val.IsValid() && Val->TryGetString(S) && !S.IsEmpty())
				{
					NameFilter.Add(S);
				}
			}
		}
	}
	const bool bUseFilter = bHasIdFilter || bHasNameFilter;

	int32 ClearedActorCount = 0;
	int32 ClearedComponentCount = 0;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (bUseFilter
		    && !IdFilter.Contains(It->GetPathName())
		    && !NameFilter.Contains(It->GetActorLabel()))
		{
			continue;
		}
		bool bClearedAnyOnThisActor = false;
		for (UActorComponent* Comp : It->GetComponents())
		{
			if (UPrimitiveComponent* PC = Cast<UPrimitiveComponent>(Comp))
			{
				if (PC->bRenderCustomDepth)
				{
					PC->SetRenderCustomDepth(false);
					PC->SetCustomDepthStencilValue(0);
					++ClearedComponentCount;
					bClearedAnyOnThisActor = true;
				}
			}
		}
		if (bClearedAnyOnThisActor)
		{
			++ClearedActorCount;
		}
	}

	return UE::ModelContextProtocol::MakeTextResult(
		FString::Printf(
			TEXT("{\"success\":true,\"clearedActorCount\":%d,\"clearedComponentCount\":%d}"),
			ClearedActorCount, ClearedComponentCount));
}

FString FUnrealCanvasSetStencilColorMapTool::GetDescription() const
{
	return TEXT("Updates the stencil color map used by the viewport streaming compute shaders. "
		"Each group maps a stencil ID (1-254) to an RGB color (0-255). "
		"Call this whenever color groups are added, removed, or changed.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetStencilColorMapTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject GroupItem;
	GroupItem.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject ItemProps;

	FJsonDomBuilder::FObject SidProp;
	SidProp.Set(TEXT("type"), TEXT("integer"));
	SidProp.Set(TEXT("description"), TEXT("Stencil ID (1-254)"));
	ItemProps.Set(TEXT("stencilId"), SidProp);

	auto ColorChannelProp = [](const TCHAR* Desc) -> FJsonDomBuilder::FObject
	{
		FJsonDomBuilder::FObject P;
		P.Set(TEXT("type"), TEXT("integer"));
		P.Set(TEXT("description"), Desc);
		return P;
	};
	ItemProps.Set(TEXT("r"), ColorChannelProp(TEXT("Red 0-255")));
	ItemProps.Set(TEXT("g"), ColorChannelProp(TEXT("Green 0-255")));
	ItemProps.Set(TEXT("b"), ColorChannelProp(TEXT("Blue 0-255")));

	FJsonDomBuilder::FObject VisibleProp;
	VisibleProp.Set(TEXT("type"), TEXT("boolean"));
	VisibleProp.Set(TEXT("description"), TEXT("Optional. When false the group is excluded from the matte pass. Default true."));
	ItemProps.Set(TEXT("visible"), VisibleProp);

	GroupItem.Set(TEXT("properties"), ItemProps);

	FJsonDomBuilder::FObject GroupsProp;
	GroupsProp.Set(TEXT("type"), TEXT("array"));
	GroupsProp.Set(TEXT("items"), GroupItem);
	GroupsProp.Set(TEXT("description"), TEXT("Array of stencil-to-color mappings (max 32)"));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("groups"), GroupsProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("groups"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSetStencilColorMapTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	if (!Params.IsValid())
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("Missing params."));
	}

	const TArray<TSharedPtr<FJsonValue>>* GroupsArray = nullptr;
	if (!Params->TryGetArrayField(TEXT("groups"), GroupsArray) || !GroupsArray)
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("'groups' array is required."));
	}

	TArray<FUnrealCanvasStencilColorEntry> ColorMap;
	for (const TSharedPtr<FJsonValue>& Val : *GroupsArray)
	{
		const TSharedPtr<FJsonObject>* ObjPtr = nullptr;
		if (!Val->TryGetObject(ObjPtr) || !ObjPtr)
		{
			continue;
		}
		const TSharedPtr<FJsonObject>& Obj = *ObjPtr;

		int32 StencilId = 0, R = 0, G = 0, B = 0;
		Obj->TryGetNumberField(TEXT("stencilId"), StencilId);
		Obj->TryGetNumberField(TEXT("r"), R);
		Obj->TryGetNumberField(TEXT("g"), G);
		Obj->TryGetNumberField(TEXT("b"), B);

		bool bVisible = true;
		Obj->TryGetBoolField(TEXT("visible"), bVisible);

		if (StencilId < 1 || StencilId > 254)
		{
			continue;
		}

		FUnrealCanvasStencilColorEntry Entry;
		Entry.StencilId = static_cast<uint8>(FMath::Clamp(StencilId, 1, 254));
		Entry.R         = static_cast<uint8>(FMath::Clamp(R, 0, 255));
		Entry.G         = static_cast<uint8>(FMath::Clamp(G, 0, 255));
		Entry.B         = static_cast<uint8>(FMath::Clamp(B, 0, 255));
		Entry.bVisible  = bVisible;
		ColorMap.Add(Entry);

		if (ColorMap.Num() >= 32)
		{
			break;
		}
	}

	FUnrealCanvasViewportStreamer::Get().SetStencilColorMap(ColorMap);

	return UE::ModelContextProtocol::MakeTextResult(
		FString::Printf(TEXT("{\"success\":true,\"groupCount\":%d}"), ColorMap.Num()));
}

FString FUnrealCanvasSetDepthRangeTool::GetDescription() const
{
	return TEXT("Set the depth normalize pass parameters: cm cutoffs (nearCm/farCm; 0 or omitted = "
		"use per-frame min/max) and encoding (\"ndc\" | \"metric\" | \"hilbert\"). NDC outputs "
		"raw reverse-Z grayscale (near=bright; ControlNet-style). Metric outputs linear cm "
		"grayscale (near=dark; current default). Hilbert outputs Vision Banana RGB (power "
		"transform + 3D Hilbert curve walk through the RGB cube).");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetDepthRangeTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject NearProp;
	NearProp.Set(TEXT("type"), TEXT("number"));
	NearProp.Set(TEXT("description"), TEXT("Near cutoff in cm. 0 / omitted = use frame min."));
	NearProp.Set(TEXT("minimum"), 0);

	FJsonDomBuilder::FObject FarProp;
	FarProp.Set(TEXT("type"), TEXT("number"));
	FarProp.Set(TEXT("description"), TEXT("Far cutoff in cm. 0 / omitted = use frame max."));
	FarProp.Set(TEXT("minimum"), 0);

	FJsonDomBuilder::FObject EncodingProp;
	EncodingProp.Set(TEXT("type"), TEXT("string"));
	EncodingProp.Set(TEXT("description"), TEXT("Output encoding. Omit to leave the current mode unchanged."));
	FJsonDomBuilder::FArray EncodingEnum;
	EncodingEnum.Add(TEXT("ndc"));
	EncodingEnum.Add(TEXT("metric"));
	EncodingEnum.Add(TEXT("hilbert"));
	EncodingProp.Set(TEXT("enum"), EncodingEnum);

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("nearCm"),   NearProp);
	Properties.Set(TEXT("farCm"),    FarProp);
	Properties.Set(TEXT("encoding"), EncodingProp);
	Schema.Set(TEXT("properties"), Properties);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSetDepthRangeTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	double NearCm = 0.0, FarCm = 0.0;
	FString Encoding;
	bool bEncodingProvided = false;
	if (Params.IsValid())
	{
		Params->TryGetNumberField(TEXT("nearCm"), NearCm);
		Params->TryGetNumberField(TEXT("farCm"),  FarCm);
		bEncodingProvided = Params->TryGetStringField(TEXT("encoding"), Encoding);
	}
	FUnrealCanvasViewportStreamer::Get().SetDepthRange(static_cast<float>(NearCm), static_cast<float>(FarCm));
	if (bEncodingProvided)
	{
		uint8 EncIdx = 1; // default Metric
		if (Encoding.Equals(TEXT("ndc"), ESearchCase::IgnoreCase))
		{
			EncIdx = 0;
		}
		else if (Encoding.Equals(TEXT("metric"), ESearchCase::IgnoreCase))
		{
			EncIdx = 1;
		}
		else if (Encoding.Equals(TEXT("hilbert"), ESearchCase::IgnoreCase))
		{
			EncIdx = 2;
		}
		else
		{
			return UE::ModelContextProtocol::MakeErrorResult(
				FString::Printf(TEXT("encoding must be \"ndc\", \"metric\", or \"hilbert\"; got \"%s\"."), *Encoding));
		}
		FUnrealCanvasViewportStreamer::Get().SetDepthEncoding(EncIdx);
	}
	return UE::ModelContextProtocol::MakeTextResult(
		FString::Printf(TEXT("{\"success\":true,\"nearCm\":%.3f,\"farCm\":%.3f}"), NearCm, FarCm));
}

FString FUnrealCanvasSetCaptureStageTool::GetDescription() const
{
	return TEXT("Select the post-process stage at which scene color (AND stencil compositing) "
		"runs for the viewport stream. \"pre_postprocess\" = linear HDR scene color before "
		"post-process (sRGB-encoded on capture so it's display-correct; legacy linear-HDR "
		"stencil path); \"post_tonemap\" = after the Tonemap pass (includes TSR/TAA in modern "
		"UE5); \"post_final\" = after FXAA/SMAA when enabled. Stencil compositing runs at the "
		"selected stage (no longer forced to pre_postprocess). Default: post_final. Cascades "
		"automatically when the chosen stage's PP pass isn't enabled in the project: "
		"post_final -> post_tonemap -> pre_postprocess. First frame after stream start may "
		"briefly show pre_postprocess color while the predictor warms up.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetCaptureStageTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject StageProp;
	StageProp.Set(TEXT("type"), TEXT("string"));
	StageProp.Set(TEXT("description"), TEXT("Capture stage: pre_postprocess | post_tonemap | post_final."));
	FJsonDomBuilder::FArray StageEnum;
	StageEnum.Add(TEXT("pre_postprocess"));
	StageEnum.Add(TEXT("post_tonemap"));
	StageEnum.Add(TEXT("post_final"));
	StageProp.Set(TEXT("enum"), StageEnum);

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("stage"), StageProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("stage"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSetCaptureStageTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	FString StageStr;
	if (!Params.IsValid() || !Params->TryGetStringField(TEXT("stage"), StageStr))
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("Missing required string field \"stage\"."));
	}
	uint8 StageIdx;
	if (StageStr.Equals(TEXT("pre_postprocess"), ESearchCase::IgnoreCase))
	{
		StageIdx = 0;
	}
	else if (StageStr.Equals(TEXT("post_tonemap"), ESearchCase::IgnoreCase))
	{
		StageIdx = 1;
	}
	else if (StageStr.Equals(TEXT("post_final"), ESearchCase::IgnoreCase))
	{
		StageIdx = 2;
	}
	else
	{
		return UE::ModelContextProtocol::MakeErrorResult(
			FString::Printf(TEXT("stage must be one of \"pre_postprocess\" | \"post_tonemap\" | \"post_final\"; got \"%s\"."), *StageStr));
	}
	FUnrealCanvasViewportStreamer::Get().SetCaptureStage(StageIdx);
	return UE::ModelContextProtocol::MakeTextResult(
		FString::Printf(TEXT("{\"success\":true,\"stage\":\"%s\"}"), *StageStr.ToLower()));
}

// ── AskAssistant ────────────────────────────────────────────────────────────
// Drives the in-editor AI Assistant (EDA) plugin from the Unreal Canvas canvas. See
// FUnrealCanvasAskAssistantTool in UnrealCanvasBridgeTools.h.

/**
 * Fallback system prompt for a caller that creates a conversation without
 * supplying one.
 *
 * Deliberately minimal: the real prompt is Unreal Canvas's to write and arrives as the
 * `systemPrompt` param (the canvas system prompt in
 * src/lib/unreal/askAssistant.ts in the web frontend repo), where it sits beside the
 * hiddenContext builder it describes and ships with a frontend build rather than
 * an engine rebuild. This exists so a hand-made AskAssistant call — MCP
 * Inspector, a test, an older frontend — still gets framing instead of the
 * unprompted conversation every ask used to get.
 */
static const TCHAR* const UNREALCANVAS_FALLBACK_SYSTEM_PROMPT =
	TEXT("You are answering a question asked from the Unreal Canvas canvas inside the Unreal Editor. "
	     "Unreal Canvas is a node-graph tool for AI asset generation; the question is about the node(s) "
	     "the user selected, described in the hidden JSON block on their message. Load the "
	     "Unreal Canvas toolset; its three tools are a dispatch layer, not the capabilities, so call "
	     "list_tools first to see what is available and run_tool to invoke one. Prefer running a "
	     "saved workflow over building one.");

FString FUnrealCanvasAskAssistantTool::GetDescription() const
{
	return TEXT("Sends 'message' to the in-editor AI Assistant, opening its panel, plus optional "
		"'hiddenContext' (extra context appended to the model input but not shown in chat — e.g. serialized "
		"canvas node context as JSON). Continues 'conversationId' when supplied; when it is omitted, CREATES "
		"the conversation first, applying 'systemPrompt' (durable framing for the whole conversation) and "
		"'devOptions' (dev-options JSON object). Both are creation-only and are ignored when continuing, so "
		"put durable role/constraint text in 'systemPrompt' and volatile per-turn state in 'hiddenContext', "
		"which is re-sent every turn. Refuses while the assistant is generating — sending mid-turn corrupts "
		"the tool_use/tool_result sequence, and creating abandons the in-flight turn — so check "
		"GetAssistantStatus first. Returns {\"conversationId\": <id>} as soon as the message is bound; it "
		"does NOT wait for the assistant's reply, which renders in the panel. Backs the canvas 'Ask the "
		"Assistant' affordance when the in-app assistant is disabled. Runs on the game thread; completes "
		"asynchronously.");
}

TSharedPtr<FJsonObject> FUnrealCanvasAskAssistantTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Message;
	Message.Set(TEXT("type"), TEXT("string"));
	Message.Set(TEXT("description"), TEXT("The user-visible question/prompt to send."));

	FJsonDomBuilder::FObject HiddenContext;
	HiddenContext.Set(TEXT("type"), TEXT("string"));
	HiddenContext.Set(TEXT("description"),
		TEXT("Optional context appended to the model input but not shown in chat (e.g. serialized canvas "
			"node context as JSON)."));

	FJsonDomBuilder::FObject ConversationId;
	ConversationId.Set(TEXT("type"), TEXT("string"));
	ConversationId.Set(TEXT("description"),
		TEXT("Optional existing conversation id to continue; empty/omitted creates a new conversation."));

	FJsonDomBuilder::FObject SystemPrompt;
	SystemPrompt.Set(TEXT("type"), TEXT("string"));
	SystemPrompt.Set(TEXT("description"),
		TEXT("Durable system prompt applied to the whole conversation. CREATION-ONLY: used when "
			"conversationId is empty/omitted and ignored otherwise. Put role and constraints here rather "
			"than in hiddenContext, which is re-sent every turn. A built-in default applies when omitted."));

	FJsonDomBuilder::FObject DevOptions;
	DevOptions.Set(TEXT("type"), TEXT("string"));
	DevOptions.Set(TEXT("description"),
		TEXT("Optional dev-options JSON object string (e.g. model/context overrides) applied to the new "
			"conversation. CREATION-ONLY, same as systemPrompt."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("message"), Message);
	Properties.Set(TEXT("hiddenContext"), HiddenContext);
	Properties.Set(TEXT("conversationId"), ConversationId);
	Properties.Set(TEXT("systemPrompt"), SystemPrompt);
	Properties.Set(TEXT("devOptions"), DevOptions);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("message"));

	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	Schema.Set(TEXT("properties"), Properties);
	Schema.Set(TEXT("required"), Required);
	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasAskAssistantTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	// Parse inputs up front (safe on any thread). Empty conversationId => create a
	// conversation first; systemPrompt/devOptions apply to that creation only.
	FString Message, HiddenContext, ConversationId, SystemPrompt, DevOptions;
	if (Params.IsValid())
	{
		Params->TryGetStringField(TEXT("message"), Message);
		Params->TryGetStringField(TEXT("hiddenContext"), HiddenContext);
		Params->TryGetStringField(TEXT("conversationId"), ConversationId);
		Params->TryGetStringField(TEXT("systemPrompt"), SystemPrompt);
		Params->TryGetStringField(TEXT("devOptions"), DevOptions);
	}
	if (Message.IsEmpty())
	{
		OnComplete(UE::ModelContextProtocol::MakeErrorResult(
			TEXT("AskAssistant requires a non-empty 'message'.")));
		return;
	}
	if (SystemPrompt.IsEmpty())
	{
		SystemPrompt = UNREALCANVAS_FALLBACK_SYSTEM_PROMPT;
	}
	if (DevOptions.IsEmpty())
	{
		// The EDA serializes this as raw JSON, so it must be a syntactically valid
		// object — an empty string is not one.
		DevOptions = TEXT("{}");
	}

	// The AI Assistant singleton touches editor/Slate + the web app, so every call
	// and result read must happen on the game thread. Drive the whole exchange
	// from one core ticker, as a small state machine:
	//
	//   Create -> Send -> Done      (no conversationId: create, then send into it)
	//   Send   -> Done              (conversationId supplied: continue it)
	//
	// We poll each UAsyncFunctionResultString rather than subscribe to
	// UAsyncFunctionResult::OnCompleted because that delegate is a DYNAMIC
	// multicast (UFUNCTION-only) — a plain lambda can't bind to it. `Pending`
	// holds a strong ref so the UObject result survives GC while in flight, and
	// is re-pointed at the second call when the first resolves.
	//
	// Why create explicitly instead of letting an empty id mint one implicitly:
	// the implicit path takes no system prompt, so every canvas conversation ran
	// with NO durable framing and the only channel left was hiddenContext — which
	// is re-sent every turn and meant for volatile state. CreateConversation is
	// where a system prompt can be applied, so it is worth the extra round trip.
	//
	// `Elapsed` bounds the WHOLE exchange, not each call: both resolve on binding
	// rather than on the reply (a frame or two in practice), so one budget across
	// two hops is still generous, and a per-call budget would let a wedged pair
	// hold the ticker for twice as long.
	enum class EStage : uint8 { Create, Send, Done };
	EStage Stage = ConversationId.IsEmpty() ? EStage::Create : EStage::Send;

	TStrongObjectPtr<UAsyncFunctionResultString> Pending;
	double Elapsed = 0.0;
	bool bStarted = false;

	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[OnComplete, Message, HiddenContext, ConversationId, SystemPrompt, DevOptions,
		 Stage, Pending, Elapsed, bStarted](float DeltaTime) mutable -> bool
	{
		// ── Stage entry: kick off whichever call this stage owns ──────────────
		if (!Pending.IsValid())
		{
			if (!bStarted)
			{
				bStarted = true;
				// First tick (game thread): Get() forces the EDA panel open and binds
				// the web app (side effect only); the send/create entry points are static.
				UAIAssistantInstance::Get();
				// Busy-guard: the EDA is single-active-operation. Acting while a turn
				// is generating either CORRUPTS it (continue → tool_use/tool_result
				// mismatch, Anthropic 400) or ABANDONS it (a new conversation clears the
				// active one). Refuse instead, leaving the in-flight turn to finish. The
				// canvas grays out the affordance while busy, so this is the race
				// backstop; the frontend surfaces the message rather than retrying.
				//
				// Checked once, before EITHER call — creating a conversation abandons an
				// in-flight turn just as surely as sending into one corrupts it.
				//
				// Best-effort only: IsBusy() is populated from OnConversationUpdated
				// events observed after the watcher first binds (see
				// UUnrealCanvasAskAssistantWatcher). A generation already in flight when the
				// watcher binds — e.g. one started directly in the assistant panel
				// before the first AskAssistant / GetAssistantStatus call — is not
				// seen, so this guard can miss it. A robust fix needs a synchronous,
				// panel-inclusive generation-state query from the AIAssistant plugin.
				if (UUnrealCanvasAskAssistantWatcher::Get()->IsBusy())
				{
					OnComplete(UE::ModelContextProtocol::MakeErrorResult(
						TEXT("AskAssistant: the assistant is still answering — wait for it to finish before sending another prompt.")));
					return false; // stop ticking
				}
			}

			UAsyncFunctionResultString* Result = nullptr;
			const TCHAR* WhichCall = nullptr;
			if (Stage == EStage::Create)
			{
				Result = UAIAssistantInstance::CreateConversation(SystemPrompt, DevOptions);
				WhichCall = TEXT("CreateConversation");
			}
			else
			{
				Result = UAIAssistantInstance::SendTextMessage(ConversationId, Message, HiddenContext);
				WhichCall = TEXT("SendTextMessage");
			}
			if (!Result)
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(FString::Printf(
					TEXT("AskAssistant: %s returned null (assistant panel unavailable)."), WhichCall)));
				return false; // stop ticking
			}
			Pending.Reset(Result);
			// fall through and check completion on this same tick
		}

		// ── Stage poll ────────────────────────────────────────────────────────
		if (!Pending->bIsComplete)
		{
			Elapsed += DeltaTime;
			if (Elapsed >= 30.0)
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(
					Stage == EStage::Create
						? TEXT("AskAssistant: timed out waiting for the assistant to create the conversation.")
						: TEXT("AskAssistant: timed out waiting for the assistant to bind the message.")));
				Pending.Reset();
				return false; // stop ticking
			}
			return true; // keep polling
		}

		if (!Pending->Error.IsEmpty())
		{
			OnComplete(UE::ModelContextProtocol::MakeErrorResult(Pending->Error));
			Pending.Reset();
			return false; // stop ticking
		}

		// ── Stage advance ─────────────────────────────────────────────────────
		if (Stage == EStage::Create)
		{
			// CreateConversation resolves with the new conversation's canonical id;
			// the send addresses it explicitly rather than relying on it also being
			// the active one.
			ConversationId = Pending->Value;
			Pending.Reset();
			if (ConversationId.IsEmpty())
			{
				OnComplete(UE::ModelContextProtocol::MakeErrorResult(
					TEXT("AskAssistant: CreateConversation succeeded but returned an empty conversation id.")));
				return false; // stop ticking
			}
			Stage = EStage::Send;
			return true; // next tick opens the send
		}

		// Send resolved: report the canonical id the message was bound to.
		{
			FJsonDomBuilder::FObject Obj;
			Obj.Set(TEXT("conversationId"), Pending->Value);
			OnComplete(UE::ModelContextProtocol::MakeTextResult(Obj.ToString()));
		}
		Pending.Reset();
		Stage = EStage::Done;
		return false; // done
	}));
}

// ── GetAssistantStatus ───────────────────────────────────────────────────────
// Read-only "is the EDA generating" for the canvas gray-out. See
// FUnrealCanvasGetAssistantStatusTool in UnrealCanvasBridgeTools.h.

FString FUnrealCanvasGetAssistantStatusTool::GetDescription() const
{
	return TEXT("Reports whether the in-editor AI Assistant (EDA) is currently generating a reply, as "
		"{\"busy\": true|false}. Read-only. The assistant handles one conversation/turn at a time, so sending "
		"a prompt while it is busy is refused — check this first. Runs on the game thread.");
}

TSharedPtr<FJsonObject> FUnrealCanvasGetAssistantStatusTool::GetInputJsonSchema() const
{
	// No inputs.
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));
	FJsonDomBuilder::FObject Properties;
	Schema.Set(TEXT("properties"), Properties);
	return Schema.AsJsonObject().ToSharedPtr();
}

void FUnrealCanvasGetAssistantStatusTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& /*Params*/,
	const FResultCallback& OnComplete)
{
	// Generation state is game-thread state (updated from OnConversationUpdated),
	// so read it on the game thread via a one-shot ticker.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[OnComplete](float) -> bool
	{
		const bool bBusy = UUnrealCanvasAskAssistantWatcher::Get()->IsBusy();
		FJsonDomBuilder::FObject Obj;
		Obj.Set(TEXT("busy"), bBusy);
		OnComplete(UE::ModelContextProtocol::MakeTextResult(Obj.ToString()));
		return false; // one-shot
	}));
}
FString FUnrealCanvasSetCaptureAnnotationsTool::GetDescription() const
{
	return TEXT("Enable or disable the 3D annotations AOV (the separate annotations-only "
		"buffer) for the viewport stream. The WebUI sets this true only when the annotations "
		"pin or tab is active, so a viewport that isn't viewing annotations pays no render / "
		"readback / stream cost. Param: { \"enabled\": bool }.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetCaptureAnnotationsTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject EnabledProp;
	EnabledProp.Set(TEXT("type"), TEXT("boolean"));
	EnabledProp.Set(TEXT("description"), TEXT("True to render+stream the annotations AOV; false to skip it."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("enabled"), EnabledProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("enabled"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSetCaptureAnnotationsTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	bool bEnabled = false;
	if (!Params.IsValid() || !Params->TryGetBoolField(TEXT("enabled"), bEnabled))
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("'enabled' (bool) is required."));
	}
	FUnrealCanvasViewportStreamer::Get().SetCaptureAnnotations(bEnabled);
	return UE::ModelContextProtocol::MakeTextResult(
		FString::Printf(TEXT("{\"success\":true,\"enabled\":%s}"), bEnabled ? TEXT("true") : TEXT("false")));
}

FString FUnrealCanvasSetShowAnnotationsInViewportTool::GetDescription() const
{
	return TEXT("Toggle the editor-viewport 3D annotation overlay. When on, placed annotations "
		"are drawn by our rasterizer (solid, scene-depth occluded) directly in the editor "
		"viewport, applied AFTER the clean scene color is captured — so the captured streams "
		"stay pure while the editor shows both. Param: { \"enabled\": bool }.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetShowAnnotationsInViewportTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject EnabledProp;
	EnabledProp.Set(TEXT("type"), TEXT("boolean"));
	EnabledProp.Set(TEXT("description"), TEXT("True to draw the annotation overlay in the editor viewport."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("enabled"), EnabledProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("enabled"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSetShowAnnotationsInViewportTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	bool bEnabled = false;
	if (!Params.IsValid() || !Params->TryGetBoolField(TEXT("enabled"), bEnabled))
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("'enabled' (bool) is required."));
	}
	FUnrealCanvasViewportStreamer::Get().SetShowAnnotationsInViewport(bEnabled);
	return UE::ModelContextProtocol::MakeTextResult(
		FString::Printf(TEXT("{\"success\":true,\"enabled\":%s}"), bEnabled ? TEXT("true") : TEXT("false")));
}

FString FUnrealCanvasSetAnnotationRenderModeTool::GetDescription() const
{
	return TEXT("Set how rasterized 3D annotations are drawn: { \"fill\": bool, "
		"\"edgeThickness\": number }. edgeThickness is the cube-local edge half-width "
		"(0 = no edges; ~0.04 = thin). fill off + edgeThickness>0 = wireframe; both off = "
		"nothing. Applies to the custom-raster annotation AOV.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetAnnotationRenderModeTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject FillProp;
	FillProp.Set(TEXT("type"), TEXT("boolean"));
	FillProp.Set(TEXT("description"), TEXT("Draw the solid filled faces."));
	FJsonDomBuilder::FObject ThicknessProp;
	ThicknessProp.Set(TEXT("type"), TEXT("number"));
	ThicknessProp.Set(TEXT("description"), TEXT("Edge half-width in cube-local units; 0 = no edges."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("fill"), FillProp);
	Properties.Set(TEXT("edgeThickness"), ThicknessProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("fill"));
	Required.Add(TEXT("edgeThickness"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSetAnnotationRenderModeTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	bool bFill = true;
	double EdgeThickness = 0.04;
	if (!Params.IsValid()
		|| !Params->TryGetBoolField(TEXT("fill"), bFill)
		|| !Params->TryGetNumberField(TEXT("edgeThickness"), EdgeThickness))
	{
		return UE::ModelContextProtocol::MakeErrorResult(TEXT("'fill' (bool) and 'edgeThickness' (number) are required."));
	}
	FUnrealCanvasViewportStreamer::Get().SetAnnotationRenderMode(bFill, static_cast<float>(EdgeThickness));
	return UE::ModelContextProtocol::MakeTextResult(
		FString::Printf(TEXT("{\"success\":true,\"fill\":%s,\"edgeThickness\":%.4f}"),
			bFill ? TEXT("true") : TEXT("false"), EdgeThickness));
}
