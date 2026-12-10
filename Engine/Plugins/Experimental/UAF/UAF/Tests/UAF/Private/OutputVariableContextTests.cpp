// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestHarness.h"
#include "AnimNextRigVMAsset.h"
#include "Param/ParamType.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/UAFOutputVariableContext.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/UAFOutputVariableReference.h"
#include "Variables/UAFVariableScope.h"
#include "UObject/GarbageCollection.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{

struct FOutputVariableContextTestFixture
{
	static UUAFSharedVariables* CreateProvider()
	{
		UUAFSharedVariables* Asset = NewObject<UUAFSharedVariables>();
		Asset->OutputVariableDefaults.AddProperty("Value", EPropertyBagPropertyType::Float);
		Asset->OutputVariableDefaults.SetValueFloat("Value", 5.0f);
		Asset->VariableScopes.Add(TEXT("Value"), EUAFVariableScope::Output);
		Asset->OutputVariableDefaults.AddProperty("Position", EPropertyBagPropertyType::Struct, TBaseStructure<FVector>::Get());
		Asset->OutputVariableDefaults.SetValueStruct("Position", FVector(5.0));
		Asset->VariableScopes.Add(TEXT("Position"), EUAFVariableScope::Output);
		Asset->InputVariableDefaults.AddProperty("Input", EPropertyBagPropertyType::Float);
		Asset->VariableScopes.Add(TEXT("Input"), EUAFVariableScope::Input);
		return Asset;
	}

	static UUAFSharedVariables* CreateInputProvider()
	{
		UUAFSharedVariables* Asset = CreateProvider();
		Asset->InputVariableDefaults = Asset->OutputVariableDefaults;
		Asset->OutputVariableDefaults.Reset();
		Asset->VariableScopes["Value"] = EUAFVariableScope::Input;
		Asset->VariableScopes["Position"] = EUAFVariableScope::Input;
		return Asset;
	}

	static void Recompile(UUAFSharedVariables* Asset)
	{
		Asset->OutputVariableDefaults.Reset();
		Asset->OutputVariableDefaults.AddProperty("Value", EPropertyBagPropertyType::Double);
		Asset->OutputVariableDefaults.SetValueDouble("Value", 7.0);
	}
};

namespace
{
FAnimNextVariableReference Ref(const UUAFRigVMAsset* Asset)
{
	return FAnimNextVariableReference::FromNameUnqualified(TEXT("Value"), Asset);
}

template<typename T>
EPropertyBagResult Set(FUAFOutputVariableContext& Context, const UUAFRigVMAsset* Asset, const T& Value)
{
	return Context.SetVariable(Ref(Asset), FAnimNextParamType::GetType<T>(),
		TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&Value), sizeof(T)));
}

template<typename T = float>
T Read(FUAFOutputVariableContext& Context, const UUAFRigVMAsset* Asset, bool bPublished)
{
	T Value{};
	EPropertyBagResult Result;
	if (bPublished)
	{
		Result = Context.ReadVariable(Ref(Asset), FAnimNextParamType::GetType<T>(), [&Value](TConstArrayView<uint8> Memory)
		{
			REQUIRE(Memory.Num() == sizeof(T));
			Value = *reinterpret_cast<const T*>(Memory.GetData());
		});
	}
	else
	{
		Result = Context.ReadLiveVariable(Ref(Asset), FAnimNextParamType::GetType<T>(),
			TArrayView<uint8>(reinterpret_cast<uint8*>(&Value), sizeof(T)));
	}
	REQUIRE(Result == EPropertyBagResult::Success);
	return Value;
}

EPropertyBagResult ReadPublishedResult(FUAFOutputVariableContext& Context, const UUAFRigVMAsset* Asset)
{
	return Context.ReadVariable(Ref(Asset), FAnimNextParamType::GetType<float>(), [](TConstArrayView<uint8>)
	{
	});
}
}

TEST_CASE("OutputVariableContext::ScopePermissions", "[UAF][unit][MustPass]")
{
	CHECK(static_cast<uint8>(EUAFVariableScope::Input) == 0);
	CHECK(static_cast<uint8>(EUAFVariableScope::Internal) == 1);
	CHECK(static_cast<uint8>(EUAFVariableScope::Local) == 2);
	CHECK(static_cast<uint8>(EUAFVariableScope::Output) == 3);
	CHECK(IsExternallyAccessible(EUAFVariableScope::Output));
	CHECK_FALSE(IsExternallyWritable(EUAFVariableScope::Output));
	CHECK(IsAnimationWritable(EUAFVariableScope::Output));
	CHECK_FALSE(IsAnimationWritable(EUAFVariableScope::Input));
	CHECK(IsCrossAssetVisible(EUAFVariableScope::Output));
}

TEST_CASE("OutputVariableContext::LiveAndPublishedReadBoundaries", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputVariableContextTestFixture::CreateProvider();
	TSharedRef<FUAFOutputVariableContext> Context = FUAFOutputVariableContext::Create();
	CHECK(ReadPublishedResult(*Context, Asset) == EPropertyBagResult::PropertyNotFound);
	CHECK(Set(*Context, Asset, 12.0f) == EPropertyBagResult::PropertyNotFound);
	TSharedPtr<FUAFOutputVariableProviderHandle> Handle = Context->RegisterVariables(Asset);
	REQUIRE(Handle);
	REQUIRE(Set(*Context, Asset, 12.0f) == EPropertyBagResult::Success);
	CHECK(Read(*Context, Asset, false) == 12.0f);
	CHECK(ReadPublishedResult(*Context, Asset) == EPropertyBagResult::PropertyNotFound);
	Context->Publish();
	CHECK(Read(*Context, Asset, true) == 12.0f);
	REQUIRE(Set(*Context, Asset, 14.0f) == EPropertyBagResult::Success);
	CHECK(Read(*Context, Asset, true) == 12.0f);
	Context->Publish();
	CHECK(Read(*Context, Asset, true) == 14.0f);
	Context->Publish();
	CHECK(Read(*Context, Asset, true) == 14.0f);
}

TEST_CASE("OutputVariableContext::ProvidersWithoutOutputsAreNotRegistered", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputVariableContextTestFixture::CreateInputProvider();
	TSharedRef<FUAFOutputVariableContext> Context = FUAFOutputVariableContext::Create();
	CHECK_FALSE(Context->RegisterVariables(Asset));
	CHECK_FALSE(Context->RegisterVariables(NewObject<UUAFSharedVariables>()));
}

TEST_CASE("OutputVariableContext::DirectMemoryWritesPublish", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputVariableContextTestFixture::CreateProvider();
	TSharedRef<FUAFOutputVariableContext> Context = FUAFOutputVariableContext::Create();
	TSharedPtr<FUAFOutputVariableProviderHandle> Handle = Context->RegisterVariables(Asset);
	uint8* Memory = Handle->GetLiveVariableMemory(TEXT("Value"));
	REQUIRE(Memory);
	*reinterpret_cast<float*>(Memory) = 27.0f;
	CHECK(ReadPublishedResult(*Context, Asset) == EPropertyBagResult::PropertyNotFound);
	Context->Publish();
	CHECK(Read(*Context, Asset, true) == 27.0f);
}

TEST_CASE("OutputVariableContext::SharingReleaseAndSystemIsolation", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputVariableContextTestFixture::CreateProvider();
	TSharedRef<FUAFOutputVariableContext> Context = FUAFOutputVariableContext::Create();
	TSharedRef<FUAFOutputVariableContext> OtherSystem = FUAFOutputVariableContext::Create();
	TSharedPtr<FUAFOutputVariableProviderHandle> First = Context->RegisterVariables(Asset);
	TSharedPtr<FUAFOutputVariableProviderHandle> Second = Context->RegisterVariables(Asset);
	REQUIRE(First != Second);
	REQUIRE(First->GetLiveVariableMemory("Value") == Second->GetLiveVariableMemory("Value"));
	REQUIRE(Set(*Context, Asset, 33.0f) == EPropertyBagResult::Success);
	Context->Publish();
	First.Reset();
	CHECK(Read(*Context, Asset, false) == 33.0f);
	CHECK(ReadPublishedResult(*OtherSystem, Asset) == EPropertyBagResult::PropertyNotFound);
	Second.Reset();
	CHECK(Read(*Context, Asset, false) == 5.0f);
	CHECK(Read(*Context, Asset, true) == 33.0f);
	Context->Publish();
	CHECK(ReadPublishedResult(*Context, Asset) == EPropertyBagResult::PropertyNotFound);
	TSharedPtr<FUAFOutputVariableProviderHandle> Reinjected = Context->RegisterVariables(Asset);
	CHECK(Read(*Context, Asset, false) == 5.0f);
}

TEST_CASE("OutputVariableContext::UnusedProvidersHaveNoPublication", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Used = FOutputVariableContextTestFixture::CreateProvider();
	UUAFSharedVariables* Unused = FOutputVariableContextTestFixture::CreateProvider();
	TSharedRef<FUAFOutputVariableContext> Context = FUAFOutputVariableContext::Create();
	TSharedPtr<FUAFOutputVariableProviderHandle> Handle = Context->RegisterVariables(Used);
	Context->Publish();
	CHECK(Read(*Context, Used, true) == 5.0f);
	CHECK(ReadPublishedResult(*Context, Unused) == EPropertyBagResult::PropertyNotFound);
}

TEST_CASE("OutputVariableContext::ConversionsAndWrongScope", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputVariableContextTestFixture::CreateProvider();
	TSharedRef<FUAFOutputVariableContext> Context = FUAFOutputVariableContext::Create();
	TSharedPtr<FUAFOutputVariableProviderHandle> Handle = Context->RegisterVariables(Asset);
	REQUIRE(Set(*Context, Asset, 12.25) == EPropertyBagResult::Success);
	CHECK(Read(*Context, Asset, false) == 12.25f);
	Context->Publish();
	CHECK(Read<double>(*Context, Asset, true) == 12.25);
	const FString WrongValue(TEXT("not a number"));
	CHECK(Set(*Context, Asset, WrongValue) == EPropertyBagResult::TypeMismatch);
	CHECK(Read(*Context, Asset, false) == 12.25f);
	const FAnimNextVariableReference Input = FAnimNextVariableReference::FromNameUnqualified(TEXT("Input"), Asset);
	CHECK(Context->AccessVariableProperty(Input, [](const FProperty*, TArrayView<uint8>)
	{
		FAIL("Input memory escaped");
	})
		== EPropertyBagResult::PropertyNotFound);
	CHECK(Context->ReadVariable(Input, FAnimNextParamType::GetType<float>(), [](TConstArrayView<uint8>)
	{
		FAIL("Read Input as Output");
	})
		== EPropertyBagResult::PropertyNotFound);
}

TEST_CASE("OutputVariableContext::RecompileMigratesCompatibleValues", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputVariableContextTestFixture::CreateProvider();
	TSharedRef<FUAFOutputVariableContext> Context = FUAFOutputVariableContext::Create();
	TSharedPtr<FUAFOutputVariableProviderHandle> Handle = Context->RegisterVariables(Asset);
	REQUIRE(Set(*Context, Asset, 42.0f) == EPropertyBagResult::Success);
	Context->Publish();
	REQUIRE(Set(*Context, Asset, 99.0f) == EPropertyBagResult::Success);
	FOutputVariableContextTestFixture::Recompile(Asset);
	TSharedPtr<FUAFOutputVariableProviderHandle> Rebound = Context->RegisterVariables(Asset);
	CHECK(Rebound != Handle);
	CHECK(Read<double>(*Context, Asset, false) == 99.0);
	CHECK(Read<double>(*Context, Asset, true) == 42.0);
	Context->Publish();
	CHECK(Read<double>(*Context, Asset, true) == 99.0);
}

TEST_CASE("OutputVariableContext::SnapshotsRootProvidersUntilRemovalPublication", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputVariableContextTestFixture::CreateProvider();
	TWeakObjectPtr<UUAFSharedVariables> WeakAsset(Asset);
	TSharedRef<FUAFOutputVariableContext> Context = FUAFOutputVariableContext::Create();
	TSharedPtr<FUAFOutputVariableProviderHandle> Handle = Context->RegisterVariables(Asset);
	Context->Publish();
	Handle.Reset();
	CollectGarbage(RF_NoFlags);
	CHECK(WeakAsset.IsValid());
	Context->Publish();
	CollectGarbage(RF_NoFlags);
	CHECK_FALSE(WeakAsset.IsValid());
}

TEST_CASE("OutputVariableContext::ReadConversionsMatchInput", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* InputAsset = FOutputVariableContextTestFixture::CreateInputProvider();
	UUAFSharedVariables* OutputAsset = FOutputVariableContextTestFixture::CreateProvider();
	TSharedRef<FUAFInputVariableContext> Inputs = FUAFInputVariableContext::Create();
	TSharedRef<FUAFOutputVariableContext> Outputs = FUAFOutputVariableContext::Create();
	TSharedPtr<FUAFInputVariableProviderHandle> InputHandle = Inputs->RegisterVariables(InputAsset);
	TSharedPtr<FUAFOutputVariableProviderHandle> OutputHandle = Outputs->RegisterVariables(OutputAsset);
	Outputs->Publish();
	for (int32 Phase = 0; Phase < 2; ++Phase)
	{
		CAPTURE(Phase);
		for (const FAnimNextParamType& Type : {
			FAnimNextParamType::GetType<float>(), FAnimNextParamType::GetType<double>(),
			FAnimNextParamType::GetType<int32>(), FAnimNextParamType::GetType<int64>(),
			FAnimNextParamType::GetType<bool>(), FAnimNextParamType::GetType<uint8>(),
			FAnimNextParamType::GetType<FName>(), FAnimNextParamType::GetType<FString>(),
			FAnimNextParamType::GetType<FVector>(), FAnimNextParamType::GetType<TArray<float>>() })
		{
			TArray<uint8> InputBytes;
			TArray<uint8> OutputBytes;
			const EPropertyBagResult InputResult = Inputs->ReadVariable(Ref(InputAsset), Type, [&InputBytes](TConstArrayView<uint8> Memory)
			{
				InputBytes.Append(Memory);
			});
			const EPropertyBagResult OutputResult = Outputs->ReadVariable(Ref(OutputAsset), Type, [&OutputBytes](TConstArrayView<uint8> Memory)
			{
				OutputBytes.Append(Memory);
			});
			CHECK(OutputResult == InputResult);
			CHECK(OutputBytes == InputBytes);
			if (InputResult != EPropertyBagResult::Success)
			{
				CHECK(InputBytes.IsEmpty());
				CHECK(OutputBytes.IsEmpty());
			}
		}
		double InputCopy = 0.0;
		double OutputCopy = 0.0;
		REQUIRE(Inputs->ReadLiveVariable(Ref(InputAsset), FAnimNextParamType::GetType<double>(),
			TArrayView<uint8>(reinterpret_cast<uint8*>(&InputCopy), sizeof(InputCopy))) == EPropertyBagResult::Success);
		REQUIRE(Outputs->ReadLiveVariable(Ref(OutputAsset), FAnimNextParamType::GetType<double>(),
			TArrayView<uint8>(reinterpret_cast<uint8*>(&OutputCopy), sizeof(OutputCopy))) == EPropertyBagResult::Success);
		CHECK(InputCopy == OutputCopy);
		CHECK(OutputCopy == (Phase == 0 ? 5.0 : 12.25));
		const float Value = 12.25f;
		REQUIRE(Inputs->SetVariable(Ref(InputAsset), FAnimNextParamType::GetType<float>(),
			TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&Value), sizeof(Value))) == EPropertyBagResult::Success);
		REQUIRE(Set(*Outputs, OutputAsset, Value) == EPropertyBagResult::Success);
		Inputs->FlushDirtyInputs();
		Outputs->Publish();
	}

	for (const FAnimNextParamType& Type : { FAnimNextParamType::GetType<FVector>(), FAnimNextParamType::GetType<FString>() })
	{
		int32 InputCalls = 0;
		int32 OutputCalls = 0;
		const EPropertyBagResult InputResult = Inputs->ReadVariable(
			FAnimNextVariableReference::FromNameUnqualified("Position", InputAsset), Type, [&InputCalls](TConstArrayView<uint8> Memory)
			{
				++InputCalls;
				CHECK(*reinterpret_cast<const FVector*>(Memory.GetData()) == FVector(5.0));
			});
		const EPropertyBagResult OutputResult = Outputs->ReadVariable(
			FAnimNextVariableReference::FromNameUnqualified("Position", OutputAsset), Type, [&OutputCalls](TConstArrayView<uint8> Memory)
			{
				++OutputCalls;
				CHECK(*reinterpret_cast<const FVector*>(Memory.GetData()) == FVector(5.0));
			});
		CHECK(OutputResult == InputResult);
		CHECK(OutputCalls == InputCalls);
		CHECK(OutputCalls == (Type == FAnimNextParamType::GetType<FVector>() ? 1 : 0));
	}
}

TEST_CASE("OutputVariableContext::RegistrationTokenCopiesAndContextLifetime", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FOutputVariableContextTestFixture::CreateProvider();
	TSharedPtr<FUAFOutputVariableContext> Context = FUAFOutputVariableContext::Create();
	TWeakPtr<FUAFOutputVariableContext> WeakContext = Context;
	TSharedPtr<FUAFOutputVariableProviderHandle> First = Context->RegisterVariables(Asset);
	TSharedPtr<FUAFOutputVariableProviderHandle> Copy = First;
	TSharedPtr<FUAFOutputVariableProviderHandle> Second = Context->RegisterVariables(Asset);
	REQUIRE(Set(*Context, Asset, 31.0f) == EPropertyBagResult::Success);
	First.Reset();
	Second.Reset();
	CHECK(Read(*Context, Asset, false) == 31.0f);
	Copy.Reset();
	CHECK(Read(*Context, Asset, false) == 5.0f);

	TSharedPtr<FUAFOutputVariableProviderHandle> Survivor = Context->RegisterVariables(Asset);
	Context.Reset();
	CHECK_FALSE(WeakContext.IsValid());
	Survivor.Reset();
}

} // namespace UE::UAF::Tests
