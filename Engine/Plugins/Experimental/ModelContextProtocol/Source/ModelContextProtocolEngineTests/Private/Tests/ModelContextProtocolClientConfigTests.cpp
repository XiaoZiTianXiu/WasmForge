// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolClientConfig.h"
#include "ModelContextProtocol.h"

#include "Containers/Array.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FModelContextProtocolClientConfigTests, "AIAssistant.ModelContextProtocol.ClientConfig", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	FString TestDirectory;
	TArray<FString> RegisteredServerConfigurationNames;

	bool RegisterTestServerConfiguration(const UE::ModelContextProtocol::ClientConfiguration::FServerConfiguration& ServerConfiguration)
	{
		if (!UE::ModelContextProtocol::ClientConfiguration::RegisterServerConfiguration(ServerConfiguration))
		{
			return false;
		}
		RegisteredServerConfigurationNames.AddUnique(ServerConfiguration.Name);
		return true;
	}

	TSharedPtr<FJsonObject> ReadJsonFile(const FString& FilePath)
	{
		FString Content;
		if (!FFileHelper::LoadFileToString(Content, *FilePath))
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> JsonObject;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Content);
		FJsonSerializer::Deserialize(Reader, JsonObject);
		return JsonObject;
	}
END_DEFINE_SPEC(FModelContextProtocolClientConfigTests)

void FModelContextProtocolClientConfigTests::Define()
{
	BeforeEach([this]()
	{
		TestDirectory = FPaths::Combine(FPaths::RootDir(), TEXT(".sandbox"), TEXT("MCPClientConfigTests"), FGuid::NewGuid().ToString(EGuidFormats::Digits));
		IFileManager::Get().MakeDirectory(*TestDirectory, true);
	});

	AfterEach([this]()
	{
		for (const FString& Name : RegisteredServerConfigurationNames)
		{
			UE::ModelContextProtocol::ClientConfiguration::UnregisterServerConfiguration(Name);
		}
		RegisteredServerConfigurationNames.Reset();
		IFileManager::Get().DeleteDirectory(*TestDirectory, false, true);
	});

	Describe("Client configuration paths", [this]()
	{
		It("should return every client path", [this]()
		{
			TestEqual("Should return the explicit root directory", UE::ModelContextProtocol::ClientConfiguration::GetRootDirectory(TestDirectory), TestDirectory);
			TestEqual("Should return the Claude Code path", UE::ModelContextProtocol::ClientConfiguration::GetRelativePath(EModelContextProtocolClient::ClaudeCode), FString(TEXT(".mcp.json")));
			TestEqual("Should return the Codex path", UE::ModelContextProtocol::ClientConfiguration::GetRelativePath(EModelContextProtocolClient::Codex), FString(TEXT(".codex/config.toml")));
			TestEqual("Should return the Cursor path", UE::ModelContextProtocol::ClientConfiguration::GetRelativePath(EModelContextProtocolClient::Cursor), FString(TEXT(".cursor/mcp.json")));
			TestEqual("Should return the Gemini path", UE::ModelContextProtocol::ClientConfiguration::GetRelativePath(EModelContextProtocolClient::Gemini), FString(TEXT(".gemini/settings.json")));
			TestEqual("Should return the VS Code path", UE::ModelContextProtocol::ClientConfiguration::GetRelativePath(EModelContextProtocolClient::VSCode), FString(TEXT(".vscode/mcp.json")));
		});

		It("should combine the root and client path", [this]()
		{
			TestEqual("Should return the full client path", UE::ModelContextProtocol::ClientConfiguration::GetFilePath(EModelContextProtocolClient::Codex, TestDirectory), FPaths::Combine(TestDirectory, TEXT(".codex/config.toml")));
		});
	});

	Describe("Write", [this]()
	{
		It("should write ClaudeCode .mcp.json with correct format", [this]()
		{
			TestTrue("Should write successfully", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::ClaudeCode, 8000, TEXT("/mcp"), TestDirectory));

			const FString FilePath = FPaths::Combine(TestDirectory, TEXT(".mcp.json"));
			TSharedPtr<FJsonObject> Root = ReadJsonFile(FilePath);
			if (!TestTrue("Should parse JSON", Root.IsValid())) { return; }

			const TSharedPtr<FJsonObject>* Servers = nullptr;
			if (!TestTrue("Should have mcpServers", Root->TryGetObjectField(TEXT("mcpServers"), Servers))) { return; }

			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (!TestTrue("Should have unreal-mcp entry", (*Servers)->TryGetObjectField(UE::ModelContextProtocol::DefaultServerName, Entry))) { return; }

			FString Type, Url;
			TestTrue("Should have type field", (*Entry)->TryGetStringField(TEXT("type"), Type));
			TestEqual("Type should be http", Type, TEXT("http"));
			TestTrue("Should have url field", (*Entry)->TryGetStringField(TEXT("url"), Url));
			TestEqual("URL should match", Url, TEXT("http://127.0.0.1:8000/mcp"));
		});

		It("should write Cursor .cursor/mcp.json with correct format", [this]()
		{
			TestTrue("Should write successfully", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::Cursor, 9000, TEXT("/mcp"), TestDirectory));

			const FString FilePath = FPaths::Combine(TestDirectory, TEXT(".cursor/mcp.json"));
			TSharedPtr<FJsonObject> Root = ReadJsonFile(FilePath);
			if (!TestTrue("Should parse JSON", Root.IsValid())) { return; }

			const TSharedPtr<FJsonObject>* Servers = nullptr;
			if (!TestTrue("Should have mcpServers", Root->TryGetObjectField(TEXT("mcpServers"), Servers))) { return; }

			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (!TestTrue("Should have unreal-mcp entry", (*Servers)->TryGetObjectField(UE::ModelContextProtocol::DefaultServerName, Entry))) { return; }

			FString Url;
			TestTrue("Should have url field", (*Entry)->TryGetStringField(TEXT("url"), Url));
			TestEqual("URL should match", Url, TEXT("http://127.0.0.1:9000/mcp"));
			TestFalse("Should NOT have type field", (*Entry)->HasField(TEXT("type")));
		});

		It("should write VSCode .vscode/mcp.json with servers root key", [this]()
		{
			TestTrue("Should write successfully", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::VSCode, 8000, TEXT("/mcp"), TestDirectory));

			const FString FilePath = FPaths::Combine(TestDirectory, TEXT(".vscode/mcp.json"));
			TSharedPtr<FJsonObject> Root = ReadJsonFile(FilePath);
			if (!TestTrue("Should parse JSON", Root.IsValid())) { return; }

			const TSharedPtr<FJsonObject>* Servers = nullptr;
			TestTrue("Should have servers (not mcpServers)", Root->TryGetObjectField(TEXT("servers"), Servers));
			TestFalse("Should NOT have mcpServers", Root->HasField(TEXT("mcpServers")));
		});

		It("should write Gemini .gemini/settings.json with httpUrl field", [this]()
		{
			TestTrue("Should write successfully", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::Gemini, 8000, TEXT("/mcp"), TestDirectory));

			const FString FilePath = FPaths::Combine(TestDirectory, TEXT(".gemini/settings.json"));
			TSharedPtr<FJsonObject> Root = ReadJsonFile(FilePath);
			if (!TestTrue("Should parse JSON", Root.IsValid())) { return; }

			const TSharedPtr<FJsonObject>* Servers = nullptr;
			if (!TestTrue("Should have mcpServers", Root->TryGetObjectField(TEXT("mcpServers"), Servers))) { return; }

			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (!TestTrue("Should have unreal-mcp entry", (*Servers)->TryGetObjectField(UE::ModelContextProtocol::DefaultServerName, Entry))) { return; }

			FString HttpUrl;
			TestTrue("Should have httpUrl field", (*Entry)->TryGetStringField(TEXT("httpUrl"), HttpUrl));
			TestEqual("httpUrl should match", HttpUrl, TEXT("http://127.0.0.1:8000/mcp"));
			TestFalse("Should NOT have url field", (*Entry)->HasField(TEXT("url")));
		});

		It("should write Codex .codex/config.toml with correct format", [this]()
		{
			TestTrue("Should write successfully", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::Codex, 8000, TEXT("/mcp"), TestDirectory));

			const FString FilePath = FPaths::Combine(TestDirectory, TEXT(".codex/config.toml"));
			FString Content;
			if (!TestTrue("Should read file", FFileHelper::LoadFileToString(Content, *FilePath))) { return; }

			TestTrue("Should contain mcp_servers section", Content.Contains(TEXT("[mcp_servers.\"unreal-mcp\"]")));
			TestTrue("Should contain url", Content.Contains(TEXT("url = \"http://127.0.0.1:8000/mcp\"")));
		});

		It("should refuse to overwrite existing Codex config", [this]()
		{
			// Write once
			UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::Codex, 8000, TEXT("/mcp"), TestDirectory);

			// Attempt overwrite
			AddExpectedError(TEXT("already exists"), EAutomationExpectedErrorFlags::Contains);
			TestFalse("Should refuse to overwrite", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::Codex, 9000, TEXT("/mcp"), TestDirectory));
			FString Content;
			TestTrue("Must read the original TOML", FFileHelper::LoadFileToString(Content, *UE::ModelContextProtocol::ClientConfiguration::GetFilePath(EModelContextProtocolClient::Codex, TestDirectory)));
			TestTrue("Must retain the original port", Content.Contains(TEXT("http://127.0.0.1:8000/mcp")));
		});

		It("should preserve existing entries when updating JSON config", [this]()
		{
			const FString FilePath = FPaths::Combine(TestDirectory, TEXT(".mcp.json"));

			// Write a pre-existing entry
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			TSharedPtr<FJsonObject> Servers = MakeShared<FJsonObject>();
			TSharedPtr<FJsonObject> ExistingEntry = MakeShared<FJsonObject>();
			ExistingEntry->SetStringField(TEXT("command"), TEXT("my-server"));
			Servers->SetObjectField(TEXT("my-existing-server"), ExistingEntry);
			TSharedPtr<FJsonObject> PrimaryEntry = MakeShared<FJsonObject>();
			PrimaryEntry->SetStringField(TEXT("url"), TEXT("http://127.0.0.1:8000/mcp"));
			Servers->SetObjectField(UE::ModelContextProtocol::DefaultServerName, PrimaryEntry);
			Root->SetObjectField(TEXT("mcpServers"), Servers);
			Root->SetStringField(TEXT("unrelated"), TEXT("preserved"));

			FString OutputString;
			TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputString);
			FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
			FFileHelper::SaveStringToFile(OutputString, *FilePath);

			// Now write the MCP config
			TestTrue("Should write successfully", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::ClaudeCode, 9001, TEXT("/changed"), TestDirectory));

			TSharedPtr<FJsonObject> UpdatedRoot = ReadJsonFile(FilePath);
			if (!TestTrue("Should parse updated JSON", UpdatedRoot.IsValid())) { return; }

			const TSharedPtr<FJsonObject>* UpdatedServers = nullptr;
			if (!TestTrue("Should have mcpServers", UpdatedRoot->TryGetObjectField(TEXT("mcpServers"), UpdatedServers))) { return; }

			const TSharedPtr<FJsonObject>* PreservedEntry = nullptr;
			if (!TestTrue("Should still have existing server", (*UpdatedServers)->TryGetObjectField(TEXT("my-existing-server"), PreservedEntry))) { return; }
			const TSharedPtr<FJsonObject>* UpdatedPrimary = nullptr;
			if (!TestTrue("Should also have unreal-mcp", (*UpdatedServers)->TryGetObjectField(UE::ModelContextProtocol::DefaultServerName, UpdatedPrimary))) { return; }
			TestEqual("Should preserve the root field", UpdatedRoot->GetStringField(TEXT("unrelated")), FString(TEXT("preserved")));
			TestEqual("Should preserve the existing command", (*PreservedEntry)->GetStringField(TEXT("command")), FString(TEXT("my-server")));
			TestEqual("Should use the current endpoint", (*UpdatedPrimary)->GetStringField(TEXT("url")), FString(TEXT("http://127.0.0.1:9001/changed")));
		});
	});

	Describe("Server configuration registration", [this]()
	{
		It("must preserve registered server configurations in every client format", [this]()
		{
			using namespace UE::ModelContextProtocol::ClientConfiguration;
			TestTrue("Must register the first server", RegisterTestServerConfiguration({ TEXT("first-server"), TEXT("first-1") }));
			TestTrue("Must register the second server", RegisterTestServerConfiguration({ TEXT("second-server"), TEXT("second") }));
			TestTrue("Must register the HTTP server", RegisterTestServerConfiguration({ TEXT("remote-server"), FString(), TEXT("https://example.com/mcp/1") }));
			TestEqual("Must write every format", WriteAll(8123, TEXT("/tools"), TestDirectory), static_cast<int32>(EModelContextProtocolClient::Count));
			for (uint8 Index = 0; Index < static_cast<uint8>(EModelContextProtocolClient::Codex); ++Index)
			{
				const EModelContextProtocolClient Client = static_cast<EModelContextProtocolClient>(Index);
				const TSharedPtr<FJsonObject> Root = ReadJsonFile(GetFilePath(Client, TestDirectory));
				if (!TestTrue("Must parse JSON", Root.IsValid())) { return; }
				const TSharedPtr<FJsonObject>* Servers = nullptr;
				if (!TestTrue("Must use the client root key", Root->TryGetObjectField(Client == EModelContextProtocolClient::VSCode ? TEXT("servers") : TEXT("mcpServers"), Servers))) { return; }
				const TSharedPtr<FJsonObject>* Primary = nullptr;
				if (!TestTrue("Must retain the primary server", (*Servers)->TryGetObjectField(UE::ModelContextProtocol::DefaultServerName, Primary))) { return; }
				TestEqual("Must use the client URL field", (*Primary)->GetStringField(Client == EModelContextProtocolClient::Gemini ? TEXT("httpUrl") : TEXT("url")), FString(TEXT("http://127.0.0.1:8123/tools")));
				const TSharedPtr<FJsonObject>* Remote = nullptr;
				if (!TestTrue("Must contain the HTTP provider", (*Servers)->TryGetObjectField(TEXT("remote-server"), Remote))) { return; }
				TestEqual("Must use the registered URL and client field", (*Remote)->GetStringField(Client == EModelContextProtocolClient::Gemini ? TEXT("httpUrl") : TEXT("url")), FString(TEXT("https://example.com/mcp/1")));
				TestFalse("HTTP must omit command", (*Remote)->HasField(TEXT("command")));
				const bool bIncludeHttpType = Client == EModelContextProtocolClient::ClaudeCode || Client == EModelContextProtocolClient::VSCode;
				TestEqual("Must preserve the HTTP type convention", (*Remote)->HasField(TEXT("type")), bIncludeHttpType);
				if (bIncludeHttpType)
				{
					TestEqual("Must use http", (*Remote)->GetStringField(TEXT("type")), FString(TEXT("http")));
				}
				for (const FString& Name : { FString(TEXT("first-server")), FString(TEXT("second-server")) })
				{
					const TSharedPtr<FJsonObject>* Entry = nullptr;
					if (!TestTrue("Must contain each provider", (*Servers)->TryGetObjectField(Name, Entry))) { return; }
					TestEqual("Must use the registered command", (*Entry)->GetStringField(TEXT("command")), Name == TEXT("first-server") ? FString(TEXT("first-1")) : FString(TEXT("second")));
					TestFalse("Stdio must omit URL", (*Entry)->HasField(TEXT("url")) || (*Entry)->HasField(TEXT("httpUrl")));
					const bool bIncludeType = Client == EModelContextProtocolClient::ClaudeCode || Client == EModelContextProtocolClient::VSCode;
					TestEqual("Must preserve the client type convention", (*Entry)->HasField(TEXT("type")), bIncludeType);
					if (bIncludeType)
					{
						TestEqual("Must use stdio", (*Entry)->GetStringField(TEXT("type")), FString(TEXT("stdio")));
					}
				}
			}
			FString Toml;
			TestTrue("Must read TOML", FFileHelper::LoadFileToString(Toml, *GetFilePath(EModelContextProtocolClient::Codex, TestDirectory)));
			TestTrue("Must contain the first provider", Toml.Contains(TEXT("[mcp_servers.\"first-server\"]\ncommand = \"first-1\"")));
			TestTrue("Must contain the second provider", Toml.Contains(TEXT("[mcp_servers.\"second-server\"]\ncommand = \"second\"")));
			TestTrue("Must contain the HTTP provider", Toml.Contains(TEXT("[mcp_servers.\"remote-server\"]\nurl = \"https://example.com/mcp/1\"")));
		});

		It("must distinguish provider absence from explicit removal", [this]()
		{
			using namespace UE::ModelContextProtocol::ClientConfiguration;
			const FString FilePath = GetFilePath(EModelContextProtocolClient::ClaudeCode, TestDirectory);
			TestTrue("Must create existing config", FFileHelper::SaveStringToFile(TEXT("{\"mcpServers\":{\"optional\":{\"command\":\"old\"}}}"), *FilePath));
			TestTrue("Must write without providers", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::ClaudeCode, 8000, TEXT("/mcp"), TestDirectory));
			TSharedPtr<FJsonObject> Root = ReadJsonFile(FilePath);
			if (!TestTrue("Must parse JSON", Root.IsValid())) { return; }
			const TSharedPtr<FJsonObject>* Servers = nullptr;
			if (!TestTrue("Must contain the servers object", Root->TryGetObjectField(TEXT("mcpServers"), Servers))) { return; }
			TestTrue("An absent provider must preserve its entry", (*Servers)->HasField(TEXT("optional")));
			TestTrue("Must register the server", RegisterTestServerConfiguration({ TEXT("optional"), TEXT("new") }));

			TestTrue("Must write with the provider", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::ClaudeCode, 8000, TEXT("/mcp"), TestDirectory));
			Root = ReadJsonFile(FilePath);
			if (!TestTrue("Must parse updated JSON", Root.IsValid())) { return; }
			if (!TestTrue("Must contain the updated servers object", Root->TryGetObjectField(TEXT("mcpServers"), Servers))) { return; }
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (!TestTrue("Must contain the updated provider", (*Servers)->TryGetObjectField(TEXT("optional"), Entry))) { return; }
			TestEqual("Must update the command", (*Entry)->GetStringField(TEXT("command")), FString(TEXT("new")));
			TestTrue("Must unregister the stdio definition", UnregisterServerConfiguration(TEXT("optional")));
			TestTrue("Must register the server", RegisterTestServerConfiguration({ TEXT("optional"), FString(), TEXT("https://example.com/mcp") }));

			TestTrue("Must change the provider transport", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::ClaudeCode, 8000, TEXT("/mcp"), TestDirectory));
			Root = ReadJsonFile(FilePath);
			if (!TestTrue("Must parse the HTTP config", Root.IsValid())) { return; }
			if (!TestTrue("Must contain the HTTP servers object", Root->TryGetObjectField(TEXT("mcpServers"), Servers))) { return; }
			if (!TestTrue("Must contain the HTTP provider", (*Servers)->TryGetObjectField(TEXT("optional"), Entry))) { return; }
			TestEqual("Must update the URL", (*Entry)->GetStringField(TEXT("url")), FString(TEXT("https://example.com/mcp")));
			TestFalse("Must remove the old command", (*Entry)->HasField(TEXT("command")));
			TestTrue("Must unregister the HTTP definition", UnregisterServerConfiguration(TEXT("optional")));
			TestTrue("Must write after provider removal", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::ClaudeCode, 8000, TEXT("/mcp"), TestDirectory));
			Root = ReadJsonFile(FilePath);
			if (!TestTrue("Must parse JSON after removal", Root.IsValid())) { return; }
			if (!TestTrue("Must preserve the servers object", Root->TryGetObjectField(TEXT("mcpServers"), Servers))) { return; }
			if (!TestTrue("Must preserve the provider", (*Servers)->TryGetObjectField(TEXT("optional"), Entry))) { return; }
			TestEqual("Must preserve the last URL", (*Entry)->GetStringField(TEXT("url")), FString(TEXT("https://example.com/mcp")));
			TestTrue("Must register the server", RegisterTestServerConfiguration({ TEXT("optional"), FString() }));

			TestTrue("Must remove the named JSON entry", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::ClaudeCode, 8000, TEXT("/mcp"), TestDirectory));
			Root = ReadJsonFile(FilePath);
			if (!TestTrue("Must parse JSON after explicit removal", Root.IsValid())) { return; }
			if (!TestTrue("Must retain the servers object after removal", Root->TryGetObjectField(TEXT("mcpServers"), Servers))) { return; }
			TestFalse("Must omit the removed entry", (*Servers)->HasField(TEXT("optional")));
			TestTrue("Must write new TOML", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::Codex, 8000, TEXT("/mcp"), TestDirectory));
			FString Toml;
			TestTrue("Must read TOML", FFileHelper::LoadFileToString(Toml, *GetFilePath(EModelContextProtocolClient::Codex, TestDirectory)));
			TestFalse("Must omit a removed server from TOML", Toml.Contains(TEXT("optional")));
		});

		It("must reject conflicting transports without changing files", [this]()
		{
			using namespace UE::ModelContextProtocol::ClientConfiguration;
			const FString FilePath = GetFilePath(EModelContextProtocolClient::ClaudeCode, TestDirectory);
			const FString Original = TEXT("{\"keep\":true}");
			TestTrue("Must create the fixture", FFileHelper::SaveStringToFile(Original, *FilePath));
			AddExpectedMessage(TEXT("MCP server has both Command and Url"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains);
			TestFalse("Must reject conflicting transports", RegisterTestServerConfiguration({ TEXT("conflict"), TEXT("tool"), TEXT("https://example.com/mcp") }));
			FString Content;
			TestTrue("Must read the fixture", FFileHelper::LoadFileToString(Content, *FilePath));
			TestEqual("Registration must leave saved files intact", Content, Original);
			TestTrue("A rejected registration must not block generation", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::ClaudeCode, 8000, TEXT("/mcp"), TestDirectory));
			const TSharedPtr<FJsonObject> Root = ReadJsonFile(FilePath);
			if (!TestTrue("Must parse JSON", Root.IsValid())) { return; }
			const TSharedPtr<FJsonObject>* Servers = nullptr;
			if (!TestTrue("Must contain the servers object", Root->TryGetObjectField(TEXT("mcpServers"), Servers))) { return; }
			TestFalse("Must omit the rejected server", (*Servers)->HasField(TEXT("conflict")));
		});

		for (const FString& InvalidName : { FString(), FString(TEXT("duplicate")), FString(TEXT("unreal-mcp")) })
		{
			It(FString::Printf(TEXT("must reject invalid name '%s' during registration"), *InvalidName), [this, InvalidName]()
			{
				using namespace UE::ModelContextProtocol::ClientConfiguration;
				TestTrue("Must register the original server", RegisterTestServerConfiguration({ TEXT("duplicate"), TEXT("first") }));
				AddExpectedMessage(TEXT("Invalid or duplicate MCP server name"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains);
				TestFalse("Must reject invalid registration", RegisterTestServerConfiguration({ InvalidName, TEXT("second") }));
				TestFalse("Registration must not generate configuration", IFileManager::Get().FileExists(*GetFilePath(EModelContextProtocolClient::ClaudeCode, TestDirectory)));
				TestTrue("Must generate accepted definitions", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::ClaudeCode, 8000, TEXT("/mcp"), TestDirectory));
				const TSharedPtr<FJsonObject> Root = ReadJsonFile(GetFilePath(EModelContextProtocolClient::ClaudeCode, TestDirectory));
				if (!TestTrue("Must parse JSON", Root.IsValid())) { return; }
				const TSharedPtr<FJsonObject>* Servers = nullptr;
				if (!TestTrue("Must contain the servers object", Root->TryGetObjectField(TEXT("mcpServers"), Servers))) { return; }
				const TSharedPtr<FJsonObject>* Entry = nullptr;
				if (!TestTrue("Must preserve the original server", (*Servers)->TryGetObjectField(TEXT("duplicate"), Entry))) { return; }
				TestEqual("Must retain the original command", (*Entry)->GetStringField(TEXT("command")), FString(TEXT("first")));
			});
		}

		It("must copy server configurations and stop generating unregistered entries", [this]()
		{
			using namespace UE::ModelContextProtocol::ClientConfiguration;
			FServerConfiguration ServerConfiguration{ TEXT("copied-server"), TEXT("original") };
			TestTrue("Must register the server", RegisterTestServerConfiguration(ServerConfiguration));
			ServerConfiguration.Command = TEXT("changed");
			TestTrue("Must generate the copied definition", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::ClaudeCode, 8000, TEXT("/mcp"), TestDirectory));
			const TSharedPtr<FJsonObject> Root = ReadJsonFile(GetFilePath(EModelContextProtocolClient::ClaudeCode, TestDirectory));
			if (!TestTrue("Must parse JSON", Root.IsValid())) { return; }
			const TSharedPtr<FJsonObject>* Servers = nullptr;
			if (!TestTrue("Must contain the servers object", Root->TryGetObjectField(TEXT("mcpServers"), Servers))) { return; }
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (!TestTrue("Must contain the registered server", (*Servers)->TryGetObjectField(ServerConfiguration.Name, Entry))) { return; }
			TestEqual("Must retain the copied command", (*Entry)->GetStringField(TEXT("command")), FString(TEXT("original")));
			TestTrue("Must unregister the server", UnregisterServerConfiguration(ServerConfiguration.Name));
			TestFalse("Must report an absent registration", UnregisterServerConfiguration(ServerConfiguration.Name));
			TestTrue("Must generate new TOML after unregistration", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::Codex, 8000, TEXT("/mcp"), TestDirectory));
			FString Toml;
			TestTrue("Must read TOML", FFileHelper::LoadFileToString(Toml, *GetFilePath(EModelContextProtocolClient::Codex, TestDirectory)));
			TestFalse("Must omit the unregistered server", Toml.Contains(ServerConfiguration.Name));
		});

		It("must replace malformed JSON with a valid config", [this]()
		{
			using namespace UE::ModelContextProtocol::ClientConfiguration;
			const FString FilePath = GetFilePath(EModelContextProtocolClient::ClaudeCode, TestDirectory);
			TestTrue("Must write malformed JSON", FFileHelper::SaveStringToFile(TEXT("{"), *FilePath));
			AddExpectedMessage(TEXT("malformed JSON"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains);
			TestTrue("Must replace malformed JSON", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::ClaudeCode, 8000, TEXT("/mcp"), TestDirectory));
			const TSharedPtr<FJsonObject> Root = ReadJsonFile(FilePath);
			TestTrue("Must parse the replacement", Root.IsValid());
		});

		It("must save non-ASCII providers as UTF-8 for every client", [this]()
		{
			using namespace UE::ModelContextProtocol::ClientConfiguration;
			TestTrue("Must register the server", RegisterTestServerConfiguration({ TEXT("test-\u00e9"), TEXT("C:/Tools/\u4e2d.exe") }));
			TestEqual("Must write every format", WriteAll(8000, TEXT("/mcp"), TestDirectory), static_cast<int32>(EModelContextProtocolClient::Count));
			for (uint8 Index = 0; Index < static_cast<uint8>(EModelContextProtocolClient::Count); ++Index)
			{
				const FString FilePath = GetFilePath(static_cast<EModelContextProtocolClient>(Index), TestDirectory);
				FString Content;
				TArray<uint8> Bytes;
				if (!TestTrue("Must read the configuration text", FFileHelper::LoadFileToString(Content, *FilePath))) { return; }
				if (!TestTrue("Must read the configuration bytes", FFileHelper::LoadFileToArray(Bytes, *FilePath))) { return; }
				TestTrue("Must retain the provider name", Content.Contains(TEXT("test-\u00e9")));
				TestTrue("Must retain the provider command", Content.Contains(TEXT("C:/Tools/\u4e2d.exe")));
				const FTCHARToUTF8 Utf8Content(*Content);
				TestEqual("Must use the UTF-8 byte count", Bytes.Num(), Utf8Content.Length());
				TestTrue("Must save UTF-8 without a byte order mark", Bytes.Num() == Utf8Content.Length() && FMemory::Memcmp(Bytes.GetData(), Utf8Content.Get(), Bytes.Num()) == 0);
			}
		});

		It("must escape TOML names and commands", [this]()
		{
			using namespace UE::ModelContextProtocol::ClientConfiguration;
			const FString Name = TEXT("test.server\"\\\t\n\r\b\f\x0001\x007f");
			const FString Command = TEXT("C:\\Tools\\\"tool\"\t\n\r\b\f\x0002\x007f.exe");
			TestTrue("Must register the server", RegisterTestServerConfiguration({ Name, Command }));
			TestTrue("Must register the server", RegisterTestServerConfiguration({ TEXT("remote.server"), FString(), TEXT("https://example.com/mcp?value=\"quoted\"&path=\\tools") }));

			TestTrue("Must write TOML", UE::ModelContextProtocol::ClientConfiguration::Write(EModelContextProtocolClient::Codex, 8000, TEXT("/mcp"), TestDirectory));
			const FString FilePath = GetFilePath(EModelContextProtocolClient::Codex, TestDirectory);
			FString Content;
			if (!TestTrue("Must read TOML", FFileHelper::LoadFileToString(Content, *FilePath))) { return; }
			TestTrue("Must quote and escape the name", Content.Contains(TEXT("[mcp_servers.\"test.server\\\"\\\\\\t\\n\\r\\b\\f\\u0001\\u007F\"]")));
			TestTrue("Must escape the command", Content.Contains(TEXT("command = \"C:\\\\Tools\\\\\\\"tool\\\"\\t\\n\\r\\b\\f\\u0002\\u007F.exe\"")));
			FString ReportDirectory;
			if (FParse::Value(FCommandLine::Get(), TEXT("ReportExportPath="), ReportDirectory))
			{
				IFileManager::Get().MakeDirectory(*ReportDirectory, true);
				TestTrue("Must export the TOML fixture", FFileHelper::SaveStringToFile(Content, *FPaths::Combine(ReportDirectory, TEXT("client-config.toml"))));
				TSharedRef<FJsonObject> Expected = MakeShared<FJsonObject>();
				Expected->SetStringField(TEXT("name"), Name);
				Expected->SetStringField(TEXT("command"), Command);
				FString ExpectedJson;
				FJsonSerializer::Serialize(Expected, TJsonWriterFactory<>::Create(&ExpectedJson));
				TestTrue("Must export the expected values", FFileHelper::SaveStringToFile(ExpectedJson, *FPaths::Combine(ReportDirectory, TEXT("client-config-expected.json"))));
			}
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
