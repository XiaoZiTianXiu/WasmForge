// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"
#include "AnimNextRigVMAsset.h"
#include "BindableValue/UAFBindableOutputTypes.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAFAssetInstance.h"
#include "Script/UAFRigVMComponent.h"
#include "RigVMCore/RigVM.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/VariableOverridesCollection.h"
#include "InstanceTaskContext.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModuleInstance.h"
#include "Variables/UAFInputVariableReference.h"
#include "Variables/UAFOutputVariableContext.h"
#include "Variables/UAFOutputVariableReference.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Misc/FeedbackContext.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "EngineLogs.h"
#include "UAFTestVars.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{

struct FOutputBindingTestFixture
{
	template<typename AssetType = UUAFSharedVariables>
	static AssetType* CreateAsset(EUAFVariableScope Scope = EUAFVariableScope::Internal)
	{
		AssetType* Asset = NewObject<AssetType>();
		FInstancedPropertyBag& Bag = Scope == EUAFVariableScope::Output ? Asset->OutputVariableDefaults
			: Scope == EUAFVariableScope::Input ? Asset->InputVariableDefaults : Asset->VariableDefaults;
		Bag.AddProperties({
			FPropertyBagPropertyDesc(TEXT("Value"), EPropertyBagPropertyType::Float),
			FPropertyBagPropertyDesc(TEXT("Position"), EPropertyBagPropertyType::Struct, TBaseStructure<FVector>::Get()),
		});
		Bag.SetValueFloat("Value", 5.0f);
		Bag.SetValueStruct("Position", FVector(2.0, 3.0, 4.0));
		Asset->VariableScopes.Add(TEXT("Value"), Scope);
		Asset->VariableScopes.Add(TEXT("Position"), Scope);
		Asset->RebuildVariableNameIndex();
		return Asset;
	}

	static TUniquePtr<FUAFAssetInstance> CreateInstance(UUAFSharedVariables* Asset, UUAFSharedVariables* Reference = nullptr, const TSharedPtr<const FVariableOverridesCollection>& InOverrides = nullptr)
	{
		if (Reference)
		{
			Asset->ReferencedVariableAssets.Add(Reference);
		}
		TUniquePtr<FUAFAssetInstance> Instance = MakeUnique<FUAFAssetInstance>(FUAFAssetInstance::StaticStruct());
		Instance->Asset = Asset;
		Instance->InitializeVariables(InOverrides);
		return Instance;
	}

	static UUAFSharedVariables* CreateTypedAsset()
	{
		UUAFSharedVariables* Asset = NewObject<UUAFSharedVariables>();
		Asset->VariableDefaults.AddProperties({
			FPropertyBagPropertyDesc(TEXT("Mode"), EPropertyBagPropertyType::Enum, StaticEnum<EUAFTestEnum>()),
			FPropertyBagPropertyDesc(TEXT("Target"), EPropertyBagPropertyType::Object, UUAFRigVMAsset::StaticClass()),
			FPropertyBagPropertyDesc(TEXT("Position"), EPropertyBagPropertyType::Struct, TBaseStructure<FVector>::Get()),
		});
		for (const FName Name : { FName("Mode"), FName("Target"), FName("Position") })
		{
			Asset->VariableScopes.Add(Name, EUAFVariableScope::Internal);
		}
		Asset->RebuildVariableNameIndex();
		return Asset;
	}

	static UUAFSharedVariables* CreateWideEnumAsset()
	{
		UUAFSharedVariables* Asset = NewObject<UUAFSharedVariables>();
		Asset->VariableDefaults.AddProperties({
			FPropertyBagPropertyDesc(TEXT("Wide"), EPropertyBagPropertyType::Struct, FUAFWideEnumStruct::StaticStruct()),
		});
		Asset->VariableScopes.Add(TEXT("Wide"), EUAFVariableScope::Internal);
		Asset->RebuildVariableNameIndex();
		return Asset;
	}

	static void InitHosted(FUAFAssetInstance& InInstance, UUAFRigVMAsset* InAsset, const TSharedPtr<FUAFAssetInstance>& InHost)
	{
		InInstance.Asset = InAsset;
		InInstance.HostInstance = InHost.Get();
		InInstance.InitializeVariables();
	}

	static void Reinitialize(FUAFAssetInstance& InInstance)
	{
		InInstance.InitializeVariables();
	}

	static void SetInputPosition(UUAFRigVMAsset* InAsset, const FVector& InPosition)
	{
		InAsset->InputVariableDefaults.SetValueStruct("Position", InPosition);
	}

	static void SetInputContext(FAnimNextModuleInstance& InInstance, const TSharedPtr<FUAFInputVariableContext>& InInputs)
	{
		InInstance.InputVariableContext = InInputs;
	}

	static TUniquePtr<FAnimNextModuleInstance> CreateModule(EUAFVariableScope InScope)
	{
		UUAFSystem* System = CreateAsset<UUAFSystem>(InScope);
		TUniquePtr<FAnimNextModuleInstance> Instance = MakeUnique<FAnimNextModuleInstance>(System, EAnimNextModuleInitMethod::None);
		Instance->InitializeVariables();
		return Instance;
	}

	static void BindExternals(
		FUAFRigVMEntry& OutEntry,
		UUAFRigVMAsset* InAsset,
		const TSharedPtr<FUAFInputVariableContext>& InInputs,
		const TSharedPtr<FUAFOutputVariableContext>& InOutputs)
	{
		InAsset->RigVM = NewObject<URigVM>();
		InAsset->RigVM->SetExternalVariableDefs(InAsset->GetExternalVariablesImpl(false));
		FUAFRigVMComponent::InitEntry(OutEntry, InAsset, {}, 0, InInputs, InOutputs);
	}

	static EPropertyBagResult ReadOutput(
		FAnimNextModuleInstance& InInstance,
		const FAnimNextVariableReference& InReference,
		TFunctionRef<void(TConstArrayView<uint8>)> InFunction)
	{
		return InInstance.ReadOutputVariable(FUAFOutputVariableReference(InReference), FAnimNextParamType::GetType<float>(), InFunction);
	}

	static EPropertyBagResult DebugRead(
		FAnimNextModuleInstance& InInstance,
		const FAnimNextVariableReference& InReference,
		TFunctionRef<void(TConstArrayView<uint8>)> InFunction)
	{
		return InInstance.DebugReadInternalVariable(InReference, FAnimNextParamType::GetType<float>(), InFunction);
	}

	static EPropertyBagResult DebugWrite(
		FAnimNextModuleInstance& InInstance,
		const FAnimNextVariableReference& InReference,
		TFunctionRef<void(TArrayView<uint8>)> InFunction)
	{
		return InInstance.DebugWriteInternalVariable(InReference, FAnimNextParamType::GetType<float>(), InFunction);
	}

	static FUAFOutputPropertyBinding Bind(UUAFSharedVariables* Asset, FName Name, const TCHAR* Path = TEXT(""))
	{
		FUAFOutputPropertyBinding Binding;
		Binding.TargetVariable = FAnimNextVariableReference::FromNameUnqualified(Name, Asset);
		if (*Path)
		{
			Binding.TargetType = EUAFBindingTargetType::SubProperty;
			Binding.SubPropertyPath.FromString(Path);
		}
		return Binding;
	}
};

TEST_CASE("OutputBinding::WholeWritesMatchVariableSetter", "[UAF][unit][MustPass]")
{
	for (EUAFVariableScope Scope : { EUAFVariableScope::Internal, EUAFVariableScope::Local, EUAFVariableScope::Input, EUAFVariableScope::Output })
	{
		CAPTURE(Scope);
		UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateAsset(Scope);
		TUniquePtr<FUAFAssetInstance> Instance = FOutputBindingTestFixture::CreateInstance(Asset);
		const FUAFOutputPropertyBinding Binding = FOutputBindingTestFixture::Bind(Asset, "Value");
		FBindableOutputDouble Writer;
		CHECK_FALSE(Writer.SetValue(Instance.Get(), 13.5));
		Writer.SetBinding(Binding);
		CHECK_FALSE(Writer.SetValue(nullptr, 13.5));
		const EPropertyBagResult DirectResult = Instance->SetVariable(Binding.TargetVariable, 12.5);
		CHECK(Writer.SetValue(Instance.Get(), 13.5) == (DirectResult == EPropertyBagResult::Success));
		float Value = 0.0f;
		REQUIRE(Instance->GetVariable(Binding.TargetVariable, Value) == EPropertyBagResult::Success);
		CHECK(Value == (Scope == EUAFVariableScope::Input ? 5.0f : 13.5f));

		FBindableOutputName WrongType;
		WrongType.SetBinding(Binding);
		CHECK_FALSE(WrongType.SetValue(Instance.Get(), FName("WrongType")));
		float AfterFailure = 0.0f;
		REQUIRE(Instance->GetVariable(Binding.TargetVariable, AfterFailure) == EPropertyBagResult::Success);
		CHECK(AfterFailure == Value);
	}
}

TEST_CASE("OutputBinding::InstanceOverridesOnlyReachInternalAndLocal", "[UAF][unit][MustPass]")
{
	for (EUAFVariableScope Scope : { EUAFVariableScope::Input, EUAFVariableScope::Output, EUAFVariableScope::Internal, EUAFVariableScope::Local })
	{
		CAPTURE(Scope);
		UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateAsset(Scope);
		float OverrideValue = 39.0f;
		TSharedPtr<FVariableOverridesCollection> Overrides = MakeShared<FVariableOverridesCollection>();
		TArray<FVariableOverrides::FOverride> Values;
		Values.Emplace("Value", FAnimNextParamType::GetType<float>(), reinterpret_cast<uint8*>(&OverrideValue));
		Overrides->Collection.Emplace(Asset, MoveTemp(Values));
		TUniquePtr<FUAFAssetInstance> Instance;
		{
			// Input and Output overrides are rejected with an expected error
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogAnimation, ELogVerbosity::Fatal);
			Instance = FOutputBindingTestFixture::CreateInstance(Asset, nullptr, Overrides);
		}
		const FAnimNextVariableReference Reference = FAnimNextVariableReference::FromNameUnqualified("Value", Asset);
		float Value = 0.0f;
		REQUIRE(Instance->GetVariable(Reference, Value) == EPropertyBagResult::Success);
		const bool bUsesOverride = Scope == EUAFVariableScope::Internal || Scope == EUAFVariableScope::Local;
		CHECK(Value == (bUsesOverride ? OverrideValue : 5.0f));
		if (Scope != EUAFVariableScope::Input)
		{
			REQUIRE(Instance->SetVariable(Reference, 41.0f) == EPropertyBagResult::Success);
			CHECK(OverrideValue == (bUsesOverride ? 41.0f : 39.0f));
		}
	}
}

TEST_CASE("OutputBinding::InputAndForeignLocalAreRejected", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* InputAsset = FOutputBindingTestFixture::CreateAsset(EUAFVariableScope::Input);
	TUniquePtr<FUAFAssetInstance> InputInstance = FOutputBindingTestFixture::CreateInstance(InputAsset);
	FBindableOutputFloat Writer;
	Writer.SetBinding(FOutputBindingTestFixture::Bind(InputAsset, TEXT("Value")));
	CHECK_FALSE(Writer.SetValue(InputInstance.Get(), 99.0f));

	UUAFSharedVariables* Owner = FOutputBindingTestFixture::CreateAsset();
	UUAFSharedVariables* PrivateProvider = FOutputBindingTestFixture::CreateAsset(EUAFVariableScope::Local);
	TUniquePtr<FUAFAssetInstance> Referencer = FOutputBindingTestFixture::CreateInstance(Owner, PrivateProvider);
	Writer.SetBinding(FOutputBindingTestFixture::Bind(PrivateProvider, TEXT("Value")));
	CHECK_FALSE(Writer.SetValue(Referencer.Get(), 99.0f));
}

TEST_CASE("OutputBinding::DebugAccessOnlyReachesInternalAndLocal", "[UAF][unit][MustPass]")
{
	for (EUAFVariableScope Scope : { EUAFVariableScope::Input, EUAFVariableScope::Output, EUAFVariableScope::Internal, EUAFVariableScope::Local })
	{
		CAPTURE(Scope);
		TUniquePtr<FAnimNextModuleInstance> Instance = FOutputBindingTestFixture::CreateModule(Scope);
		const FAnimNextVariableReference Reference = FAnimNextVariableReference::FromNameUnqualified("Value", Instance->GetSystem());
		const bool bInternalAccess = Scope == EUAFVariableScope::Internal || Scope == EUAFVariableScope::Local;
		const EPropertyBagResult ExpectedResult = bInternalAccess ? EPropertyBagResult::Success : EPropertyBagResult::PropertyNotFound;

		float Value = 0.0f;
		REQUIRE(Instance->GetVariable(Reference, Value) == EPropertyBagResult::Success);
		CHECK(Value == 5.0f);

		bool bReadCalled = false;
		Value = -1.0f;
		CHECK(FOutputBindingTestFixture::DebugRead(*Instance, Reference, [&bReadCalled, &Value](TConstArrayView<uint8> Memory)
		{
			bReadCalled = true;
			Value = *reinterpret_cast<const float*>(Memory.GetData());
		}) == ExpectedResult);
		CHECK(bReadCalled == bInternalAccess);
		CHECK(Value == (bInternalAccess ? 5.0f : -1.0f));

		bool bWriteCalled = false;
		CHECK(FOutputBindingTestFixture::DebugWrite(*Instance, Reference, [&bWriteCalled](TArrayView<uint8> Memory)
		{
			bWriteCalled = true;
			*reinterpret_cast<float*>(Memory.GetData()) = 9.0f;
		}) == ExpectedResult);
		CHECK(bWriteCalled == bInternalAccess);
		REQUIRE(Instance->GetVariable(Reference, Value) == EPropertyBagResult::Success);
		CHECK(Value == (bInternalAccess ? 9.0f : 5.0f));
	}
}

TEST_CASE("OutputBinding::VariableAccessRoutesByScope", "[UAF][unit][MustPass]")
{
	for (EUAFVariableScope Scope : { EUAFVariableScope::Input, EUAFVariableScope::Output, EUAFVariableScope::Internal, EUAFVariableScope::Local })
	{
		CAPTURE(Scope);
		UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateAsset(Scope);
		TUniquePtr<FUAFAssetInstance> Instance = FOutputBindingTestFixture::CreateInstance(Asset);
		const FAnimNextVariableReference Reference = FAnimNextVariableReference::FromNameUnqualified("Value", Asset);
		const bool bWritable = Scope != EUAFVariableScope::Input;
		const EPropertyBagResult ExpectedResult = bWritable ? EPropertyBagResult::Success : EPropertyBagResult::PropertyNotFound;

		float Value = 0.0f;
		REQUIRE(Instance->GetVariable(Reference, Value) == EPropertyBagResult::Success);
		CHECK(Value == 5.0f);
		CHECK(Instance->SetVariable(Reference, 12.5) == ExpectedResult);
		REQUIRE(Instance->GetVariable(Reference, Value) == EPropertyBagResult::Success);
		CHECK(Value == (bWritable ? 12.5f : 5.0f));

		bool bAccessCalled = false;
		CHECK(Instance->AccessVariable<float>(Reference, [&bAccessCalled](float& InValue)
		{
			bAccessCalled = true;
			InValue = 17.0f;
		}) == ExpectedResult);
		CHECK(bAccessCalled == bWritable);

		const EPropertyBagResult ExpectedTypeResult = bWritable ? EPropertyBagResult::TypeMismatch : EPropertyBagResult::PropertyNotFound;
		CHECK(Instance->AccessVariable<double>(Reference, [](double&)
		{
			FAIL("Mismatched mutable access must not invoke its callback");
		}) == ExpectedTypeResult);
		CHECK(Instance->SetVariable(Reference, FString(TEXT("Wrong type"))) == ExpectedTypeResult);

		bool bPropertyAccessCalled = false;
		CHECK(Instance->AccessVariableProperty(Reference, [&bPropertyAccessCalled](const FProperty*, TArrayView<uint8> Memory)
		{
			bPropertyAccessCalled = true;
			*reinterpret_cast<float*>(Memory.GetData()) = 23.0f;
		}) == ExpectedResult);
		CHECK(bPropertyAccessCalled == bWritable);
		REQUIRE(Instance->GetVariable(Reference, Value) == EPropertyBagResult::Success);
		CHECK(Value == (bWritable ? 23.0f : 5.0f));
	}
}

TEST_CASE("OutputBinding::RigVMContextBindingKeepsWritableMemoryOffDefaults", "[UAF][unit][MustPass]")
{
	for (EUAFVariableScope Scope : { EUAFVariableScope::Input, EUAFVariableScope::Output })
	{
		CAPTURE(Scope);
		UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateAsset(Scope);
		FUAFRigVMEntry NoContext;
		{
			// Output variables without an output context fail to bind with an expected error
			LOG_SCOPE_VERBOSITY_OVERRIDE(LogAnimation, ELogVerbosity::Fatal);
			FOutputBindingTestFixture::BindExternals(NoContext, Asset, nullptr, nullptr);
		}
		CHECK((NoContext.VM != nullptr) == (Scope == EUAFVariableScope::Input));

		TSharedPtr<FUAFInputVariableContext> Inputs = FUAFInputVariableContext::Create();
		TSharedPtr<FUAFOutputVariableContext> Outputs = FUAFOutputVariableContext::Create();
		FUAFRigVMEntry Entry;
		FOutputBindingTestFixture::BindExternals(Entry, Asset, Inputs, Outputs);
		REQUIRE(Entry.VM != nullptr);
		REQUIRE(Entry.ExtendedExecuteContext.ExternalVariableRuntimeData.Num() == 2);
		if (Scope == EUAFVariableScope::Output)
		{
			REQUIRE(Entry.OutputProviderHandles.Num() == 1);
			uint8* Memory = Entry.OutputProviderHandles[0]->GetLiveVariableMemory("Value");
			REQUIRE(Memory != nullptr);
			CHECK(Entry.ExtendedExecuteContext.ExternalVariableRuntimeData[0].Memory == Memory);
			*reinterpret_cast<float*>(Memory) = 21.0f;
			CHECK(Asset->GetOutputVariableDefaults().GetValueFloat("Value").GetValue() == 5.0f);
		}
		else
		{
			REQUIRE(Entry.InputProviderHandles.Num() == 1);
			CHECK(Entry.ExtendedExecuteContext.ExternalVariableRuntimeData[0].Memory == Entry.InputProviderHandles[0]->GetLiveVariableMemory("Value"));
			CHECK(Entry.OutputProviderHandles.IsEmpty());
		}
	}
}

TEST_CASE("OutputBinding::ModuleOutputReadUsesPublishedScope", "[UAF][unit][MustPass]")
{
	for (EUAFVariableScope Scope : { EUAFVariableScope::Input, EUAFVariableScope::Output, EUAFVariableScope::Internal, EUAFVariableScope::Local })
	{
		CAPTURE(Scope);
		TUniquePtr<FAnimNextModuleInstance> Instance = FOutputBindingTestFixture::CreateModule(Scope);
		const FAnimNextVariableReference Reference = FAnimNextVariableReference::FromNameUnqualified("Value", Instance->GetSystem());
		bool bCalled = false;
		float Value = -1.0f;
		auto Read = [&bCalled, &Value](TConstArrayView<uint8> Memory)
		{
			bCalled = true;
			Value = *reinterpret_cast<const float*>(Memory.GetData());
		};
		CHECK(FOutputBindingTestFixture::ReadOutput(*Instance, Reference, Read) == EPropertyBagResult::PropertyNotFound);
		CHECK_FALSE(bCalled);
		Instance->GetOutputVariableContext()->Publish();
		const EPropertyBagResult Expected = Scope == EUAFVariableScope::Output ? EPropertyBagResult::Success : EPropertyBagResult::PropertyNotFound;
		CHECK(FOutputBindingTestFixture::ReadOutput(*Instance, Reference, Read) == Expected);
		CHECK(bCalled == (Scope == EUAFVariableScope::Output));
		if (Scope == EUAFVariableScope::Output)
		{
			CHECK(Value == 5.0f);
			REQUIRE(Instance->SetVariable(Reference, 13.0f) == EPropertyBagResult::Success);
			REQUIRE(FOutputBindingTestFixture::ReadOutput(*Instance, Reference, Read) == Expected);
			CHECK(Value == 5.0f);
			Instance->GetOutputVariableContext()->Publish();
			REQUIRE(FOutputBindingTestFixture::ReadOutput(*Instance, Reference, Read) == Expected);
			CHECK(Value == 13.0f);
		}
	}
}

TEST_CASE("OutputBinding::StructFieldWritesPreserveSiblings", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateAsset();
	TUniquePtr<FUAFAssetInstance> Instance = FOutputBindingTestFixture::CreateInstance(Asset);
	FBindableOutputFloat Writer;
	Writer.SetBinding(FOutputBindingTestFixture::Bind(Asset, TEXT("Position"), TEXT("X")));
	REQUIRE(Writer.SetValue(Instance.Get(), 42.0f));
	FVector Position;
	REQUIRE(Instance->GetVariable(Writer.GetBinding()->TargetVariable, Position) == EPropertyBagResult::Success);
	CHECK(Position == FVector(42.0, 3.0, 4.0));
	for (const TCHAR* Path : { TEXT("Missing"), TEXT("X.Missing"), TEXT("X[0]") })
	{
		Writer.SetBinding(FOutputBindingTestFixture::Bind(Asset, TEXT("Position"), Path));
		CHECK_FALSE(Writer.SetValue(Instance.Get(), 99.0f));
		REQUIRE(Instance->GetVariable(Writer.GetBinding()->TargetVariable, Position) == EPropertyBagResult::Success);
		CHECK(Position == FVector(42.0, 3.0, 4.0));
	}
}

TEST_CASE("OutputBinding::ReflectedCopyTextAndBinarySerialization", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateAsset();
	FBindableOutputFloat Original;
	Original.SetBinding(FOutputBindingTestFixture::Bind(Asset, TEXT("Position"), TEXT("X")));
	FBindableOutputFloat Copy = Original;
	Copy.ClearBinding();
	CHECK(Original.HasBinding());
	CHECK_FALSE(Copy.HasBinding());
	CHECK_FALSE(FBindableOutputFloat::StaticStruct()->CompareScriptStruct(&Original, &Copy, 0));

	FString Text;
	FBindableOutputFloat::StaticStruct()->ExportText(Text, &Original, nullptr, nullptr, PPF_None, nullptr);
	REQUIRE(FBindableOutputFloat::StaticStruct()->ImportText(*Text, &Copy, nullptr, PPF_None, GWarn, TEXT("OutputBinding")));
	CHECK(FBindableOutputFloat::StaticStruct()->CompareScriptStruct(&Original, &Copy, 0));

	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive Save(Writer, false);
	FBindableOutputFloat::StaticStruct()->SerializeItem(Save, &Original, nullptr);
	Copy.ClearBinding();
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive Load(Reader, false);
	FBindableOutputFloat::StaticStruct()->SerializeItem(Load, &Copy, nullptr);
	CHECK(FBindableOutputFloat::StaticStruct()->CompareScriptStruct(&Original, &Copy, 0));
}

TEST_CASE("OutputBinding::LegacyStructReferenceTextMigration", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateAsset();
	const FAnimNextVariableReference Previous = FOutputBindingTestFixture::Bind(Asset, TEXT("Position")).TargetVariable;
	FString Text;
	FAnimNextVariableReference::StaticStruct()->ExportText(Text, &Previous, nullptr, nullptr, PPF_None, nullptr);
	FBindableOutputStruct Migrated(TBaseStructure<FVector>::Get());
	REQUIRE(FBindableOutputStruct::StaticStruct()->ImportText(*Text, &Migrated, nullptr, PPF_None, GWarn, TEXT("LegacyPoseHistory")));
	REQUIRE(Migrated.HasBinding());
	CHECK(Migrated.GetBinding()->TargetVariable == Previous);
	CHECK(Migrated.StructClass == TBaseStructure<FVector>::Get());
	TUniquePtr<FUAFAssetInstance> Instance = FOutputBindingTestFixture::CreateInstance(Asset);
	CHECK(Migrated.SetValue(Instance.Get(), FVector(7.0, 8.0, 9.0)));
}

TEST_CASE("OutputBinding::ScheduledInputFeedsCannotWriteOutputStorage", "[UAF][unit][MustPass]")
{
	struct FTaskContext : FInstanceTaskContext
	{
		explicit FTaskContext(FUAFAssetInstance& Instance) : FInstanceTaskContext(Instance) {}
	};
	UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateAsset(EUAFVariableScope::Output);
	TUniquePtr<FUAFAssetInstance> Instance = FOutputBindingTestFixture::CreateInstance(Asset);
	FTaskContext Task(*Instance);
	const FAnimNextVariableReference Reference = FOutputBindingTestFixture::Bind(Asset, TEXT("Value")).TargetVariable;
	CHECK_FALSE(Task.AccessInputVariable<float>(FUAFInputVariableReference(Reference), [](float& Value)
	{
		Value = 99.0f;
	}));
	float Value = 0.0f;
	REQUIRE(Instance->GetVariable(Reference, Value) == EPropertyBagResult::Success);
	CHECK(Value == 5.0f);
}

TEST_CASE("OutputBinding::LegacyReferenceTaggedPropertyMigration", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateAsset();
	const FAnimNextVariableReference Previous = FOutputBindingTestFixture::Bind(Asset, TEXT("Position")).TargetVariable;
	const FName PropertyName("Destination");
	FInstancedPropertyBag OldLayout;
	OldLayout.AddProperty(PropertyName, EPropertyBagPropertyType::Struct, FAnimNextVariableReference::StaticStruct());
	OldLayout.SetValueStruct(PropertyName, Previous);
	FInstancedPropertyBag NewLayout;
	NewLayout.AddProperty(PropertyName, EPropertyBagPropertyType::Struct, FBindableOutputStruct::StaticStruct());
	NewLayout.SetValueStruct(PropertyName, FBindableOutputStruct(TBaseStructure<FVector>::Get()));

	// Serialize tagged VALUES using the old property schema, then load them using
	// the new schema, as an existing node descriptor does after the field type changes.
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive Save(Writer, false);
	const_cast<UPropertyBag*>(OldLayout.GetPropertyBagStruct())->SerializeItem(Save, OldLayout.GetMutableValue().GetMemory(), nullptr);
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive Load(Reader, false);
	const_cast<UPropertyBag*>(NewLayout.GetPropertyBagStruct())->SerializeItem(Load, NewLayout.GetMutableValue().GetMemory(), nullptr);
	const FPropertyBagPropertyDesc* Desc = NewLayout.FindPropertyDescByName(PropertyName);
	REQUIRE(Desc != nullptr);
	const FBindableOutputStruct* Migrated = Desc->CachedProperty->ContainerPtrToValuePtr<FBindableOutputStruct>(NewLayout.GetValue().GetMemory());
	REQUIRE(Migrated->HasBinding());
	CHECK(Migrated->GetBinding()->TargetVariable == Previous);
	CHECK(Migrated->StructClass == TBaseStructure<FVector>::Get());
}

TEST_CASE("OutputBinding::NestedPathsUsePropertyBindingIndirections", "[UAF][unit][MustPass]")
{
	FInstancedPropertyBag Fields;
	Fields.AddProperty("Nested", EPropertyBagPropertyType::Struct, TBaseStructure<FVector>::Get());
	Fields.SetValueStruct("Nested", FVector(2.0, 3.0, 4.0));
	FUAFOutputPropertyBinding Binding;
	Binding.TargetType = EUAFBindingTargetType::SubProperty;
	Binding.SubPropertyPath.FromString(TEXT("Nested.X"));
	uint8* Memory = Fields.GetMutableValue().GetMemory();
	const FProperty* Leaf = Binding.ResolveTargetSubProperty(Fields.GetPropertyBagStruct(), &Memory);
	REQUIRE(Leaf != nullptr);
	CHECK(FAnimNextParamType::FromProperty(Leaf) == FAnimNextParamType::GetType<double>());
	CHECK(*reinterpret_cast<double*>(Memory) == 2.0);
	*reinterpret_cast<double*>(Memory) = 9.0;
	CHECK(*Fields.GetValueStruct<FVector>("Nested").GetValue() == FVector(9.0, 3.0, 4.0));

	for (const TCHAR* Path : { TEXT("Nested.Missing"), TEXT("Nested.X.Missing"), TEXT("Nested.X[0]"), TEXT("Nested[0].X") })
	{
		Binding.SubPropertyPath.FromString(Path);
		Memory = Fields.GetMutableValue().GetMemory();
		CHECK(Binding.ResolveTargetSubProperty(Fields.GetPropertyBagStruct(), &Memory) == nullptr);
		CHECK(Memory == Fields.GetMutableValue().GetMemory());
	}
	Binding.SubPropertyPath.FromString(TEXT("Nested.X"));
	Binding.SubPropertyPath.GetMutableSegments()[0].SetInstanceStruct(TBaseStructure<FVector>::Get());
	CHECK(Binding.ResolveTargetSubProperty(Fields.GetPropertyBagStruct()) == nullptr);
}

TEST_CASE("OutputBinding::TypedWrappersGuardTheirDeclaredType", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateTypedAsset();
	TUniquePtr<FUAFAssetInstance> Instance = FOutputBindingTestFixture::CreateInstance(Asset);

	FBindableOutputEnum Mode;
	Mode.SetBinding(FOutputBindingTestFixture::Bind(Asset, TEXT("Mode")));
	CHECK_FALSE(Mode.SetValue(Instance.Get(), 1));
	Mode.EnumClass = StaticEnum<EUAFTestEnum>();
	CHECK_FALSE(Mode.SetValue(Instance.Get(), -1));
	CHECK_FALSE(Mode.SetValue(Instance.Get(), 256));
	REQUIRE(Mode.SetValue(Instance.Get(), static_cast<int32>(EUAFTestEnum::ValueC)));
	EUAFTestEnum ModeValue = EUAFTestEnum::ValueA;
	REQUIRE(Instance->GetVariable(Mode.GetBinding()->TargetVariable, ModeValue) == EPropertyBagResult::Success);
	CHECK(ModeValue == EUAFTestEnum::ValueC);
	Mode.EnumClass = StaticEnum<EUAFTestByteEnum::Type>();
	CHECK_FALSE(Mode.SetValue(Instance.Get(), static_cast<int32>(EUAFTestEnum::ValueB)));
	REQUIRE(Instance->GetVariable(Mode.GetBinding()->TargetVariable, ModeValue) == EPropertyBagResult::Success);
	CHECK(ModeValue == EUAFTestEnum::ValueC);

	FBindableOutputObject Target;
	Target.ObjectClass = UUAFRigVMAsset::StaticClass();
	Target.SetBinding(FOutputBindingTestFixture::Bind(Asset, TEXT("Target")));
	REQUIRE(Target.SetValue(Instance.Get(), Asset));
	CHECK_FALSE(Target.SetValue(Instance.Get(), UObject::StaticClass()));
	TObjectPtr<UUAFRigVMAsset> TargetValue = nullptr;
	REQUIRE(Instance->GetVariable(Target.GetBinding()->TargetVariable, TargetValue) == EPropertyBagResult::Success);
	CHECK(TargetValue == Asset);
	REQUIRE(Target.SetValue(Instance.Get(), nullptr));
	REQUIRE(Instance->GetVariable(Target.GetBinding()->TargetVariable, TargetValue) == EPropertyBagResult::Success);
	CHECK(TargetValue == nullptr);

	FBindableOutputStruct Position(TBaseStructure<FVector>::Get());
	Position.SetBinding(FOutputBindingTestFixture::Bind(Asset, TEXT("Position")));
	CHECK_FALSE(Position.SetValue(Instance.Get(), FQuat::Identity));
	REQUIRE(Position.SetValue(Instance.Get(), FVector(1.0, 2.0, 3.0)));
	FVector PositionValue = FVector::ZeroVector;
	REQUIRE(Instance->GetVariable(Position.GetBinding()->TargetVariable, PositionValue) == EPropertyBagResult::Success);
	CHECK(PositionValue == FVector(1.0, 2.0, 3.0));
}

TEST_CASE("OutputBinding::EnumWritesReachWideAndNegativeValues", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateWideEnumAsset();
	TUniquePtr<FUAFAssetInstance> Instance = FOutputBindingTestFixture::CreateInstance(Asset);

	FBindableOutputEnum Mode;
	Mode.EnumClass = StaticEnum<EUAFTestWideEnum>();
	Mode.SetBinding(FOutputBindingTestFixture::Bind(Asset, TEXT("Wide"), TEXT("EnumVal")));
	const FAnimNextVariableReference Wide = Mode.GetBinding()->TargetVariable;

	FUAFWideEnumStruct Value;
	REQUIRE(Mode.SetValue(Instance.Get(), static_cast<int64>(EUAFTestWideEnum::Small)));
	REQUIRE(Mode.SetValue(Instance.Get(), static_cast<int64>(EUAFTestWideEnum::Large)));
	REQUIRE(Instance->GetVariable(Wide, Value) == EPropertyBagResult::Success);
	CHECK(Value.EnumVal == EUAFTestWideEnum::Large);

	REQUIRE(Mode.SetValue(Instance.Get(), static_cast<int64>(EUAFTestWideEnum::Negative)));
	REQUIRE(Instance->GetVariable(Wide, Value) == EPropertyBagResult::Success);
	CHECK(Value.EnumVal == EUAFTestWideEnum::Negative);

	// A value beyond the int32 underlying type fails and leaves the destination untouched
	CHECK_FALSE(Mode.SetValue(Instance.Get(), static_cast<int64>(1) << 40));
	REQUIRE(Instance->GetVariable(Wide, Value) == EPropertyBagResult::Success);
	CHECK(Value.EnumVal == EUAFTestWideEnum::Negative);
	CHECK(Value.Before == 0);
	CHECK(Value.After == 0);
}

TEST_CASE("OutputBinding::HostedInstancesShareTheModuleOutputContext", "[UAF][unit][MustPass]")
{
	TSharedPtr<FAnimNextModuleInstance> Module = MakeShared<FAnimNextModuleInstance>(
		FOutputBindingTestFixture::CreateAsset<UUAFSystem>(EUAFVariableScope::Output), EAnimNextModuleInitMethod::None);
	FOutputBindingTestFixture::Reinitialize(*Module);
	TSharedPtr<FUAFOutputVariableContext> Context = Module->GetOutputVariableContext();
	REQUIRE(Context.IsValid());

	UUAFSharedVariables* Provider = FOutputBindingTestFixture::CreateAsset(EUAFVariableScope::Output);
	TSharedPtr<FUAFAssetInstance> Hosted = MakeShared<FUAFAssetInstance>(FUAFAssetInstance::StaticStruct());
	FOutputBindingTestFixture::InitHosted(*Hosted, Provider, Module);
	const FAnimNextVariableReference Reference = FAnimNextVariableReference::FromNameUnqualified("Value", Provider);

	float Published = 0.0f;
	auto ReadPublished = [&Published](TConstArrayView<uint8> Memory)
	{
		Published = *reinterpret_cast<const float*>(Memory.GetData());
	};

	// A hosted write lands in the module's context and publishes with it
	REQUIRE(Hosted->SetVariable(Reference, 21.0f) == EPropertyBagResult::Success);
	CHECK(Context->ReadVariable(Reference, FAnimNextParamType::GetType<float>(), ReadPublished) == EPropertyBagResult::PropertyNotFound);
	Context->Publish();
	REQUIRE(Context->ReadVariable(Reference, FAnimNextParamType::GetType<float>(), ReadPublished) == EPropertyBagResult::Success);
	CHECK(Published == 21.0f);

	// Reinitialization keeps live values
	FOutputBindingTestFixture::Reinitialize(*Hosted);
	float Live = 0.0f;
	REQUIRE(Hosted->GetVariable(Reference, Live) == EPropertyBagResult::Success);
	CHECK(Live == 21.0f);

	// Releasing the only registration drops the provider at the next publication
	Hosted.Reset();
	REQUIRE(Context->ReadVariable(Reference, FAnimNextParamType::GetType<float>(), ReadPublished) == EPropertyBagResult::Success);
	CHECK(Published == 21.0f);
	Context->Publish();
	CHECK(Context->ReadVariable(Reference, FAnimNextParamType::GetType<float>(), ReadPublished) == EPropertyBagResult::PropertyNotFound);
}

TEST_CASE("BindableStruct::TryGetBoundValueResolvesVariable", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateAsset();
	TUniquePtr<FUAFAssetInstance> Instance = FOutputBindingTestFixture::CreateInstance(Asset);
	FBindableStruct Bound(TBaseStructure<FVector>::Get());
	FUAFPropertyBinding Source;
	Source.SourceVariable = FAnimNextVariableReference::FromNameUnqualified(TEXT("Position"), Asset);
	Bound.SetBinding(Source);

	FVector Resolved = FVector::ZeroVector;
	REQUIRE(Bound.TryGetBoundValue(Instance.Get(), Resolved));
	CHECK(Resolved.Equals(FVector(2.0, 3.0, 4.0)));
	CHECK_FALSE(Bound.TryGetBoundValue(nullptr, Resolved));
}

TEST_CASE("BindableStruct::TryGetBoundValueFailsWhenUnbound", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateAsset();
	TUniquePtr<FUAFAssetInstance> Instance = FOutputBindingTestFixture::CreateInstance(Asset);
	const FBindableStruct Unbound(TBaseStructure<FVector>::Get());

	FVector Resolved(1.0, 1.0, 1.0);
	CHECK_FALSE(Unbound.TryGetBoundValue(Instance.Get(), Resolved));

	// GetValue still falls back to the default value.
	Unbound.GetValue(Instance.Get(), Resolved);
	CHECK(Resolved.IsZero());
}

TEST_CASE("BindableStruct::TryGetBoundValueFailsWhenVariableHasWrongType", "[UAF][unit][MustPass]")
{
	FLogScopedVerbosityOverride AnimLogSuppressor(&LogAnimation, ELogVerbosity::Fatal);
	UUAFSharedVariables* Asset = FOutputBindingTestFixture::CreateAsset();
	TUniquePtr<FUAFAssetInstance> Instance = FOutputBindingTestFixture::CreateInstance(Asset);
	FBindableStruct Bound(TBaseStructure<FVector>::Get());
	FUAFPropertyBinding Source;
	Source.SourceVariable = FAnimNextVariableReference::FromNameUnqualified(TEXT("Value"), Asset);
	Bound.SetBinding(Source);

	FVector Resolved = FVector::ZeroVector;
	CHECK_FALSE(Bound.TryGetBoundValue(Instance.Get(), Resolved));
}

TEST_CASE("BindableStruct::TryGetBoundValueResolvesNameOnlyReference", "[UAF][unit][MustPass]")
{
	TSharedPtr<FAnimNextModuleInstance> Module = MakeShared<FAnimNextModuleInstance>(
		FOutputBindingTestFixture::CreateAsset<UUAFSystem>(EUAFVariableScope::Output), EAnimNextModuleInitMethod::None);
	TSharedRef<FUAFInputVariableContext> Inputs = FUAFInputVariableContext::Create();
	FOutputBindingTestFixture::SetInputContext(*Module, Inputs);
	FOutputBindingTestFixture::Reinitialize(*Module);

	UUAFSharedVariables* Provider = FOutputBindingTestFixture::CreateAsset(EUAFVariableScope::Input);
	FOutputBindingTestFixture::SetInputPosition(Provider, FVector(7.0, 8.0, 9.0));
	TSharedPtr<FUAFInputVariableProviderHandle> Handle = Inputs->RegisterVariables(Provider);
	REQUIRE(Handle.IsValid());

	// Legacy content can hold a reference with a name and no object, which only the instance can resolve.
	FAnimNextVariableReference NameOnly;
	REQUIRE(FAnimNextVariableReference::StaticStruct()->ImportText(TEXT("(Name=\"Position\")"), &NameOnly, nullptr, PPF_None, GWarn, TEXT("NameOnly")));
	REQUIRE(NameOnly.GetObject() == nullptr);
	REQUIRE(NameOnly.ResolveProperty() == nullptr);

	FBindableStruct Bound(TBaseStructure<FVector>::Get());
	FUAFPropertyBinding Source;
	Source.SourceVariable = NameOnly;
	Bound.SetBinding(Source);

	FVector Resolved = FVector::ZeroVector;
	REQUIRE(Bound.TryGetBoundValue(Module.Get(), Resolved));
	CHECK(Resolved.Equals(FVector(7.0, 8.0, 9.0)));
}

} // namespace UE::UAF::Tests
