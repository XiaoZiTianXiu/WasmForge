// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolSettingsCustomization.h"

#include "HttpServerModule.h"
#include "Internationalization/Text.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolTestUtilities.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FModelContextProtocolSettingsCustomizationTests, "AIAssistant.ModelContextProtocol.SettingsCustomization", EAutomationTestFlags::ProductFilter | EAutomationTestFlags_ApplicationContextMask)
	// The port that the case with a running server last used. The next run starts on that port again, so the HTTP module keeps one listener registration for this spec.
	uint32 ListenerPort = 0;
END_DEFINE_SPEC(FModelContextProtocolSettingsCustomizationTests)

void FModelContextProtocolSettingsCustomizationTests::Define()
{
	Describe("ResolveClientSelection", [this]()
	{
		It("should resolve every client selection", [this]()
		{
			const TOptional<EModelContextProtocolClient> ClaudeCode = FModelContextProtocolSettingsCustomization::ResolveClientSelection(EModelContextProtocolClientSelection::ClaudeCode);
			const TOptional<EModelContextProtocolClient> Codex = FModelContextProtocolSettingsCustomization::ResolveClientSelection(EModelContextProtocolClientSelection::Codex);
			const TOptional<EModelContextProtocolClient> Cursor = FModelContextProtocolSettingsCustomization::ResolveClientSelection(EModelContextProtocolClientSelection::Cursor);
			const TOptional<EModelContextProtocolClient> Gemini = FModelContextProtocolSettingsCustomization::ResolveClientSelection(EModelContextProtocolClientSelection::Gemini);
			const TOptional<EModelContextProtocolClient> VSCode = FModelContextProtocolSettingsCustomization::ResolveClientSelection(EModelContextProtocolClientSelection::VSCode);

			TestTrue("Should resolve Claude Code", ClaudeCode.IsSet() && ClaudeCode.GetValue() == EModelContextProtocolClient::ClaudeCode);
			TestTrue("Should resolve Codex", Codex.IsSet() && Codex.GetValue() == EModelContextProtocolClient::Codex);
			TestTrue("Should resolve Cursor", Cursor.IsSet() && Cursor.GetValue() == EModelContextProtocolClient::Cursor);
			TestTrue("Should resolve Gemini", Gemini.IsSet() && Gemini.GetValue() == EModelContextProtocolClient::Gemini);
			TestTrue("Should resolve VS Code", VSCode.IsSet() && VSCode.GetValue() == EModelContextProtocolClient::VSCode);
		});

		It("should not resolve aggregate or invalid selections", [this]()
		{
			TestFalse("Should not resolve All", FModelContextProtocolSettingsCustomization::ResolveClientSelection(EModelContextProtocolClientSelection::All).IsSet());
			TestFalse("Should not resolve an invalid value", FModelContextProtocolSettingsCustomization::ResolveClientSelection(static_cast<EModelContextProtocolClientSelection>(MAX_uint8)).IsSet());
		});
	});

	Describe("ResolveClientConfigurationConnection", [this]()
	{
		It("should return no connection while no server is running", [this]()
		{
			FModelContextProtocolServer StoppedServer;

			TestFalse("Should return no connection without a server", FModelContextProtocolSettingsCustomization::ResolveClientConfigurationConnection(nullptr).IsSet());
			TestFalse("Should return no connection for a server that never started", FModelContextProtocolSettingsCustomization::ResolveClientConfigurationConnection(&StoppedServer).IsSet());
		});

		It("should return the port and URL path of a running server until its listener stops", [this]()
		{
			// This URL path differs from the configured URL path, so a lookup that returns the configured connection fails this case.
			const FString RunningUrlPath = TEXT("/mcp-client-config");
			AddExpectedError(TEXT("Licensed Technology under the UE EULA"), EAutomationExpectedErrorFlags::Contains, -1);
			// StartOnAvailablePort() tries another port after a bind failure, and each failed attempt logs these two errors.
			AddExpectedError(TEXT("HttpListener unable to bind"), EAutomationExpectedErrorFlags::Contains, -1);
			AddExpectedError(TEXT("MCP server listener could not start on port"), EAutomationExpectedErrorFlags::Contains, -1);
			FModelContextProtocolServer Server;
			ListenerPort = UE::ModelContextProtocol::Tests::StartOnAvailablePort(Server, RunningUrlPath, ListenerPort);
			const uint32 RunningPort = ListenerPort;
			if (!TestNotEqual("Should start the server on an available port", RunningPort, 0u))
			{
				return;
			}
			// Server.Stop() unbinds the routes and leaves the listener open, so this case closes the listener.
			ON_SCOPE_EXIT
			{
				Server.Stop();
				FHttpServerModule::Get().StopListener(RunningPort);
			};

			const TOptional<FModelContextProtocolSettingsCustomization::FClientConfigurationConnection> Connection = FModelContextProtocolSettingsCustomization::ResolveClientConfigurationConnection(&Server);
			if (!TestTrue("Should return a connection", Connection.IsSet()))
			{
				return;
			}
			TestEqual("Should return the running port", Connection->Port, RunningPort);
			TestEqual("Should return the running URL path", Connection->UrlPath, RunningUrlPath);

			// The server keeps its routes and its port after the listener stops, and only IsRunning() reports the stop.
			FHttpServerModule::Get().StopListener(RunningPort);
			TestFalse("Should return no connection after the listener stops", FModelContextProtocolSettingsCustomization::ResolveClientConfigurationConnection(&Server).IsSet());
		});
	});

	Describe("GetServerActionText", [this]()
	{
		It("should match the server state", [this]()
		{
			TestEqual("Should start a stopped server", FTextInspector::GetSourceStringRef(FModelContextProtocolSettingsCustomization::GetServerActionText(false)), FString(TEXT("Start Server")));
			TestEqual("Should stop a running server", FTextInspector::GetSourceStringRef(FModelContextProtocolSettingsCustomization::GetServerActionText(true)), FString(TEXT("Stop Server")));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
