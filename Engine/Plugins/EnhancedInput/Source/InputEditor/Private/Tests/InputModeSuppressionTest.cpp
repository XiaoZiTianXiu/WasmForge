// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InputTestFramework.h"

#include "EnhancedInputComponent.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"

// Tests covering the legacy-input suppression and viewport-routing-override extension
// points added on FInputModeDataBase / APlayerController. See Enhanced_Input_UI_Unification_Plan.md.

constexpr auto SuppressionTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

// Build a UControllablePlayer wrapping a custom PC subclass. Mirrors AControllablePlayer in
// InputTestFramework.cpp but lets the test pick the controller class.
template<typename TPCClass>
static UControllablePlayer& AControllablePlayerWithPCClass(UWorld* World)
{
	EKeys::Initialize();

	UControllablePlayer* PlayerData = NewObject<UControllablePlayer>(World);

	PlayerData->Player = NewObject<TPCClass>(World->GetCurrentLevel());
	PlayerData->Player->InputComponent = NewObject<UEnhancedInputComponent>(PlayerData->Player);
	PlayerData->Player->PlayerInput = NewObject<UEnhancedPlayerInput>(PlayerData->Player);
	PlayerData->PlayerInput = Cast<UEnhancedPlayerInput>(PlayerData->Player->PlayerInput);
	PlayerData->InputComponent = Cast<UEnhancedInputComponent>(PlayerData->Player->InputComponent);
	PlayerData->Player->InitInputSystem();
	PlayerData->UserSettings = NewObject<UMockInputUserSettings>(GetTransientPackage(), UMockInputUserSettings::StaticClass());
	PlayerData->Subsystem = NewObject<UMockedEnhancedInputSubsystem>(PlayerData->Player);
	PlayerData->Subsystem->Init(*PlayerData);

	return *PlayerData;
}

// ******************************
// Input mode flag defaults
// ******************************

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInputModeUIOnlySuppressesLegacyTest, "Input.InputMode.UIOnlySuppressesLegacy", SuppressionTestFlags)

bool FInputModeUIOnlySuppressesLegacyTest::RunTest(const FString& Parameters)
{
	FInputModeUIOnly Mode;
	THEN(Mode.ShouldSuppressLegacyInputDelegates());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInputModeGameOnlyDoesNotSuppressLegacyTest, "Input.InputMode.GameOnlyDoesNotSuppressLegacy", SuppressionTestFlags)

bool FInputModeGameOnlyDoesNotSuppressLegacyTest::RunTest(const FString& Parameters)
{
	FInputModeGameOnly Mode;
	THEN(!Mode.ShouldSuppressLegacyInputDelegates());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInputModeGameAndUIDoesNotSuppressLegacyTest, "Input.InputMode.GameAndUIDoesNotSuppressLegacy", SuppressionTestFlags)

bool FInputModeGameAndUIDoesNotSuppressLegacyTest::RunTest(const FString& Parameters)
{
	FInputModeGameAndUI Mode;
	THEN(!Mode.ShouldSuppressLegacyInputDelegates());
	return true;
}

// ******************************
// PlayerController defaults
// ******************************

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerControllerDefaultsViewportRoutingOptOutTest, "Input.PlayerController.DefaultViewportRoutingOptOut", SuppressionTestFlags)

bool FPlayerControllerDefaultsViewportRoutingOptOutTest::RunTest(const FString& Parameters)
{
	UWorld* World =
	GIVEN(AnEmptyWorld());

	UControllablePlayer& Data =
	AND(AControllablePlayer(World));
	TestTrue(TEXT("Controllable Player is valid"), Data.IsValid());

	APlayerController* PC = Data.Player;

	// Default vanilla PC opts out of UI-only routing.
	THEN(!PC->ShouldViewportContinueRoutingInputInUIOnlyMode());

	// Default vanilla PC has the suppression bit cleared until SetInputMode caches a UI-only mode.
	THEN(!PC->ShouldSuppressLegacyInputDelegates());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerControllerSubclassCanOptInToViewportRoutingTest, "Input.PlayerController.SubclassCanOptInToViewportRouting", SuppressionTestFlags)

bool FPlayerControllerSubclassCanOptInToViewportRoutingTest::RunTest(const FString& Parameters)
{
	UWorld* World =
	GIVEN(AnEmptyWorld());

	ATestSuppressingPlayerController* PC = NewObject<ATestSuppressingPlayerController>(World->GetCurrentLevel());

	THEN(PC->ShouldViewportContinueRoutingInputInUIOnlyMode());

	PC->bOptInToUIOnlyRouting = false;
	THEN(!PC->ShouldViewportContinueRoutingInputInUIOnlyMode());

	return true;
}

// ******************************
// Integration: EI dispatch under suppression
// ******************************

/**
 * When ShouldSuppressLegacyInputDelegates() returns true, UPlayerInput::EvaluateInputDelegates
 * early-outs before the legacy iteration. UEnhancedPlayerInput::EvaluateInputDelegates calls
 * Super first, then runs its own post-Super logic — verify EI dispatch is unaffected.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnhancedInputFiresUnderLegacySuppressionTest, "Input.PlayerController.EnhancedInputFiresUnderLegacySuppression", SuppressionTestFlags)

bool FEnhancedInputFiresUnderLegacySuppressionTest::RunTest(const FString& Parameters)
{
	UWorld* World =
	GIVEN(AnEmptyWorld());

	UControllablePlayer& Data =
	AND(AControllablePlayerWithPCClass<ATestSuppressingPlayerController>(World));
	TestTrue(TEXT("Controllable Player is valid"), Data.IsValid());

	ATestSuppressingPlayerController* SuppressingPC = Cast<ATestSuppressingPlayerController>(Data.Player);
	TestNotNull(TEXT("PC is the suppressing test subclass"), SuppressingPC);
	if (!SuppressingPC)
	{
		return false;
	}

	// Subclass forces suppression on regardless of input mode.
	TestTrue(TEXT("Suppressing PC reports legacy suppression"), SuppressingPC->ShouldSuppressLegacyInputDelegates());

	// Standard EI binding setup.
	AND(AnInputContextIsAppliedToAPlayer(Data, TestContext, 0));
	AND(AnInputAction(Data, TestAction, EInputActionValueType::Boolean));
	AND(AnActionIsMappedToAKey(Data, TestContext, TestAction, TestKey));

	// Press the key, tick — EI Triggered should fire even though Super::EvaluateInputDelegates early-outs.
	WHEN(AKeyIsActuated(Data, TestKey));
	AND(InputIsTicked(Data));
	THEN(FInputTestHelper::TestTriggered(Data, TestAction));

	// Release, tick — EI Completed should fire as well.
	WHEN(AKeyIsReleased(Data, TestKey));
	AND(InputIsTicked(Data));
	THEN(FInputTestHelper::TestCompleted(Data, TestAction));

	// Flip suppression off and confirm EI is still unaffected (sanity: the gate didn't break anything either way).
	SuppressingPC->bForceSuppressLegacy = false;
	WHEN(AKeyIsActuated(Data, TestKey));
	AND(InputIsTicked(Data));
	THEN(FInputTestHelper::TestTriggered(Data, TestAction));

	return true;
}
