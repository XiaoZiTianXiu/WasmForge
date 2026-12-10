// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolToolHashMappingCommandlet.h"

#include "IModelContextProtocolModule.h"
#include "IModelContextProtocolTool.h"
#include "ModelContextProtocolAnalytics.h"
#include "ModelContextProtocolToolSearch.h"
#include "ModelContextProtocolSettings.h"

#include "Commandlets/Commandlet.h"
#include "Containers/SortedMap.h"
#include "Containers/Set.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "ISourceControlState.h"
#include "Logging/LogMacros.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "SourceControlOperations.h"
#include "Templates/SharedPointer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModelContextProtocolToolHashMappingCommandlet)

DEFINE_LOG_CATEGORY_STATIC(LogModelContextProtocolToolHashMapping, Log, All);

namespace UE::ModelContextProtocol::Private
{
	FString ResolveOutputPath(const FString& Params)
	{
		FString OutputPath;
		FParse::Value(*Params, TEXT("Output="), OutputPath);
		if (OutputPath.IsEmpty())
		{
			OutputPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("Build"), TEXT("ModelContextProtocol"), TEXT("ToolHashMapping.json"));
		}
		return FPaths::ConvertRelativePathToFull(OutputPath);
	}

	// Best-effort source control checkout; the IsReadOnly check in Main is the authoritative gate that decides whether to proceed with the write.
	void RequestCheckOut(const FString& Path)
	{
		ISourceControlModule& SourceControlModule = ISourceControlModule::Get();
		if (!SourceControlModule.IsEnabled())
		{
			UE_LOGF(LogModelContextProtocolToolHashMapping, Warning, "-AutoCheckOut requested but source control is disabled. Pass -SCCProvider=<provider> on the command line so the commandlet can open the file for edit.");
			return;
		}

		ISourceControlProvider& Provider = SourceControlModule.GetProvider();
		const FSourceControlStatePtr State = Provider.GetState(Path, EStateCacheUsage::ForceUpdate);
		if (!State.IsValid() || !State->IsSourceControlled())
		{
			return;
		}
		if (State->IsCheckedOut() || State->IsAdded())
		{
			return;
		}

		if (Provider.Execute(ISourceControlOperation::Create<FCheckOut>(), Path) != ECommandResult::Succeeded)
		{
			UE_LOGF(LogModelContextProtocolToolHashMapping, Warning, "Source control checkout failed for %ls; the read-only gate below will report the resulting write failure.", *Path);
		}
	}

	void DisableToolSearch()
	{
		GetMutableDefault<UModelContextProtocolSettings>()->bEnableToolSearch = false;
	}

	void CollectToolNames(const IModelContextProtocolModule& Module, TSet<FString>& OutNames)
	{
		for (const TSharedRef<IModelContextProtocolTool>& Tool : Module.GetTools())
		{
			OutNames.Add(Tool->GetName());
		}
		// Tool-search-mode meta-tools never appear in eager-mode GetTools() but must be in the mapping so analytics records from tool-search sessions can be decoded.
		OutNames.Add(UE::ModelContextProtocol::ListToolsetsName);
		OutNames.Add(UE::ModelContextProtocol::DescribeToolsetsName);
		OutNames.Add(UE::ModelContextProtocol::DescribeToolsName);
		OutNames.Add(UE::ModelContextProtocol::CallToolName);
	}

	FString SerializeMapping(const TSortedMap<FString, FString>& Tools, const TSortedMap<FString, FString>& Toolsets)
	{
		constexpr TCHAR MappingDescription[] = TEXT("blake3(utf-8) hashes of MCP tool and toolset identifiers. See UE::ModelContextProtocol::Analytics::HashToolIdentifier.");

		FString Output;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);

		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("description"), MappingDescription);
		Writer->WriteValue(TEXT("toolCount"), Tools.Num());
		Writer->WriteValue(TEXT("toolsetCount"), Toolsets.Num());

		Writer->WriteObjectStart(TEXT("tools"));
		for (const TPair<FString, FString>& Entry : Tools)
		{
			Writer->WriteObjectStart(Entry.Key);
			Writer->WriteValue(TEXT("fullName"), Entry.Value);
			Writer->WriteObjectEnd();
		}
		Writer->WriteObjectEnd();

		Writer->WriteObjectStart(TEXT("toolsets"));
		for (const TPair<FString, FString>& Entry : Toolsets)
		{
			Writer->WriteObjectStart(Entry.Key);
			Writer->WriteValue(TEXT("toolsetName"), Entry.Value);
			Writer->WriteObjectEnd();
		}
		Writer->WriteObjectEnd();

		Writer->WriteObjectEnd();
		Writer->Close();

		return Output;
	}
}

bool UModelContextProtocolToolHashMappingCommandlet::ParseHashMapsFromJson(const FString& Json, TSortedMap<FString, FString>& OutTools, TSortedMap<FString, FString>& OutToolsets)
{
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}

	const TSharedPtr<FJsonObject>* ToolsObject = nullptr;
	if (Root->TryGetObjectField(TEXT("tools"), ToolsObject))
	{
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Entry : (*ToolsObject)->Values)
		{
			const TSharedPtr<FJsonObject>* EntryObject = nullptr;
			FString FullName;
			if (Entry.Value.IsValid() && Entry.Value->TryGetObject(EntryObject) && (*EntryObject)->TryGetStringField(TEXT("fullName"), FullName))
			{
				OutTools.Add(FString(Entry.Key), FullName);
			}
			else
			{
				UE_LOGF(LogModelContextProtocolToolHashMapping, Verbose, "Skipping malformed tools entry under key %ls (missing or non-string `fullName`).", *Entry.Key);
			}
		}
	}

	const TSharedPtr<FJsonObject>* ToolsetsObject = nullptr;
	if (Root->TryGetObjectField(TEXT("toolsets"), ToolsetsObject))
	{
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Entry : (*ToolsetsObject)->Values)
		{
			const TSharedPtr<FJsonObject>* EntryObject = nullptr;
			FString ToolsetName;
			if (Entry.Value.IsValid() && Entry.Value->TryGetObject(EntryObject) && (*EntryObject)->TryGetStringField(TEXT("toolsetName"), ToolsetName))
			{
				OutToolsets.Add(FString(Entry.Key), ToolsetName);
			}
			else
			{
				UE_LOGF(LogModelContextProtocolToolHashMapping, Verbose, "Skipping malformed toolsets entry under key %ls (missing or non-string `toolsetName`).", *Entry.Key);
			}
		}
	}

	return true;
}

void UModelContextProtocolToolHashMappingCommandlet::BuildHashMaps(const TSet<FString>& Names, TSortedMap<FString, FString>& OutTools, TSortedMap<FString, FString>& OutToolsets)
{
	bool bHasTopLevelTool = false;

	for (const FString& Name : Names)
	{
		OutTools.Add(UE::ModelContextProtocol::Analytics::HashToolIdentifier(Name), Name);

		const FString Prefix = UE::ModelContextProtocol::Analytics::ParseToolsetName(Name);
		if (Prefix.IsEmpty())
		{
			bHasTopLevelTool = true;
			continue;
		}
		// Multiple tools can share a toolset prefix; FindOrAdd deduplicates.
		OutToolsets.FindOrAdd(UE::ModelContextProtocol::Analytics::HashToolIdentifier(Prefix)) = Prefix;
	}

	// Top-level tools (no dot in the name) hash against an empty toolset prefix; include that entry so analytics rows for such tools decode.
	if (bHasTopLevelTool)
	{
		OutToolsets.FindOrAdd(UE::ModelContextProtocol::Analytics::HashToolIdentifier(FString())) = FString();
	}
}

int32 UModelContextProtocolToolHashMappingCommandlet::Main(const FString& Params)
{
	// Match the convention of other ticking commandlets (e.g. UFileServerCommandlet): mark the engine as running so subsystems that gate behavior on `GIsRunning` advance correctly during the manual tick loop below.
	GIsRunning = true;

	IModelContextProtocolModule* Module = IModelContextProtocolModule::Get();
	if (!Module)
	{
		UE_LOGF(LogModelContextProtocolToolHashMapping, Error, "IModelContextProtocolModule is not available; cannot enumerate tools.");
		return 1;
	}

	UE::ModelContextProtocol::Private::DisableToolSearch();

	// Commandlets do not run the normal editor tick loop, so any async work kicked off by -ExecCmds (e.g. GameFeature.Activate) would be frozen mid-load when we enumerate. Manually drive engine frames for a configurable window so GFP activations and their downstream OnToolsetRegistered -> MCP adapter re-registration callbacks can complete.
	float TickEngineSeconds = 30.0f;
	FParse::Value(*Params, TEXT("TickEngineSeconds="), TickEngineSeconds);
	if (TickEngineSeconds > 0.0f)
	{
		UE_LOGF(LogModelContextProtocolToolHashMapping, Display, "Ticking the engine for %.2fs to let -ExecCmds, game feature activations, and toolset registrations complete.", TickEngineSeconds);

		const double EndTime = FPlatformTime::Seconds() + TickEngineSeconds;
		while (FPlatformTime::Seconds() < EndTime && !IsEngineExitRequested())
		{
			constexpr float DeltaTime = 0.05f;
			CommandletHelpers::TickEngine(nullptr, DeltaTime);
			FPlatformProcess::Sleep(DeltaTime);
		}
	}

	// Finalize tool-search-disabled state: even if something activated a toolset in tool-search mode before we flipped the setting, this re-broadcast forces every OnRefreshTools subscriber (notably the ToolsetRegistry adapter manager) to re-register with tool search disabled.
	Module->RefreshTools();

	TSet<FString> Names;
	UE::ModelContextProtocol::Private::CollectToolNames(*Module, Names);
	if (Names.IsEmpty())
	{
		UE_LOGF(LogModelContextProtocolToolHashMapping, Error, "Module->GetTools() returned no tools after RefreshTools().");
		return 1;
	}

	const FString OutputPath = UE::ModelContextProtocol::Private::ResolveOutputPath(Params);
	const FString OutputDir = FPaths::GetPath(OutputPath);
	if (!IFileManager::Get().MakeDirectory(*OutputDir, /*Tree=*/true))
	{
		UE_LOGF(LogModelContextProtocolToolHashMapping, Error, "Failed to create output directory: %ls", *OutputDir);
		return 1;
	}

	TSortedMap<FString, FString> Tools;
	TSortedMap<FString, FString> Toolsets;
	if (IFileManager::Get().FileExists(*OutputPath))
	{
		FString ExistingJson;
		if (!FFileHelper::LoadFileToString(ExistingJson, *OutputPath))
		{
			UE_LOGF(LogModelContextProtocolToolHashMapping, Error, "Failed to read existing mapping at: %ls", *OutputPath);
			return 1;
		}
		if (!ParseHashMapsFromJson(ExistingJson, Tools, Toolsets))
		{
			UE_LOGF(LogModelContextProtocolToolHashMapping, Error, "Existing mapping at %ls is malformed; refusing to overwrite. Delete the file to start fresh.", *OutputPath);
			return 1;
		}
		UE_LOGF(LogModelContextProtocolToolHashMapping, Display, "Merging into existing mapping: %d tool hashes, %d toolset hashes carried forward.", Tools.Num(), Toolsets.Num());

		if (FParse::Param(*Params, TEXT("AutoCheckOut")))
		{
			UE::ModelContextProtocol::Private::RequestCheckOut(OutputPath);
		}
		if (IFileManager::Get().IsReadOnly(*OutputPath))
		{
			UE_LOGF(LogModelContextProtocolToolHashMapping, Error, "Mapping file is read-only: %ls. Run `p4 edit` (or pass -AutoCheckOut -SCCProvider=<provider> on the command line) before invoking.", *OutputPath);
			return 1;
		}
	}

	BuildHashMaps(Names, Tools, Toolsets);

	const FString Json = UE::ModelContextProtocol::Private::SerializeMapping(Tools, Toolsets);
	if (!FFileHelper::SaveStringToFile(Json, *OutputPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOGF(LogModelContextProtocolToolHashMapping, Error, "Failed to write mapping to: %ls", *OutputPath);
		return 1;
	}

	UE_LOGF(LogModelContextProtocolToolHashMapping, Display, "Wrote %d tool hashes and %d toolset hashes to %ls", Tools.Num(), Toolsets.Num(), *OutputPath);

	if (FParse::Param(*Params, TEXT("Print")))
	{
		UE_LOGF(LogModelContextProtocolToolHashMapping, Display, "%ls", *Json);
	}

	return 0;
}
