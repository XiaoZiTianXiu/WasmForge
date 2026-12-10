// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
 * Editor-automation tests for the Material Parameter Validator.
 *
 * Drives FMVVMViewBlueprintCompiler::ValidateMaterialParameterBindings indirectly by
 * calling FKismetEditorUtilities::CompileBlueprint on a fixture WBP, then captures the
 * compile log and asserts on error and warning counts.
 *
 * Fixture WBPs live under /Engine/Test/MVVMValidatorFixture/ (mount-point form; on disk:
 * Engine/Content/Test/MVVMValidatorFixture/). When a fixture is missing the test logs a
 * warning and returns true.
 *
 * GlobalMode is configured per-test by mutating
 * UMVVMDeveloperProjectSettings::MaterialParameterValidationMode on the CDO
 * via TGuardValue. The guard restores the prior value when the test exits.
 */

#include "Misc/AutomationTest.h"

#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "MVVMDeveloperProjectSettings.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "WidgetBlueprint.h"

#if WITH_AUTOMATION_WORKER

namespace UE::MVVM
{

namespace Private
{
	// Mutate the project setting's MaterialParameterValidationMode on the CDO
	// for the duration of a test. The guard restores the prior value on
	// destruction so subsequent tests run with the ambient mode.
	using FScopedValidationMode = TGuardValue<EMVVMMaterialParameterValidationMode>;

	UWidgetBlueprint* TryLoadFixture(const TCHAR* PackagePath)
	{
		return Cast<UWidgetBlueprint>(StaticLoadObject(UWidgetBlueprint::StaticClass(), nullptr, PackagePath));
	}

	// Compile a WBP and return its error/warning counts. Failing to load the
	// fixture returns a default-constructed FCompileResults (zero counts) so
	// tests can short-circuit gracefully.
	struct FCompileResults
	{
		int32 NumErrors   = 0;
		int32 NumWarnings = 0;
	};

	FCompileResults CompileAndCapture(UWidgetBlueprint* WBP)
	{
		FCompileResults Results;
		if (!WBP)
		{
			return Results;
		}
		FCompilerResultsLog Log;
		FKismetEditorUtilities::CompileBlueprint(WBP, EBlueprintCompileOptions::None, &Log);
		Results.NumErrors   = Log.NumErrors;
		Results.NumWarnings = Log.NumWarnings;
		return Results;
	}
}

// Valid binding compiles clean.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMVVMMaterialParameterValidatorValidBindingTest,
	"System.Plugins.MVVM.MaterialParameterPicker.Validator.ValidBinding",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMVVMMaterialParameterValidatorValidBindingTest::RunTest(const FString& /*Parameters*/)
{
	Private::FScopedValidationMode Mode(
		GetMutableDefault<UMVVMDeveloperProjectSettings>()->MaterialParameterValidationMode,
		EMVVMMaterialParameterValidationMode::Error);

	UWidgetBlueprint* WBP = Private::TryLoadFixture(TEXT("/Engine/Test/MVVMValidatorFixture/V1_Valid.V1_Valid"));
	if (!WBP)
	{
		AddWarning(TEXT("Fixture WBP /Engine/Test/MVVMValidatorFixture/V1_Valid not found; skipping V1."));
		return true;
	}

	const Private::FCompileResults R = Private::CompileAndCapture(WBP);
	TestEqual(TEXT("V1 valid binding produces zero compile errors"), R.NumErrors, 0);
	TestEqual(TEXT("V1 valid binding produces zero compile warnings"), R.NumWarnings, 0);
	return true;
}


// Typo'd ParameterName fails compile in Error mode.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMVVMMaterialParameterValidatorTypoTest,
	"System.Plugins.MVVM.MaterialParameterPicker.Validator.Typo",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMVVMMaterialParameterValidatorTypoTest::RunTest(const FString& /*Parameters*/)
{
	Private::FScopedValidationMode Mode(
		GetMutableDefault<UMVVMDeveloperProjectSettings>()->MaterialParameterValidationMode,
		EMVVMMaterialParameterValidationMode::Error);

	UWidgetBlueprint* WBP = Private::TryLoadFixture(TEXT("/Engine/Test/MVVMValidatorFixture/V2_TypoFName.V2_TypoFName"));
	if (!WBP)
	{
		AddWarning(TEXT("Fixture WBP /Engine/Test/MVVMValidatorFixture/V2_TypoFName not found; skipping V2."));
		return true;
	}

	const Private::FCompileResults R = Private::CompileAndCapture(WBP);
	TestTrue(TEXT("V2 typo produces at least one compile error"), R.NumErrors >= 1);
	return true;
}


// GlobalMode=Off short-circuit (typo fixture) -- when GlobalMode=Off the
// validator must emit zero diagnostics regardless of binding state. Reuses
// the V2 typo fixture.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMVVMMaterialParameterValidatorOffModeTest,
	"System.Plugins.MVVM.MaterialParameterPicker.Validator.OffMode",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMVVMMaterialParameterValidatorOffModeTest::RunTest(const FString& /*Parameters*/)
{
	Private::FScopedValidationMode Mode(
		GetMutableDefault<UMVVMDeveloperProjectSettings>()->MaterialParameterValidationMode,
		EMVVMMaterialParameterValidationMode::Off);

	UWidgetBlueprint* WBP = Private::TryLoadFixture(TEXT("/Engine/Test/MVVMValidatorFixture/V2_TypoFName.V2_TypoFName"));
	if (!WBP)
	{
		AddWarning(TEXT("Fixture WBP /Engine/Test/MVVMValidatorFixture/V2_TypoFName not found; skipping Off-mode test."));
		return true;
	}

	const Private::FCompileResults R = Private::CompileAndCapture(WBP);
	TestEqual(TEXT("GlobalMode=Off emits zero errors even on typo"), R.NumErrors, 0);
	TestEqual(TEXT("GlobalMode=Off emits zero warnings even on typo"), R.NumWarnings, 0);
	return true;
}


// In Warn mode an Error-class scenario must demote to a Warning, not a compile
// failure.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMVVMMaterialParameterValidatorWarnModeDemoteTest,
	"System.Plugins.MVVM.MaterialParameterPicker.Validator.WarnModeDemote",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMVVMMaterialParameterValidatorWarnModeDemoteTest::RunTest(const FString& /*Parameters*/)
{
	Private::FScopedValidationMode Mode(
		GetMutableDefault<UMVVMDeveloperProjectSettings>()->MaterialParameterValidationMode,
		EMVVMMaterialParameterValidationMode::Warn);

	UWidgetBlueprint* WBP = Private::TryLoadFixture(TEXT("/Engine/Test/MVVMValidatorFixture/V2_TypoFName.V2_TypoFName"));
	if (!WBP)
	{
		AddWarning(TEXT("Fixture WBP /Engine/Test/MVVMValidatorFixture/V2_TypoFName not found; skipping Warn-mode demote test."));
		return true;
	}

	const Private::FCompileResults R = Private::CompileAndCapture(WBP);
	TestEqual(TEXT("Warn mode demotes Error to Warning -- zero errors"), R.NumErrors, 0);
	TestTrue(TEXT("Warn mode produces at least one warning on typo"), R.NumWarnings >= 1);
	return true;
}


// Unset ParameterName (pin literal default empty, shows <select parameter> in the picker)
// against a cleanly-resolving material must fail compile in Error mode. The conversion
// would silently no-op at runtime because UMaterialInstanceDynamic::SetScalarParameterValue
// against NAME_None is a no-op.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMVVMMaterialParameterValidatorUnsetNameErrorTest,
	"System.Plugins.MVVM.MaterialParameterPicker.Validator.UnsetNameError",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMVVMMaterialParameterValidatorUnsetNameErrorTest::RunTest(const FString& /*Parameters*/)
{
	Private::FScopedValidationMode Mode(
		GetMutableDefault<UMVVMDeveloperProjectSettings>()->MaterialParameterValidationMode,
		EMVVMMaterialParameterValidationMode::Error);

	UWidgetBlueprint* WBP = Private::TryLoadFixture(TEXT("/Engine/Test/MVVMValidatorFixture/V_UnsetName.V_UnsetName"));
	if (!WBP)
	{
		AddWarning(TEXT("Fixture WBP /Engine/Test/MVVMValidatorFixture/V_UnsetName not found; skipping unset-name Error test."));
		return true;
	}

	const Private::FCompileResults R = Private::CompileAndCapture(WBP);
	TestTrue(TEXT("Unset ParameterName produces at least one compile error in Error mode"), R.NumErrors >= 1);
	return true;
}


// In Warn mode the unset-name Error must demote to a Warning, not a compile failure.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMVVMMaterialParameterValidatorUnsetNameWarnTest,
	"System.Plugins.MVVM.MaterialParameterPicker.Validator.UnsetNameWarn",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMVVMMaterialParameterValidatorUnsetNameWarnTest::RunTest(const FString& /*Parameters*/)
{
	Private::FScopedValidationMode Mode(
		GetMutableDefault<UMVVMDeveloperProjectSettings>()->MaterialParameterValidationMode,
		EMVVMMaterialParameterValidationMode::Warn);

	UWidgetBlueprint* WBP = Private::TryLoadFixture(TEXT("/Engine/Test/MVVMValidatorFixture/V_UnsetName.V_UnsetName"));
	if (!WBP)
	{
		AddWarning(TEXT("Fixture WBP /Engine/Test/MVVMValidatorFixture/V_UnsetName not found; skipping unset-name Warn test."));
		return true;
	}

	const Private::FCompileResults R = Private::CompileAndCapture(WBP);
	TestEqual(TEXT("Warn mode demotes unset-name Error to Warning -- zero errors"), R.NumErrors, 0);
	TestTrue(TEXT("Warn mode produces at least one warning on unset name"), R.NumWarnings >= 1);
	return true;
}


// GlobalMode=Off short-circuits the validator entirely, including for unset names.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FMVVMMaterialParameterValidatorUnsetNameOffTest,
	"System.Plugins.MVVM.MaterialParameterPicker.Validator.UnsetNameOff",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMVVMMaterialParameterValidatorUnsetNameOffTest::RunTest(const FString& /*Parameters*/)
{
	Private::FScopedValidationMode Mode(
		GetMutableDefault<UMVVMDeveloperProjectSettings>()->MaterialParameterValidationMode,
		EMVVMMaterialParameterValidationMode::Off);

	UWidgetBlueprint* WBP = Private::TryLoadFixture(TEXT("/Engine/Test/MVVMValidatorFixture/V_UnsetName.V_UnsetName"));
	if (!WBP)
	{
		AddWarning(TEXT("Fixture WBP /Engine/Test/MVVMValidatorFixture/V_UnsetName not found; skipping unset-name Off test."));
		return true;
	}

	const Private::FCompileResults R = Private::CompileAndCapture(WBP);
	TestEqual(TEXT("GlobalMode=Off emits zero errors on unset name"), R.NumErrors, 0);
	TestEqual(TEXT("GlobalMode=Off emits zero warnings on unset name"), R.NumWarnings, 0);
	return true;
}

} // namespace UE::MVVM

#endif // WITH_AUTOMATION_WORKER
