// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dom/JsonObject.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopedTemporaryDirectory.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#include "AIAssistantConfig.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::AIAssistant;

// TODO: Remove the temporary ProgramContext flag when EDA conversations support model and subagent settings.
BEGIN_DEFINE_SPEC(FAIAssistantConfigTest,
	"AIAssistant.Assistant.Config",
	AIAssistantTest::Flags | EAutomationTestFlags::ProgramContext)

	// Creates a temporary configuration file.
	class FTemporaryConfig
	{
	public:
		FTemporaryConfig(const FString& Contents)
			: Filename(FPaths::Combine(TemporaryDirectory.GetPath(), FConfig::DefaultFilename))
		{
			verify(TemporaryDirectory.IsValid());
			verify(FFileHelper::SaveStringToFile(Contents, *Filename));
		}

		const FString& GetFilename() const { return Filename; }

	private:
		UE::FScopedTemporaryDirectory TemporaryDirectory;
		FString Filename;
	};
END_DEFINE_SPEC(FAIAssistantConfigTest)


void FAIAssistantConfigTest::Define()
{
	using namespace UE::AIAssistant;

	Describe(TEXT("GetDefaultSearchDirectories"), [this]() -> void
	{
		It(TEXT("Returns some search directories"), [this]() -> void
		{
			const auto DefaultSearchDirectories = FConfig::GetDefaultSearchDirectories();
			(void)TestNotEqual(
				TEXT("NumDefaultSearchDirectories"), DefaultSearchDirectories.Num(), 0);
		});
	});

	Describe(TEXT("FindConfigFile"), [this]() -> void
	{
		It(TEXT("Returns existing file"), [this]() -> void
		{
			using namespace UE;
			const FScopedTemporaryDirectory TemporaryDirectoryUnused;  // Should be ignored.
			const FScopedTemporaryDirectory TemporaryDirectoryWithConfig;
			const FString ConfigFilename = FPaths::Combine(TemporaryDirectoryWithConfig.GetPath(), FConfig::DefaultFilename);
			TestTrue(
				TEXT("CreateTempDirs"),
				TemporaryDirectoryUnused.IsValid() && TemporaryDirectoryWithConfig.IsValid());
			TestTrue(
				TEXT("WriteConfigFile"),
				FFileHelper::SaveStringToFile(TEXT(""), *ConfigFilename));
			(void)TestEqual(
				TEXT("FindConfigFileExists"),
				FConfig::FindConfigFile(
					{ TemporaryDirectoryUnused.GetPath(), TemporaryDirectoryWithConfig.GetPath() }),
				ConfigFilename);
		});

		It(TEXT("Returns nothing for missing file"), [this]() -> void
		{
			using namespace UE;
			const FScopedTemporaryDirectory TemporaryDirectory;
			(void)TestEqual(
				TEXT("FindConfigFileMissing"),
				FConfig::FindConfigFile({ TemporaryDirectory.GetPath() }),
				TEXT(""));
		});
	});

	Describe(TEXT("Load"), [this]() -> void
	{
		It(TEXT("Returns default config with no input filename"), [this]() -> void
		{
			const FConfig Config = FConfig::Load("");
			(void)TestEqual(TEXT("main_url"), Config.MainUrl, FConfig::DefaultMainUrl);
			(void)TestEqual(
				TEXT("load_timeout_in_seconds"), Config.LoadTimeoutInSeconds,
				FConfig::DefaultLoadTimeoutInSeconds);
			// TODO: Remove these compiled-default checks when EDA conversations support model and subagent settings.
			TSharedPtr<FJsonObject> DevOptions;
			if (!TestTrue(TEXT("Valid dev options"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Config.DevOptionsRawJson.IsEmpty() ? TEXT("{}") : Config.DevOptionsRawJson), DevOptions) && DevOptions.IsValid()))
			{
				return;
			}
#if defined(UE_AIASSISTANT_DEFAULT_MODEL)
			TestEqual(TEXT("Default model"), DevOptions->GetStringField(TEXT("model_override")), TEXT(UE_AIASSISTANT_DEFAULT_MODEL));
#else
			TestFalse(TEXT("No compiled model override"), DevOptions->HasField(TEXT("model_override")));
#endif
#if defined(UE_AIASSISTANT_DEFAULT_ENABLE_DYNAMIC_SUBAGENTS)
			TestEqual(TEXT("Default dynamic subagents"), DevOptions->GetBoolField(TEXT("enable_dynamic_subagents")), UE_AIASSISTANT_DEFAULT_ENABLE_DYNAMIC_SUBAGENTS != 0);
#else
			TestFalse(TEXT("No compiled dynamic subagent override"), DevOptions->HasField(TEXT("enable_dynamic_subagents")));
#endif
		});

		It(TEXT("Returns config with main URL set"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(
				TEXT(R"json({"main_url": "https://localhost/assistant"})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			(void)TestEqual(TEXT("main_url"), Config.MainUrl, TEXT("https://localhost/assistant"));
		});

		It(TEXT("Returns config with load timeout set"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(
				TEXT(R"json({"load_timeout_in_seconds": 42})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			(void)TestEqual(
				TEXT("load_timeout_in_seconds"), Config.LoadTimeoutInSeconds, 42.0f, 0.001f);
		});

		It(TEXT("Returns config with dev options set"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(
				TEXT(R"json({"dev_options": {"foo":"bar"}})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			TSharedPtr<FJsonObject> DevOptions;
			if (!TestTrue(TEXT("Valid dev options"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Config.DevOptionsRawJson), DevOptions) && DevOptions.IsValid()))
			{
				return;
			}
			TestEqual(TEXT("Unrelated option"), DevOptions->GetStringField(TEXT("foo")), TEXT("bar"));
			// TODO: Remove these compiled-default checks when EDA conversations support model and subagent settings.
#if defined(UE_AIASSISTANT_DEFAULT_MODEL)
			TestEqual(TEXT("Default model"), DevOptions->GetStringField(TEXT("model_override")), TEXT(UE_AIASSISTANT_DEFAULT_MODEL));
#else
			TestFalse(TEXT("No compiled model override"), DevOptions->HasField(TEXT("model_override")));
#endif
			// TODO: Remove these compiled-default checks when EDA conversations support dynamic subagent settings.
#if defined(UE_AIASSISTANT_DEFAULT_ENABLE_DYNAMIC_SUBAGENTS)
			TestEqual(TEXT("Default dynamic subagents"), DevOptions->GetBoolField(TEXT("enable_dynamic_subagents")), UE_AIASSISTANT_DEFAULT_ENABLE_DYNAMIC_SUBAGENTS != 0);
#else
			TestFalse(TEXT("No compiled dynamic subagent override"), DevOptions->HasField(TEXT("enable_dynamic_subagents")));
#endif
		});

		It(TEXT("Preserves an explicit model override"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(TEXT(R"json({"dev_options":{"model_override":"opus","enable_dynamic_subagents":true}})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			TestEqual(TEXT("dev_options"), Config.DevOptionsRawJson, TEXT(R"json({"model_override":"opus","enable_dynamic_subagents":true})json"));
		});

		It(TEXT("Preserves a model override map"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(TEXT(R"json({"dev_options":{"model_override":{"chat.verse-coding-claude":"gpt-astra"},"enable_dynamic_subagents":false}})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			TestEqual(TEXT("dev_options"), Config.DevOptionsRawJson, TEXT(R"json({"model_override":{"chat.verse-coding-claude":"gpt-astra"},"enable_dynamic_subagents":false})json"));
		});

		It(TEXT("Preserves a null model override"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(TEXT(R"json({"dev_options":{"model_override":null,"enable_dynamic_subagents":null}})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			TestEqual(TEXT("dev_options"), Config.DevOptionsRawJson, TEXT(R"json({"model_override":null,"enable_dynamic_subagents":null})json"));
		});

		// TODO: Remove this compiled-default test when EDA conversations support dynamic subagent settings.
#if defined(UE_AIASSISTANT_DEFAULT_ENABLE_DYNAMIC_SUBAGENTS)
		It(TEXT("Defaults dynamic subagents with an explicit model override"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(TEXT(R"json({"dev_options":{"model_override":"opus"}})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			TSharedPtr<FJsonObject> DevOptions;
			if (!TestTrue(TEXT("Valid dev options"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Config.DevOptionsRawJson), DevOptions) && DevOptions.IsValid()))
			{
				return;
			}
			TestEqual(TEXT("Explicit model"), DevOptions->GetStringField(TEXT("model_override")), TEXT("opus"));
			TestEqual(TEXT("Default dynamic subagents"), DevOptions->GetBoolField(TEXT("enable_dynamic_subagents")), UE_AIASSISTANT_DEFAULT_ENABLE_DYNAMIC_SUBAGENTS != 0);
		});
#endif

		// TODO: Remove this compiled-default test when EDA conversations support model and subagent settings.
#if defined(UE_AIASSISTANT_DEFAULT_MODEL)
		It(TEXT("Defaults the model while dynamic subagents are explicitly disabled"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(TEXT(R"json({"dev_options":{"enable_dynamic_subagents":false}})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			TSharedPtr<FJsonObject> DevOptions;
			if (!TestTrue(TEXT("Valid dev options"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Config.DevOptionsRawJson), DevOptions) && DevOptions.IsValid()))
			{
				return;
			}
			TestEqual(TEXT("Default model"), DevOptions->GetStringField(TEXT("model_override")), TEXT(UE_AIASSISTANT_DEFAULT_MODEL));
			TestFalse(TEXT("Explicitly disabled dynamic subagents"), DevOptions->GetBoolField(TEXT("enable_dynamic_subagents")));
		});
#endif

		It(TEXT("Returns config ignoring additional fields"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(
				TEXT(R"json({"ignore_me": "stuff to ignore"})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			(void)TestEqual(TEXT("main_url"), Config.MainUrl, FConfig::DefaultMainUrl);
		});

		It(TEXT("Returns config with an agent"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(
				TEXT(R"json({"agent": {"command": "run-agent",)json")
				TEXT(R"json( "arguments": ["--serve", "--quiet"]}})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			if (!TestTrue(TEXT("HasAgent"), Config.Agent.IsSet()))
			{
				return;
			}
			const FAgentConfig& Agent = Config.Agent.GetValue();
			TestEqual(TEXT("command"), Agent.Command, TEXT("run-agent"));
			if (!TestEqual(TEXT("NumArguments"), Agent.Arguments.Num(), 2))
			{
				return;
			}
			TestEqual(TEXT("arguments[0]"), Agent.Arguments[0], TEXT("--serve"));
			TestEqual(TEXT("arguments[1]"), Agent.Arguments[1], TEXT("--quiet"));
		});

		It(TEXT("Returns config with MCP servers set"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(
				TEXT(R"json({"mcp_servers": [{"name": "unreal", "url": "http://localhost/mcp"}]})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			TestEqual(
				TEXT("mcp_servers"),
				Config.McpServersRawJson,
				TEXT(R"json([{"name":"unreal","url":"http://localhost/mcp"}])json"));
		});

		It(TEXT("Keeps an empty MCP server list apart from a missing one"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(TEXT(R"json({"mcp_servers": []})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			TestEqual(TEXT("mcp_servers"), Config.McpServersRawJson, TEXT("[]"));
		});

		It(TEXT("Leaves out an agent that names no command"), [this]() -> void
		{
			// A set agent enables the bridge, so one that cannot start must stay unset.
			AddExpectedMessage(
				TEXT("names no command"),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/2, /*IsRegex=*/false);
			for (const TCHAR* Json : {
					TEXT(R"json({"agent": {"arguments": ["--serve"]}})json"),
					TEXT(R"json({"agent": {"command": "  "}})json")})
			{
				FTemporaryConfig TemporaryConfig(Json);
				const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
				TestFalse(Json, Config.Agent.IsSet());
			}
		});

		It(TEXT("Reports a config that fails to parse without logging its contents"), [this]() -> void
		{
			// The contents can hold tokens or local paths.
			FTemporaryConfig TemporaryConfig(TEXT(R"json({"dev_options": {"token": "secret")json"));
			AddExpectedMessage(
				FString::Printf(
					TEXT("Failed to parse the AI assistant config in \"%s\"."),
					*TemporaryConfig.GetFilename()),
				ELogVerbosity::Error, EAutomationExpectedMessageFlags::Exact,
				/*Occurrences=*/1, /*IsRegex=*/false);
			FConfig::Load(TemporaryConfig.GetFilename());
		});

		It(TEXT("Warns about agent arguments that are not an array"), [this]() -> void
		{
			// The serializer drops them silently, so the agent would start without them.
			FTemporaryConfig TemporaryConfig(
				TEXT(R"json({"agent": {"command": "run-agent", "arguments": "--serve"}})json"));
			AddExpectedMessage(
				TEXT("\"arguments\""),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/1, /*IsRegex=*/false);
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			if (TestTrue(TEXT("HasAgent"), Config.Agent.IsSet()))
			{
				TestEqual(TEXT("NumArguments"), Config.Agent->Arguments.Num(), 0);
			}
		});

		It(TEXT("Warns about agent arguments that are not text"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(TEXT(R"json(
				{"agent": {"command": "run-agent", "arguments": ["--serve", null, {}]}})json"));
			// The JSON reader also reports each element it cannot read as text.
			AddExpectedMessage(
				TEXT("used as a 'String'"),
				EAutomationExpectedMessageFlags::Contains, /*Occurrences=*/2, /*IsRegex=*/false);
			AddExpectedMessage(
				FString::Printf(
					TEXT("An agent argument in \"%s\" is not text"),
					*TemporaryConfig.GetFilename()),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/1, /*IsRegex=*/false);
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			if (TestTrue(TEXT("HasAgent"), Config.Agent.IsSet()))
			{
				TestEqual(TEXT("NumArguments"), Config.Agent->Arguments.Num(), 3);
			}
		});

		It(TEXT("Warns about an agent that is not an object or MCP servers that are not an array"),
			[this]() -> void
		{
			FTemporaryConfig TemporaryConfig(
				TEXT(R"json({"agent": [{"command": "run-agent"}], "mcp_servers": {}})json"));
			AddExpectedMessage(
				TEXT("which has to be an object"),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/1, /*IsRegex=*/false);
			AddExpectedMessage(
				TEXT("which has to be an array"),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/1, /*IsRegex=*/false);
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			TestFalse(TEXT("HasAgent"), Config.Agent.IsSet());
			TestTrue(TEXT("mcp_servers"), Config.McpServersRawJson.IsEmpty());
		});

		It(TEXT("Returns no agent and no MCP servers when neither is configured"), [this]() -> void
		{
			FTemporaryConfig TemporaryConfig(
				TEXT(R"json({"main_url": "https://localhost/assistant"})json"));
			const FConfig Config = FConfig::Load(TemporaryConfig.GetFilename());
			TestFalse(TEXT("HasAgent"), Config.Agent.IsSet());
			TestTrue(TEXT("mcp_servers"), Config.McpServersRawJson.IsEmpty());
			TestEqual(TEXT("main_url"), Config.MainUrl, TEXT("https://localhost/assistant"));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
