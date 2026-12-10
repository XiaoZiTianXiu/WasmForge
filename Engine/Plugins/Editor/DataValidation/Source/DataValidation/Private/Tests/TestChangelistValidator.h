// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorValidatorBase.h"
#include "HAL/Platform.h"
#include "Internationalization/Text.h"

#include "TestChangelistValidator.generated.h"

#if WITH_DEV_AUTOMATION_TESTS

/** How UTestChangelistValidator treats changelists. */
enum class ETestChangelistValidatorMode : uint8
{
	/** Validates nothing. The default, so the validator has no effect outside a test that sets a mode. */
	Inactive,
	/** Reports every changelist as valid. */
	Pass,
	/** Reports every changelist as invalid, with UTestChangelistValidator::FailureText as the error. */
	Fail,
};

#endif  // WITH_DEV_AUTOMATION_TESTS

/**
 * A validator that tests use to control the verdict of changelist validation. The editor registers
 * every native validator class on startup, so this one is always registered but does nothing until
 * a test sets Mode. Use FScopedTestChangelistValidatorMode rather than setting Mode directly.
 *
 * The class itself can't be guarded, since UHT reflects it regardless, so only its members are.
 */
UCLASS()
class UTestChangelistValidator : public UEditorValidatorBase
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
public:
	static ETestChangelistValidatorMode Mode;

	/** The error added to a changelist when Mode is Fail. */
	static FText FailureText();

protected:
	virtual bool CanValidateAsset_Implementation(const FAssetData& InAssetData, UObject* InObject, FDataValidationContext& InContext) const override;
	virtual EDataValidationResult ValidateLoadedAsset_Implementation(const FAssetData& InAssetData, UObject* InAsset, FDataValidationContext& Context) override;
#endif  // WITH_DEV_AUTOMATION_TESTS
};

#if WITH_DEV_AUTOMATION_TESTS

/** Sets UTestChangelistValidator::Mode for its lifetime, then restores the previous mode. */
class FScopedTestChangelistValidatorMode
{
public:
	explicit FScopedTestChangelistValidatorMode(ETestChangelistValidatorMode InMode)
		: PreviousMode(UTestChangelistValidator::Mode)
	{
		UTestChangelistValidator::Mode = InMode;
	}

	~FScopedTestChangelistValidatorMode()
	{
		UTestChangelistValidator::Mode = PreviousMode;
	}

	FScopedTestChangelistValidatorMode(const FScopedTestChangelistValidatorMode&) = delete;
	FScopedTestChangelistValidatorMode& operator=(const FScopedTestChangelistValidatorMode&) = delete;

private:
	ETestChangelistValidatorMode PreviousMode;
};

#endif  // WITH_DEV_AUTOMATION_TESTS
