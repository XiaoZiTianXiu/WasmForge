// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AssetRegistry/AssetData.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphSchema.h"
#include "AnimNode/UAFAnimTreeGraphUtils.h"
#include "BindableValue/UAFBindableTypes.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "ControlRigRuntimeAsset.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeExit.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyDefines.h"
#include "RigVMCore/RigVM.h"
#include "RigVMCore/RigVMPropertyBag.h"
#include "RigVMTypeUtils.h"
#include "Rigs/FKControlRig.h"
#include "StructUtils/PropertyBag.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescUpgrade.h"
#include "UAF/AnimNodeCore/UAFAnimNodeReferenceCollector.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescValidationSink.h"
#include "UAF/AnimNodes/UAFControlRigModifierNode.h"
#include "UAF/AnimNodes/UAFControlRigNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAFAnimNodeDescFactory.h"
#include "UAFAnimTreeTestUtils.h"
#include "UAFControlRigKind.h"
#include "UAFAssetInstance.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectHash.h"
#include "Units/Execution/RigUnit_InverseExecution.h"
#include "Variables/AnimNextVariableReference.h"

// A unity build merges this suite's test files into one translation unit, where an anonymous namespace
// does not keep names apart. This file's own namespace keeps its helpers apart from those of the sibling files.
namespace UE::UAF::AnimNode::Tests::ControlRigNode
{
	namespace
	{
		const FName SpeedName(TEXT("Speed"));
		const FName OffsetName(TEXT("Offset"));
		const FName ModeName(TEXT("Mode"));
		const FName TintName(TEXT("Tint"));
		const FName TargetName(TEXT("Target"));
		const FName HiddenName(TEXT("Hidden"));
		const FName AddedName(TEXT("Added"));
		const FName WeightsName(TEXT("Weights"));
		const FName PointsName(TEXT("Points"));
		const FName TargetsName(TEXT("Targets"));
		const FName ModesName(TEXT("Modes"));
		const FName ClassesName(TEXT("Classes"));

		// Returns a reflected member that C++ access rules hide from this test
		template<typename TValue>
		TValue& GetReflectedMember(const UStruct& Struct, void* Container, const FName MemberName)
		{
			const FProperty* Property = Struct.FindPropertyByName(MemberName);
			checkf(Property != nullptr, TEXT("%s has no reflected member %s"), *Struct.GetName(), *MemberName.ToString());
			return *Property->ContainerPtrToValuePtr<TValue>(Container);
		}

		FInstancedPropertyBag& GetInputBindings(FUAFControlRigDesc& Desc)
		{
			return GetReflectedMember<FInstancedPropertyBag>(*FUAFControlRigDesc::StaticStruct(), &Desc, TEXT("InputBindings"));
		}

		FInstancedPropertyBag& GetInputDefaults(FUAFControlRigDesc& Desc)
		{
			return GetReflectedMember<FInstancedPropertyBag>(*FUAFControlRigDesc::StaticStruct(), &Desc, TEXT("InputDefaults"));
		}

		TArray<FName>& GetExposedVariableNames(FUAFControlRigDesc& Desc)
		{
			return GetReflectedMember<TArray<FName>>(*FUAFControlRigDesc::StaticStruct(), &Desc, TEXT("ExposedPropertyVariableNames"));
		}

		// Returns the bindable struct a refresh chose for a variable, or null when it made no binding
		const UObject* GetBindingType(const FInstancedPropertyBag& Bindings, const FName Name)
		{
			const FPropertyBagPropertyDesc* PropertyDesc = Bindings.FindPropertyDescByName(Name);
			return PropertyDesc != nullptr ? PropertyDesc->ValueTypeObject.Get() : nullptr;
		}

		template<typename TBinding>
		TBinding* FindBinding(const FInstancedPropertyBag& Bindings, const FName Name)
		{
			TValueOrError<TBinding*, EPropertyBagResult> Result = Bindings.GetValueStruct<TBinding>(Name);
			return Result.HasValue() ? Result.GetValue() : nullptr;
		}

		// Describes a rig variable. Without CPF_DisableEditOnInstance, a variable reads back as public and writable
		FRigVMPropertyDescription MakeVariable(const FName Name, const FString& CPPType, UObject* CPPTypeObject = nullptr, const bool bIsPublic = true)
		{
			EPropertyFlags PropertyFlags = CPF_Edit | CPF_BlueprintVisible;
			if (!bIsPublic)
			{
				PropertyFlags |= CPF_DisableEditOnInstance;
			}

			return FRigVMPropertyDescription(Name, CPPType, CPPTypeObject, FString(), PropertyFlags, TMap<FName, FString>());
		}

		// Describes a public rig variable that is an array of the given element type
		FRigVMPropertyDescription MakeArrayVariable(const FName Name, const FString& ElementCPPType, UObject* ElementCPPTypeObject = nullptr)
		{
			return MakeVariable(Name, RigVMTypeUtils::ArrayTypeFromBaseType(ElementCPPType), ElementCPPTypeObject);
		}

		/**
		 * Creates a Control Rig asset that has the given variables and no graph.
		 *
		 * The variable API of URigVMRuntimeAsset is protected, so this fills the Variables bag through
		 * reflection. GetExternalVariables reads only that bag.
		 */
		TStrongObjectPtr<UControlRigRuntimeAsset> MakeRigAsset(const TArray<FRigVMPropertyDescription>& Variables)
		{
			UControlRigRuntimeAsset* Asset = NewObject<UControlRigRuntimeAsset>(GetTransientPackage(), NAME_None, RF_Transient);

			// The asset factory gets the VM from Initialize, which also creates an editor asset that these
			// tests do not need. Instancing a rig needs the VM, and copies the hierarchy into the instance
			GetReflectedMember<TObjectPtr<URigVM>>(*URigVMRuntimeAsset::StaticClass(), Asset, TEXT("VM")) = NewObject<URigVM>(Asset);
			Asset->SetHierarchy(NewObject<URigHierarchy>(Asset));

			GetReflectedMember<FRigVMPropertyBag>(*URigVMRuntimeAsset::StaticClass(), Asset, TEXT("Variables")).AddProperties(Variables);

			return TStrongObjectPtr<UControlRigRuntimeAsset>(Asset);
		}

		FControlRigAssetStrongReference MakeReference(const TStrongObjectPtr<UControlRigRuntimeAsset>& Asset)
		{
			return FControlRigAssetStrongReference(TObjectPtr<UControlRigRuntimeAsset>(Asset.Get()));
		}

		// Returns the property the rig declares for a variable, or null when the rig has no such variable
		const FProperty* FindRigVariableProperty(const TStrongObjectPtr<UControlRigRuntimeAsset>& Asset, const FName Name)
		{
			const TArray<FRigVMExternalVariable> RigVariables = MakeReference(Asset).GetExternalVariables();
			const FRigVMExternalVariable* RigVariable = RigVariables.FindByPredicate([Name](const FRigVMExternalVariable& Candidate)
				{
					return Candidate.GetName() == Name;
				});
			return RigVariable != nullptr ? RigVariable->GetProperty() : nullptr;
		}

		UControlRig* FindControlRigOuteredTo(UObject* HostObject)
		{
			TArray<UObject*> Inner;
			GetObjectsWithOuter(HostObject, Inner, EGetObjectsFlags::None);

			for (UObject* Object : Inner)
			{
				if (UControlRig* ControlRig = Cast<UControlRig>(Object))
				{
					return ControlRig;
				}
			}

			return nullptr;
		}

		// A rig that GetControlRigKind reports as a modifier. UFKControlRig maps an incoming pose onto its
		// controls, which is what makes it one
		FControlRigAssetStrongReference MakeModifierRig()
		{
			return FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass()));
		}

		// A bare UControlRig class has no VM, so it reports no events at all
		FControlRigAssetStrongReference MakeGeneratorRig()
		{
			return FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UControlRig::StaticClass()));
		}

		// Collects what a descriptor reports, so a test can check the severity and the wording
		struct FRecordingSink : public IUAFAnimNodeDescValidationSink
		{
			virtual void AddError(const FText& Message) override
			{
				Errors.Add(Message.ToString());
			}

			virtual void AddWarning(const FText& Message) override
			{
				Warnings.Add(Message.ToString());
			}

			TArray<FString> Errors;
			TArray<FString> Warnings;
		};

		template<typename TDesc>
		FRecordingSink Validate(const TDesc& Desc)
		{
			FRecordingSink Sink;
			Desc.Validate(Sink);
			return Sink;
		}

		// Old content saved the input under the name "Input". The lookup uses that name, so a test also fails
		// if the deprecated member stops receiving what old content saved
		FUAFAnimNodeDescEx& GetDeprecatedInput(FUAFControlRigDesc& Desc)
		{
			return GetReflectedMember<FUAFAnimNodeDescEx>(*FUAFControlRigDesc::StaticStruct(), &Desc, TEXT("Input"));
		}

		TInstancedStruct<FUAFAnimNodeDesc> MakeLeafDesc()
		{
			return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFSequencePlayerNodeDesc>(FUAFSequencePlayerNodeDesc());
		}

		// Gives a node of type TDesc a rig with a variable, and authors a constant that exposes the variable. Then gives
		// the node a rig without the variable through the factory. The two rigs have the same kind, so the node keeps
		// its type and the factory keeps its settings
		template<typename TDesc>
		void TestRigSwapDropsTheOldBindings(FAutomationTestBase& Test, const TStrongObjectPtr<UControlRigRuntimeAsset>& OldRig,
			const TStrongObjectPtr<UControlRigRuntimeAsset>& NewRig)
		{
			const UScriptStruct* DescStruct = TDesc::StaticStruct();
			const FString DescName = DescStruct->GetName();

			TInstancedStruct<FUAFAnimNodeDesc> Node = TInstancedStruct<FUAFAnimNodeDesc>::Make<TDesc>();
			Node.GetMutable<TDesc>().SetControlRigReference(MakeReference(OldRig));

			TDesc& OldDesc = Node.GetMutable<TDesc>();
			FBindableFloat* SpeedBinding = FindBinding<FBindableFloat>(GetReflectedMember<FInstancedPropertyBag>(*DescStruct, &OldDesc, TEXT("InputBindings")), SpeedName);
			if (!Test.TestNotNull(FString::Printf(TEXT("The old rig gives %s a binding"), *DescName), SpeedBinding))
			{
				return;
			}

			SpeedBinding->SetConstantValue(5.0f);
			OldDesc.Refresh();
			if (!Test.TestTrue(FString::Printf(TEXT("The authored constant exposes the variable on %s"), *DescName),
				GetReflectedMember<TArray<FName>>(*DescStruct, &OldDesc, TEXT("ExposedPropertyVariableNames")).Contains(SpeedName)))
			{
				return;
			}

			TInstancedStruct<FUAFAnimNodeDesc> Result = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(NewRig.Get(), Node, /*bAllowModifiers*/ true);
			if (!Test.TestTrue(FString::Printf(TEXT("The new rig keeps %s"), *DescName), Result.GetScriptStruct() == DescStruct))
			{
				return;
			}

			TDesc& NewDesc = Result.GetMutable<TDesc>();
			Test.TestTrue(FString::Printf(TEXT("%s runs the new rig"), *DescName), NewDesc.GetControlRigReference().GetControlRigAsset() == NewRig.Get());

			const FInstancedPropertyBag& NewBindings = GetReflectedMember<FInstancedPropertyBag>(*DescStruct, &NewDesc, TEXT("InputBindings"));
			Test.TestTrue(FString::Printf(TEXT("%s drops the binding of the old rig"), *DescName), GetBindingType(NewBindings, SpeedName) == nullptr);
			Test.TestFalse(FString::Printf(TEXT("%s no longer exposes the variable of the old rig"), *DescName),
				GetReflectedMember<TArray<FName>>(*DescStruct, &NewDesc, TEXT("ExposedPropertyVariableNames")).Contains(SpeedName));
		}
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_RefreshBindsEachPublicVariable, "Animation.UAF.AnimNode.ControlRig.Refresh.BindsEachPublicVariable", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A refresh must give every public variable a binding of the matching bindable type, and a default
	// value of the variable's own type. A private variable must get neither.
	bool FControlRigNode_RefreshBindsEachPublicVariable::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset(
		{
			MakeVariable(SpeedName, RigVMTypeUtils::FloatType),
			MakeVariable(OffsetName, RigVMTypeUtils::GetUniqueStructTypeName(TBaseStructure<FVector>::Get()), TBaseStructure<FVector>::Get()),
			MakeVariable(ModeName, RigVMTypeUtils::CPPTypeFromEnum(StaticEnum<ERigControlType>()), StaticEnum<ERigControlType>()),
			MakeVariable(TintName, RigVMTypeUtils::GetUniqueStructTypeName(TBaseStructure<FLinearColor>::Get()), TBaseStructure<FLinearColor>::Get()),
			MakeVariable(TargetName, RigVMTypeUtils::CPPTypeFromObject(UObject::StaticClass()), UObject::StaticClass()),
			MakeVariable(HiddenName, RigVMTypeUtils::FloatType, nullptr, /*bIsPublic*/ false),
		});

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(MakeReference(Asset));

		const FInstancedPropertyBag& Bindings = GetInputBindings(Desc);
		TestTrue(TEXT("A float variable gets a float binding"), GetBindingType(Bindings, SpeedName) == FBindableFloat::StaticStruct());
		TestTrue(TEXT("A vector variable gets a vector binding"), GetBindingType(Bindings, OffsetName) == FBindableVector::StaticStruct());
		TestTrue(TEXT("An enum variable gets an enum binding"), GetBindingType(Bindings, ModeName) == FBindableEnum::StaticStruct());
		TestTrue(TEXT("A struct variable with no dedicated binding gets a struct binding"), GetBindingType(Bindings, TintName) == FBindableStruct::StaticStruct());
		TestTrue(TEXT("An object variable gets an object binding"), GetBindingType(Bindings, TargetName) == FBindableObject::StaticStruct());
		TestTrue(TEXT("A private variable gets no binding"), GetBindingType(Bindings, HiddenName) == nullptr);

		const FInstancedPropertyBag& Defaults = GetInputDefaults(Desc);
		const FPropertyBagPropertyDesc* SpeedDefault = Defaults.FindPropertyDescByName(SpeedName);
		const FPropertyBagPropertyDesc* OffsetDefault = Defaults.FindPropertyDescByName(OffsetName);
		const FPropertyBagPropertyDesc* ModeDefault = Defaults.FindPropertyDescByName(ModeName);
		const FPropertyBagPropertyDesc* TintDefault = Defaults.FindPropertyDescByName(TintName);
		const FPropertyBagPropertyDesc* TargetDefault = Defaults.FindPropertyDescByName(TargetName);
		TestTrue(TEXT("The float default is a float"), SpeedDefault != nullptr && SpeedDefault->ValueType == EPropertyBagPropertyType::Float);
		TestTrue(TEXT("The vector default is an FVector"), OffsetDefault != nullptr && OffsetDefault->ValueTypeObject == TBaseStructure<FVector>::Get());
		TestTrue(TEXT("The enum default has the variable's enum"), ModeDefault != nullptr && ModeDefault->ValueTypeObject == StaticEnum<ERigControlType>());
		TestTrue(TEXT("The struct default has the variable's struct"), TintDefault != nullptr && TintDefault->ValueTypeObject == TBaseStructure<FLinearColor>::Get());
		TestTrue(TEXT("The object default has the variable's class"), TargetDefault != nullptr && TargetDefault->ValueTypeObject == UObject::StaticClass());
		TestTrue(TEXT("A private variable gets no default"), Defaults.FindPropertyDescByName(HiddenName) == nullptr);

		const FBindableEnum* ModeBinding = FindBinding<FBindableEnum>(Bindings, ModeName);
		TestTrue(TEXT("The enum binding knows the variable's enum"), ModeBinding != nullptr && ModeBinding->GetEnumClass() == StaticEnum<ERigControlType>());

		TestTrue(TEXT("A fresh binding overrides nothing, so no variable is exposed"), GetExposedVariableNames(Desc).IsEmpty());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_RefreshExposesAChangedConstant, "Animation.UAF.AnimNode.ControlRig.Refresh.ExposesAChangedConstant", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A binding whose constant differs from the default overrides the rig's own variable mapping, so a
	// refresh must expose it. The refresh must also keep the constant the user authored.
	bool FControlRigNode_RefreshExposesAChangedConstant::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset(
		{
			MakeVariable(SpeedName, RigVMTypeUtils::FloatType),
			MakeVariable(ModeName, RigVMTypeUtils::CPPTypeFromEnum(StaticEnum<ERigControlType>()), StaticEnum<ERigControlType>()),
		});

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(MakeReference(Asset));

		FBindableFloat* SpeedBinding = FindBinding<FBindableFloat>(GetInputBindings(Desc), SpeedName);
		if (!TestNotNull(TEXT("The float variable has a binding"), SpeedBinding))
		{
			return false;
		}

		SpeedBinding->SetConstantValue(5.0f);
		Desc.Refresh();

		TestTrue(TEXT("A changed float constant exposes its variable"), GetExposedVariableNames(Desc).Contains(SpeedName));
		TestFalse(TEXT("An unchanged enum constant does not expose its variable"), GetExposedVariableNames(Desc).Contains(ModeName));

		FBindableEnum* ModeBinding = FindBinding<FBindableEnum>(GetInputBindings(Desc), ModeName);
		if (!TestNotNull(TEXT("The enum variable has a binding"), ModeBinding))
		{
			return false;
		}

		ModeBinding->SetConstantValue(ERigControlType::Transform);
		Desc.Refresh();

		TestTrue(TEXT("A changed enum constant exposes its variable"), GetExposedVariableNames(Desc).Contains(ModeName));

		const FBindableFloat* RefreshedSpeedBinding = FindBinding<FBindableFloat>(GetInputBindings(Desc), SpeedName);
		TestTrue(TEXT("A refresh keeps the authored constant"), RefreshedSpeedBinding != nullptr && RefreshedSpeedBinding->GetConstantValue() == 5.0f);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_RefreshWaitsForTheRigToLoad, "Animation.UAF.AnimNode.ControlRig.Refresh.WaitsForTheRigToLoad", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A descriptor that loads before its rig cannot read the rig, so it must defer the refresh until the
	// rig has loaded. A copy made in the meantime must carry the pending refresh with it.
	bool FControlRigNode_RefreshWaitsForTheRigToLoad::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset(
		{
			MakeVariable(SpeedName, RigVMTypeUtils::FloatType),
		});

		// Make the rig look like it is still loading
		Asset->SetFlags(RF_NeedPostLoad);
		ON_SCOPE_EXIT
		{
			Asset->ClearFlags(RF_NeedPostLoad);
		};

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(MakeReference(Asset));
		TestTrue(TEXT("A rig that is still loading gives no binding"), GetBindingType(GetInputBindings(Desc), SpeedName) == nullptr);

		FUAFControlRigDesc Copy = Desc;

		Desc.ConditionalRefresh();
		TestTrue(TEXT("A conditional refresh cannot run while the rig is still loading"), GetBindingType(GetInputBindings(Desc), SpeedName) == nullptr);

		Asset->ClearFlags(RF_NeedPostLoad);

		Desc.ConditionalRefresh();
		TestTrue(TEXT("The pending refresh runs once the rig has loaded"), GetBindingType(GetInputBindings(Desc), SpeedName) == FBindableFloat::StaticStruct());

		Copy.ConditionalRefresh();
		TestTrue(TEXT("A copy carries the pending refresh"), GetBindingType(GetInputBindings(Copy), SpeedName) == FBindableFloat::StaticStruct());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_UpdateWritesABoundConstantIntoTheRig, "Animation.UAF.AnimNode.ControlRig.Update.WritesABoundConstantIntoTheRig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The first update evaluates every binding, and an exposed binding must then reach the rig variable
	// it overrides. This covers the path from the descriptor's bindings to the rig instance.
	bool FControlRigNode_UpdateWritesABoundConstantIntoTheRig::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset(
		{
			MakeVariable(SpeedName, RigVMTypeUtils::FloatType),
		});

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(MakeReference(Asset));

		FBindableFloat* SpeedBinding = FindBinding<FBindableFloat>(GetInputBindings(Desc), SpeedName);
		if (!TestNotNull(TEXT("The float variable has a binding"), SpeedBinding))
		{
			return false;
		}

		constexpr float BoundSpeed = 5.0f;
		SpeedBinding->SetConstantValue(BoundSpeed);
		Desc.Refresh();

		if (!TestTrue(TEXT("The changed constant exposes the variable"), GetExposedVariableNames(Desc).Contains(SpeedName)))
		{
			return false;
		}

		// A unique package per run. A rig from an earlier run stays outered to its package until GC, and
		// FindControlRigOuteredTo could return that rig
		const FName HostPackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("/Temp/UAFControlRigNodeTest_WritesABoundConstant"));
		TStrongObjectPtr<UPackage> HostObject(CreatePackage(*HostPackageName.ToString()));
		FUAFAssetInstance AssetInstance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Node;

		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, 0.0f);

			Node = Desc.CreateInstance(Context);
			UControlRig* ControlRig = FindControlRigOuteredTo(HostObject.Get());
			if (TestNotNull(TEXT("The node creates a rig instance"), ControlRig))
			{
				static_cast<FUAFControlRig*>(Node.GetReference())->PreUpdate(Context);

				const FRigVMExternalVariable SpeedVariable = ControlRig->GetPublicVariableByName(SpeedName);
				if (TestTrue(TEXT("The rig instance has the variable"), SpeedVariable.IsValid() && SpeedVariable.GetMemory() != nullptr))
				{
					TestEqual(TEXT("The update writes the bound constant into the rig"), *reinterpret_cast<const float*>(SpeedVariable.GetMemory()), BoundSpeed);
				}
			}
		}

		// A node must be destroyed inside a live update context
		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, 0.0f);
			Node = nullptr;
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_UpdateGivesTheRigTheClockDeltaTime,
		"Animation.UAF.AnimNode.ControlRig.Update.GivesTheRigTheClockDeltaTime",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A rig advances at the clock delta time, ignoring the play rates above the Control Rig node, unless
	// a.UAF.ControlRig.UseScaledDeltaTime asks for the scaled delta. This graph has no System, so its update delta stands in for the clock.
	bool FControlRigNode_UpdateGivesTheRigTheClockDeltaTime::RunTest(const FString& InParameters)
	{
		IConsoleVariable* UseScaledDeltaTime = IConsoleManager::Get().FindConsoleVariable(TEXT("a.UAF.ControlRig.UseScaledDeltaTime"));
		if (!TestNotNull(TEXT("The Control Rig module registers a.UAF.ControlRig.UseScaledDeltaTime"), UseScaledDeltaTime))
		{
			return false;
		}

		// Set at the priority it already has, so the test does not raise it for the rest of the session
		const int32 PreviousUseScaledDeltaTime = UseScaledDeltaTime->GetInt();
		const EConsoleVariableFlags Priority = static_cast<EConsoleVariableFlags>(UseScaledDeltaTime->GetFlags() & ECVF_SetByMask);
		ON_SCOPE_EXIT
		{
			UseScaledDeltaTime->Set(PreviousUseScaledDeltaTime, Priority);
		};

		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset({});

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(MakeReference(Asset));

		// A unique package per run, as in WritesABoundConstantIntoTheRig
		const FName HostPackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("/Temp/UAFControlRigNodeTest_ScaledDeltaTime"));
		TStrongObjectPtr<UPackage> HostObject(CreatePackage(*HostPackageName.ToString()));
		FUAFAssetInstance AssetInstance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Node;

		constexpr float FrameDelta = 0.1f;
		constexpr float PlayRate = 2.0f;
		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, FrameDelta);

			Node = Desc.CreateInstance(Context);
			UControlRig* ControlRig = FindControlRigOuteredTo(HostObject.Get());
			if (TestNotNull(TEXT("The node creates a rig instance"), ControlRig))
			{
				FUAFControlRig* ControlRigNode = static_cast<FUAFControlRig*>(Node.GetReference());

				UseScaledDeltaTime->Set(0, Priority);
				Context.PushPlayRate(PlayRate);
				ControlRigNode->PreUpdate(Context);
				Context.PopPlayRate();
				TestNearlyEqual(TEXT("By default the rig's delta time ignores the play rate"), ControlRig->GetDeltaTime(), FrameDelta,
					UE_KINDA_SMALL_NUMBER);

				UseScaledDeltaTime->Set(1, Priority);
				Context.PushPlayRate(PlayRate);
				ControlRigNode->PreUpdate(Context);
				Context.PopPlayRate();
				TestNearlyEqual(TEXT("With UseScaledDeltaTime the rig's delta time is scaled by the play rate"), ControlRig->GetDeltaTime(),
					FrameDelta * PlayRate, UE_KINDA_SMALL_NUMBER);
			}
		}

		// A node must be destroyed inside a live update context
		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, 0.0f);
			Node = nullptr;
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_ValidateChecksTheRigKind, "Animation.UAF.AnimNode.ControlRig.Validate.ChecksTheRigKind", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// Each Control Rig descriptor must accept a rig of its own kind and fail the compile for a rig of the
	// other kind. The Control Rig node has no input pin, so a modifier rig there gets no pose to modify. The
	// modifier node discards its input under a generator rig, which makes its weight and its pin useless.
	bool FControlRigNode_ValidateChecksTheRigKind::RunTest(const FString& InParameters)
	{
		// The kind limits under test hold only while the kind is enforced, whatever the console variable holds
		const ControlRig::FScopedRigKindEnforcement EnforceRigKind(true);

		{
			FUAFControlRigDesc Desc;
			Desc.SetControlRigReference(MakeGeneratorRig());

			const FRecordingSink Sink = Validate(Desc);
			TestTrue(TEXT("The Control Rig node accepts a generator rig"), Sink.Errors.IsEmpty() && Sink.Warnings.IsEmpty());
		}

		{
			FUAFControlRigDesc Desc;
			Desc.SetControlRigReference(MakeModifierRig());

			const FRecordingSink Sink = Validate(Desc);
			if (TestEqual(TEXT("The Control Rig node rejects a modifier rig with one error"), Sink.Errors.Num(), 1))
			{
				TestTrue(TEXT("The error names the node to use instead"), Sink.Errors[0].Contains(TEXT("Control Rig Modifier")));
			}
		}

		{
			FUAFControlRigModifierDesc Desc;
			Desc.SetControlRigReference(MakeModifierRig());

			const FRecordingSink Sink = Validate(Desc);
			TestTrue(TEXT("The Control Rig Modifier node accepts a modifier rig"), Sink.Errors.IsEmpty() && Sink.Warnings.IsEmpty());
		}

		{
			FUAFControlRigModifierDesc Desc;
			Desc.SetControlRigReference(MakeGeneratorRig());

			const FRecordingSink Sink = Validate(Desc);
			if (TestEqual(TEXT("The Control Rig Modifier node rejects a generator rig with one error"), Sink.Errors.Num(), 1))
			{
				TestTrue(TEXT("The error names the node to use instead"), Sink.Errors[0].Contains(TEXT("Control Rig node")));
			}
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_ValidateWarnsWithoutARig, "Animation.UAF.AnimNode.ControlRig.Validate.WarnsWithoutARig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// An unassigned rig is an unfinished graph, so it must warn and must not fail the compile.
	bool FControlRigNode_ValidateWarnsWithoutARig::RunTest(const FString& InParameters)
	{
		{
			const FRecordingSink Sink = Validate(FUAFControlRigDesc());
			TestTrue(TEXT("The Control Rig node reports no error without a rig"), Sink.Errors.IsEmpty());
			TestEqual(TEXT("The Control Rig node warns once without a rig"), Sink.Warnings.Num(), 1);
		}

		{
			const FRecordingSink Sink = Validate(FUAFControlRigModifierDesc());
			TestTrue(TEXT("The Control Rig Modifier node reports no error without a rig"), Sink.Errors.IsEmpty());
			TestEqual(TEXT("The Control Rig Modifier node warns once without a rig"), Sink.Warnings.Num(), 1);
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_UpgradeMovesAnInputToTheModifier, "Animation.UAF.AnimNode.ControlRig.Upgrade.MovesAnInputToTheModifier", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// Old content wired a pose into the Control Rig node, which no longer has an input pin. A node that held
	// such an input must load as a Control Rig Modifier that wraps the same input. A node with nothing wired
	// must stay as it is, because it already ran its rig over a null pose.
	bool FControlRigNode_UpgradeMovesAnInputToTheModifier::RunTest(const FString& InParameters)
	{
		{
			FUAFControlRigDesc OldDesc;
			OldDesc.SetControlRigReference(MakeGeneratorRig());
			OldDesc.Settings.bResetInputPoseToInitial = false;
			GetDeprecatedInput(OldDesc) = FUAFAnimNodeDescEx::Make(MakeLeafDesc(), {});

			TInstancedStruct<FUAFAnimNodeDesc> Tree = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFControlRigDesc>(OldDesc);
			TestTrue(TEXT("The walk reports a change"), UpgradeDescTree(Tree));

			const FUAFControlRigModifierDesc* Upgraded = Tree.GetPtr<FUAFControlRigModifierDesc>();
			if (TestNotNull(TEXT("A stored node with an input becomes a Control Rig Modifier"), Upgraded))
			{
				TestTrue(TEXT("The modifier wraps the old input"), Upgraded->Input.GetScriptStruct() == FUAFSequencePlayerNodeDesc::StaticStruct());
				TestTrue(TEXT("The modifier keeps the rig"), Upgraded->GetControlRigReference().GetRigClass() == UControlRig::StaticClass());
				TestFalse(TEXT("The modifier keeps the settings"), Upgraded->Settings.bResetInputPoseToInitial);
			}
		}

		{
			FUAFControlRigDesc OldDesc;
			OldDesc.SetControlRigReference(MakeGeneratorRig());

			TInstancedStruct<FUAFAnimNodeDesc> Tree = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFControlRigDesc>(OldDesc);
			TestFalse(TEXT("A node with no input reports no change"), UpgradeDescTree(Tree));
			TestTrue(TEXT("A node with no input stays a Control Rig node"), Tree.GetScriptStruct() == FUAFControlRigDesc::StaticStruct());
		}

		{
			// An authored graph node keeps the old input as a link on its pin, and reports the pin by name
			const FUAFControlRigDesc OldDesc;

			const TInstancedStruct<FUAFAnimNodeDesc> Upgraded = OldDesc.Upgrade({ FUAFControlRigDesc::OldInputPinName });
			TestTrue(TEXT("A link on the old input pin converts the node"), Upgraded.GetScriptStruct() == FUAFControlRigModifierDesc::StaticStruct());

			const TInstancedStruct<FUAFAnimNodeDesc> Unchanged = OldDesc.Upgrade({ FName(TEXT("SomeOtherPin")) });
			TestFalse(TEXT("A link on another pin does not convert the node"), Unchanged.IsValid());
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_UpgradeKeepsTheBindingsWithoutTheRig, "Animation.UAF.AnimNode.ControlRig.Upgrade.KeepsTheBindingsWithoutTheRig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// Upgrade runs during load, where the rig may still be loading, so it must not read the rig. The modifier
	// must still get the bindings and the authored constants that the old node built from that rig.
	bool FControlRigNode_UpgradeKeepsTheBindingsWithoutTheRig::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset(
		{
			MakeVariable(SpeedName, RigVMTypeUtils::FloatType),
		});

		FUAFControlRigDesc OldDesc;
		OldDesc.SetControlRigReference(MakeReference(Asset));

		FBindableFloat* SpeedBinding = FindBinding<FBindableFloat>(GetInputBindings(OldDesc), SpeedName);
		if (!TestNotNull(TEXT("The float variable has a binding"), SpeedBinding))
		{
			return false;
		}

		SpeedBinding->SetConstantValue(5.0f);
		OldDesc.Refresh();
		GetDeprecatedInput(OldDesc) = FUAFAnimNodeDescEx::Make(MakeLeafDesc(), {});

		// Make the rig look like it is still loading. A refresh cannot run then, so a modifier that rebuilt
		// its bindings from the rig would come out with none
		Asset->SetFlags(RF_NeedPostLoad);
		ON_SCOPE_EXIT
		{
			Asset->ClearFlags(RF_NeedPostLoad);
		};

		TInstancedStruct<FUAFAnimNodeDesc> Upgraded = OldDesc.Upgrade({});
		FUAFControlRigModifierDesc* Modifier = Upgraded.GetMutablePtr<FUAFControlRigModifierDesc>();
		if (!TestNotNull(TEXT("The node becomes a Control Rig Modifier"), Modifier))
		{
			return false;
		}

		const UScriptStruct& ModifierStruct = *FUAFControlRigModifierDesc::StaticStruct();

		const FInstancedPropertyBag& Bindings = GetReflectedMember<FInstancedPropertyBag>(ModifierStruct, Modifier, TEXT("InputBindings"));
		const FBindableFloat* UpgradedBinding = FindBinding<FBindableFloat>(Bindings, SpeedName);
		TestTrue(TEXT("The modifier keeps the authored constant"), UpgradedBinding != nullptr && UpgradedBinding->GetConstantValue() == 5.0f);

		const TArray<FName>& ExposedNames = GetReflectedMember<TArray<FName>>(ModifierStruct, Modifier, TEXT("ExposedPropertyVariableNames"));
		TestTrue(TEXT("The modifier keeps the exposed variable"), ExposedNames.Contains(SpeedName));

		const FInstancedPropertyBag& Defaults = GetReflectedMember<FInstancedPropertyBag>(ModifierStruct, Modifier, TEXT("InputDefaults"));
		TestNotNull(TEXT("The modifier keeps the default values"), Defaults.FindPropertyDescByName(SpeedName));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_UpgradeKeepsTheLinkOfAGraphNode, "Animation.UAF.AnimNode.ControlRig.Upgrade.KeepsTheLinkOfAGraphNode", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// An authored graph node keeps its input as a link on the pin that the old descriptor declared. The upgrade
	// must turn the node into a Control Rig Modifier, and the link must survive, because the modifier declares
	// an input of the same name.
	bool FControlRigNode_UpgradeKeepsTheLinkOfAGraphNode::RunTest(const FString& InParameters)
	{
		UUAFAnimTree* Asset = NewObject<UUAFAnimTree>(GetTransientPackage(), NAME_None, RF_Transient);
		UUAFAnimTreeEdGraph* Graph = NewObject<UUAFAnimTreeEdGraph>(Asset, TEXT("TestGraph"), RF_Transient);
		Graph->Schema = UUAFAnimTreeEdGraphSchema::StaticClass();
		Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);

		FUAFControlRigDesc OldDesc;
		OldDesc.SetControlRigReference(MakeGeneratorRig());

		UUAFAnimTreeEdGraphNode* Node = AddNode(*Graph, OldDesc);
		UUAFAnimTreeEdGraphNode* Leaf = AddNode(*Graph, FUAFSequencePlayerNodeDesc());

		// The current descriptor does not declare this pin, so create it by hand as old content still holds it
		UEdGraphPin* OldPin = Node->CreatePin(EGPD_Input, UUAFAnimTreeEdGraphSchema::MakePosePinType(), FUAFControlRigDesc::OldInputPinName);
		OldPin->MakeLinkTo(Leaf->GetOutputPin());

		Node->UpgradeNodeData();

		TestTrue(TEXT("A linked old input pin turns the node into a Control Rig Modifier"),
			Node->NodeData.GetScriptStruct() == FUAFControlRigModifierDesc::StaticStruct());

		const UEdGraphPin* InputPin = Node->FindPin(FUAFControlRigDesc::OldInputPinName, EGPD_Input);
		TestTrue(TEXT("The link survives the upgrade"),
			InputPin != nullptr && InputPin->LinkedTo.Num() == 1 && InputPin->LinkedTo[0] == Leaf->GetOutputPin());

		Node->ReconstructNode();

		const UEdGraphPin* ReconstructedPin = Node->FindPin(FUAFControlRigDesc::OldInputPinName, EGPD_Input);
		TestTrue(TEXT("The link survives a reconstruct of the upgraded node"),
			ReconstructedPin != nullptr && ReconstructedPin->LinkedTo.Num() == 1 && ReconstructedPin->LinkedTo[0] == Leaf->GetOutputPin());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_CanPlaceRigMatchesTheSlot, "Animation.UAF.AnimNode.ControlRig.Picker.CanPlaceRigMatchesTheSlot", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A rig picked for a slot replaces whatever node the slot holds, so only a slot that allows no modifier limits
	// the kind. A rig with no known Backwards Solve event counts as a generator.
	bool FControlRigNode_CanPlaceRigMatchesTheSlot::RunTest(const FString& InParameters)
	{
		// The kind limits under test hold only while the kind is enforced, whatever the console variable holds
		const ControlRig::FScopedRigKindEnforcement EnforceRigKind(true);

		using ControlRig::CanPlaceRig;
		using ControlRig::EUAFControlRigKind;

		const TOptional<EUAFControlRigKind> Generator = EUAFControlRigKind::Generator;
		const TOptional<EUAFControlRigKind> Modifier = EUAFControlRigKind::Modifier;
		const TOptional<EUAFControlRigKind> Unknown;

		TestTrue(TEXT("A slot with modifiers takes a generator rig"), CanPlaceRig(Generator, true));
		TestTrue(TEXT("A slot with modifiers takes a modifier rig"), CanPlaceRig(Modifier, true));
		TestTrue(TEXT("A slot with modifiers takes a rig of unknown kind"), CanPlaceRig(Unknown, true));

		TestTrue(TEXT("A slot without modifiers takes a generator rig"), CanPlaceRig(Generator, false));
		TestFalse(TEXT("A slot without modifiers refuses a modifier rig"), CanPlaceRig(Modifier, false));
		TestTrue(TEXT("A slot without modifiers takes a rig of unknown kind"), CanPlaceRig(Unknown, false));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_FilterGivesTheReason, "Animation.UAF.AnimNode.ControlRig.Picker.FilterGivesTheReason", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A slot that refuses a rig tells the author why. The filter reads the registry data of the rig, so the rigs here
	// exist only as registry data.
	bool FControlRigNode_FilterGivesTheReason::RunTest(const FString& InParameters)
	{
		// The kind limits under test hold only while the kind is enforced, whatever the console variable holds
		const ControlRig::FScopedRigKindEnforcement EnforceRigKind(true);

		if (!TestTrue(TEXT("The Control Rig editor module registers the rig class"), FUAFAnimNodeDataFactory::IsAssetRegistered(UControlRigRuntimeAsset::StaticClass())))
		{
			return false;
		}

		auto MakeRigAssetData = [](const TCHAR* TagName, const FString& TagValue)
		{
			FAssetDataTagMap Tags;
			Tags.Add(FName(TagName), TagValue);
			return FAssetData(
				FName(TEXT("/Game/Test/UAFControlRigFilterFixture")),
				FName(TEXT("/Game/Test")),
				FName(TEXT("UAFControlRigFilterFixture")),
				UControlRigRuntimeAsset::StaticClass()->GetClassPathName(),
				MoveTemp(Tags));
		};

		const FAssetData RigModule = MakeRigAssetData(TEXT("ControlRigType"), TEXT("RigModule"));
		const FAssetData ModifierRig = MakeRigAssetData(TEXT("SupportedEventNames"),
			FString::Printf(TEXT("Forward Solve,%s"), *FRigUnit_InverseExecution::EventName.ToString()));

		const FUAFAnimNodeDataFactory::FAssetFilterContext SlotWithModifiers;
		FUAFAnimNodeDataFactory::FAssetFilterContext SlotWithoutModifiers;
		SlotWithoutModifiers.bAllowModifiers = false;

		FText RigModuleReason;
		TestFalse(TEXT("A slot refuses a rig module"), FUAFAnimNodeDataFactory::IsAssetAllowed(RigModule, SlotWithModifiers, &RigModuleReason));
		TestFalse(TEXT("The refusal of a rig module gives a reason"), RigModuleReason.IsEmpty());

		FText ModifierRigReason;
		TestFalse(TEXT("A slot without modifiers refuses a modifier rig"), FUAFAnimNodeDataFactory::IsAssetAllowed(ModifierRig, SlotWithoutModifiers, &ModifierRigReason));
		TestFalse(TEXT("The refusal of a modifier rig gives a reason"), ModifierRigReason.IsEmpty());
		TestFalse(TEXT("The two refusals give different reasons"), ModifierRigReason.EqualTo(RigModuleReason));

		FText AllowedReason;
		TestTrue(TEXT("A slot with modifiers takes a modifier rig"), FUAFAnimNodeDataFactory::IsAssetAllowed(ModifierRig, SlotWithModifiers, &AllowedReason));
		TestTrue(TEXT("An allowed rig gets no reason"), AllowedReason.IsEmpty());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_DoesRigSuitDescMatchesTheKind, "Animation.UAF.AnimNode.ControlRig.Picker.DoesRigSuitDescMatchesTheKind", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The rig row in the details panel changes the rig and keeps the descriptor, so it offers only rigs of the kind
	// that the descriptor runs.
	bool FControlRigNode_DoesRigSuitDescMatchesTheKind::RunTest(const FString& InParameters)
	{
		// The kind limits under test hold only while the kind is enforced, whatever the console variable holds
		const ControlRig::FScopedRigKindEnforcement EnforceRigKind(true);

		using ControlRig::DoesRigSuitDesc;
		using ControlRig::EUAFControlRigKind;

		const TOptional<EUAFControlRigKind> Generator = EUAFControlRigKind::Generator;
		const TOptional<EUAFControlRigKind> Modifier = EUAFControlRigKind::Modifier;
		const TOptional<EUAFControlRigKind> Unknown;

		const UScriptStruct* GeneratorNode = FUAFControlRigDesc::StaticStruct();
		TestTrue(TEXT("A Control Rig node takes a generator rig"), DoesRigSuitDesc(Generator, GeneratorNode));
		TestFalse(TEXT("A Control Rig node refuses a modifier rig"), DoesRigSuitDesc(Modifier, GeneratorNode));
		TestTrue(TEXT("A Control Rig node takes a rig of unknown kind"), DoesRigSuitDesc(Unknown, GeneratorNode));

		const UScriptStruct* ModifierNode = FUAFControlRigModifierDesc::StaticStruct();
		TestTrue(TEXT("A Control Rig Modifier node takes a modifier rig"), DoesRigSuitDesc(Modifier, ModifierNode));
		TestFalse(TEXT("A Control Rig Modifier node refuses a generator rig"), DoesRigSuitDesc(Generator, ModifierNode));
		TestFalse(TEXT("A Control Rig Modifier node refuses a rig of unknown kind"), DoesRigSuitDesc(Unknown, ModifierNode));

		const UScriptStruct* OtherNode = FUAFSequencePlayerNodeDesc::StaticStruct();
		TestTrue(TEXT("A node of another type takes a generator rig"), DoesRigSuitDesc(Generator, OtherNode));
		TestTrue(TEXT("A node of another type takes a modifier rig"), DoesRigSuitDesc(Modifier, OtherNode));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_ValidateWarnsWhileTheRigLoads, "Animation.UAF.AnimNode.ControlRig.Validate.WarnsWhileTheRigLoads", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A compile that runs during a load cannot read the kind of a rig that is still loading. It must say so, because
	// that compile clears the flag that would compile the graph again, and the kind would go unchecked.
	bool FControlRigNode_ValidateWarnsWhileTheRigLoads::RunTest(const FString& InParameters)
	{
		// The kind limits under test hold only while the kind is enforced, whatever the console variable holds
		const ControlRig::FScopedRigKindEnforcement EnforceRigKind(true);

		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset({});

		FUAFControlRigDesc GeneratorDesc;
		GeneratorDesc.SetControlRigReference(MakeReference(Asset));
		FUAFControlRigModifierDesc ModifierDesc;
		ModifierDesc.SetControlRigReference(MakeReference(Asset));

		// Make the rig look like it is still loading
		Asset->SetFlags(RF_NeedPostLoad);
		ON_SCOPE_EXIT
		{
			Asset->ClearFlags(RF_NeedPostLoad);
		};

		{
			const FRecordingSink Sink = Validate(GeneratorDesc);
			TestTrue(TEXT("The Control Rig node reports no error for a rig that is still loading"), Sink.Errors.IsEmpty());
			TestEqual(TEXT("The Control Rig node warns once for a rig that is still loading"), Sink.Warnings.Num(), 1);
		}

		{
			const FRecordingSink Sink = Validate(ModifierDesc);
			TestTrue(TEXT("The Control Rig Modifier node reports no error for a rig that is still loading"), Sink.Errors.IsEmpty());
			TestEqual(TEXT("The Control Rig Modifier node warns once for a rig that is still loading"), Sink.Warnings.Num(), 1);
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_FactoryChecksTheLoadedRig, "Animation.UAF.AnimNode.ControlRig.Picker.FactoryChecksTheLoadedRig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The kind of the loaded rig picks the node, whatever node the slot held. The pickers filter on asset registry
	// tags, which a rig writes only when it is saved, so the factory that the Control Rig editor module registers
	// checks the loaded rig again and refuses a modifier rig where no modifier is allowed. A rig asset with no
	// Backwards Solve event is a generator.
	bool FControlRigNode_FactoryChecksTheLoadedRig::RunTest(const FString& InParameters)
	{
		// The kind limits under test hold only while the kind is enforced, whatever the console variable holds
		const ControlRig::FScopedRigKindEnforcement EnforceRigKind(true);

		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset({});
		if (!TestTrue(TEXT("The Control Rig editor module registers the rig asset class"), FUAFAnimNodeDataFactory::IsAssetRegistered(UControlRigRuntimeAsset::StaticClass())))
		{
			return false;
		}

		const TInstancedStruct<FUAFAnimNodeDesc> NoDesc;
		const TInstancedStruct<FUAFAnimNodeDesc> GeneratorNode = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFControlRigDesc>();
		const TInstancedStruct<FUAFAnimNodeDesc> ModifierNode = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFControlRigModifierDesc>();

		const TInstancedStruct<FUAFAnimNodeDesc> InEmptySlot = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(Asset.Get(), NoDesc, /*bAllowModifiers*/ true);
		TestTrue(TEXT("A generator rig in an empty slot makes a Control Rig node"), InEmptySlot.GetScriptStruct() == FUAFControlRigDesc::StaticStruct());

		const TInstancedStruct<FUAFAnimNodeDesc> OverGenerator = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(Asset.Get(), GeneratorNode, /*bAllowModifiers*/ true);
		TestTrue(TEXT("A generator rig replaces the rig of a Control Rig node"), OverGenerator.GetScriptStruct() == FUAFControlRigDesc::StaticStruct());

		const TInstancedStruct<FUAFAnimNodeDesc> OverModifier = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(Asset.Get(), ModifierNode, /*bAllowModifiers*/ true);
		TestTrue(TEXT("A generator rig turns a Control Rig Modifier node into a Control Rig node"), OverModifier.GetScriptStruct() == FUAFControlRigDesc::StaticStruct());

		const TInstancedStruct<FUAFAnimNodeDesc> InBaseSlot = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(Asset.Get(), NoDesc, /*bAllowModifiers*/ false);
		TestTrue(TEXT("A generator rig can be the base of a node list"), InBaseSlot.GetScriptStruct() == FUAFControlRigDesc::StaticStruct());

		// The loaded rig decides, so the event list of the asset is enough to make it a modifier
		const TStrongObjectPtr<UControlRigRuntimeAsset> ModifierAsset = MakeRigAsset({});
		ModifierAsset->GetSupportedEventNames().Add(FRigUnit_InverseExecution::EventName);

		const TInstancedStruct<FUAFAnimNodeDesc> ModifierOverGenerator = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(ModifierAsset.Get(), GeneratorNode, /*bAllowModifiers*/ true);
		TestTrue(TEXT("A modifier rig turns a Control Rig node into a Control Rig Modifier node"), ModifierOverGenerator.GetScriptStruct() == FUAFControlRigModifierDesc::StaticStruct());

		const TInstancedStruct<FUAFAnimNodeDesc> ModifierInBaseSlot = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(ModifierAsset.Get(), NoDesc, /*bAllowModifiers*/ false);
		TestFalse(TEXT("A modifier rig cannot be the base of a node list"), ModifierInBaseSlot.IsValid());

		// A rig module runs only inside a modular rig, whatever its kind
		const TStrongObjectPtr<UControlRigRuntimeAsset> ModuleAsset = MakeRigAsset({});
		EControlRigType ModuleType = EControlRigType::RigModule;
		ModuleAsset->SetControlRigType(ModuleType);

		TestFalse(TEXT("A rig module cannot make a node"),
			FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(ModuleAsset.Get(), NoDesc, /*bAllowModifiers*/ true).IsValid());

		// A drop or a paste onto an anim tree graph asks the same question before it opens a transaction
		using UncookedOnly::AnimTreeGraph::FUAFAnimNodeDescFactoryBridge;
		TestTrue(TEXT("A graph builds a node for a rig"), FUAFAnimNodeDescFactoryBridge::CanMakeNodeFromAsset(ModifierAsset.Get()));
		TestFalse(TEXT("A graph builds no node for a rig module"), FUAFAnimNodeDescFactoryBridge::CanMakeNodeFromAsset(ModuleAsset.Get()));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_FactoryRebuildsTheBindingsOfANewRig, "Animation.UAF.AnimNode.ControlRig.Picker.FactoryRebuildsTheBindingsOfANewRig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A rig that replaces the rig of a node of the same type keeps the other settings of the node. The factory takes
	// from the new rig only the values that differ from their defaults, and a fresh rig exposes no variable, which is
	// the default. So the node must rebuild its bindings from the new rig, or it keeps exposing a variable that the
	// new rig does not have.
	bool FControlRigNode_FactoryRebuildsTheBindingsOfANewRig::RunTest(const FString& InParameters)
	{
		// The kind picks the node type, so the test holds it fixed whatever the console variable holds
		const ControlRig::FScopedRigKindEnforcement EnforceRigKind(true);

		const TStrongObjectPtr<UControlRigRuntimeAsset> OldGeneratorRig = MakeRigAsset({ MakeVariable(SpeedName, RigVMTypeUtils::FloatType) });
		const TStrongObjectPtr<UControlRigRuntimeAsset> NewGeneratorRig = MakeRigAsset({});
		TestRigSwapDropsTheOldBindings<FUAFControlRigDesc>(*this, OldGeneratorRig, NewGeneratorRig);

		const TStrongObjectPtr<UControlRigRuntimeAsset> OldModifierRig = MakeRigAsset({ MakeVariable(SpeedName, RigVMTypeUtils::FloatType) });
		OldModifierRig->GetSupportedEventNames().Add(FRigUnit_InverseExecution::EventName);
		const TStrongObjectPtr<UControlRigRuntimeAsset> NewModifierRig = MakeRigAsset({});
		NewModifierRig->GetSupportedEventNames().Add(FRigUnit_InverseExecution::EventName);
		TestRigSwapDropsTheOldBindings<FUAFControlRigModifierDesc>(*this, OldModifierRig, NewModifierRig);

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_KindNotEnforcedAllowsAnyRig, "Animation.UAF.AnimNode.ControlRig.Picker.KindNotEnforcedAllowsAnyRig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The kind is a proxy that misses rigs which modify the pose without a Backwards Solve event, so a console
	// variable turns its limits off. Then every slot and both Control Rig nodes take any rig, a rig that replaces the
	// rig of a Control Rig node keeps that node, and the compile is silent.
	bool FControlRigNode_KindNotEnforcedAllowsAnyRig::RunTest(const FString& InParameters)
	{
		IConsoleVariable* EnforceRigKind = IConsoleManager::Get().FindConsoleVariable(TEXT("UAF.ControlRig.EnforceRigKind"));
		if (!TestNotNull(TEXT("The Control Rig module registers UAF.ControlRig.EnforceRigKind"), EnforceRigKind))
		{
			return false;
		}

		// The test overrides the mode in place of setting the variable, which would raise its priority for the session
		const ControlRig::FScopedRigKindEnforcement NotEnforced(false);

		using ControlRig::EUAFControlRigKind;
		const TOptional<EUAFControlRigKind> Generator = EUAFControlRigKind::Generator;
		const TOptional<EUAFControlRigKind> Modifier = EUAFControlRigKind::Modifier;

		TestTrue(TEXT("A slot without modifiers takes a modifier rig"), ControlRig::CanPlaceRig(Modifier, false));
		TestTrue(TEXT("A Control Rig node takes a modifier rig"), ControlRig::DoesRigSuitDesc(Modifier, FUAFControlRigDesc::StaticStruct()));
		TestTrue(TEXT("A Control Rig Modifier node takes a generator rig"), ControlRig::DoesRigSuitDesc(Generator, FUAFControlRigModifierDesc::StaticStruct()));

		{
			FUAFControlRigDesc Desc;
			Desc.SetControlRigReference(MakeModifierRig());
			const FRecordingSink Sink = Validate(Desc);
			TestTrue(TEXT("The Control Rig node reports nothing for a modifier rig"), Sink.Errors.IsEmpty() && Sink.Warnings.IsEmpty());
		}

		{
			FUAFControlRigModifierDesc Desc;
			Desc.SetControlRigReference(MakeGeneratorRig());
			const FRecordingSink Sink = Validate(Desc);
			TestTrue(TEXT("The Control Rig Modifier node reports nothing for a generator rig"), Sink.Errors.IsEmpty() && Sink.Warnings.IsEmpty());
		}

		const TStrongObjectPtr<UControlRigRuntimeAsset> ModifierAsset = MakeRigAsset({});
		ModifierAsset->GetSupportedEventNames().Add(FRigUnit_InverseExecution::EventName);
		const TInstancedStruct<FUAFAnimNodeDesc> InBaseSlot = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(ModifierAsset.Get(), TInstancedStruct<FUAFAnimNodeDesc>(), /*bAllowModifiers*/ false);
		TestTrue(TEXT("A modifier rig in a slot without modifiers makes a Control Rig node"), InBaseSlot.GetScriptStruct() == FUAFControlRigDesc::StaticStruct());

		const TInstancedStruct<FUAFAnimNodeDesc> InGraph = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(ModifierAsset.Get(), TInstancedStruct<FUAFAnimNodeDesc>(), /*bAllowModifiers*/ true);
		TestTrue(TEXT("The kind still picks the node that a modifier rig makes"), InGraph.GetScriptStruct() == FUAFControlRigModifierDesc::StaticStruct());

		const TStrongObjectPtr<UControlRigRuntimeAsset> GeneratorAsset = MakeRigAsset({});
		const TInstancedStruct<FUAFAnimNodeDesc> GeneratorInGraph = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(GeneratorAsset.Get(), TInstancedStruct<FUAFAnimNodeDesc>(), /*bAllowModifiers*/ true);
		TestTrue(TEXT("The kind still picks the node that a generator rig makes"), GeneratorInGraph.GetScriptStruct() == FUAFControlRigDesc::StaticStruct());

		// The author chose the node, so a rig that replaces the rig of a Control Rig node keeps that node, whatever its kind
		const TInstancedStruct<FUAFAnimNodeDesc> ModifierNode = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFControlRigModifierDesc>();
		const TInstancedStruct<FUAFAnimNodeDesc> GeneratorOverModifier = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(GeneratorAsset.Get(), ModifierNode, /*bAllowModifiers*/ true);
		TestTrue(TEXT("A generator rig keeps a Control Rig Modifier node"), GeneratorOverModifier.GetScriptStruct() == FUAFControlRigModifierDesc::StaticStruct());
		if (const FUAFControlRigModifierDesc* KeptModifier = GeneratorOverModifier.GetPtr<FUAFControlRigModifierDesc>())
		{
			TestTrue(TEXT("The kept Control Rig Modifier node runs the new rig"), KeptModifier->GetControlRigReference().GetControlRigAsset() == GeneratorAsset.Get());
		}

		const TInstancedStruct<FUAFAnimNodeDesc> GeneratorNode = TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFControlRigDesc>();
		const TInstancedStruct<FUAFAnimNodeDesc> ModifierOverGenerator = FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(ModifierAsset.Get(), GeneratorNode, /*bAllowModifiers*/ true);
		TestTrue(TEXT("A modifier rig keeps a Control Rig node"), ModifierOverGenerator.GetScriptStruct() == FUAFControlRigDesc::StaticStruct());
		if (const FUAFControlRigDesc* KeptGenerator = ModifierOverGenerator.GetPtr<FUAFControlRigDesc>())
		{
			TestTrue(TEXT("The kept Control Rig node runs the new rig"), KeptGenerator->GetControlRigReference().GetControlRigAsset() == ModifierAsset.Get());
		}
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_ImportTextAdvancesTheBuffer, "Animation.UAF.AnimNode.ControlRig.ImportText.AdvancesTheBuffer", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A struct with a custom text import must leave the buffer after the text that it read, because the caller
	// continues to parse from there. Each Control Rig descriptor imports its own text and calls a refresh.
	bool FControlRigNode_ImportTextAdvancesTheBuffer::RunTest(const FString& InParameters)
	{
		const TCHAR* const Trailer = TEXT(",Next=1");

		{
			FUAFControlRigDesc Source;
			FString Text;
			FUAFControlRigDesc::StaticStruct()->ExportText(Text, &Source, &Source, nullptr, PPF_None, nullptr);
			Text += Trailer;

			FUAFControlRigDesc Imported;
			const TCHAR* Buffer = *Text;
			TestTrue(TEXT("The Control Rig node imports its text"), Imported.ImportTextItem(Buffer, PPF_None, nullptr, GLog));
			TestEqual(TEXT("The Control Rig node leaves the buffer after its text"), FString(Buffer), FString(Trailer));
		}

		{
			FUAFControlRigModifierDesc Source;
			FString Text;
			FUAFControlRigModifierDesc::StaticStruct()->ExportText(Text, &Source, &Source, nullptr, PPF_None, nullptr);
			Text += Trailer;

			FUAFControlRigModifierDesc Imported;
			const TCHAR* Buffer = *Text;
			TestTrue(TEXT("The Control Rig Modifier node imports its text"), Imported.ImportTextItem(Buffer, PPF_None, nullptr, GLog));
			TestEqual(TEXT("The Control Rig Modifier node leaves the buffer after its text"), FString(Buffer), FString(Trailer));
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_UpdateFollowsARigCompile, "Animation.UAF.AnimNode.ControlRig.Update.FollowsARigCompile", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A compile that adds a variable to a rig asset replaces the variable storage of every rig instance in
	// place, without reinstancing, and frees the old storage. The next update must write the bound values
	// into the new storage. It wrote through pointers into the freed storage instead, which crashed the
	// editor when a rig was compiled during PIE (UE-400792).
	bool FControlRigNode_UpdateFollowsARigCompile::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset(
		{
			MakeVariable(SpeedName, RigVMTypeUtils::FloatType),
			MakeVariable(OffsetName, RigVMTypeUtils::GetUniqueStructTypeName(TBaseStructure<FVector>::Get()), TBaseStructure<FVector>::Get()),
			MakeVariable(ModeName, RigVMTypeUtils::CPPTypeFromEnum(StaticEnum<ERigControlType>()), StaticEnum<ERigControlType>()),
		});

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(MakeReference(Asset));

		FBindableFloat* SpeedBinding = FindBinding<FBindableFloat>(GetInputBindings(Desc), SpeedName);
		FBindableVector* OffsetBinding = FindBinding<FBindableVector>(GetInputBindings(Desc), OffsetName);
		FBindableEnum* ModeBinding = FindBinding<FBindableEnum>(GetInputBindings(Desc), ModeName);
		if (!TestNotNull(TEXT("The float variable has a binding"), SpeedBinding)
			|| !TestNotNull(TEXT("The vector variable has a binding"), OffsetBinding)
			|| !TestNotNull(TEXT("The enum variable has a binding"), ModeBinding))
		{
			return false;
		}

		// The vector takes the struct path, which is where the crash happened. The enum checks that the
		// node's cached property counts as the same type as the rig variable, which the node requires
		constexpr float BoundSpeed = 5.0f;
		const FVector BoundOffset(1.0, 2.0, 3.0);
		constexpr ERigControlType BoundMode = ERigControlType::Transform;
		SpeedBinding->SetConstantValue(BoundSpeed);
		OffsetBinding->SetConstantValue(BoundOffset);
		ModeBinding->SetConstantValue(BoundMode);
		Desc.Refresh();

		const TArray<FName>& ExposedNames = GetExposedVariableNames(Desc);
		if (!TestTrue(TEXT("The changed constants expose every variable"), ExposedNames.Contains(SpeedName) && ExposedNames.Contains(OffsetName) && ExposedNames.Contains(ModeName)))
		{
			return false;
		}

		const FName HostPackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("/Temp/UAFControlRigNodeTest_FollowsARigCompile"));
		TStrongObjectPtr<UPackage> HostObject(CreatePackage(*HostPackageName.ToString()));
		FUAFAssetInstance AssetInstance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Node;

		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, 0.0f);

			Node = Desc.CreateInstance(Context);

			const TStrongObjectPtr<UControlRig> ControlRig(FindControlRigOuteredTo(HostObject.Get()));
			if (TestTrue(TEXT("The node creates a rig instance"), ControlRig.IsValid()))
			{
				FUAFControlRig* ControlRigNode = static_cast<FUAFControlRig*>(Node.GetReference());
				ControlRigNode->PreUpdate(Context);

				// Do what a compile through the rig editor does to the asset and to its instances. The instance
				// frees its old storage when it takes the new one
				GetReflectedMember<FRigVMPropertyBag>(*URigVMRuntimeAsset::StaticClass(), Asset.Get(), TEXT("Variables")).AddProperties({ MakeVariable(AddedName, RigVMTypeUtils::FloatType) });
				ControlRig->CopyExternalVariableDefaultValuesFromCDO();

				ControlRigNode->PreUpdate(Context);

				const FRigVMExternalVariable SpeedVariable = ControlRig->GetPublicVariableByName(SpeedName);
				if (TestTrue(TEXT("The compiled rig still has the float variable"), SpeedVariable.IsValid() && SpeedVariable.GetMemory() != nullptr))
				{
					TestEqual(TEXT("The update writes the bound float into the new storage"), *reinterpret_cast<const float*>(SpeedVariable.GetMemory()), BoundSpeed);
				}

				const FRigVMExternalVariable OffsetVariable = ControlRig->GetPublicVariableByName(OffsetName);
				if (TestTrue(TEXT("The compiled rig still has the vector variable"), OffsetVariable.IsValid() && OffsetVariable.GetMemory() != nullptr))
				{
					TestEqual(TEXT("The update writes the bound vector into the new storage"), *reinterpret_cast<const FVector*>(OffsetVariable.GetMemory()), BoundOffset);
				}

				const FRigVMExternalVariable ModeVariable = ControlRig->GetPublicVariableByName(ModeName);
				if (TestTrue(TEXT("The compiled rig still has the enum variable"), ModeVariable.IsValid() && ModeVariable.GetMemory() != nullptr))
				{
					TestTrue(TEXT("The update writes the bound enum into the new storage"), *reinterpret_cast<const ERigControlType*>(ModeVariable.GetMemory()) == BoundMode);
				}
			}
		}

		// A node must be destroyed inside a live update context
		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, 0.0f);
			Node = nullptr;
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_UpdateSkipsAVariableWhoseTypeChanged, "Animation.UAF.AnimNode.ControlRig.Update.SkipsAVariableWhoseTypeChanged", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A compile can change the type of an exposed variable before the descriptor refreshes. The node's
	// cached value then has the old type, and copying it into the new, smaller variable writes past the
	// variable. The update must leave that variable alone until the descriptor catches up.
	bool FControlRigNode_UpdateSkipsAVariableWhoseTypeChanged::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset(
		{
			MakeVariable(OffsetName, RigVMTypeUtils::GetUniqueStructTypeName(TBaseStructure<FVector>::Get()), TBaseStructure<FVector>::Get()),
		});

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(MakeReference(Asset));

		FBindableVector* OffsetBinding = FindBinding<FBindableVector>(GetInputBindings(Desc), OffsetName);
		if (!TestNotNull(TEXT("The vector variable has a binding"), OffsetBinding))
		{
			return false;
		}

		OffsetBinding->SetConstantValue(FVector(1.0, 2.0, 3.0));
		Desc.Refresh();

		if (!TestTrue(TEXT("The changed constant exposes the variable"), GetExposedVariableNames(Desc).Contains(OffsetName)))
		{
			return false;
		}

		const FName HostPackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("/Temp/UAFControlRigNodeTest_SkipsAVariableWhoseTypeChanged"));
		TStrongObjectPtr<UPackage> HostObject(CreatePackage(*HostPackageName.ToString()));
		FUAFAssetInstance AssetInstance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Node;

		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, 0.0f);

			Node = Desc.CreateInstance(Context);

			const TStrongObjectPtr<UControlRig> ControlRig(FindControlRigOuteredTo(HostObject.Get()));
			if (TestTrue(TEXT("The node creates a rig instance"), ControlRig.IsValid()))
			{
				FUAFControlRig* ControlRigNode = static_cast<FUAFControlRig*>(Node.GetReference());
				ControlRigNode->PreUpdate(Context);

				// Compile the asset with the variable changed to a smaller struct. The descriptor is not refreshed
				FRigVMPropertyBag& AssetVariables = GetReflectedMember<FRigVMPropertyBag>(*URigVMRuntimeAsset::StaticClass(), Asset.Get(), TEXT("Variables"));
				AssetVariables.RemovePropertyByName(OffsetName);
				AssetVariables.AddProperties({ MakeVariable(OffsetName, RigVMTypeUtils::GetUniqueStructTypeName(TBaseStructure<FVector2D>::Get()), TBaseStructure<FVector2D>::Get()) });
				ControlRig->CopyExternalVariableDefaultValuesFromCDO();

				ControlRigNode->PreUpdate(Context);

				const FRigVMExternalVariable OffsetVariable = ControlRig->GetPublicVariableByName(OffsetName);
				if (TestTrue(TEXT("The compiled rig has the retyped variable"), OffsetVariable.IsValid() && OffsetVariable.GetMemory() != nullptr && OffsetVariable.GetCPPTypeObject() == TBaseStructure<FVector2D>::Get()))
				{
					TestEqual(TEXT("The update does not copy the old type into the retyped variable"), *reinterpret_cast<const FVector2D*>(OffsetVariable.GetMemory()), FVector2D::ZeroVector);
				}
			}
		}

		// A node must be destroyed inside a live update context
		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, 0.0f);
			Node = nullptr;
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_UpdateSkipsAVariableTheRigRemoved, "Animation.UAF.AnimNode.ControlRig.Update.SkipsAVariableTheRigRemoved", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A compile can remove an exposed variable before the descriptor refreshes. The update must skip that
	// variable and still write the others into the new storage.
	bool FControlRigNode_UpdateSkipsAVariableTheRigRemoved::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset(
		{
			MakeVariable(SpeedName, RigVMTypeUtils::FloatType),
			MakeVariable(OffsetName, RigVMTypeUtils::GetUniqueStructTypeName(TBaseStructure<FVector>::Get()), TBaseStructure<FVector>::Get()),
		});

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(MakeReference(Asset));

		FBindableFloat* SpeedBinding = FindBinding<FBindableFloat>(GetInputBindings(Desc), SpeedName);
		FBindableVector* OffsetBinding = FindBinding<FBindableVector>(GetInputBindings(Desc), OffsetName);
		if (!TestNotNull(TEXT("The float variable has a binding"), SpeedBinding) || !TestNotNull(TEXT("The vector variable has a binding"), OffsetBinding))
		{
			return false;
		}

		constexpr float BoundSpeed = 5.0f;
		SpeedBinding->SetConstantValue(BoundSpeed);
		OffsetBinding->SetConstantValue(FVector(1.0, 2.0, 3.0));
		Desc.Refresh();

		if (!TestTrue(TEXT("The changed constants expose both variables"), GetExposedVariableNames(Desc).Contains(SpeedName) && GetExposedVariableNames(Desc).Contains(OffsetName)))
		{
			return false;
		}

		const FName HostPackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("/Temp/UAFControlRigNodeTest_SkipsAVariableTheRigRemoved"));
		TStrongObjectPtr<UPackage> HostObject(CreatePackage(*HostPackageName.ToString()));
		FUAFAssetInstance AssetInstance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Node;

		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, 0.0f);

			Node = Desc.CreateInstance(Context);

			const TStrongObjectPtr<UControlRig> ControlRig(FindControlRigOuteredTo(HostObject.Get()));
			if (TestTrue(TEXT("The node creates a rig instance"), ControlRig.IsValid()))
			{
				FUAFControlRig* ControlRigNode = static_cast<FUAFControlRig*>(Node.GetReference());
				ControlRigNode->PreUpdate(Context);

				// Compile the asset without the vector variable. The descriptor is not refreshed
				GetReflectedMember<FRigVMPropertyBag>(*URigVMRuntimeAsset::StaticClass(), Asset.Get(), TEXT("Variables")).RemovePropertyByName(OffsetName);
				ControlRig->CopyExternalVariableDefaultValuesFromCDO();

				ControlRigNode->PreUpdate(Context);

				TestFalse(TEXT("The compiled rig no longer has the vector variable"), ControlRig->GetPublicVariableByName(OffsetName).IsValid());

				const FRigVMExternalVariable SpeedVariable = ControlRig->GetPublicVariableByName(SpeedName);
				if (TestTrue(TEXT("The compiled rig still has the float variable"), SpeedVariable.IsValid() && SpeedVariable.GetMemory() != nullptr))
				{
					TestEqual(TEXT("The update still writes the remaining bound float"), *reinterpret_cast<const float*>(SpeedVariable.GetMemory()), BoundSpeed);
				}
			}
		}

		// A node must be destroyed inside a live update context
		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, 0.0f);
			Node = nullptr;
		}

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_RefreshBindsArrayVariablesAsContainers, "Animation.UAF.AnimNode.ControlRig.Refresh.BindsArrayVariablesAsContainers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A refresh must bind each public array variable with a container of the variable's own array type, and
	// give it an array default the rig mappings accept. A class array gets no binding, like a class variable.
	bool FControlRigNode_RefreshBindsArrayVariablesAsContainers::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset(
		{
			MakeArrayVariable(WeightsName, RigVMTypeUtils::FloatType),
			MakeArrayVariable(PointsName, RigVMTypeUtils::GetUniqueStructTypeName(TBaseStructure<FVector>::Get()), TBaseStructure<FVector>::Get()),
			MakeArrayVariable(TargetsName, RigVMTypeUtils::CPPTypeFromObject(UObject::StaticClass()), UObject::StaticClass()),
			MakeArrayVariable(ModesName, RigVMTypeUtils::CPPTypeFromEnum(StaticEnum<ERigControlType>()), StaticEnum<ERigControlType>()),
			MakeArrayVariable(ClassesName, RigVMTypeUtils::CPPTypeFromObject(UClass::StaticClass()), UClass::StaticClass()),
		});

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(MakeReference(Asset));

		const FInstancedPropertyBag& Bindings = GetInputBindings(Desc);
		const FInstancedPropertyBag& Defaults = GetInputDefaults(Desc);

		struct FExpectedArray
		{
			FName Name;
			FAnimNextParamType Type;
		};
		const FExpectedArray ExpectedArrays[] =
		{
			{ WeightsName, FAnimNextParamType::GetType<TArray<float>>() },
			{ PointsName, FAnimNextParamType::GetType<TArray<FVector>>() },
			{ TargetsName, FAnimNextParamType::GetType<TArray<TObjectPtr<UObject>>>() },
			{ ModesName, FAnimNextParamType::GetType<TArray<ERigControlType>>() },
		};

		for (const FExpectedArray& Expected : ExpectedArrays)
		{
			const FString ArrayName = Expected.Name.ToString();
			TestTrue(FString::Printf(TEXT("The %s array gets a container binding"), *ArrayName), GetBindingType(Bindings, Expected.Name) == FBindableContainer::StaticStruct());

			const FBindableContainer* ArrayBinding = FindBinding<FBindableContainer>(Bindings, Expected.Name);
			TestTrue(FString::Printf(TEXT("The %s container holds the variable's array type"), *ArrayName), ArrayBinding != nullptr && ArrayBinding->GetValueType() == Expected.Type);
			TestTrue(FString::Printf(TEXT("The %s container has a constant of that type"), *ArrayName), ArrayBinding != nullptr && ArrayBinding->GetValueProperty() != nullptr);

			// The rig mappings ensure on a type mismatch between the default and the rig variable
			const FPropertyBagPropertyDesc* ArrayDefault = Defaults.FindPropertyDescByName(Expected.Name);
			const FProperty* RigProperty = FindRigVariableProperty(Asset, Expected.Name);
			TestTrue(FString::Printf(TEXT("The %s default is an array"), *ArrayName), ArrayDefault != nullptr && ArrayDefault->ContainerTypes.GetFirstContainerType() == EPropertyBagContainerType::Array);
			TestTrue(FString::Printf(TEXT("The %s default has the rig variable's type"), *ArrayName),
				ArrayDefault != nullptr && ArrayDefault->CachedProperty != nullptr && RigProperty != nullptr && ArrayDefault->CachedProperty->SameType(RigProperty));
		}

		TestTrue(TEXT("A class array gets no binding"), GetBindingType(Bindings, ClassesName) == nullptr);
		TestTrue(TEXT("A class array gets no default"), Defaults.FindPropertyDescByName(ClassesName) == nullptr);
		TestTrue(TEXT("A fresh container overrides nothing, so no variable is exposed"), GetExposedVariableNames(Desc).IsEmpty());
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_RefreshExposesAChangedArrayConstant, "Animation.UAF.AnimNode.ControlRig.Refresh.ExposesAChangedArrayConstant", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A container constant lives in a bag rather than a ConstantValue member, so the refresh needs its own
	// comparison against the array default. It must also keep the authored array.
	bool FControlRigNode_RefreshExposesAChangedArrayConstant::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset(
		{
			MakeArrayVariable(WeightsName, RigVMTypeUtils::FloatType),
			MakeArrayVariable(PointsName, RigVMTypeUtils::GetUniqueStructTypeName(TBaseStructure<FVector>::Get()), TBaseStructure<FVector>::Get()),
		});

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(MakeReference(Asset));

		FBindableContainer* WeightsBinding = FindBinding<FBindableContainer>(GetInputBindings(Desc), WeightsName);
		if (!TestNotNull(TEXT("The float array has a container binding"), WeightsBinding))
		{
			return false;
		}

		const TArray<float> AuthoredWeights = { 1.0f, 2.0f };
		WeightsBinding->SetConstantValue(AuthoredWeights);
		Desc.Refresh();

		TestTrue(TEXT("A changed array constant exposes its variable"), GetExposedVariableNames(Desc).Contains(WeightsName));
		TestFalse(TEXT("An unchanged array constant does not expose its variable"), GetExposedVariableNames(Desc).Contains(PointsName));

		const FBindableContainer* RefreshedWeightsBinding = FindBinding<FBindableContainer>(GetInputBindings(Desc), WeightsName);
		const TArray<float>* RefreshedWeights = RefreshedWeightsBinding != nullptr ? RefreshedWeightsBinding->GetConstantValuePtr<TArray<float>>() : nullptr;
		TestTrue(TEXT("A refresh keeps the authored array"), RefreshedWeights != nullptr && *RefreshedWeights == AuthoredWeights);
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_RefreshRetypesContainerWhenRigElementTypeChanges, "Animation.UAF.AnimNode.ControlRig.Refresh.RetypesContainerWhenRigElementTypeChanges", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// A rig can change an array variable's element type while the binding stays a container. The refresh
	// must redeclare the container, convert its constant, and keep exposing it.
	bool FControlRigNode_RefreshRetypesContainerWhenRigElementTypeChanges::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UControlRigRuntimeAsset> FloatAsset = MakeRigAsset(
		{
			MakeArrayVariable(WeightsName, RigVMTypeUtils::FloatType),
		});

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(MakeReference(FloatAsset));

		FBindableContainer* WeightsBinding = FindBinding<FBindableContainer>(GetInputBindings(Desc), WeightsName);
		if (!TestNotNull(TEXT("The float array has a container binding"), WeightsBinding))
		{
			return false;
		}

		WeightsBinding->SetConstantValue(TArray<float>{ 1.0f, 2.0f });

		const TStrongObjectPtr<UControlRigRuntimeAsset> DoubleAsset = MakeRigAsset(
		{
			MakeArrayVariable(WeightsName, RigVMTypeUtils::DoubleType),
		});
		Desc.SetControlRigReference(MakeReference(DoubleAsset));

		const FBindableContainer* RetypedBinding = FindBinding<FBindableContainer>(GetInputBindings(Desc), WeightsName);
		if (!TestNotNull(TEXT("The retyped array keeps a container binding"), RetypedBinding))
		{
			return false;
		}

		TestTrue(TEXT("The container takes the rig's new array type"), RetypedBinding->GetValueType() == FAnimNextParamType::GetType<TArray<double>>());

		const TArray<double>* ConvertedWeights = RetypedBinding->GetConstantValuePtr<TArray<double>>();
		TestTrue(TEXT("The constant converts into the new element type"), ConvertedWeights != nullptr && *ConvertedWeights == TArray<double>{ 1.0, 2.0 });
		TestTrue(TEXT("A converted non-empty constant stays exposed by the refresh that retyped it"), GetExposedVariableNames(Desc).Contains(WeightsName));

		const FPropertyBagPropertyDesc* WeightsDefault = GetInputDefaults(Desc).FindPropertyDescByName(WeightsName);
		TestTrue(TEXT("The default takes the rig's new element type"), WeightsDefault != nullptr && WeightsDefault->ValueType == EPropertyBagPropertyType::Double);

		Desc.Refresh();
		TestTrue(TEXT("The next refresh keeps exposing the converted constant"), GetExposedVariableNames(Desc).Contains(WeightsName));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigNode_UpdateWritesABoundArrayConstantIntoTheRig, "Animation.UAF.AnimNode.ControlRig.Update.WritesABoundArrayConstantIntoTheRig", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// The first update resolves every container into the cached array, and the rig mappings must then copy
	// that whole array into the rig variable it overrides.
	bool FControlRigNode_UpdateWritesABoundArrayConstantIntoTheRig::RunTest(const FString& InParameters)
	{
		const TStrongObjectPtr<UControlRigRuntimeAsset> Asset = MakeRigAsset(
		{
			MakeArrayVariable(WeightsName, RigVMTypeUtils::FloatType),
		});

		FUAFControlRigDesc Desc;
		Desc.SetControlRigReference(MakeReference(Asset));

		FBindableContainer* WeightsBinding = FindBinding<FBindableContainer>(GetInputBindings(Desc), WeightsName);
		if (!TestNotNull(TEXT("The float array has a container binding"), WeightsBinding))
		{
			return false;
		}

		const TArray<float> BoundWeights = { 0.25f, 0.5f, 0.75f };
		WeightsBinding->SetConstantValue(BoundWeights);
		Desc.Refresh();

		if (!TestTrue(TEXT("The changed array constant exposes the variable"), GetExposedVariableNames(Desc).Contains(WeightsName)))
		{
			return false;
		}

		// A unique package per run, see UpdateWritesABoundConstantIntoTheRig
		const FName HostPackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("/Temp/UAFControlRigNodeTest_WritesABoundArrayConstant"));
		TStrongObjectPtr<UPackage> HostObject(CreatePackage(*HostPackageName.ToString()));
		FUAFAssetInstance AssetInstance;
		FUAFAnimNodeReferenceCollector GCReferences;
		FUAFAnimNodePtr Node;

		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, 0.0f);

			Node = Desc.CreateInstance(Context);
			UControlRig* ControlRig = FindControlRigOuteredTo(HostObject.Get());
			if (TestNotNull(TEXT("The node creates a rig instance"), ControlRig))
			{
				static_cast<FUAFControlRig*>(Node.GetReference())->PreUpdate(Context);

				const FRigVMExternalVariable WeightsVariable = ControlRig->GetPublicVariableByName(WeightsName);
				if (TestTrue(TEXT("The rig instance has the array variable"), WeightsVariable.IsValid() && WeightsVariable.GetMemory() != nullptr))
				{
					TestTrue(TEXT("The update writes the bound array into the rig"), *reinterpret_cast<const TArray<float>*>(WeightsVariable.GetMemory()) == BoundWeights);
				}
			}
		}

		// A node must be destroyed inside a live update context
		{
			FUAFAnimGraphUpdateContext Context(HostObject.Get(), &AssetInstance, GCReferences, 0.0f);
			Node = nullptr;
		}

		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
