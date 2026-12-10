// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Signing/SigningSetupWorkflow.h"

#include "CoreGlobals.h"
#include "HAL/IConsoleManager.h"
#include "LogAssetProvenance.h"
#include "Misc/AssertionMacros.h"
#include "Misc/Build.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Provenance/Interface/IProvenanceStandardSigningSetup.h"

namespace UE::AssetProvenance::SigningSetupWorkflowDetail
{
static TAutoConsoleVariable<bool> CVarEnabled(
	TEXT("AssetProvenance.SigningAutoSetup.Enabled"),
	true,
	TEXT("Sets up default signing the first time something signs, when nothing is configured.")
	);

static TAutoConsoleVariable<bool> CVarRetryEverySign(
	TEXT("AssetProvenance.SigningAutoSetup.RetryEverySign"),
	false,
	TEXT("Attempts setup on every sign that is not set up. When false, setup is attempted at most once per standard per session.")
	);

static TAutoConsoleVariable<bool> CVarAllowUnattended(
	TEXT("AssetProvenance.SigningAutoSetup.AllowUnattended"),
	false,
	TEXT("Also sets up default signing in commandlets and -unattended runs, where nobody sees the notification that credentials were generated. ")
	TEXT("For whoever starts such a session on a user's behalf, e.g. -dpcvars=AssetProvenance.SigningAutoSetup.AllowUnattended=1.")
	);

#if WITH_AUTOMATION_WORKER
static TAutoConsoleVariable<bool> CVarSimulateFailure(
	TEXT("AssetProvenance.SigningAutoSetup.SimulateFailure"),
	false,
	TEXT("Reports setup as failed without running it, even when signing is already set up. For tests.")
	);
#endif

static const TCHAR* ToString(ESetUpDefaultSigningResult InResult)
{
	static_assert(static_cast<int32>(ESetUpDefaultSigningResult::Count) == 3, "ESetUpDefaultSigningResult gained a value; handle it below.");
	switch (InResult)
	{
	case ESetUpDefaultSigningResult::Success:
		return TEXT("Success");
	case ESetUpDefaultSigningResult::AlreadySetUp:
		return TEXT("AlreadySetUp");
	case ESetUpDefaultSigningResult::Failed:
		return TEXT("Failed");
	default:
		checkNoEntry();
		return TEXT("");
	}
}

static bool IsUnattendedSession()
{
	return IsRunningCommandlet() || FParse::Param(FCommandLine::Get(), TEXT("Unattended"));
}

static bool ShouldAttemptSetUp(bool bInIsDisabledUnattended, int32 InSuspendCount, bool bInAlreadyAttempted)
{
	const bool bIsThrottled = bInAlreadyAttempted && !CVarRetryEverySign.GetValueOnGameThread();
	return !bInIsDisabledUnattended && InSuspendCount == 0 && CVarEnabled.GetValueOnGameThread() && !bIsThrottled;
}

static ESetUpDefaultSigningResult RunSetUp(IProvenanceStandardSigningSetup& InSetup)
{
#if WITH_AUTOMATION_WORKER
	if (CVarSimulateFailure.GetValueOnGameThread())
	{
		return ESetUpDefaultSigningResult::Failed;
	}
#endif
	return InSetup.SetUpDefaultSigningIfNeeded();
}
}

namespace UE::AssetProvenance
{
FSigningSetupWorkflow::FSigningSetupWorkflow()
	: bIsUnattendedSession(SigningSetupWorkflowDetail::IsUnattendedSession())
{
}

bool FSigningSetupWorkflow::IsAutoSetUpDisabledUnattended() const
{
	// Not while an automation test runs: tests run unattended too, and suspend setup themselves where they must not set it up.
	return bIsUnattendedSession && !GIsAutomationTesting && !SigningSetupWorkflowDetail::CVarAllowUnattended.GetValueOnAnyThread();
}

bool FSigningSetupWorkflow::PrepareSigning(FName InStandardIdentifier)
{
	EnsureSigningSetUp(InStandardIdentifier);

	const TSharedRef<IProvenanceStandardSigningSetup>* const Setup = StandardSetups.Find(InStandardIdentifier);
	return !Setup || (*Setup)->CanSign();
}

void FSigningSetupWorkflow::EnsureSigningSetUp(FName InStandardIdentifier)
{
	using namespace SigningSetupWorkflowDetail;

	if (!ensureMsgf(IsInGameThread(), TEXT("Default signing is only set up on the game thread. Signing continues with the current settings.")))
	{
		return;
	}

	const TSharedRef<IProvenanceStandardSigningSetup>* const Setup = StandardSetups.Find(InStandardIdentifier);
	const bool bAlreadyAttempted = AttemptedStandards.Contains(InStandardIdentifier);
	const bool bIsDisabledUnattended = IsAutoSetUpDisabledUnattended();
	if (!Setup || !ShouldAttemptSetUp(bIsDisabledUnattended, SuspendCount, bAlreadyAttempted))
	{
		// Only when the session being unattended is what stopped setup, since AllowUnattended is what the warning offers.
		if (Setup && bIsDisabledUnattended && ShouldAttemptSetUp(/*bInIsDisabledUnattended*/ false, SuspendCount, bAlreadyAttempted))
		{
			WarnOnceIfUnattendedCannotSign(InStandardIdentifier, **Setup);
		}
		return;
	}

	const ESetUpDefaultSigningResult Result = RunSetUp(**Setup);

	// Not remembered as an attempt, so that signing is still set up if the user clears the settings later in the session.
	if (Result == ESetUpDefaultSigningResult::AlreadySetUp)
	{
		return;
	}

	AttemptedStandards.Add(InStandardIdentifier);
	UE_LOGF(LogAssetProvenance, Display, "Setting up default signing for '%ls' finished with %ls.",
		*InStandardIdentifier.ToString(), ToString(Result)
		);
	OnDefaultSigningSetUpDelegate.Broadcast(FDefaultSigningSetUpEvent{ .StandardIdentifier = InStandardIdentifier, .Result = Result });
}

void FSigningSetupWorkflow::WarnOnceIfUnattendedCannotSign(FName InStandardIdentifier, const IProvenanceStandardSigningSetup& InSetup)
{
	// Checked once per standard whatever the answer: CanSign creates a signer, too costly to repeat on every sign.
	if (UnattendedCheckedStandards.Contains(InStandardIdentifier))
	{
		return;
	}

	UnattendedCheckedStandards.Add(InStandardIdentifier);
	if (InSetup.CanSign())
	{
		return;
	}

	UE_LOGF(LogAssetProvenance, Warning,
		"Nothing signs for '%ls' in this session: its signing settings do not work, and default signing is not set up in commandlets and "
		"-unattended runs. Set up signing in an attended session of this project, or allow setup here with "
		"-dpcvars=AssetProvenance.SigningAutoSetup.AllowUnattended=1.",
		*InStandardIdentifier.ToString()
		);
}

void FSigningSetupWorkflow::RegisterStandardSetup(FName InStandardIdentifier, const TSharedRef<IProvenanceStandardSigningSetup>& InSetup)
{
	check(IsInGameThread());
	const bool bAlreadyRegistered = StandardSetups.Contains(InStandardIdentifier);
	if (ensureMsgf(!bAlreadyRegistered, TEXT("A signing setup is already registered for '%s'."), *InStandardIdentifier.ToString()))
	{
		StandardSetups.Add(InStandardIdentifier, InSetup);
	}
}

void FSigningSetupWorkflow::UnregisterStandardSetup(FName InStandardIdentifier)
{
	check(IsInGameThread());
	StandardSetups.Remove(InStandardIdentifier);
}

void FSigningSetupWorkflow::SuspendAutoSetUp()
{
	check(IsInGameThread());
	++SuspendCount;
}

void FSigningSetupWorkflow::ResumeAutoSetUp()
{
	check(IsInGameThread());
	if (ensureMsgf(SuspendCount > 0, TEXT("ResumeAutoSetUp was called without a matching SuspendAutoSetUp.")))
	{
		--SuspendCount;
	}
}
}
