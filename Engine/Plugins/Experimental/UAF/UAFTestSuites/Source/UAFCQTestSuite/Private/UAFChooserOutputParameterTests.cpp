// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "AnimNextTest.h"
#include "Animation/AnimSequence.h"
#include "ChooserParameters.h"
#include "CQTest.h"
#include "Editor.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/ModuleTaskContext.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "Module/SystemReference.h"
#include "Module/UAFSystemAssetData.h"
#include "ObjectTools.h"
#include "OutputFloatColumn.h"
#include "RigVMModel/RigVMClient.h"
#include "StructUtils/InstancedStruct.h"
#include "UAFChooserOutputParameters.h"
#include "UncookedOnlyUtils.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/UAFVariableScope.h"

namespace UE::UAF::Tests
{

// Chooser output parameters write into a System's variables through checked bindings.
TEST_CLASS(FUAFChooserOutputParameterTests, "Animation.UAF.Chooser")
{
	UUAFSystem* System = nullptr;

	AFTER_EACH()
	{
		// Collecting garbage flushes the System pool's deferred releases, which otherwise keep the asset referenced.
		// A failed delete reselects the asset, and the stale selection breaks later tests that unload packages.
		FUtils::CleanupAfterTests();
		if (System)
		{
			ObjectTools::DeleteSingleObject(System);
			System = nullptr;
		}
		FUtils::CleanupAfterTests();
	}

	void CreateSystem(const TCHAR* InAssetName)
	{
		System = CastChecked<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(
			NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), InAssetName));
	}

	// Returns false if the variable could not be added in the requested scope.
	bool AddSystemVariable(const TCHAR* InName, const FAnimNextParamType& InType, const TCHAR* InDefault, EUAFVariableScope InScope)
	{
		IUAFRigVMVariableInterface* Variable = UAFTestsUtilities::AddVariable(System, InType, InName, InDefault);
		return Variable != nullptr && Variable->SetVariableScope(InScope);
	}

	void CompileSystem()
	{
		CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System))->RecompileVM();
	}

	template<typename ParameterType>
	static FInstancedStruct MakeOutputParameter(const UObject* InProvider, FName InVariable, TConstArrayView<FName> InFieldPath = {})
	{
		FInstancedStruct Parameter;
		Parameter.InitializeAs(ParameterType::StaticStruct());
		FBindableOutputBase& Output = Parameter.GetMutable<ParameterType>().Output;
		FBindableOutputBase::SetResolvedBinding(decltype(ParameterType::Output)::StaticStruct(), Output,
			FUAFOutputPropertyBinding::Make(FAnimNextVariableReference::FromName(InVariable, InProvider), InFieldPath));
		return Parameter;
	}

	// Editor validation rejects destinations the runtime would refuse.
	TEST_METHOD(OutputValidationMatchesRuntime)
	{
		TestCommandBuilder.Do(TEXT("Chooser outputs report unwritable destinations at compile time"), [this]()
		{
			CreateSystem(TEXT("Sys_ChooserOutputValidation"));
			ASSERT_THAT(IsTrue(AddSystemVariable(TEXT("V"), FAnimNextParamType::GetType<float>(), TEXT("1.0"), EUAFVariableScope::Output)));
			ASSERT_THAT(IsTrue(AddSystemVariable(TEXT("Input"), FAnimNextParamType::GetType<float>(), TEXT("3.0"), EUAFVariableScope::Input)));
			ASSERT_THAT(IsTrue(AddSystemVariable(TEXT("Mode"), FAnimNextParamType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, StaticEnum<EAnimNextModuleInitMethod>()), TEXT("None"), EUAFVariableScope::Output)));
			CompileSystem();

			FText Message;
			const FInstancedStruct Valid = MakeOutputParameter<FUAFFloatOutputParameter>(System, TEXT("V"));
			ASSERT_THAT(IsFalse(Valid.Get<FChooserParameterFloatBase>().HasCompileErrors(Message)));
			const FInstancedStruct ToInput = MakeOutputParameter<FUAFFloatOutputParameter>(System, TEXT("Input"));
			ASSERT_THAT(IsTrue(ToInput.Get<FChooserParameterFloatBase>().HasCompileErrors(Message)));
			ASSERT_THAT(IsFalse(Message.IsEmpty()));

			// An enum output without an enum class can never write, so it must not pass validation
			FInstancedStruct NoEnumClass;
			NoEnumClass.InitializeAs(FUAFEnumOutputParameter::StaticStruct());
			NoEnumClass.GetMutable<FUAFEnumOutputParameter>().Output.SetBinding(FUAFOutputPropertyBinding::Make(FAnimNextVariableReference::FromName(TEXT("Mode"), System)));
			Message = FText::GetEmpty();
			ASSERT_THAT(IsTrue(NoEnumClass.Get<FChooserParameterEnumBase>().HasCompileErrors(Message)));
			ASSERT_THAT(IsFalse(Message.IsEmpty()));
		});
	}

	TEST_METHOD(OutputParametersWriteCheckedDestinations)
	{
		TestCommandBuilder.Do(TEXT("Every Chooser output type and the legacy writer target checked storage"), [this]()
		{
			CreateSystem(TEXT("Sys_ChooserOutputs"));
			ASSERT_THAT(IsTrue(AddSystemVariable(TEXT("V"), FAnimNextParamType::GetType<float>(), TEXT("1.0"), EUAFVariableScope::Output)));
			ASSERT_THAT(IsTrue(AddSystemVariable(TEXT("Position"), FAnimNextParamType::GetType<FVector>(), TEXT("(X=2.0,Y=3.0,Z=4.0)"), EUAFVariableScope::Output)));
			ASSERT_THAT(IsTrue(AddSystemVariable(TEXT("Flag"), FAnimNextParamType::GetType<bool>(), TEXT("false"), EUAFVariableScope::Output)));
			ASSERT_THAT(IsTrue(AddSystemVariable(TEXT("Label"), FAnimNextParamType::GetType<FName>(), TEXT("None"), EUAFVariableScope::Output)));
			ASSERT_THAT(IsTrue(AddSystemVariable(TEXT("Mode"), FAnimNextParamType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, StaticEnum<EAnimNextModuleInitMethod>()), TEXT("None"), EUAFVariableScope::Output)));
			ASSERT_THAT(IsTrue(AddSystemVariable(TEXT("Sequence"), FAnimNextParamType::GetType<TObjectPtr<UAnimSequence>>(), TEXT(""), EUAFVariableScope::Output)));
			ASSERT_THAT(IsTrue(AddSystemVariable(TEXT("Input"), FAnimNextParamType::GetType<float>(), TEXT("3.0"), EUAFVariableScope::Input)));
			CompileSystem();

			UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UAnimSequence::StaticClass(), TEXT("ChooserOutputSequence")));
			FSystemReference SystemRef(FUAFSystemFactoryAsset_System(System), GEditor->GetEditorWorldContext().World(),
				EAnimNextModuleInitMethod::None, FUAFInputVariableContext::Create());
			UUAFSystem* Provider = System;
			TMap<FString, bool> Results;
			SystemRef.QueueTask([Provider, Sequence, &Results](const FModuleTaskContext& Context)
			{
				FUAFAssetInstance& Instance = Context.GetAssetInstance();
				FChooserEvaluationContext ChooserContext;
				ChooserContext.AddStructParam(Instance);
				auto Ref = [Provider](const TCHAR* InName)
				{
					return FAnimNextVariableReference::FromName(InName, Provider);
				};

				FOutputFloatColumn Column;
				Column.InputValue = MakeOutputParameter<FUAFFloatOutputParameter>(Provider, TEXT("V"));
				Column.RowValues = { 12.5 };
				Column.FallbackValue = 7.0;
				float Value = 0.0f;
				Column.SetOutputs(ChooserContext, 0);
				Results.Add(TEXT("Row"), Instance.GetVariable(Ref(TEXT("V")), Value) == EPropertyBagResult::Success && Value == 12.5f);
				Column.SetOutputs(ChooserContext, ChooserColumn_SpecialIndex_Fallback);
				Results.Add(TEXT("Fallback"), Instance.GetVariable(Ref(TEXT("V")), Value) == EPropertyBagResult::Success && Value == 7.0f);
				Column.InputValue = MakeOutputParameter<FUAFFloatOutputParameter>(Provider, TEXT("Position"), { FName(TEXT("X")) });
				Column.SetOutputs(ChooserContext, 0);
				FVector Position = FVector::ZeroVector;
				Results.Add(TEXT("Field"), Instance.GetVariable(Ref(TEXT("Position")), Position) == EPropertyBagResult::Success && Position == FVector(12.5, 3.0, 4.0));

				FInstancedStruct Flag = MakeOutputParameter<FUAFBoolOutputParameter>(Provider, TEXT("Flag"));
				bool bFlag = false;
				Results.Add(TEXT("Bool"), Flag.GetMutable<FChooserParameterBoolBase>().SetValue(ChooserContext, true)
					&& Instance.GetVariable(Ref(TEXT("Flag")), bFlag) == EPropertyBagResult::Success && bFlag);

				FInstancedStruct Label = MakeOutputParameter<FUAFNameOutputParameter>(Provider, TEXT("Label"));
				FName LabelValue;
				Results.Add(TEXT("Name"), Label.GetMutable<FChooserParameterNameBase>().SetValue(ChooserContext, FName(TEXT("Picked")))
					&& Instance.GetVariable(Ref(TEXT("Label")), LabelValue) == EPropertyBagResult::Success && LabelValue == FName(TEXT("Picked")));

				FInstancedStruct Mode = MakeOutputParameter<FUAFEnumOutputParameter>(Provider, TEXT("Mode"));
				EAnimNextModuleInitMethod ModeValue = EAnimNextModuleInitMethod::None;
				Results.Add(TEXT("Enum"), Mode.GetMutable<FChooserParameterEnumBase>().SetValue(ChooserContext, static_cast<uint8>(EAnimNextModuleInitMethod::InitializeAndPause))
					&& Instance.GetVariable(Ref(TEXT("Mode")), ModeValue) == EPropertyBagResult::Success && ModeValue == EAnimNextModuleInitMethod::InitializeAndPause);

				FInstancedStruct Object = MakeOutputParameter<FUAFObjectOutputParameter>(Provider, TEXT("Sequence"));
				FChooserParameterObjectBase& ObjectParameter = Object.GetMutable<FChooserParameterObjectBase>();
				TObjectPtr<UAnimSequence> SequenceValue = nullptr;
				Results.Add(TEXT("Object"), ObjectParameter.SetValue(ChooserContext, static_cast<UObject*>(Sequence))
					&& Instance.GetVariable(Ref(TEXT("Sequence")), SequenceValue) == EPropertyBagResult::Success && SequenceValue == Sequence);
				Results.Add(TEXT("WrongObjectRejected"), !ObjectParameter.SetValue(ChooserContext, static_cast<UObject*>(Provider))
					&& Instance.GetVariable(Ref(TEXT("Sequence")), SequenceValue) == EPropertyBagResult::Success && SequenceValue == Sequence);
				Results.Add(TEXT("UnloadedSoftPathWritesNull"), ObjectParameter.SetValue(ChooserContext, FSoftObjectPath(TEXT("/Game/UAFTests/DoesNotExist.DoesNotExist")))
					&& Instance.GetVariable(Ref(TEXT("Sequence")), SequenceValue) == EPropertyBagResult::Success && SequenceValue == nullptr);
				Results.Add(TEXT("LoadedSoftPath"), ObjectParameter.SetValue(ChooserContext, FSoftObjectPath(Sequence))
					&& Instance.GetVariable(Ref(TEXT("Sequence")), SequenceValue) == EPropertyBagResult::Success && SequenceValue == Sequence);

				FInstancedStruct Legacy;
				Legacy.InitializeAs(FFloatAnimProperty::StaticStruct());
				auto BindLegacy = [&Legacy](const FAnimNextVariableReference& InVariable)
				{
					FUAFPropertyBinding Binding;
					Binding.SourceVariable = InVariable;
					Legacy.GetMutable<FFloatAnimProperty>().Value.SetBinding(Binding);
				};
				BindLegacy(Ref(TEXT("V")));
				FChooserParameterFloatBase& LegacyParameter = Legacy.GetMutable<FChooserParameterFloatBase>();
				Results.Add(TEXT("Legacy"), LegacyParameter.SetValue(ChooserContext, 22.0)
					&& Instance.GetVariable(Ref(TEXT("V")), Value) == EPropertyBagResult::Success && Value == 22.0f);
				BindLegacy(Ref(TEXT("Input")));
				Results.Add(TEXT("LegacyInputRejected"), !LegacyParameter.SetValue(ChooserContext, 99.0));
			});
			SystemRef.RunEvent(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName, 0.1f);
			for (const TCHAR* Name : { TEXT("Row"), TEXT("Fallback"), TEXT("Field"), TEXT("Bool"), TEXT("Name"), TEXT("Enum"), TEXT("Object"),
				TEXT("WrongObjectRejected"), TEXT("UnloadedSoftPathWritesNull"), TEXT("LoadedSoftPath"), TEXT("Legacy"), TEXT("LegacyInputRejected") })
			{
				const bool* bPassed = Results.Find(Name);
				ASSERT_THAT(IsTrue(bPassed != nullptr && *bPassed, Name));
			}
			SystemRef.Reset();
		});
	}
};

} // namespace UE::UAF::Tests

#endif
