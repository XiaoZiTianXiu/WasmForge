// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasCacheTools.h"

#include "Dom/JsonObject.h"
#include "Editor.h"
#include "JsonDomBuilder.h"
#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "Containers/Ticker.h"
#include "Misc/Paths.h"
#include "UnrealCanvasExternalNames.h"
#include "ModelContextProtocolToolResults.h"

FString FUnrealCanvasConvertArtifactTool::GetDescription() const
{
	return FString::Printf(TEXT(
		"Convert a Unreal Canvas artifact (by absolute file path + content hash) into a cached UE asset "
		"under /%s. Idempotent: returns 'cached' with the asset path when the conversion "
		"already exists, 'importing'/'queued' when it is in flight. Conversions run on the editor "
		"game thread, paced in the background. Supported kinds: 'splat' (.ply/.spz) and 'mesh' "
		"(.glb; skinned GLBs convert to skeletal meshes under the same kind). Kind may be omitted "
		"— it is inferred from the file extension."),
		UE::UnrealCanvas::ExternalNames::ConversionCacheMountName);
}

TSharedPtr<FJsonObject> FUnrealCanvasConvertArtifactTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject FilePathProp;
	FilePathProp.Set(TEXT("type"), TEXT("string"));
	FilePathProp.Set(TEXT("description"), TEXT("Absolute path of the artifact file on this machine."));

	FJsonDomBuilder::FObject HashProp;
	HashProp.Set(TEXT("type"), TEXT("string"));
	HashProp.Set(TEXT("description"), TEXT("SHA-256 of the artifact, 64 lowercase hex chars (the Unreal Canvas blob-store hash)."));

	FJsonDomBuilder::FObject KindProp;
	KindProp.Set(TEXT("type"), TEXT("string"));
	KindProp.Set(TEXT("description"), TEXT("Artifact kind: 'splat' (.ply/.spz) or 'mesh' (.glb). Optional — inferred from the file extension when omitted."));

	FJsonDomBuilder::FObject PriorityProp;
	PriorityProp.Set(TEXT("type"), TEXT("string"));
	PriorityProp.Set(TEXT("description"), TEXT("'background' (default, paced) or 'urgent' (next tick)."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("FilePath"), FilePathProp);
	Properties.Set(TEXT("Hash"), HashProp);
	Properties.Set(TEXT("Kind"), KindProp);
	Properties.Set(TEXT("Priority"), PriorityProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("FilePath"));
	Required.Add(TEXT("Hash"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

static FModelContextProtocolToolResult FUnrealCanvasConvertArtifactTool_RunOnGameThread(const TSharedPtr<FJsonObject>& Params)
{
	using UE::ModelContextProtocol::MakeErrorResult;
	using UE::ModelContextProtocol::MakeTextResult;

	if (!Params.IsValid())
	{
		return MakeErrorResult(TEXT("Missing params."));
	}

	FString FilePath;
	if (!Params->TryGetStringField(TEXT("FilePath"), FilePath) || FilePath.IsEmpty())
	{
		return MakeErrorResult(TEXT("'FilePath' is required."));
	}
	FString Hash;
	if (!Params->TryGetStringField(TEXT("Hash"), Hash) || Hash.IsEmpty())
	{
		return MakeErrorResult(TEXT("'Hash' is required."));
	}
	Hash.ToLowerInline(); // cache keys are lowercase hex; accept either casing
	FString Kind;
	Params->TryGetStringField(TEXT("Kind"), Kind);
	if (Kind.IsEmpty())
	{
		const FUnrealCanvasConversionKindDesc* Desc =
			UUnrealCanvasAssetConversionCache::FindConversionKindForExtension(FPaths::GetExtension(FilePath));
		if (!Desc)
		{
			// Defaulting to a kind here would queue a job guaranteed to fail
			// later, with "queued" already reported — a false success.
			return MakeErrorResult(FString::Printf(
				TEXT("No conversion kind accepts extension '.%s' — pass Kind explicitly or register the kind."),
				*FPaths::GetExtension(FilePath)));
		}
		Kind = Desc->Kind;
	}
	else
	{
		// An EXPLICIT kind gets the same guarantee: mismatched kind/extension
		// would report "queued" for a job the importer is guaranteed to
		// reject, and this tool never subscribes to the failure broadcast.
		const FUnrealCanvasConversionKindDesc* Desc = UUnrealCanvasAssetConversionCache::FindConversionKind(Kind);
		if (!Desc)
		{
			return MakeErrorResult(FString::Printf(TEXT("Unknown conversion kind '%s'."), *Kind));
		}
		if (!Desc->Extensions.Contains(FPaths::GetExtension(FilePath).ToLower()))
		{
			return MakeErrorResult(FString::Printf(
				TEXT("Kind '%s' does not accept extension '.%s'."), *Kind, *FPaths::GetExtension(FilePath)));
		}
	}
	FString Priority = TEXT("background");
	Params->TryGetStringField(TEXT("Priority"), Priority);

	if (!GEditor)
	{
		return MakeErrorResult(TEXT("No editor context."));
	}
	UUnrealCanvasAssetConversionCache* Cache = GEditor->GetEditorSubsystem<UUnrealCanvasAssetConversionCache>();
	if (!Cache)
	{
		return MakeErrorResult(TEXT("Conversion cache subsystem unavailable."));
	}

	FString AssetPath;
	const FString Status = Cache->EnqueueConvert(Kind, FilePath, Hash, Priority == TEXT("urgent"), AssetPath);

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("status"), Status);
	if (!AssetPath.IsEmpty())
	{
		Result.Set(TEXT("assetPath"), AssetPath);
	}
	return MakeTextResult(Result.ToString());
}

void FUnrealCanvasConvertArtifactTool::RunAsync(
	const FModelContextProtocolToolRequestId& /*RequestId*/,
	const TSharedPtr<FJsonObject>& Params,
	const FResultCallback& OnComplete)
{
	// The cache subsystem is game-thread-only (containers, mount registration,
	// ScanEntries). Same deferral pattern as FUnrealCanvasImportAssetTool: the MCP
	// dispatch context is not guaranteed to be the game thread, so hop.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
		[Params, OnComplete](float) -> bool
	{
		OnComplete(FUnrealCanvasConvertArtifactTool_RunOnGameThread(Params));
		return false; // one-shot
	}));
}

namespace UE::UnrealCanvasBridge
{
	void AddCacheTools(FUnrealCanvasToolList& OutTools)
	{
		OutTools.PanelTools.Add(MakeShared<FUnrealCanvasConvertArtifactTool>());
	}
}
