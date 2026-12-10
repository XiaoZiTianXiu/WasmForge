// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantConfig.h"

#include "Containers/Set.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Templates/UnrealTemplate.h"

#include "AIAssistantLog.h"

namespace UE::AIAssistant
{
	namespace
	{
		// The serializer skips these fields when their types differ, so report configuration errors.
		void WarnAboutAgentFields(const FString& Json, const FString& Filename)
		{
			TSharedPtr<FJsonObject> Object;
			if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Object) ||
				!Object.IsValid())
			{
				return;
			}
			const TSharedPtr<FJsonObject>* Agent = nullptr;
			if (Object->HasField(TEXT("agent")) && !Object->TryGetObjectField(TEXT("agent"), Agent))
			{
				UE_LOGF(
					LogAIAssistant, Warning,
					"Ignored \"agent\" in \"%ls\", which has to be an object.", *Filename);
			}
			else if (Agent && (*Agent)->HasField(TEXT("arguments")) &&
				!(*Agent)->HasTypedField<EJson::Array>(TEXT("arguments")))
			{
				UE_LOGF(
					LogAIAssistant, Warning,
					"Ignored the agent's \"arguments\" in \"%ls\", which has to be an array.",
					*Filename);
			}
			else if (Agent && (*Agent)->HasField(TEXT("arguments")))
			{
				// The serializer turns numbers and booleans into their text, and anything else into
				// an empty argument.
				for (const TSharedPtr<FJsonValue>& Argument :
					(*Agent)->GetArrayField(TEXT("arguments")))
				{
					if (Argument->Type == EJson::Null || Argument->Type == EJson::Object ||
						Argument->Type == EJson::Array)
					{
						UE_LOGF(
							LogAIAssistant, Warning,
							"An agent argument in \"%ls\" is not text, so the agent receives an "
							"empty argument in its place.",
							*Filename);
						break;
					}
				}
			}
			if (Object->HasField(TEXT("mcp_servers")) &&
				!Object->HasTypedField<EJson::Array>(TEXT("mcp_servers")))
			{
				UE_LOGF(
					LogAIAssistant, Warning,
					"Ignored \"mcp_servers\" in \"%ls\", which has to be an array.", *Filename);
			}
		}
	}

	const FString FConfig::DefaultFilename("AIAssistant.json");

	const FString FConfig::DefaultMainUrl(
		TEXT("https://dev.epicgames.com/embed-view/assistant/"));

	const float FConfig::DefaultLoadTimeoutInSeconds = 10.0f;

	TArray<FString> FConfig::GetDefaultSearchDirectories()
	{
		TArray<FString> BaseSearchPaths =
		{
			FPaths::EngineConfigDir(),
			FPaths::EngineUserDir(),
			FPaths::EngineVersionAgnosticUserDir(),
		};
		TArray<FString> AllPathsToSearch;
		TArray<TOptional<FPaths::EPathConversion>> PathConversions =
		{
			TOptional(FPaths::EPathConversion::Engine_NotForLicensees),
			TOptional(FPaths::EPathConversion::Engine_NoRedist),
			TOptional(FPaths::EPathConversion::Engine_LimitedAccess),
			TOptional<FPaths::EPathConversion>(),
		};
		for (const TOptional<FPaths::EPathConversion>& PathConversion : PathConversions)
		{
			for (const FString& BaseSearchPath : BaseSearchPaths)
			{
				AllPathsToSearch.Emplace(
					PathConversion.IsSet()
					? FPaths::ConvertPath(BaseSearchPath, PathConversion.GetValue())
					: BaseSearchPath);
			}

		}
		return AllPathsToSearch;
	}

	FString FConfig::FindConfigFile(const TArray<FString>& SearchDirectories)
	{
		for (auto SearchDirectory : SearchDirectories)
		{
			auto FullFilename = FPaths::Combine(SearchDirectory, DefaultFilename);
			UE_LOGF(
				LogAIAssistant, Verbose, "Searching for AI assistant config in %ls",
				*FullFilename);
			if (FPaths::FileExists(FullFilename))
			{
				return FullFilename;
			}
		}
		return FString();
	}

	FConfig FConfig::Load(const FString& Filename)
	{
		FString Json(TEXT("{}"));
		if (!Filename.IsEmpty() && !FFileHelper::LoadFileToString(Json, *Filename))
		{
			UE_LOGF(
				LogAIAssistant, Error, "Failed to load AI assistant config from \"%ls\".",
				*Filename);
		}
		FConfig Config;
		if (!Config.FromJson(Json))
		{
			UE_LOGF(
				LogAIAssistant, Error, "Failed to parse the AI assistant config in \"%ls\".",
				*Filename);
			// Use the default config.
			(void)Config.FromJson(FString());
		}
		else
		{
			WarnAboutAgentFields(Json, Filename);
			// The bridge gate tests whether Agent is set, so clear an agent that cannot start.
			if (Config.Agent.IsSet() && Config.Agent->Command.TrimStartAndEnd().IsEmpty())
			{
				UE_LOGF(
					LogAIAssistant, Warning,
					"Ignored \"agent\" in \"%ls\", which names no command.", *Filename);
				Config.Agent.Reset();
			}
		}
		// TODO: Remove these temporary defaults when EDA conversations support model and subagent settings.
#if defined(UE_AIASSISTANT_DEFAULT_MODEL) || defined(UE_AIASSISTANT_DEFAULT_ENABLE_DYNAMIC_SUBAGENTS)
		TSharedPtr<FJsonObject> DevOptions;
		if (Config.DevOptionsRawJson.IsEmpty())
		{
			DevOptions = MakeShared<FJsonObject>();
		}
		else
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Config.DevOptionsRawJson), DevOptions);
		}
		if (DevOptions.IsValid())
		{
			bool bAddedDefault = false;
#if defined(UE_AIASSISTANT_DEFAULT_MODEL)
			if (!DevOptions->HasField(TEXT("model_override")))
			{
				DevOptions->SetStringField(TEXT("model_override"), TEXT(UE_AIASSISTANT_DEFAULT_MODEL));
				bAddedDefault = true;
			}
#endif
#if defined(UE_AIASSISTANT_DEFAULT_ENABLE_DYNAMIC_SUBAGENTS)
			if (!DevOptions->HasField(TEXT("enable_dynamic_subagents")))
			{
				DevOptions->SetBoolField(TEXT("enable_dynamic_subagents"), UE_AIASSISTANT_DEFAULT_ENABLE_DYNAMIC_SUBAGENTS != 0);
				bAddedDefault = true;
			}
#endif
			if (bAddedDefault)
			{
				Config.DevOptionsRawJson.Reset();
				FJsonSerializer::Serialize(DevOptions.ToSharedRef(), TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Config.DevOptionsRawJson));
			}
		}
#endif
		return Config;
	}
}