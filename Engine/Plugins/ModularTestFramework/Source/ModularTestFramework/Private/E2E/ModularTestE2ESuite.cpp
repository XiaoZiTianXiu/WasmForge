// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/ModularTestE2ESuite.h"

#include "E2E/MTFBackendRequirement.h"
#include "E2E/MTFEnv.h"
#include "E2E/MTFRoles.h"
#include "GameFramework/GameModeBase.h"
#include "MTFTimeoutSettings.h"
#include "MTFTimeoutTypes.h"
#include "ModularTestLiveEvents.h"

DEFINE_LOG_CATEGORY_STATIC(LogMTFE2ESuite, Log, All);

namespace UE::MTF::E2E
{
	FMTFBackendRequirement ComputeBackendRequirement(const UModularTestSuite* Suite)
	{
		const UE2EModularTestSuite* E2ESuite = Cast<UE2EModularTestSuite>(Suite);
		if (E2ESuite == nullptr)
		{
			return FMTFBackendRequirement();
		}

		FMTFEnvBuilder Builder;
		E2ESuite->BuildEffectiveTopology(Builder);

		FMTFBackendRequirement Requirement;
		Requirement.RequiredBackend = Builder.GetRequiredBackend();
		Requirement.Applicability = Requirement.RequiredBackend.IsSet() ? EMTFBackendApplicability::Requires : EMTFBackendApplicability::Agnostic;

		return Requirement;
	}

	bool DoesTopologyRequireRendering(const FMTFEnvBuilder& Builder)
	{
		for (const FMTFRoleSpec& Role : Builder.GetRoles())
		{
			if (Role.UsesRendering())
			{
				return true;
			}
		}

		return false;
	}

	bool DoesSuiteRequireRendering(const UModularTestSuite* Suite)
	{
		const UE2EModularTestSuite* E2ESuite = Cast<UE2EModularTestSuite>(Suite);
		if (E2ESuite == nullptr)
		{
			return false;
		}

		FMTFEnvBuilder Builder;
		E2ESuite->BuildEffectiveTopology(Builder);

		return DoesTopologyRequireRendering(Builder);
	}
}

UMTFEnv* UE2EModularTestSuite::GetEnv(UModularTestSuite* Suite)
{
	const UE2EModularTestSuite* E2ESuite = Cast<UE2EModularTestSuite>(Suite);
	return E2ESuite != nullptr ? E2ESuite->Env.Get() : nullptr;
}

void UE2EModularTestSuite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient();
}

void UE2EModularTestSuite::BuildEffectiveTopology(FMTFEnvBuilder& Builder) const
{
	// This const_cast is safe only by the pure-builder contract DeclareTopology's declaration carries; a const virtual would put that guarantee in the signature instead.
	const_cast<UE2EModularTestSuite*>(this)->DeclareTopology(Builder);

	Builder.RequireClientsAtLeast(GetDeclaredClientCount());
	Builder.RequireServerMapWhereUnset(GetDeclaredMap());
	Builder.RequireServerGameModeWhereUnset(GetDeclaredGameMode());

	const EMTFBackend DeclaredBackend = GetDeclaredBackend();
	if (DeclaredBackend != EMTFBackend::Unknown && !Builder.GetRequiredBackend().IsSet())
	{
		Builder.RequireBackend(DeclaredBackend);
	}

	int32 ClientCount = 0;
	for (const FMTFRoleSpec& Role : Builder.GetRoles())
	{
		if (!Role.IsServer())
		{
			++ClientCount;
		}
	}

	for (int32 ClientIndex = 0; ClientIndex < ClientCount; ++ClientIndex)
	{
		if (RequiresClientRendering(ClientIndex))
		{
			Builder.RequireClientRendering(ClientIndex);
		}
	}
}

void UE2EModularTestSuite::SetupTestSuite_Implementation()
{
	Super::SetupTestSuite_Implementation();

	FMTFEnvBuilder Builder;
	BuildEffectiveTopology(Builder);

	const TOptional<EMTFBackend> Required = Builder.GetRequiredBackend();
	if (Required.IsSet())
	{
		const EMTFBackend Resolved = UMTFEnv::GetRequestedBackend();
		if (Resolved != Required.GetValue())
		{
			const FString Reason = FString::Printf(
				TEXT("Suite %ls requires backend %ls; runner resolved %ls. Pass -MTF.Backend=%ls on cmdline to run this suite."),
				*GetClass()->GetName(),
				LexToString(Required.GetValue()),
				LexToString(Resolved),
				LexToString(Required.GetValue()));
			UE_LOGF(LogMTFE2ESuite, Display, "%ls", *Reason);
			SetShouldSkipTests(true, Reason);
			bSetupComplete = true;
			return;
		}
	}

	const bool bRequiresRendering = UE::MTF::E2E::DoesTopologyRequireRendering(Builder);

	// Ahead of InitBackend: a rendering role cannot claim a prewarmed -NullRHI slot, so letting setup proceed cold-spawns the worker this skip exists to avoid.
	if (bRequiresRendering && !UE::MTF::E2E::HostAllowsWorkerRendering())
	{
		const FString Reason = FString::Printf(TEXT("Suite %ls declares a rendering role; this host has no renderer. Pass -MTF.E2E.WorkerRendering=1 on cmdline to run this suite."), *GetClass()->GetName());
		UE_LOGF(LogMTFE2ESuite, Display, "%ls", *Reason);
		SetShouldSkipTests(true, Reason);
		bSetupComplete = true;
		return;
	}

	const TSubclassOf<AGameModeBase> DeclaredGameMode = GetDeclaredGameMode();
	if (DeclaredGameMode != nullptr && DeclaredGameMode->HasAnyClassFlags(CLASS_Abstract))
	{
		UE_LOGF(LogMTFE2ESuite, Warning, "Suite %ls declared abstract game mode %ls; ignored, so the server falls through to the default layers.", *GetClass()->GetName(), *DeclaredGameMode->GetPathName());
	}

	if (bRequiresRendering && UMTFEnv::GetRequestedBackend() == EMTFBackend::InProcess)
	{
		UE_LOGF(LogMTFE2ESuite, Warning, "Suite %ls declares a rendering role, but the resolved backend is InProcess, which ignores it. Declare MultiProcess to get a rendering client.", *GetClass()->GetName());
	}

	Env = NewObject<UMTFEnv>(this);
	Env->SetDeclaredAdditionalClientPrewarm(GetAdditionalClientPrewarmCount());

	PostWorldsTickedHandle = Env->OnPostWorldsTicked.AddUObject(this, &UE2EModularTestSuite::OnPostWorldsTicked);

	SetupStartTimeSeconds = FPlatformTime::Seconds();

	// Async - readiness polled via IsSetupTestSuiteComplete below.
	Env->InitBackend(Builder);
}

void UE2EModularTestSuite::OnPostWorldsTicked()
{
}

FString UE2EModularTestSuite::BuildRoleStatusText() const
{
	if (Env == nullptr)
	{
		return FString();
	}

	UMTFServerRole* Server = Env->GetServer();
	FString RoleStatus = FString::Printf(TEXT("server-ready=%d"), Server != nullptr && Server->IsReady() ? 1 : 0);

	for (int32 ClientIndex = 0; ClientIndex < Env->GetClientCount(); ++ClientIndex)
	{
		UMTFClientRole* Client = Env->GetClient(ClientIndex);
		RoleStatus += FString::Printf(TEXT(" client%d-connected=%d"), ClientIndex, Client != nullptr && Client->IsConnected() ? 1 : 0);
	}

	return RoleStatus;
}

bool UE2EModularTestSuite::AreWorkerCompanionsPending() const
{
	// A suite that has already failed or been told to skip runs no tests, so there is nothing left to hold back.
	if (HasErrors() || ShouldSkipTests())
	{
		return false;
	}

	return Env != nullptr && Env->AreWorkerCompanionsPending();
}

FString UE2EModularTestSuite::GetLiveStatusText_Implementation() const
{
	if (Env == nullptr)
	{
		return FString();
	}

	if (!bSetupComplete && !bLoggedBackendInitComplete && SetupStartTimeSeconds > 0.0)
	{
		const double InitElapsedSeconds = FPlatformTime::Seconds() - SetupStartTimeSeconds;
		const FString BackendDetail = Env->GetLiveStatusText();

		return BackendDetail.IsEmpty()
			? FString::Printf(TEXT("backend-init %.0fs"), InitElapsedSeconds)
			: FString::Printf(TEXT("backend-init %.0fs (%ls)"), InitElapsedSeconds, *BackendDetail);
	}

	if (!bSetupComplete && ReadyWaitStartTimeSeconds > 0.0)
	{
		// The setup ceiling anchors at backend-init-complete, not at phase start; report the clock a stall will actually trip.
		const double WaitElapsedSeconds = FPlatformTime::Seconds() - ReadyWaitStartTimeSeconds;

		const FString BackendDetail = Env->GetLiveStatusText();
		const FString DetailSuffix = BackendDetail.IsEmpty() ? FString() : FString::Printf(TEXT(" (%ls)"), *BackendDetail);

		// Suppressed timeouts mean nothing enforces the ceiling, so printing one would advertise a deadline that cannot fire.
		if (UE::MTF::AreTimeoutsSuppressed())
		{
			return FString::Printf(TEXT("role-wait %.0fs (%ls)%ls"), WaitElapsedSeconds, *BuildRoleStatusText(), *DetailSuffix);
		}

		return FString::Printf(TEXT("role-wait %.0fs/%.0fs (%ls)%ls"), WaitElapsedSeconds, static_cast<double>(GetPhaseTimeout()) * UE::MTF::GetEffectiveTimeoutScale(), *BuildRoleStatusText(), *DetailSuffix);
	}

	// A Join-In-Progress claim waits after setup on a worker that is still a pool slot, so no role speaks for it yet.
	const FString RoleStatus = BuildRoleStatusText();
	const FString BackendDetail = Env->GetLiveStatusText();

	return BackendDetail.IsEmpty() ? RoleStatus : FString::Printf(TEXT("%ls (%ls)"), *RoleStatus, *BackendDetail);
}

bool UE2EModularTestSuite::IsSetupTestSuiteComplete_Implementation()
{
	if (bSetupComplete)
	{
		return true;
	}
	if (Env == nullptr)
	{
		return false;
	}

	if (!Env->IsInitBackendComplete())
	{
		return false;
	}

	// Backend cannot honor the suite's required content (e.g. a cooked worker lacking the map). Skip without error so the runner records a clean skip, not a failure.
	if (Env->IsBackendInitSkipped())
	{
		const FString Reason = FString::Printf(TEXT("MTF E2E suite skipped: %ls"), *Env->GetBackendInitSkipReason());
		UE_LOGF(LogMTFE2ESuite, Display, "%ls", *Reason);
		SetShouldSkipTests(true, Reason);
		bSetupComplete = true;
		return true;
	}

	// Terminal failure (timeout, cancelled PIE, factory returned null). Record + skip so the runner moves on instead of polling forever.
	if (Env->IsBackendInitFailed())
	{
		const FString BackendReason = Env->GetBackendInitFailureReason();
		const double ElapsedSeconds = FPlatformTime::Seconds() - SetupStartTimeSeconds;

		const FString Reason = BackendReason.IsEmpty()
			? FString::Printf(TEXT("MTF E2E backend init failed after %.2fs. See LogMTFE2EInProc for details."), ElapsedSeconds)
			: FString::Printf(TEXT("MTF E2E backend init failed after %.2fs: %ls"), ElapsedSeconds, *BackendReason);

		UE_LOGF(LogMTFE2ESuite, Error, "%ls", *Reason);
		AddError(Reason);
		SetShouldSkipTests(true, Reason, /*bFromFailure=*/true);
		bSetupComplete = true;
		return true;
	}

	if (!bLoggedBackendInitComplete)
	{
		bLoggedBackendInitComplete = true;
		ReadyWaitStartTimeSeconds = FPlatformTime::Seconds();
		UE_LOGF(LogMTFE2ESuite, Display, "%ls backend init complete after %.2fs - waiting for server ready + client connections", LexToString(Env->GetBackend()), FPlatformTime::Seconds() - SetupStartTimeSeconds);
		FModularTestLiveEvents::Get().EmitMilestone(TEXT("backend init complete"), FPlatformTime::Seconds() - SetupStartTimeSeconds);
	}

	// Fail the suite at the phase budget: the executor's watchdog only errors at the budget and force-continues at triple it, so a wedged setup would otherwise stall the run.
	// Anchored at backend-init-complete because cold worker boot is budgeted by the backend's own init ceiling, not this one.
	if (!UE::MTF::AreTimeoutsSuppressed())
	{
		const double SetupElapsedSeconds = FPlatformTime::Seconds() - ReadyWaitStartTimeSeconds;
		const double SetupCeilingSeconds = static_cast<double>(GetPhaseTimeout()) * UE::MTF::GetEffectiveTimeoutScale();

		if (SetupElapsedSeconds > SetupCeilingSeconds)
		{
			const FString BackendDetail = Env->GetLiveStatusText();
			const FString DetailSuffix = BackendDetail.IsEmpty() ? FString() : FString::Printf(TEXT(" (%ls)"), *BackendDetail);
			const FString Reason = FString::Printf(TEXT("MTF E2E suite setup exceeded %.0fs ceiling waiting for server ready + client connections (%ls)%ls"), SetupCeilingSeconds, *BuildRoleStatusText(), *DetailSuffix);

			UE_LOGF(LogMTFE2ESuite, Error, "%ls", *Reason);
			AddError(Reason);
			SetShouldSkipTests(true, Reason, /*bFromFailure=*/true);
			bSetupComplete = true;
			return true;
		}
	}

	// Outer engine tick drives the handshake between our polls - don't pump it here.
	// Gate test start on server listening + every client having its PlayerController.
	UMTFServerRole* Server = Env->GetServer();
	if (Server == nullptr || !Server->IsReady())
	{
		return false;
	}

	const bool bFrameworkConnects = ShouldFrameworkConnectClient();

	if (bFrameworkConnects)
	{
		for (int32 ClientIndex = 0; ClientIndex < Env->GetClientCount(); ++ClientIndex)
		{
			UMTFClientRole* Client = Env->GetClient(ClientIndex);
			if (Client == nullptr || !Client->IsConnected())
			{
				return false;
			}
		}
	}

	UE_LOGF(LogMTFE2ESuite, Display, "Backend ready (server%ls) after %.2fs total", bFrameworkConnects ? TEXT(" + clients") : TEXT("; suite drives client connect"), FPlatformTime::Seconds() - SetupStartTimeSeconds);
	FModularTestLiveEvents::Get().EmitMilestone(TEXT("roles ready"), FPlatformTime::Seconds() - SetupStartTimeSeconds);

	bSetupComplete = true;
	return true;
}

void UE2EModularTestSuite::TeardownTestSuite_Implementation()
{
	if (Env != nullptr)
	{
		Env->OnPostWorldsTicked.Remove(PostWorldsTickedHandle);
		PostWorldsTickedHandle.Reset();

		Env->ShutdownBackend();
		Env = nullptr;
	}
	// Reset setup state so a suite UObject reused for a second run re-initialises the backend
	// instead of short-circuiting on bSetupComplete.
	bSetupComplete = false;
	bLoggedBackendInitComplete = false;
	SetupStartTimeSeconds = 0.0;
	ReadyWaitStartTimeSeconds = 0.0;
	bTeardownComplete = true;
	Super::TeardownTestSuite_Implementation();
}

bool UE2EModularTestSuite::IsTeardownTestSuiteComplete_Implementation()
{
	if (!bTeardownComplete)
	{
		return false;
	}

	return Env == nullptr || Env->IsShutdownBackendComplete();
}

UWorld* UE2EModularTestSuite::GetTestWorld_Implementation() const
{
	// Pick the server world as the representative (log-capture + editor integration
	// need one UWorld). Multi-process backends return null here - Super handles fallback.
	if (bSetupComplete && Env != nullptr)
	{
		if (UMTFServerRole* Server = Env->GetServer())
		{
			return Server->GetHandlerWorld();
		}
	}
	return Super::GetTestWorld_Implementation();
}

void UE2EModularTestSuite::OnBeforeTest(UModularTest* Test)
{
	Super::OnBeforeTest(Test);

	if (!bSetupComplete || Env == nullptr)
	{
		return;
	}

	if (UMTFServerRole* Server = Env->GetServer())
	{
		Server->ClearHandlers();
	}

	for (int32 ClientIndex = 0; ClientIndex < Env->GetClientCount(); ++ClientIndex)
	{
		if (UMTFClientRole* Client = Env->GetClient(ClientIndex))
		{
			Client->ClearHandlers();
		}
	}

	Env->ClearEditorHandlers();
}

EMTFTestContext UE2EModularTestSuite::GetSupportedContexts_Implementation() const
{
	// PIE backend orchestrates from editor; spawns Game workers internally.
	// Framework filter intersects this with current process contexts.
	return EMTFTestContext::Editor;
}

bool UE2EModularTestSuite::ShouldFailOnIgnoreListedErrors_Implementation() const
{
	// E2E suites boot real game content whose ambient Error spew is not the test's failure; ensures/checks still fail.
	return false;
}

float UE2EModularTestSuite::GetPhaseTimeout_Implementation() const
{
	// Unscaled: callers apply UE::MTF::GetEffectiveTimeoutScale() themselves, the same as every other GetPhaseTimeout_Implementation() override.
	// Suite phase (setup / teardown) has to cover backend init in the worst case; pull from the same setting that bounds init so they stay in sync.
	const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
	const double BaseSeconds = Settings != nullptr ? Settings->OverallCeilingSeconds : 450.0;
	const double Multiplier = Env != nullptr ? Env->GetBackendCostMultiplier() : 1.0;

	return static_cast<float>(BaseSeconds * Multiplier);
}

bool UE2EModularTestSuite::ShouldFrameworkConnectClient_Implementation() const
{
	return true;
}

int32 UE2EModularTestSuite::GetAdditionalClientPrewarmCount_Implementation() const
{
	return 0;
}

bool UE2EModularTestSuite::AllowSharedEnvBoundary_Implementation() const
{
	return true;
}

int32 UE2EModularTestSuite::GetDeclaredClientCount_Implementation() const
{
	return 0;
}

bool UE2EModularTestSuite::RequiresClientRendering_Implementation(int32 ClientIndex) const
{
	return false;
}

FString UE2EModularTestSuite::GetDeclaredMap_Implementation() const
{
	return FString();
}

TSubclassOf<AGameModeBase> UE2EModularTestSuite::GetDeclaredGameMode_Implementation() const
{
	return nullptr;
}

EMTFBackend UE2EModularTestSuite::GetDeclaredBackend_Implementation() const
{
	return EMTFBackend::Unknown;
}
