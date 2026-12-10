// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AnimNextRigVMAsset.h"
#include "Component/AnimNextComponent.h"
#include "InputVariableContextTestStructs.h"
#include "Param/ParamType.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/StructDataCache.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/UAFInputVariableReference.h"
#include "Variables/UAFVariableScope.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{

// Builds provider assets with a hand-authored Input bag, standing in for the
// compiler output that editor builds produce
struct FInputVariableContextTestFixture
{
	static constexpr const TCHAR* BoolVarName = TEXT("TestBool");
	static constexpr const TCHAR* FloatVarName = TEXT("TestFloat");

	static UUAFSharedVariables* CreateProviderAsset()
	{
		UUAFSharedVariables* Asset = NewObject<UUAFSharedVariables>(GetTransientPackage());

		Asset->InputVariableDefaults.AddProperties(
			{
				FPropertyBagPropertyDesc(BoolVarName, EPropertyBagPropertyType::Bool),
				FPropertyBagPropertyDesc(FloatVarName, EPropertyBagPropertyType::Float)
			});
		Asset->InputVariableDefaults.SetValueBool(BoolVarName, true);
		Asset->InputVariableDefaults.SetValueFloat(FloatVarName, 5.0f);

		Asset->VariableScopes.Add(BoolVarName, EUAFVariableScope::Input);
		Asset->VariableScopes.Add(FloatVarName, EUAFVariableScope::Input);

		return Asset;
	}

	// Rebuilds the provider's Input bag as a recompile would: FloatVarName becomes
	// a double and a new float variable appears
	static void SimulateRecompileWithNewLayout(UUAFSharedVariables* Asset, const TCHAR* NewVarName)
	{
		Asset->InputVariableDefaults.Reset();
		Asset->InputVariableDefaults.AddProperties(
			{
				FPropertyBagPropertyDesc(FloatVarName, EPropertyBagPropertyType::Double),
				FPropertyBagPropertyDesc(NewVarName, EPropertyBagPropertyType::Float)
			});
		Asset->InputVariableDefaults.SetValueDouble(FloatVarName, 5.0);
		Asset->InputVariableDefaults.SetValueFloat(NewVarName, 7.0f);
		Asset->VariableScopes.Add(NewVarName, EUAFVariableScope::Input);
	}
};

namespace
{

FAnimNextVariableReference MakeFloatRef(const UUAFRigVMAsset* InAsset)
{
	return FAnimNextVariableReference::FromName(FInputVariableContextTestFixture::FloatVarName, InAsset);
}

EPropertyBagResult SetFloat(FUAFInputVariableContext& InContext, const FAnimNextVariableReference& InRef, float InValue)
{
	return InContext.SetVariable(InRef, FAnimNextParamType::GetType<float>(), TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&InValue), sizeof(float)));
}

EPropertyBagResult ReadFloat(const FUAFInputVariableContext& InContext, const FAnimNextVariableReference& InRef, float& OutValue)
{
	return InContext.ReadVariable(InRef, FAnimNextParamType::GetType<float>(),
		[&OutValue](TConstArrayView<uint8> InData)
		{
			if (InData.Num() >= sizeof(float))
			{
				FMemory::Memcpy(&OutValue, InData.GetData(), sizeof(float));
			}
		});
}

// Evaluation-side read: the live (flushed) value, or the compiled default when no entry exists.
float ReadLiveFloat(const FUAFInputVariableContext& InContext, const FAnimNextVariableReference& InRef)
{
	float Value = 0.0f;
	const EPropertyBagResult Result = InContext.ReadLiveVariable(InRef, FAnimNextParamType::GetType<float>(), TArrayView<uint8>(reinterpret_cast<uint8*>(&Value), sizeof(float)));
	REQUIRE(Result == EPropertyBagResult::Success);
	return Value;
}

} // namespace

TEST_CASE("InputVariableContext::RegisterAndResolve", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FInputVariableContextTestFixture::CreateProviderAsset();
	TSharedRef<FUAFInputVariableContext> Context = FUAFInputVariableContext::Create();

	TSharedPtr<FUAFInputVariableProviderHandle> Handle = Context->RegisterVariables(Asset);
	REQUIRE(Handle.IsValid());

	// Reads return the compiled defaults before anything is written
	CHECK(ReadLiveFloat(*Context, MakeFloatRef(Asset)) == 5.0f);

	// Re-registering joins the same entry: a value written via the first handle is still live.
	REQUIRE(SetFloat(*Context, MakeFloatRef(Asset), 42.0f) == EPropertyBagResult::Success);
	Context->FlushDirtyInputs();
	TSharedPtr<FUAFInputVariableProviderHandle> SecondHandle = Context->RegisterVariables(Asset);
	CHECK(ReadLiveFloat(*Context, MakeFloatRef(Asset)) == 42.0f);
}

TEST_CASE("InputVariableContext::WriteFlushRead", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FInputVariableContextTestFixture::CreateProviderAsset();
	TSharedRef<FUAFInputVariableContext> Context = FUAFInputVariableContext::Create();
	TSharedPtr<FUAFInputVariableProviderHandle> Handle = Context->RegisterVariables(Asset);

	const FAnimNextVariableReference FloatRef = MakeFloatRef(Asset);
	REQUIRE(SetFloat(*Context, FloatRef, 42.0f) == EPropertyBagResult::Success);

	// External read-back sees the pending value immediately
	float ReadBack = 0.0f;
	REQUIRE(ReadFloat(*Context, FloatRef, ReadBack) == EPropertyBagResult::Success);
	CHECK(ReadBack == 42.0f);

	// Evaluation-side (live) reads see the old value until the flush
	CHECK(ReadLiveFloat(*Context, FloatRef) == 5.0f);

	Context->FlushDirtyInputs();
	CHECK(ReadLiveFloat(*Context, FloatRef) == 42.0f);

	// Compatible types convert on write, incompatible ones are rejected and leave the value alone
	const bool bBoolValue = false;
	REQUIRE(Context->SetVariable(FloatRef, FAnimNextParamType::GetType<bool>(), TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&bBoolValue), sizeof(bool))) == EPropertyBagResult::Success);
	REQUIRE(ReadFloat(*Context, FloatRef, ReadBack) == EPropertyBagResult::Success);
	CHECK(ReadBack == 0.0f);

	const float KeptValue = 7.0f;
	REQUIRE(Context->SetVariable(FloatRef, FAnimNextParamType::GetType<float>(), TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&KeptValue), sizeof(float))) == EPropertyBagResult::Success);
	const FName NameValue(TEXT("NotANumber"));
	CHECK(Context->SetVariable(FloatRef, FAnimNextParamType::GetType<FName>(), TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&NameValue), sizeof(FName))) == EPropertyBagResult::TypeMismatch);
	REQUIRE(ReadFloat(*Context, FloatRef, ReadBack) == EPropertyBagResult::Success);
	CHECK(ReadBack == KeptValue);
}

TEST_CASE("InputVariableContext::LazyEntryCreationOnExternalWrite", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FInputVariableContextTestFixture::CreateProviderAsset();
	TSharedRef<FUAFInputVariableContext> Context = FUAFInputVariableContext::Create();

	const FAnimNextVariableReference FloatRef = MakeFloatRef(Asset);

	// Reads with no entry fall back to the compiled defaults
	float Value = 0.0f;
	REQUIRE(ReadFloat(*Context, FloatRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 5.0f);

	// Unknown variables are rejected, not lazily created
	const FAnimNextVariableReference UnknownRef = FAnimNextVariableReference::FromName(TEXT("DoesNotExist"), Asset);
	float UnknownValue = 0.0f;
	CHECK(ReadFloat(*Context, UnknownRef, UnknownValue) == EPropertyBagResult::PropertyNotFound);
	CHECK(SetFloat(*Context, UnknownRef, 1.0f) == EPropertyBagResult::PropertyNotFound);

	// A write to a never-registered provider lazily creates a context-owned entry
	REQUIRE(SetFloat(*Context, FloatRef, 11.0f) == EPropertyBagResult::Success);
	Context->FlushDirtyInputs();
	CHECK(ReadLiveFloat(*Context, FloatRef) == 11.0f);
}

TEST_CASE("InputVariableContext::ValueSurvivesHandleOverlapAcrossReRegister", "[UAF][unit][MustPass]")
{
	// Models a system swap or editor recompile: a second registration overlaps the first.
	UUAFSharedVariables* Asset = FInputVariableContextTestFixture::CreateProviderAsset();
	TSharedRef<FUAFInputVariableContext> Context = FUAFInputVariableContext::Create();
	const FAnimNextVariableReference FloatRef = MakeFloatRef(Asset);

	TSharedPtr<FUAFInputVariableProviderHandle> FirstHandle = Context->RegisterVariables(Asset);
	REQUIRE(SetFloat(*Context, FloatRef, 42.0f) == EPropertyBagResult::Success);
	Context->FlushDirtyInputs();

	// Second registration joins the SAME live entry (values are not reset)
	TSharedPtr<FUAFInputVariableProviderHandle> SecondHandle = Context->RegisterVariables(Asset);
	CHECK(ReadLiveFloat(*Context, FloatRef) == 42.0f);

	// Dropping the first handle must not tear the entry down while the second still holds it
	FirstHandle.Reset();
	CHECK(ReadLiveFloat(*Context, FloatRef) == 42.0f);

	// Dropping the last handle finally releases the entry -> reads fall back to defaults
	SecondHandle.Reset();
	float ReadBack = 0.0f;
	REQUIRE(ReadFloat(*Context, FloatRef, ReadBack) == EPropertyBagResult::Success);
	CHECK(ReadBack == 5.0f);
}

TEST_CASE("InputVariableContext::ReRegisterReconcilesRecompiledLayout", "[UAF][unit][MustPass]")
{
	// Models an editor recompile that changes the Input bag while the entry survives (handle
	// overlap). The entry must adopt the recompiled layout and preserve externally-written
	// values where they migrate.
	UUAFSharedVariables* Asset = FInputVariableContextTestFixture::CreateProviderAsset();
	TSharedRef<FUAFInputVariableContext> Context = FUAFInputVariableContext::Create();
	const FAnimNextVariableReference FloatRef = MakeFloatRef(Asset);

	TSharedPtr<FUAFInputVariableProviderHandle> FirstHandle = Context->RegisterVariables(Asset);
	REQUIRE(SetFloat(*Context, FloatRef, 42.0f) == EPropertyBagResult::Success);
	Context->FlushDirtyInputs();
	REQUIRE(ReadLiveFloat(*Context, FloatRef) == 42.0f);

	FInputVariableContextTestFixture::SimulateRecompileWithNewLayout(Asset, TEXT("TestNew"));

	// Module re-init after the recompile re-registers with handle overlap
	TSharedPtr<FUAFInputVariableProviderHandle> SecondHandle = Context->RegisterVariables(Asset);
	FirstHandle.Reset();

	// The new variable is part of the entry: writable, and bindable by RigVM
	const FAnimNextVariableReference NewRef = FAnimNextVariableReference::FromName(TEXT("TestNew"), Asset);
	float NewValue = 9.0f;
	CHECK(Context->SetVariable(NewRef, FAnimNextParamType::GetType<float>(), TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&NewValue), sizeof(float))) == EPropertyBagResult::Success);
	CHECK(SecondHandle->GetLiveVariableMemory(TEXT("TestNew")) != nullptr);

	// The retyped variable stores per the new layout: an exact-typed write succeeds
	double RetypedValue = 43.0;
	CHECK(Context->SetVariable(FloatRef, FAnimNextParamType::GetType<double>(), TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&RetypedValue), sizeof(double))) == EPropertyBagResult::Success);

	// The externally-written value migrates across the retype
	double MigratedValue = 0.0;
	REQUIRE(Context->ReadLiveVariable(FloatRef, FAnimNextParamType::GetType<double>(), TArrayView<uint8>(reinterpret_cast<uint8*>(&MigratedValue), sizeof(double))) == EPropertyBagResult::Success);
	CHECK(MigratedValue == 42.0);
}

TEST_CASE("InputVariableContext::NativeInputStructMovesToInputStorage", "[UAF][unit][MustPass]")
{
	TSharedRef<FStructDataCache> StructData = FStructDataCache::GetStructInfo(FUAFTestNativeInputVariables::StaticStruct());
	REQUIRE(StructData->IsInputStruct());

	// Every member is Input, and none keeps container storage
	const UPropertyBag* InputBag = StructData->GetNativeInputVariableDefaults().GetPropertyBagStruct();
	REQUIRE(InputBag != nullptr);
	CHECK(InputBag->GetPropertyDescs().Num() == 2);
	CHECK(StructData->GetProperties().IsEmpty());
	CHECK(StructData->GetVariableScope(GET_MEMBER_NAME_CHECKED(FUAFTestNativeInputVariables, InputFloat)) == EUAFVariableScope::Input);
	CHECK(StructData->GetVariableScope(GET_MEMBER_NAME_CHECKED(FUAFTestNativeInputVariables, bInputBool)) == EUAFVariableScope::Input);
	CHECK(StructData->GetVariableScope(TEXT("NotAMember")) == EUAFVariableScope::Internal);

	// Defaults come from the native member initializers
	TValueOrError<float, EPropertyBagResult> DefaultValue = StructData->GetNativeInputVariableDefaults().GetValueFloat(GET_MEMBER_NAME_CHECKED(FUAFTestNativeInputVariables, InputFloat));
	REQUIRE(DefaultValue.HasValue());
	CHECK(DefaultValue.GetValue() == 3.0f);
	TValueOrError<bool, EPropertyBagResult> BoolDefaultValue = StructData->GetNativeInputVariableDefaults().GetValueBool(GET_MEMBER_NAME_CHECKED(FUAFTestNativeInputVariables, bInputBool));
	REQUIRE(BoolDefaultValue.HasValue());
	CHECK(BoolDefaultValue.GetValue());
}

TEST_CASE("InputVariableContext::NativeStructWithoutInputBaseStaysInternal", "[UAF][unit][MustPass]")
{
	TSharedRef<FStructDataCache> StructData = FStructDataCache::GetStructInfo(FUAFTestNativeInternalVariables::StaticStruct());
	CHECK_FALSE(StructData->IsInputStruct());
	CHECK(StructData->GetProperties().Num() == 1);
	CHECK(StructData->GetNativeInputVariableDefaults().GetPropertyBagStruct() == nullptr);
	CHECK(StructData->GetVariableScope(GET_MEMBER_NAME_CHECKED(FUAFTestNativeInternalVariables, InternalFloat)) == EUAFVariableScope::Internal);
	CHECK(FUAFInputVariableContext::GetProviderInputDefaults(FUAFTestNativeInternalVariables::StaticStruct())->GetNumPropertiesInBag() == 0);
}

TEST_CASE("InputVariableContext::NativeStructProvider", "[UAF][unit][MustPass]")
{
	const UScriptStruct* Struct = FUAFTestNativeInputVariables::StaticStruct();
	TSharedRef<FUAFInputVariableContext> Context = FUAFInputVariableContext::Create();

	const FAnimNextVariableReference InputRef = FAnimNextVariableReference::FromName(GET_MEMBER_NAME_CHECKED(FUAFTestNativeInputVariables, InputFloat), Struct);
	const FAnimNextVariableReference InternalRef = FAnimNextVariableReference::FromName(GET_MEMBER_NAME_CHECKED(FUAFTestNativeInternalVariables, InternalFloat), FUAFTestNativeInternalVariables::StaticStruct());

	// Before registration, reads fall back to the native default and writes create the entry lazily
	CHECK(ReadLiveFloat(*Context, InputRef) == 3.0f);
	REQUIRE(SetFloat(*Context, InputRef, 11.0f) == EPropertyBagResult::Success);
	Context->FlushDirtyInputs();
	CHECK(ReadLiveFloat(*Context, InputRef) == 11.0f);

	// Registering joins the lazily created entry
	TSharedPtr<FUAFInputVariableProviderHandle> Handle = Context->RegisterVariables(Struct);
	REQUIRE(Handle.IsValid());
	CHECK(Handle->GetLiveVariableMemory(InputRef.GetName()) != nullptr);
	REQUIRE(SetFloat(*Context, InputRef, 42.0f) == EPropertyBagResult::Success);
	CHECK(ReadLiveFloat(*Context, InputRef) == 11.0f);
	Context->FlushDirtyInputs();
	CHECK(ReadLiveFloat(*Context, InputRef) == 42.0f);

	// Internal members are not part of the Input domain
	CHECK(SetFloat(*Context, InternalRef, 1.0f) == EPropertyBagResult::PropertyNotFound);
	CHECK(Handle->GetLiveVariableMemory(InternalRef.GetName()) == nullptr);

	// Name-only references can be qualified against the struct provider
	CHECK(Context->FindProviderByName(InputRef.GetName()) == Struct);
}

TEST_CASE("InputVariableReference::EqualityAndHashMatchBase", "[UAF][unit][MustPass]")
{
	// FUAFInputVariableReference is a member-identical subtype of FAnimNextVariableReference.
	// It must hash/compare identically and be usable to look up base-keyed containers
	// (the component's InputToComponentMappings is keyed on the base type).
	UUAFSharedVariables* Asset = FInputVariableContextTestFixture::CreateProviderAsset();

	const FAnimNextVariableReference BaseRef = FAnimNextVariableReference::FromName(FInputVariableContextTestFixture::FloatVarName, Asset);
	const FUAFInputVariableReference TypedRef = FUAFInputVariableReference::FromName(FInputVariableContextTestFixture::FloatVarName, Asset);

	CHECK(TypedRef == BaseRef);
	CHECK(GetTypeHash(TypedRef) == GetTypeHash(BaseRef));

	// Insert via base, find via the typed ref
	TMap<FAnimNextVariableReference, int32> Map;
	Map.Add(BaseRef, 99);
	const int32* Found = Map.Find(TypedRef);
	REQUIRE(Found != nullptr);
	CHECK(*Found == 99);

	// A different name does not collide
	const FUAFInputVariableReference OtherRef = FUAFInputVariableReference::FromName(TEXT("DoesNotExist"), Asset);
	CHECK(Map.Find(OtherRef) == nullptr);
}

} // namespace UE::UAF::Tests
