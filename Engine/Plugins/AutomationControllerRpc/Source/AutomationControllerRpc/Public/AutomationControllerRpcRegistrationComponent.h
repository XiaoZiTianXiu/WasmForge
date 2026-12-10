// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/AutomationTest.h"
#include "ExternalRpcRegistrationComponent.h"

#include "AutomationControllerRpcRegistrationComponent.generated.h"

#define UE_API AUTOMATIONCONTROLLERRPC_API

#if WITH_AUTOMATION_TESTS
class FAutomationControllerRpcBridge;
#endif // WITH_AUTOMATION_TESTS

/** States for the underlying automation controller process */
UENUM()
enum class EAutomationControllerState : uint8
{
	Uninitialized,		// Automation process has not been setup
	Idle,				// Automation process is not running
	FindingWorkers,		// Find workers to run the tests
	RequestTests,		// Find the tests that can be run on the workers
	DoingRequestedWork,	// Do whatever was requested
	Complete			// The process is finished
};

UCLASS(MinimalAPI)
class UAutomationControllerRpcRegistrationComponent : public UExternalRpcRegistrationComponent
{
	GENERATED_BODY()

public:
	/** Gets the singleton instance of this component. */
	static UE_API UAutomationControllerRpcRegistrationComponent* GetInstance();

	/** Registers the necessary routes to the AutomationController. */
	UE_API void RegisterAlwaysOnHttpCallbacks() override;

	/** Deregisters all previously registered routes. */
	UE_API void DeregisterHttpCallbacks() override;

	UE_API void BeginDestroy() override;

private:

#if WITH_AUTOMATION_TESTS && WITH_RPC_REGISTRY
	/** Registers the route to initialize the AutomationController. */
	UE_API bool HttpAutomationControllerInitializeCommand(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);

	/** Registers the route to get the various states of the AutomationController. */
	UE_API bool HttpAutomationControllerGetStateCommand(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);

	/** Registers the route to fetch all registered tests from the AutomationController. */
	UE_API bool HttpAutomationControllerGetAvailableTestsCommand(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);

	/** Registers the route to trigger test execution from the AutomationController. */
	UE_API bool HttpAutomationControllerRunTestsCommand(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);

	/** Registers the route to generate a report from the previous test execution from the AutomationController. */
	UE_API bool HttpAutomationControllerGenerateReportsCommand(const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);
#endif // WITH_AUTOMATION_TESTS && WITH_RPC_REGISTRY

	/** Instance of this RPC component. */
	static UE_API UAutomationControllerRpcRegistrationComponent* ObjectInstance;

#if WITH_AUTOMATION_TESTS
	/** Instance of the AutomationController. */
	TUniquePtr<FAutomationControllerRpcBridge> AutomationControllerRpcBridge = nullptr;
#endif // WITH_AUTOMATION_TESTS
};

#undef UE_API
