// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HttpPath.h"
#include "HttpServerConfig.h"
#include "HttpServerModule.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "IHttpRouter.h"
#include "IPAddress.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/ScopeExit.h"
#include "Sockets.h"
#include "SocketSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	class FHttpServerListenerTestFixture
	{
	public:
		FHttpServerListenerTestFixture() : ExistingModule(FHttpServerModule::Get())
		{
			Module.StartupModule();
			GConfig->GetArray(TEXT("HTTPServer.Listeners"), TEXT("ListenerOverrides"), ExistingOverrides, GEngineIni);
			if (const FConfigFile* Configuration = GConfig->FindConfigFile(GEngineIni))
			{
				bConfigurationDirty = Configuration->Dirty;
			}
		}

		~FHttpServerListenerTestFixture()
		{
			Module.ShutdownModule();
			ExistingModule.StartupModule();
			GConfig->SetArray(TEXT("HTTPServer.Listeners"), TEXT("ListenerOverrides"), ExistingOverrides, GEngineIni);
			if (FConfigFile* Configuration = GConfig->FindConfigFile(GEngineIni))
			{
				Configuration->Dirty = bConfigurationDirty;
			}
			FHttpServerConfig::OnConfigSectionsChanged(GEngineIni, { TEXT("HTTPServer.Listeners") });
		}

		FUniqueSocket ReservePort(uint32& Port)
		{
			ISocketSubsystem* const SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
			if (!SocketSubsystem)
			{
				return {};
			}
			FUniqueSocket Socket = SocketSubsystem->CreateUniqueSocket(NAME_Stream, TEXT("HTTPServer test port reservation"), NAME_None);
			if (!Socket)
			{
				return {};
			}
			Socket->SetReuseAddr(false);
			const TSharedRef<FInternetAddr> Address = SocketSubsystem->CreateInternetAddr();
			Address->SetLoopbackAddress();
			Address->SetPort(0);
			if (!Socket->Bind(*Address) || !Socket->Listen(1))
			{
				return {};
			}
			Socket->GetAddress(*Address);
			Port = Address->GetPort();
			TArray<FString> Overrides;
			GConfig->GetArray(TEXT("HTTPServer.Listeners"), TEXT("ListenerOverrides"), Overrides, GEngineIni);
			Overrides.Insert(FString::Printf(TEXT("(Port=%u,BindAddress=localhost,ReuseAddressAndPort=false)"), Port), 0);
			GConfig->SetArray(TEXT("HTTPServer.Listeners"), TEXT("ListenerOverrides"), Overrides, GEngineIni);
			FHttpServerConfig::OnConfigSectionsChanged(GEngineIni, { TEXT("HTTPServer.Listeners") });
			return Socket;
		}

		FHttpServerModule& ExistingModule;
		FHttpServerModule Module;
		TArray<FString> ExistingOverrides;
		bool bConfigurationDirty = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerPreservesRouterAfterBindFailureTest, "System.Online.HttpServer.Listeners.PreservesRouterAfterBindFailure", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerPreservesRouterAfterBindFailureTest::RunTest(const FString& Parameters)
{
	FHttpServerListenerTestFixture Fixture;
	uint32 Port = 0;
	FUniqueSocket Socket = Fixture.ReservePort(Port);
	if (!Socket)
	{
		AddError(TEXT("Test socket could not bind and listen"));
		return false;
	}
	FHttpServerModule& Module = Fixture.Module;
	const TSharedPtr<IHttpRouter> Router = Module.GetHttpRouter(Port);
	if (!Router.IsValid())
	{
		AddError(TEXT("Original router creation failed"));
		return false;
	}
	bool bHandlerInvoked = false;
	const FHttpPath Path(TEXT("/preserved-route"));
	const FHttpRouteHandle Route = Router->BindRoute(Path, EHttpServerRequestVerbs::VERB_GET, FHttpRequestHandler::CreateLambda([&bHandlerInvoked](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) -> bool
	{
		bHandlerInvoked = true;
		OnComplete(FHttpServerResponse::Create(FString(TEXT("preserved")), TEXT("text/plain")));
		return true;
	}));
	if (!Route.IsValid())
	{
		AddError(TEXT("Original route binding failed"));
		return false;
	}
	ON_SCOPE_EXIT { Router->UnbindRoute(Route); };
	AddExpectedError(TEXT("HttpListener unable to bind"), EAutomationExpectedErrorFlags::Contains, 3);
	AddExpectedError(TEXT("failed to restart the existing listener"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Explicit startup on an occupied port returns no router"), Module.StartListener(Port).IsValid());
	TestFalse(TEXT("Failed startup leaves the original listener stopped"), Module.IsListening(Port, Router));
	Module.StartAllListeners();
	TestFalse(TEXT("Occupied port lookup returns no router"), Module.GetHttpRouter(Port, true).IsValid());
	Socket.Reset();
	Module.StartAllListeners();
	const TSharedPtr<IHttpRouter> RecoveredRouter = Module.GetHttpRouter(Port, true);
	if (!RecoveredRouter.IsValid())
	{
		AddError(TEXT("Router did not recover after the port was released"));
		return false;
	}
	TestEqual(TEXT("The original router remains registered"), RecoveredRouter, Router);
	const TSharedRef<FHttpServerRequest> Request = MakeShared<FHttpServerRequest>();
	Request->RelativePath = Path;
	Request->Verb = EHttpServerRequestVerbs::VERB_GET;
	bool bResponseReceived = false;
	TestTrue(TEXT("The original route handles requests after recovery"), RecoveredRouter->Query(Request, [&bResponseReceived](TUniquePtr<FHttpServerResponse> Response)
	{
		bResponseReceived = Response.IsValid();
	}));
	TestTrue(TEXT("The original handler executes"), bHandlerInvoked);
	TestTrue(TEXT("The original handler completes its response"), bResponseReceived);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerListenerLifecycleTest, "System.Online.HttpServer.Listeners.Lifecycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerListenerLifecycleTest::RunTest(const FString& Parameters)
{
	FHttpServerListenerTestFixture Fixture;
	FHttpServerModule& Module = Fixture.Module;
	uint32 Port = 0;
	uint32 OtherPort = 0;
	FUniqueSocket Socket = Fixture.ReservePort(Port);
	FUniqueSocket OtherSocket = Fixture.ReservePort(OtherPort);
	if (!TestTrue(TEXT("Test ports can be reserved"), Socket.IsValid() && OtherSocket.IsValid()))
	{
		return false;
	}
	Socket.Reset();
	OtherSocket.Reset();
	const TSharedPtr<IHttpRouter> Router = Module.GetHttpRouter(Port);
	const TSharedPtr<IHttpRouter> OtherRouter = Module.GetHttpRouter(OtherPort);
	if (!TestTrue(TEXT("Legacy lookup creates a router"), Router.IsValid()) || !TestTrue(TEXT("Legacy lookup creates the other router"), OtherRouter.IsValid()))
	{
		return false;
	}
	TestFalse(TEXT("Legacy lookup does not start a stopped listener"), Module.IsListening(Port, Router));
	TestFalse(TEXT("The other listener remains stopped"), Module.IsListening(OtherPort, OtherRouter));
	TestEqual(TEXT("Explicit start returns the original router"), Module.StartListener(Port), Router);
	TestTrue(TEXT("The explicit listener starts immediately"), Module.IsListening(Port, Router));
	TestEqual(TEXT("Repeated start returns the same router"), Module.StartListener(Port), Router);
	TestFalse(TEXT("Starting one listener leaves the other stopped"), Module.IsListening(OtherPort, OtherRouter));
	TestFalse(TEXT("The wrong router cannot report the listener active"), Module.IsListening(Port, OtherRouter));
	TestFalse(TEXT("A null router cannot report the listener active"), Module.IsListening(Port, nullptr));
	TestFalse(TEXT("An unknown port cannot report the listener active"), Module.IsListening(0, Router));
	Module.StopListener(0);
	TestTrue(TEXT("Stopping an unknown port leaves the listener active"), Module.IsListening(Port, Router));
	Module.StopListener(Port);
	Module.StopListener(Port);
	TestFalse(TEXT("Repeated stop leaves the listener stopped"), Module.IsListening(Port, Router));
	TestEqual(TEXT("Legacy lookup retains the stopped router"), Module.GetHttpRouter(Port, true), Router);
	TestFalse(TEXT("Legacy lookup with global startup disabled stays stopped"), Module.IsListening(Port, Router));
	TestEqual(TEXT("Explicit restart returns the original router"), Module.StartListener(Port), Router);
	Module.StopAllListeners();
	TestFalse(TEXT("Global stop closes explicitly started listeners immediately"), Module.IsListening(Port, Router));
	AddExpectedError(TEXT("Invalid HTTP listener port"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("Port zero cannot start"), Module.StartListener(0).IsValid());
	TestFalse(TEXT("Ports above 65535 cannot start"), Module.StartListener(65536).IsValid());
	Module.StartAllListeners();
	Module.StopListener(Port);
	TestEqual(TEXT("Legacy strict lookup restarts the original router without an error"), Module.GetHttpRouter(Port, true), Router);
	TestTrue(TEXT("The retained router reports the recovered listener active"), Module.IsListening(Port, Router));
	Module.StopListener(Port);
	const TSharedPtr<IHttpRouter> ReplacementRouter = Module.GetHttpRouter(Port);
	TestTrue(TEXT("Legacy default lookup still replaces a stopped router when global startup is enabled"), ReplacementRouter.IsValid() && ReplacementRouter != Router);
	TestFalse(TEXT("The replaced router cannot report the current listener active"), Module.IsListening(Port, Router));
	TestTrue(TEXT("The replacement router reports the current listener active"), Module.IsListening(Port, ReplacementRouter));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHttpServerInvalidPortLookupTest, "System.Online.HttpServer.Listeners.InvalidPortLookupDoesNotPoisonGlobalStartup", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::EngineFilter)
bool FHttpServerInvalidPortLookupTest::RunTest(const FString& Parameters)
{
	FHttpServerListenerTestFixture Fixture;
	FHttpServerModule& Module = Fixture.Module;
	const TSharedPtr<IHttpRouter> Router = Module.GetHttpRouter(65536);
	TestTrue(TEXT("Legacy default lookup returns an invalid-port router before startup"), Router.IsValid());
	AddExpectedError(TEXT("HttpListener detected invalid port"), EAutomationExpectedErrorFlags::Contains, 2);
	Module.StartAllListeners();
	TestFalse(TEXT("Legacy failed invalid-port lookup returns no router"), Module.GetHttpRouter(65536, true).IsValid());
	Module.StopAllListeners();
	Module.StartAllListeners();
	return true;
}

#endif
