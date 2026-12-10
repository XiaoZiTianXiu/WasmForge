// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MCPClientToolset/MCPClientToolsetSubsystem.h"
#include "MCPClientToolset/MCPClientToolset.h"
#include "MCPClientToolset/MCPToolsetSettings.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "ToolsetRegistry/Private/Tests/FakeToolset.h"
#include "ToolsetRegistry/Private/Tests/ToolsetRegistryTestFactory.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "UObject/CoreRedirects.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FMCPClientToolsetSubsystemSpec, "Editor.Plugins.MCPClientToolset.Subsystem", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	static FMCPServerConfig MakeConfig(const FString& Name, const FString& Url)
	{
		FMCPServerConfig Config;
		Config.Name = Name;
		Config.ServerUrl = Url;
		Config.bEnabled = true;
		return Config;
	}
END_DEFINE_SPEC(FMCPClientToolsetSubsystemSpec)

void FMCPClientToolsetSubsystemSpec::Define()
{
	using FSubsystem = UMCPClientToolsetSubsystem;

	Describe(TEXT("ModuleMoveCompatibility"), [this]()
	{
		It(TEXT("keeps the original config section"), [this]()
		{
			FString ConfigSection;
			GetMutableDefault<UMCPToolsetSettings>()->OverrideConfigSection(ConfigSection);
			TestEqual(TEXT("config section"), ConfigSection, TEXT("/Script/MCPClientToolset.MCPToolsetSettings"));
		});

		It(TEXT("redirects the moved reflected types"), [this]()
		{
			struct FExpectedRedirect
			{
				ECoreRedirectFlags Type;
				const TCHAR* OldName;
				const TCHAR* NewName;
			};
			const FExpectedRedirect ExpectedRedirects[] = {
				{ ECoreRedirectFlags::Type_Enum, TEXT("/Script/MCPClientToolset.EMCPTransport"), TEXT("/Script/MCPClientToolsetEditor.EMCPTransport") },
				{ ECoreRedirectFlags::Type_Enum, TEXT("/Script/MCPClientToolset.EMCPAuth"), TEXT("/Script/MCPClientToolsetEditor.EMCPAuth") },
				{ ECoreRedirectFlags::Type_Struct, TEXT("/Script/MCPClientToolset.MCPServerConfig"), TEXT("/Script/MCPClientToolsetEditor.MCPServerConfig") },
				{ ECoreRedirectFlags::Type_Class, TEXT("/Script/MCPClientToolset.MCPToolsetSettings"), TEXT("/Script/MCPClientToolsetEditor.MCPToolsetSettings") },
				{ ECoreRedirectFlags::Type_Class, TEXT("/Script/MCPClientToolset.MCPClientToolsetSubsystem"), TEXT("/Script/MCPClientToolsetEditor.MCPClientToolsetSubsystem") },
			};
			for (const FExpectedRedirect& ExpectedRedirect : ExpectedRedirects)
			{
				const FString RedirectedName = FCoreRedirects::GetRedirectedName(ExpectedRedirect.Type, FCoreRedirectObjectName(FString(ExpectedRedirect.OldName))).ToString();
				TestEqual(ExpectedRedirect.OldName, RedirectedName, FString(ExpectedRedirect.NewName));
			}
		});
	});

	Describe(TEXT("ComputeRefreshActions"), [this]()
	{
		It(TEXT("registers a new enabled server absent from the live set"), [this]()
		{
			TArray<FMCPServerConfig> Desired = { MakeConfig(TEXT("A"), TEXT("http://a")) };
			TMap<FString, FMCPServerConfig> Live;
			FSubsystem::FRefreshActions Actions = FSubsystem::ComputeRefreshActions(Desired, Live);
			TestEqual(TEXT("nothing to unregister"), Actions.ToUnregister.Num(), 0);
			if (TestEqual(TEXT("one to register"), Actions.ToRegister.Num(), 1))
			{
				TestEqual(TEXT("registers A"), Actions.ToRegister[0].Name, TEXT("A"));
			}
		});

		It(TEXT("unregisters a live server dropped from settings"), [this]()
		{
			TArray<FMCPServerConfig> Desired;
			TMap<FString, FMCPServerConfig> Live = { { TEXT("A"), MakeConfig(TEXT("A"), TEXT("http://a")) } };
			FSubsystem::FRefreshActions Actions = FSubsystem::ComputeRefreshActions(Desired, Live);
			TestEqual(TEXT("nothing to register"), Actions.ToRegister.Num(), 0);
			if (TestEqual(TEXT("one to unregister"), Actions.ToUnregister.Num(), 1))
			{
				TestEqual(TEXT("unregisters A"), Actions.ToUnregister[0], TEXT("A"));
			}
		});

		It(TEXT("unregisters a live server disabled in settings, without re-registering"), [this]()
		{
			FMCPServerConfig Disabled = MakeConfig(TEXT("A"), TEXT("http://a"));
			Disabled.bEnabled = false;
			TArray<FMCPServerConfig> Desired = { Disabled };
			TMap<FString, FMCPServerConfig> Live = { { TEXT("A"), MakeConfig(TEXT("A"), TEXT("http://a")) } };
			FSubsystem::FRefreshActions Actions = FSubsystem::ComputeRefreshActions(Desired, Live);
			TestEqual(TEXT("one to unregister"), Actions.ToUnregister.Num(), 1);
			TestEqual(TEXT("nothing to register"), Actions.ToRegister.Num(), 0);
		});

		It(TEXT("reconnects a server whose URL changed"), [this]()
		{
			TArray<FMCPServerConfig> Desired = { MakeConfig(TEXT("A"), TEXT("http://new")) };
			TMap<FString, FMCPServerConfig> Live = { { TEXT("A"), MakeConfig(TEXT("A"), TEXT("http://old")) } };
			FSubsystem::FRefreshActions Actions = FSubsystem::ComputeRefreshActions(Desired, Live);
			if (TestEqual(TEXT("one to unregister"), Actions.ToUnregister.Num(), 1) && TestEqual(TEXT("one to register"), Actions.ToRegister.Num(), 1))
			{
				TestEqual(TEXT("unregisters A"), Actions.ToUnregister[0], TEXT("A"));
				TestEqual(TEXT("re-registers new URL"), Actions.ToRegister[0].ServerUrl, TEXT("http://new"));
			}
		});

		It(TEXT("reconnects a server whose OAuth callback port changed"), [this]()
		{
			FMCPServerConfig Old = MakeConfig(TEXT("A"), TEXT("http://a"));
			FMCPServerConfig New = Old;
			New.OAuthCallbackPort = 53682;
			TArray<FMCPServerConfig> Desired = { New };
			TMap<FString, FMCPServerConfig> Live = { { TEXT("A"), Old } };
			FSubsystem::FRefreshActions Actions = FSubsystem::ComputeRefreshActions(Desired, Live);
			TestEqual(TEXT("one to unregister"), Actions.ToUnregister.Num(), 1);
			TestEqual(TEXT("one to register"), Actions.ToRegister.Num(), 1);
		});

		It(TEXT("leaves an unchanged server alone"), [this]()
		{
			TArray<FMCPServerConfig> Desired = { MakeConfig(TEXT("A"), TEXT("http://a")) };
			TMap<FString, FMCPServerConfig> Live = { { TEXT("A"), MakeConfig(TEXT("A"), TEXT("http://a")) } };
			FSubsystem::FRefreshActions Actions = FSubsystem::ComputeRefreshActions(Desired, Live);
			TestEqual(TEXT("no unregister"), Actions.ToUnregister.Num(), 0);
			TestEqual(TEXT("no register"), Actions.ToRegister.Num(), 0);
		});

		It(TEXT("collapses duplicate desired names to a single registration"), [this]()
		{
			TArray<FMCPServerConfig> Desired = { MakeConfig(TEXT("A"), TEXT("http://a")), MakeConfig(TEXT("A"), TEXT("http://a2")) };
			TMap<FString, FMCPServerConfig> Live;
			FSubsystem::FRefreshActions Actions = FSubsystem::ComputeRefreshActions(Desired, Live);
			TestEqual(TEXT("one registration for the duplicate name"), Actions.ToRegister.Num(), 1);
		});
	});

	Describe(TEXT("ShouldScheduleRetryAfterFailure"), [this]()
	{
		It(TEXT("always retries a non-OAuth failure, regardless of attempt count"), [this]()
		{
			TestTrue(TEXT("0 attempts"), FSubsystem::ShouldScheduleRetryAfterFailure(false, 0));
			TestTrue(TEXT("far past the OAuth cap"), FSubsystem::ShouldScheduleRetryAfterFailure(false, 100));
		});

		It(TEXT("retries an OAuth failure while under the automatic-attempt cap"), [this]()
		{
			TestTrue(TEXT("under cap"), FSubsystem::ShouldScheduleRetryAfterFailure(true, 0));
		});

		It(TEXT("stops an OAuth failure once the automatic-attempt cap is reached"), [this]()
		{
			TestFalse(TEXT("at cap"), FSubsystem::ShouldScheduleRetryAfterFailure(true, FSubsystem::MaxAutomaticOAuthAttempts));
			TestFalse(TEXT("past cap"), FSubsystem::ShouldScheduleRetryAfterFailure(true, FSubsystem::MaxAutomaticOAuthAttempts + 1));
		});
	});

	Describe(TEXT("NextRetryDelay"), [this]()
	{
		It(TEXT("uses the configured interval for the first retry"), [this]()
		{
			TestEqual(TEXT("1 failure -> base"), FSubsystem::NextRetryDelay(30.0f, 1), 30.0f);
		});

		It(TEXT("doubles on each subsequent consecutive failure"), [this]()
		{
			TestEqual(TEXT("2 failures -> 2x"), FSubsystem::NextRetryDelay(30.0f, 2), 60.0f);
			TestEqual(TEXT("3 failures -> 4x"), FSubsystem::NextRetryDelay(30.0f, 3), 120.0f);
		});

		It(TEXT("clamps the growth to the backoff ceiling"), [this]()
		{
			TestEqual(TEXT("many failures -> cap"), FSubsystem::NextRetryDelay(30.0f, 20), FSubsystem::MaxRetryBackoffSeconds);
		});

		It(TEXT("raises a zero or tiny configured interval to the floor"), [this]()
		{
			TestEqual(TEXT("0 -> floor"), FSubsystem::NextRetryDelay(0.0f, 1), FSubsystem::MinRetryDelaySeconds);
		});

		It(TEXT("treats a zero failure count as the first retry"), [this]()
		{
			TestEqual(TEXT("0 failures -> base"), FSubsystem::NextRetryDelay(30.0f, 0), 30.0f);
		});
	});

	Describe(TEXT("ReapplyToolsetSchema"), [this]()
	{
		It(TEXT("schedules recovery when re-registration is rejected"), [this]()
		{
			using namespace UE::ToolsetRegistry;

			const FString Name = TEXT("MCPClientToolsetSchemaRecoveryTest");
			TSharedRef<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting().ToSharedRef();
			FMCPClientToolset::FConfig ToolsetConfig;
			ToolsetConfig.Name = Name;
			TSharedPtr<FMCPClientToolset> ActiveToolset = MakeShared<FMCPClientToolset>(FMCPClientToolset::FPrivateToken{}, ToolsetConfig);
			// A bare FMCPClientToolset has no schema until a tools/list result arrives, so the registry
			// registers it disabled and Find cannot return it; the fake always lists a tool.
			TSharedPtr<FFakeToolset> CollidingToolset = MakeShared<FFakeToolset>(Name);
			FSubsystem* Subsystem = NewObject<FSubsystem>();
			Subsystem->Toolsets.Add(ActiveToolset);
			FSubsystem::FConnectionState& State = Subsystem->Connections.Add(Name);
			State.Config = MakeConfig(Name, TEXT("http://schema-recovery.test"));
			TestTrue(TEXT("initial registration"), Registry->RegisterToolset(ActiveToolset));

			bool bInjectedCollision = false;
			FDelegateHandle DelegateHandle = Registry->OnToolsetRegistered().AddLambda([&Registry, &CollidingToolset, &bInjectedCollision]()
			{
				if (!bInjectedCollision)
				{
					bInjectedCollision = true;
					Registry->RegisterToolset(CollidingToolset);
				}
			});
			ON_SCOPE_EXIT
			{
				Registry->OnToolsetRegistered().Remove(DelegateHandle);
				if (FSubsystem::FConnectionState* CleanupState = Subsystem->Connections.Find(Name); CleanupState && CleanupState->RetryTicker.IsValid())
				{
					FTSTicker::GetCoreTicker().RemoveTicker(CleanupState->RetryTicker);
					CleanupState->RetryTicker.Reset();
				}
				if (TSharedPtr<FToolset> RegisteredToolset = Registry->Find(Name))
				{
					Registry->UnregisterToolset(RegisteredToolset);
				}
			};

			Subsystem->ReapplyToolsetSchemaWithRegistry(*Registry, Name);

			TestTrue(TEXT("collision injected"), bInjectedCollision);
			TestEqual(TEXT("failed toolset removed"), Subsystem->Toolsets.Num(), 0);
			TestEqual(TEXT("failure tracked"), State.ConsecutiveFailures, 1);
			TestTrue(TEXT("retry scheduled"), State.RetryTicker.IsValid());
			TestTrue(TEXT("collision remains registered"), Registry->Find(Name).Get() == CollidingToolset.Get());
		});
	});
}

#endif
