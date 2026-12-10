// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Logging/TokenizedMessage.h"

#define UE_API MODELVIEWVIEWMODELBLUEPRINT_API

class FName;
class UBlueprint;
class UEdGraphPin;
class UFunction;
class UMaterialInterface;
class UWidget;
class UWidgetBlueprint;
class UWidgetTree;
struct FMVVMBlueprintPropertyPath;
enum class EMVVMMaterialParameterValidationMode : uint8;

/**
 * Compile-time validator for the MVVM Brush/Font Conv_Set*Parameter conversion functions.
 *
 * Catches author errors before runtime:
 *   - Typo'd literal ParameterName argument.
 *   - Unset ParameterName (author has not yet picked one).
 *   - Unresolvable destination (brush has no material; cross-mode swap; non-material resource).
 *
 * Invoked from FMVVMViewBlueprintCompiler::ValidateMaterialParameterBindings during WBP
 * PreCompile. Diagnostics route to both the compiler MessageLog and the per-binding row UI
 * overlay (UMVVMBlueprintView::AddMessageToBinding).
 *
 * Configured by EMVVMMaterialParameterValidationMode on UMVVMDeveloperProjectSettings:
 * Off skips the validator; Warn emits warnings (default; Error scenarios demote to Warning);
 * Error emits errors per the scenario default.
 *
 * The eight EEdgeCaseScenario cases below carry the policy matrix; ComputeOutcome maps
 * (scenario, mode) to (severity, emit).
 */
namespace UE::MVVM::MaterialParameterValidator
{

/**
 * Design-time resolution outcomes for a Conv_Set*Parameter binding's destination argument.
 * Numbering is authoritative; renumbering requires updating
 * System.Plugins.MVVM.MaterialParameterPicker.* tests.
 *
 * Current resolver (ResolveMaterialForBinding) produces:
 *   TypoOnResolvedMaterial, NullResourceObject, ChainedEmptyPath, ViewModelSourced,
 *   and NonMaterialResource (defensive null-Function path only).
 *
 * Real non-material resources (UTexture etc.), asset-load failures, and cross-mode
 * swaps currently collapse into NullResourceObject because distinguishing them
 * requires re-walking the FProperty chain. The richer values (NonMaterialResource,
 * CrossModeSwap, AssetLoadFailed) are reserved for the picker UI's tooltip-text
 * classification and a future resolver hardening pass.
 */
enum class EEdgeCaseScenario : uint8
{
	/** Material resolved; literal ParameterName not on it. Default Error. */
	Scenario_TypoOnResolvedMaterial = 0,

	/** UPROPERTY exists but ResourceObject/FontMaterial is nullptr (runtime-driven brush). Default Warning. Also covers conservatively-collapsed cases (see enum header). */
	Scenario_NullResourceObject = 1,

	/** Non-empty destination path resolves to no widget. Default Warning. */
	Scenario_ChainedEmptyPath = 2,

	/** Destination comes from a ViewModel UPROPERTY; no UWidget to walk. Default silent skip. */
	Scenario_ViewModelSourced = 3,

	/** ResourceObject is a UTexture or other non-UMaterialInterface. Default Error. Resolver only sets this on the defensive null-Function path; real non-material resources currently collapse into NullResourceObject. */
	Scenario_NonMaterialResource = 4,

	/** Cross-mode brush swap (e.g. SetResourceObject(MID) at runtime). Default Error. Reserved -- not produced by the current resolver. */
	Scenario_CrossModeSwap = 5,

	/** FSoftObjectPath redirector chase + load fail. Default Warning. Reserved -- not produced by the current resolver. Must not crash on null handle. */
	Scenario_AssetLoadFailed = 6,

	/** _MID variant: the Material argument is the parameter source. Scenarios 1..6 apply against the Material argument when relevant. */
	Scenario_MidVariant = 7,
};

/** Classification produced by ComputeOutcome. Severity::Info + bEmit=false is the silent-skip sentinel. */
struct FValidationOutcome
{
	EMessageSeverity::Type Severity = EMessageSeverity::Info;
	EEdgeCaseScenario      Scenario = EEdgeCaseScenario::Scenario_TypoOnResolvedMaterial;
	bool                   bEmit    = false;
};

/**
 * Maps a binding's resolution outcome to one of the design-time scenarios.
 * Pure function: shared by picker (tooltip text) and validator (severity lookup).
 * Validator must never use FWidgetBlueprintEditor::GetPreview(); pass the design-time WidgetTree.
 */
UE_API EEdgeCaseScenario ClassifyResolution(
	const UFunction*                   Function,
	const FMVVMBlueprintPropertyPath&  DestPath,
	const UEdGraphPin*                 MaterialArgPin,
	const UWidgetTree*                 WidgetTree,
	const UClass*                      SelfContext,
	const UBlueprint*                  Blueprint);

/**
 * Maps (scenario, global mode) to the outcome the validator should emit.
 *
 *   Scenario default | GlobalMode=Warn | GlobalMode=Error
 *   -----------------+-----------------+------------------
 *   Error            | Warning         | Error
 *   Warning          | Warning         | Warning
 *   Silent skip      | Silent skip     | Silent skip
 *
 * Scenario_MidVariant is a structural marker -- always a silent skip regardless of GlobalMode.
 */
UE_API FValidationOutcome ComputeOutcome(EEdgeCaseScenario Scenario, EMVVMMaterialParameterValidationMode GlobalMode);

/**
 * Returns true if the function carries a non-empty MVVMBindToDestination meta value (metadata-only check).
 * Matches UE::MVVM::FConversionHelper::GetBindToDestinationStringFromConversionFunction (MVVMConversionHelper.h).
 */
UE_API bool IsInScopeConversionFunction(const UFunction* Function);

/** Returns true if the function declares a "Material" UFUNCTION argument of type UMaterialInterface* (the _MID variant shape). */
UE_API bool IsMidVariant(const UFunction* Function);

/**
 * Fills OutParameterNames with the material's named parameters of the flavor inferred from the function's value argument.
 * Empty output is a legitimate state (material has no parameters of that flavor), not a failure.
 */
UE_API void EnumerateParameters(
	const UMaterialInterface* Material,
	const UFunction*          Function,
	TArray<FName>&            OutParameterNames);

/**
 * Walks a destination-argument property path to a (UWidget*, FieldNames) pair for WidgetMaterialTrackUtilities::GetMaterialHandle.
 * OutFieldNames is unconditionally cleared on entry and left empty on failure (nullptr return).
 */
UE_API UWidget* ResolvePathToWidget(
	const FMVVMBlueprintPropertyPath& Path,
	const UWidgetTree*                WidgetTree,
	const UClass*                     SelfContext,
	const UBlueprint*                 Blueprint,
	TArray<FName>&                    OutFieldNames);

/**
 * Resolves an in-scope binding to a UMaterialInterface via two chains: non-MID walks the destination path
 * through the WidgetTree; _MID prefers the Material argument's literal default, then falls through to the
 * destination's resource object walk. OutScenario/OutMaterial carry the classification.
 */
UE_API void ResolveMaterialForBinding(
	const UFunction*                  Function,
	const FMVVMBlueprintPropertyPath& DestPath,
	const UEdGraphPin*                MaterialArgPin,
	const UWidgetTree*                WidgetTree,
	const UClass*                     SelfContext,
	const UBlueprint*                 Blueprint,
	const UMaterialInterface*&        OutMaterial,
	EEdgeCaseScenario&                OutScenario);

} // namespace UE::MVVM::MaterialParameterValidator

#undef UE_API
