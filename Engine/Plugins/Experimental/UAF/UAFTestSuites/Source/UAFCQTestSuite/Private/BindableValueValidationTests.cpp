// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"
#include "CQTest.h"

#include "AnimNextFunctionReference.h"
#include "AnimNextRigVMAsset.h"
#include "BindableValue/UAFOutputPropertyBinding.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "BindingPropertyUtils.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Param/ParamType.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextVariableReference.h"

namespace UE::UAF::Tests::BindableValue::Validation
{

using EValidation = UE::UAF::UncookedOnly::EBindingValidationResult;
using FValidation = UE::UAF::UncookedOnly::BindingPropertyUtils::Validation;

/** Creates an empty UUAFSystem asset for hosting test variables / functions. */
UUAFSystem* CreateEmptySystemAsset()
{
	return CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
}

/** Creates an asset hosting a single parameterless, public function returning the given type. */
UUAFSystem* CreateAssetWithParameterlessFunction(const FString& InFunctionName, const FString& InReturnCPPType, const FString& InDefaultValue)
{
	UUAFSystem* Asset = CreateEmptySystemAsset();

	URigVMLibraryNode* FuncNode = UAFTestsUtilities::AddFunctionNode(Asset, InFunctionName);
	UAFTestsUtilities::AddPin(Asset, FuncNode, ERigVMPinDirection::Output,
		TEXT("ReturnValue"), InReturnCPPType, NAME_None, InDefaultValue);

	UUAFTestBlueprintLibrary::MarkFunctionAsPublic(Asset, FName(InFunctionName));
	UUAFRigVMAssetLibrary::RecompileVM(Asset);

	return Asset;
}

/** Creates a function-source binding referencing InFunctionName by wrapper event name. */
FUAFPropertyBinding MakeFunctionBinding(FName InFunctionName, const UUAFRigVMAsset* InAsset)
{
	FUAFPropertyBinding Binding;
	Binding.SourceType = EUAFBindingSourceType::Function;
	Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromEventName(UE::UAF::UncookedOnly::FUtils::MakeFunctionWrapperEventFName(InFunctionName), InAsset));
	return Binding;
}

/** Creates a function-source binding referencing InFunctionName by GUID (rename-robust). */
FUAFPropertyBinding MakeFunctionBindingWithGuid(FName InFunctionName, const UUAFRigVMAsset* InAsset)
{
	FUAFPropertyBinding Binding;
	Binding.SourceType = EUAFBindingSourceType::Function;

	FRigVMGraphFunctionHeader TempHeader;
	TempHeader.Name = InFunctionName;
	TempHeader.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), UUAFTestBlueprintLibrary::GetFunctionGuid(InAsset, InFunctionName));
	Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(TempHeader, InAsset));

	return Binding;
}

// ---------------------------------------------------------------------------
// Binding validation — failure-path coverage for BindingPropertyUtils::Validation.
// Each source kind (variable / sub-property / function) is driven to every
// EBindingValidationResult it can return, with positive controls for contrast.
// ---------------------------------------------------------------------------

TEST_CLASS(FBindableValueValidationTests, "Animation.UAF.Functional")
{
	// --- Variable source -----------------------------------------------------

	TEST_METHOD(ValidateVariable_UnsetReference_ReportsVariableNotFound)
	{
		TestCommandBuilder
			.Do(TEXT("An unset variable reference fails validation as VariableNotFound"), [&]()
			{
				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Variable;
				// SourceVariable left default — IsValid() == false.

				const EValidation Result = FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), nullptr);

				ASSERT_THAT(IsTrue(Result == EValidation::VariableNotFound));
			});
	}

	TEST_METHOD(ValidateVariable_IncompatibleType_ReportsVariableIncompatible)
	{
		TestCommandBuilder
			.Do(TEXT("A variable whose type cannot coerce to the target reports VariableIncompatible"), [&]()
			{
				UUAFSystem* Asset = CreateEmptySystemAsset();
				UAFTestsUtilities::AddVariable(Asset, FAnimNextParamType::GetType<FVector>(), TEXT("VectorVar"));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Variable;
				Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("VectorVar"), Asset);

				// An FVector source cannot coerce to a float target.
				const EValidation Result = FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), Asset);

				ASSERT_THAT(IsTrue(Result == EValidation::VariableIncompatible));
			});
	}

	TEST_METHOD(ValidateVariable_CompatibleType_ReportsValid)
	{
		TestCommandBuilder
			.Do(TEXT("A variable matching the target type validates as Valid"), [&]()
			{
				UUAFSystem* Asset = CreateEmptySystemAsset();
				UAFTestsUtilities::AddVariable(Asset, FAnimNextParamType::GetType<float>(), TEXT("FloatVar"));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Variable;
				Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("FloatVar"), Asset);

				const EValidation Result = FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), Asset);

				ASSERT_THAT(IsTrue(Result == EValidation::Valid));
			});
	}

	// --- Sub-property source -------------------------------------------------

	TEST_METHOD(ValidateSubProperty_MissingMember_ReportsSubPropertyNotFound)
	{
		TestCommandBuilder
			.Do(TEXT("A sub-property path that no longer resolves reports SubPropertyNotFound"), [&]()
			{
				UUAFSystem* Asset = CreateEmptySystemAsset();
				UAFTestsUtilities::AddVariable(Asset, FAnimNextParamType::GetType<FVector>(), TEXT("VectorVar"));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::SubProperty;
				Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("VectorVar"), Asset);
				Binding.SubPropertyPath.FromString(TEXT("DoesNotExist"));

				const EValidation Result = FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), Asset);

				ASSERT_THAT(IsTrue(Result == EValidation::SubPropertyNotFound));
			});
	}

	TEST_METHOD(ValidateSubProperty_VariableRetypedToScalar_ReportsSubPropertyNotFound)
	{
		TestCommandBuilder
			.Do(TEXT("A sub-property binding whose variable was retyped from struct to scalar reports SubPropertyNotFound"), [&]()
			{
				// Mirrors a binding that was authored against a struct variable (e.g. FVector ".X")
				// whose variable was later retyped to a scalar — the path can no longer resolve.
				UUAFSystem* Asset = CreateEmptySystemAsset();
				UAFTestsUtilities::AddVariable(Asset, FAnimNextParamType::GetType<float>(), TEXT("FloatVar"));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::SubProperty;
				Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("FloatVar"), Asset);
				Binding.SubPropertyPath.FromString(TEXT("X"));

				const EValidation Result = FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), Asset);

				ASSERT_THAT(IsTrue(Result == EValidation::SubPropertyNotFound));
			});
	}

	// --- Function source -----------------------------------------------------

	TEST_METHOD(ValidateFunction_UnknownFunction_ReportsFunctionNotFound)
	{
		TestCommandBuilder
			.Do(TEXT("A function reference that resolves to no header reports FunctionNotFound"), [&]()
			{
				UUAFSystem* Asset = CreateEmptySystemAsset();

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Function;
				Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromEventName(UE::UAF::UncookedOnly::FUtils::MakeFunctionWrapperEventFName(TEXT("NonExistentFunction")), Asset));

				const EValidation Result = FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), Asset);

				ASSERT_THAT(IsTrue(Result == EValidation::FunctionNotFound));
			});
	}

	TEST_METHOD(ValidateFunction_IncompatibleReturnType_ReportsFunctionIncompatible)
	{
		TestCommandBuilder
			.Do(TEXT("A function whose return type cannot coerce to the target reports FunctionIncompatible"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));

				// float return cannot coerce to an FVector target.
				const EValidation Result = FValidation::ValidatePropertyBinding(MakeFunctionBinding(TEXT("GetFloat"), Asset), FAnimNextParamType::GetType<FVector>(), Asset);

				ASSERT_THAT(IsTrue(Result == EValidation::FunctionIncompatible));
			});
	}

	TEST_METHOD(ValidateFunction_PrivateCrossAsset_ReportsNotCallable)
	{
		TestCommandBuilder
			.Do(TEXT("A private function referenced from a different asset reports FunctionNotCallableCrossAsset"), [&]()
			{
				UUAFSystem* OwningAsset = CreateEmptySystemAsset();
				URigVMLibraryNode* FuncNode = UAFTestsUtilities::AddFunctionNode(OwningAsset, TEXT("GetPrivateFloat"));
				UAFTestsUtilities::AddPin(OwningAsset, FuncNode, ERigVMPinDirection::Output,
					TEXT("ReturnValue"), TEXT("float"), NAME_None, TEXT("13.5"));
				UUAFTestBlueprintLibrary::MarkFunctionAsPrivate(OwningAsset, TEXT("GetPrivateFloat"));
				UUAFRigVMAssetLibrary::RecompileVM(OwningAsset);

				// A separate asset stands in for the consumer referencing the private function.
				UUAFSystem* UsingAsset = CreateEmptySystemAsset();

				const EValidation Result = FValidation::ValidatePropertyBinding(MakeFunctionBindingWithGuid(TEXT("GetPrivateFloat"), OwningAsset), FAnimNextParamType::GetType<float>(), UsingAsset);

				ASSERT_THAT(IsTrue(Result == EValidation::FunctionNotCallableCrossAsset));
			});
	}
	// --- Source-type out-param -----------------------------------------------
	// OutSourceType must hand back the same type GetBindingValueType resolves, for every source kind - this is what lets
	// the display path resolve the source value type once (via validation) instead of twice.

	TEST_METHOD(ValidatePropertyBinding_VariableSource_OutSourceTypeMatchesBindingValueType)
	{
		TestCommandBuilder
			.Do(TEXT("A variable source hands back its value type via OutSourceType, matching GetBindingValueType"), [&]()
			{
				UUAFSystem* Asset = CreateEmptySystemAsset();
				UAFTestsUtilities::AddVariable(Asset, FAnimNextParamType::GetType<float>(), TEXT("FloatVar"));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Variable;
				Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("FloatVar"), Asset);

				FAnimNextParamType SourceType;
				const EValidation Result = FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), Asset, nullptr, &SourceType);

				ASSERT_THAT(IsTrue(Result == EValidation::Valid));
				ASSERT_THAT(IsTrue(SourceType == FAnimNextParamType::GetType<float>()));
				ASSERT_THAT(IsTrue(SourceType == FValidation::GetBindingValueType(Binding)));
			});
	}

	TEST_METHOD(ValidatePropertyBinding_SubPropertySource_OutSourceTypeMatchesBindingValueType)
	{
		TestCommandBuilder
			.Do(TEXT("A sub-property source hands back its leaf type via OutSourceType, matching GetBindingValueType"), [&]()
			{
				UUAFSystem* Asset = CreateEmptySystemAsset();
				UAFTestsUtilities::AddVariable(Asset, FAnimNextParamType::GetType<FVector>(), TEXT("VectorVar"));

				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::SubProperty;
				Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("VectorVar"), Asset);
				Binding.SubPropertyPath.FromString(TEXT("X"));

				FAnimNextParamType SourceType;
				const EValidation Result = FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), Asset, nullptr, &SourceType);

				ASSERT_THAT(IsTrue(Result == EValidation::Valid));
				ASSERT_THAT(IsTrue(SourceType.IsValid()));
				ASSERT_THAT(IsTrue(SourceType == FValidation::GetBindingValueType(Binding)));
			});
	}

	TEST_METHOD(ValidatePropertyBinding_FunctionSource_OutSourceTypeMatchesBindingValueType)
	{
		TestCommandBuilder
			.Do(TEXT("A function source hands back its return type via OutSourceType, matching GetBindingValueType"), [&]()
			{
				UUAFSystem* Asset = CreateAssetWithParameterlessFunction(TEXT("GetFloat"), TEXT("float"), TEXT("42.0"));
				const FUAFPropertyBinding Binding = MakeFunctionBinding(TEXT("GetFloat"), Asset);

				FAnimNextParamType SourceType;
				const EValidation Result = FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), Asset, nullptr, &SourceType);

				ASSERT_THAT(IsTrue(Result == EValidation::Valid));
				ASSERT_THAT(IsTrue(SourceType == FAnimNextParamType::GetType<float>()));
				ASSERT_THAT(IsTrue(SourceType == FValidation::GetBindingValueType(Binding)));
			});
	}

	// --- Output destinations ---------------------------------------------------
	// The editor resolver must decline every destination shape the runtime declines, or an
	// invalid binding compiles clean and never writes.

	TEST_METHOD(ValidateOutputPropertyBinding_TargetShape_MatchesRuntimeResolver)
	{
		TestCommandBuilder
			.Do(TEXT("Editor and runtime agree on which target type and path combinations resolve"), [&]()
			{
				UUAFSystem* Asset = CreateEmptySystemAsset();
				UAFTestsUtilities::AddVariable(Asset, FAnimNextParamType::GetType<FVector>(), TEXT("VectorVar"));
				UUAFRigVMAssetLibrary::RecompileVM(Asset);

				FUAFOutputPropertyBinding Binding;
				Binding.TargetType = EUAFBindingTargetType::Variable;
				Binding.TargetVariable = FAnimNextVariableReference::FromName(TEXT("VectorVar"), Asset);
				Binding.SubPropertyPath.FromString(TEXT("X"));

				const FProperty* RootProperty = Binding.TargetVariable.ResolveProperty();
				ASSERT_THAT(IsNotNull(RootProperty));

				// Whole-variable target with a leftover path
				ASSERT_THAT(IsNull(Binding.ResolveTargetProperty(RootProperty)));
				ASSERT_THAT(IsFalse(FValidation::GetBindingValueType(Binding).IsValid()));
				ASSERT_THAT(IsTrue(FValidation::ValidateOutputPropertyBinding(Binding, FAnimNextParamType::GetType<double>(), Asset) == EValidation::SubPropertyNotFound));

				// Sub-property target with the same path
				Binding.TargetType = EUAFBindingTargetType::SubProperty;
				const FProperty* Leaf = Binding.ResolveTargetProperty(RootProperty);
				ASSERT_THAT(IsNotNull(Leaf));
				ASSERT_THAT(IsTrue(FValidation::GetBindingValueType(Binding) == FAnimNextParamType::FromProperty(Leaf)));
				ASSERT_THAT(IsTrue(FValidation::ValidateOutputPropertyBinding(Binding, FAnimNextParamType::GetType<double>(), Asset) == EValidation::Valid));

				// Sub-property target without a path
				Binding.SubPropertyPath.Reset();
				ASSERT_THAT(IsNull(Binding.ResolveTargetProperty(RootProperty)));
				ASSERT_THAT(IsFalse(FValidation::GetBindingValueType(Binding).IsValid()));
				ASSERT_THAT(IsTrue(FValidation::ValidateOutputPropertyBinding(Binding, FAnimNextParamType::GetType<double>(), Asset) == EValidation::SubPropertyNotFound));

				// Whole-variable target without a path
				Binding.TargetType = EUAFBindingTargetType::Variable;
				ASSERT_THAT(IsTrue(Binding.ResolveTargetProperty(RootProperty) == RootProperty));
				ASSERT_THAT(IsTrue(FValidation::GetBindingValueType(Binding) == FAnimNextParamType::GetType<FVector>()));
				ASSERT_THAT(IsTrue(FValidation::ValidateOutputPropertyBinding(Binding, FAnimNextParamType::GetType<FVector>(), Asset) == EValidation::Valid));
			});
	}
};

} // namespace UE::UAF::Tests::BindableValue::Validation

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
