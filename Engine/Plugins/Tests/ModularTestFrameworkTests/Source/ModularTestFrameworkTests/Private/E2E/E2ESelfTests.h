// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularSpec.h"
#include "ModularTest.h"

#include "E2E/ModularTestE2ESuite.h"

#include "E2ESelfTests.generated.h"

// TickUntil with always-false predicate returns false, honors both time bounds, no infinite loop.
UCLASS()
class UMTFSelfTest_TickUntilTimeout : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Regression: TEST_REQUIRE_TICK_UNTIL's own failure message must name itself a timeout, not read as
// a content-free "Expected '...' to be true." indistinguishable from a real assertion. Declared as a
// spec because the macro resolves Env(), which only UModularSpec provides.
UCLASS()
class UMTFSelfTest_TickUntilRequireNamesTimeout : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void Define() override;
};

// Regression: a Setup phase that never completes must report which phase timed out, not a bare
// "Phase timed out" with no name despite the phase name being available where the error fires.
UCLASS()
class UMTFSelfTest_PhaseTimeoutNamesPhase : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual float GetPhaseTimeout_Implementation() const override;
	virtual void Setup_Implementation(UModularTestSuite* Suite) override;
	virtual bool IsSetupComplete_Implementation() override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Regression: TickUntil timeout without bExpectTimeout/AddExpectedError must produce a captured
// test error. XFAILs (bHadErrors=true) when the wiring works; XPASSes (Warning) when it regresses.
UCLASS()
class UMTFSelfTest_TimeoutCountsAsTestFailure : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Outer TickUntil with a tight cap must clamp a nested inner TickUntil's much larger cap to the outer's remaining time.
UCLASS()
class UMTFSelfTest_NestedTickUntilDeadline : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Outer per-test deadline shorter than the per-call cap: failure must report TestTotal as the budget that ran out.
UCLASS()
class UMTFSelfTest_DeadlineVsCap : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Mutating UMTFTimeoutSettings::Scale must propagate end-to-end so per-call MaxSeconds is multiplied by Settings->Scale.
UCLASS()
class UMTFSelfTest_ScalePropagation : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Op dispatch must populate FMTFTimeoutFailure with Stage=OpDispatch and a non-empty WaitLabel/InFlightContext on expiry.
UCLASS()
class UMTFSelfTest_OpDispatchTimeout : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// N FActorHandle elements serialized back-to-back through the wire archive must each preserve
// NetID. Catches desync at the per-element tagged-props terminator vs manual NetID append seam.
UCLASS()
class UMTFSelfTest_HandleArrayRoundtrip : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Two back-to-back suites prove the backend drains any prior session before starting a new one.
// Backend-agnostic by design: same contract across FMTFInProcessBackend and FMTFMultiProcessBackend.

UCLASS()
class UMTFDoubleRunSuite_A : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	// MultiProcess pays worker handshake plus a cross-map hop off the shared warm session's project map; kept tight so a recycle wedge still fails here instead of burning the init ceiling.
	virtual float GetPhaseTimeout_Implementation() const override { return 420.0f; }
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;

	// The drain contract this pair pins only exists on a full boundary.
	virtual bool AllowSharedEnvBoundary_Implementation() const override { return false; }
};

UCLASS()
class UMTFDoubleRunSuite_B : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual float GetPhaseTimeout_Implementation() const override { return 420.0f; }
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
	virtual bool AllowSharedEnvBoundary_Implementation() const override { return false; }
};

UCLASS()
class UMTFSelfTest_DoubleRun_A : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFSelfTest_DoubleRun_B : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Two identical-env suites prove the shared-env boundary elides; A records the count, B asserts it advanced. A must run before B.

UCLASS()
class UMTFSharedEnvBoundarySuite_A : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual float GetPhaseTimeout_Implementation() const override { return 420.0f; }
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

UCLASS()
class UMTFSharedEnvBoundarySuite_B : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual float GetPhaseTimeout_Implementation() const override { return 420.0f; }
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

UCLASS()
class UMTFSelfTest_SharedEnvBoundary_A : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

UCLASS()
class UMTFSelfTest_SharedEnvBoundary_B : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual FString GetTags_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};

// Regression: the executor must read Suite->GetPhaseTimeout() AFTER SetupTestSuite has run so
// the suite's setup-driven state (backend cost multiplier on E2E suites, here a flag) is live.
// Suite reports 0.05s before SetupTestSuite and 1.0s after; IsSetupTestSuiteComplete holds for
// 0.15s past SetupTestSuite. If the executor regresses to reading GetPhaseTimeout at flow-
// definition time, the 0.05s pre-setup budget fires AddError and the paired test fails.
UCLASS()
class UMTFSelfTest_PhaseTimeoutCaptureOrderSuite : public UModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void SetupTestSuite_Implementation() override;
	virtual bool IsSetupTestSuiteComplete_Implementation() override;
	virtual float GetPhaseTimeout_Implementation() const override;

private:
	bool bSetupRan = false;
	double DelayStartSeconds = 0.0;
};

UCLASS()
class UMTFSelfTest_PhaseTimeoutCaptureOrder : public UModularTest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
};
