// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AnimNextFunctionReference.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"
#include "Serialization/CustomVersion.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Misc/FeedbackContext.h"
#include "Misc/OutputDeviceNull.h"
#include "EngineLogs.h"
#include "Logging/LogScopedVerbosityOverride.h"
#include "UObject/Class.h"
#include "UObject/UE5MainStreamObjectVersion.h"
#include "UAFTestVars.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/AnimNextSharedVariables.h"
#include "StructUtils/PropertyBag.h"

#include <catch2/catch_test_macros.hpp>

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

namespace
{

FUAFPropertyBinding MakeTestBinding()
{
	const FProperty* Prop = FUAFTestVars::StaticStruct()->FindPropertyByName(TEXT("FloatVal"));
	check(Prop);

	FUAFPropertyBinding Binding;
	Binding.SourceType     = EUAFBindingSourceType::Variable;
	Binding.SourceVariable = FAnimNextVariableReference::FromProperty(Prop, FUAFTestVars::StaticStruct());
	return Binding;
}

// ---------------------------------------------------------------------------
// Binary serialization helpers
// ---------------------------------------------------------------------------

template<typename BindableType>
BindableType BinaryRoundTrip(const BindableType& Source)
{
	// Serialize — use FObjectAndNameAsStringProxyArchive to handle UObject* references as strings
	TArray<uint8> Buffer;
	FMemoryWriter MemWriter(Buffer);
	FObjectAndNameAsStringProxyArchive Writer(MemWriter, false);
	UScriptStruct* Struct = BindableType::StaticStruct();
	Struct->SerializeItem(Writer, const_cast<BindableType*>(&Source), nullptr);

	// Deserialize
	BindableType Dest;
	FMemoryReader MemReader(Buffer);
	FObjectAndNameAsStringProxyArchive Reader(MemReader, false);
	Struct->SerializeItem(Reader, &Dest, nullptr);
	return Dest;
}

// ---------------------------------------------------------------------------
// Text serialization helpers
// ---------------------------------------------------------------------------

// Exports InValue the way a struct property does, with InDefault as the delta defaults.
template<typename BindableType>
FString ExportStructText(const BindableType& InValue, const BindableType& InDefault)
{
	FString Text;
	BindableType::StaticStruct()->ExportText(Text, &InValue, &InDefault, nullptr, 0, nullptr);
	return Text;
}

template<typename BindableType>
BindableType TextRoundTrip(const BindableType& Source)
{
	// Export
	const FString Text = ExportStructText(Source, BindableType());

	// Import
	BindableType Dest;
	const TCHAR* Buffer = *Text;
	const bool bImported = Dest.ImportTextItem(Buffer, 0, nullptr, nullptr);
	REQUIRE(bImported);
	REQUIRE(Buffer != nullptr);
	return Dest;
}

// ---------------------------------------------------------------------------
// Editor-style text injection helper (mimics ApplyBindableViaFormattedString)
// ---------------------------------------------------------------------------

/** Mimics the editor flow: set binding on a copy, export, import back. */
template<typename BindableType>
BindableType EditorStyleSetBinding(const BindableType& Source, const FUAFPropertyBinding& InBinding)
{
	// Step 1: Copy source and set binding on the copy
	BindableType WithBinding = Source;
	WithBinding.SetBinding(InBinding);

	// Step 2: Export the copy against itself
	const FString TextValue = ExportStructText(WithBinding, WithBinding);

	// Step 3: Import back (like SetPerObjectValues -> ImportText)
	BindableType Dest;
	const TCHAR* Buffer = *TextValue;
	const bool bImported = Dest.ImportTextItem(Buffer, 0, nullptr, nullptr);
	REQUIRE(bImported);
	REQUIRE(Buffer != nullptr);
	return Dest;
}

/** Mimics the editor flow: copy struct, clear binding on copy, export, import back.
 *  The exported text will contain Binding=None, and ImportTextItem treats that as no-binding. */
template<typename BindableType>
BindableType EditorStyleClearBinding(const BindableType& Source)
{
	// Step 1: Copy source and clear binding on the copy
	BindableType WithCleared = Source;
	WithCleared.ClearBinding();

	// Step 2: Export the copy against itself
	const FString TextValue = ExportStructText(WithCleared, WithCleared);

	// Step 3: Import back (like SetPerObjectValues -> ImportText)
	BindableType Dest;
	const TCHAR* Buffer = *TextValue;
	const bool bImported = Dest.ImportTextItem(Buffer, 0, nullptr, nullptr);
	REQUIRE(bImported);
	REQUIRE(Buffer != nullptr);
	return Dest;
}

} // anonymous namespace

// ===========================================================================
// Binary Serialize round-trip tests
// ===========================================================================

TEST_CASE("FBindableBool.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableBool Src(true);
	Src.SetBinding(MakeTestBinding());
	FBindableBool Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == true);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableBool.BinarySerialize.NoBinding", "[UAF][unit][MustPass]")
{
	FBindableBool Src(true);
	FBindableBool Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == true);
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableFloat.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableFloat Src(42.5f);
	Src.SetBinding(MakeTestBinding());
	FBindableFloat Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 42.5f);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableFloat.BinarySerialize.NoBinding", "[UAF][unit][MustPass]")
{
	FBindableFloat Src(42.5f);
	FBindableFloat Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 42.5f);
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableDouble.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableDouble Src(99.9);
	Src.SetBinding(MakeTestBinding());
	FBindableDouble Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 99.9);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableInt32.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableInt32 Src(123);
	Src.SetBinding(MakeTestBinding());
	FBindableInt32 Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 123);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableInt64.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableInt64 Src(9876543210LL);
	Src.SetBinding(MakeTestBinding());
	FBindableInt64 Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 9876543210LL);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableByte.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableByte Src(42);
	Src.SetBinding(MakeTestBinding());
	FBindableByte Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 42);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableName.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableName Src(FName(TEXT("TestName")));
	Src.SetBinding(MakeTestBinding());
	FBindableName Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == FName(TEXT("TestName")));
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableVector.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableVector Src(FVector(1.0, 2.0, 3.0));
	Src.SetBinding(MakeTestBinding());
	FBindableVector Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == FVector(1.0, 2.0, 3.0));
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableQuat.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableQuat Src(FQuat(1.0, 2.0, 3.0, 4.0));
	Src.SetBinding(MakeTestBinding());
	FBindableQuat Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue().X == 1.0);
	CHECK(Dst.GetConstantValue().W == 4.0);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableTransform.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableTransform Src(FTransform(FQuat(1.0, 2.0, 3.0, 4.0), FVector(5.0, 6.0, 7.0)));
	Src.SetBinding(MakeTestBinding());
	FBindableTransform Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue().GetTranslation().X == 5.0);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableEnum.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableEnum Src(EUAFTestEnum::ValueB);
	Src.SetBinding(MakeTestBinding());
	FBindableEnum Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueB));
	CHECK(Dst.GetEnumClass() == StaticEnum<EUAFTestEnum>());
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableStruct.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableStruct Src(FUAFTestVars::StaticStruct());
	Src.SetBinding(MakeTestBinding());
	FBindableStruct Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetStructClass() == FUAFTestVars::StaticStruct());
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableObject.BinarySerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableObject Src(UObject::StaticClass());
	Src.SetBinding(MakeTestBinding());
	FBindableObject Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetObjectClass() == UObject::StaticClass());
	CHECK(Dst.HasBinding());
}

// ===========================================================================
// Text export/ImportTextItem round-trip tests
// ===========================================================================

TEST_CASE("FBindableBool.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableBool Src(true);
	Src.SetBinding(MakeTestBinding());
	FBindableBool Dst = TextRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == true);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableBool.TextSerialize.NoBinding", "[UAF][unit][MustPass]")
{
	FBindableBool Src(true);

	// Editor and RigVM memory export a value against itself, so an empty binding is still exported
	// and importing the text clears a stale binding
	const FString Text = ExportStructText(Src, Src);
	CHECK(Text.Contains(TEXT("Binding=None")));
	CHECK_FALSE(Text.Contains(TEXT("__Binding")));

	FBindableBool Dst = TextRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == true);
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableFloat.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableFloat Src(42.5f);
	Src.SetBinding(MakeTestBinding());
	FBindableFloat Dst = TextRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 42.5f);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableDouble.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableDouble Src(99.9);
	Src.SetBinding(MakeTestBinding());
	FBindableDouble Dst = TextRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 99.9);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableInt32.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableInt32 Src(123);
	Src.SetBinding(MakeTestBinding());
	FBindableInt32 Dst = TextRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 123);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableInt64.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableInt64 Src(9876543210LL);
	Src.SetBinding(MakeTestBinding());
	FBindableInt64 Dst = TextRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 9876543210LL);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableByte.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableByte Src(42);
	Src.SetBinding(MakeTestBinding());
	FBindableByte Dst = TextRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 42);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableName.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableName Src(FName(TEXT("TestName")));
	Src.SetBinding(MakeTestBinding());
	FBindableName Dst = TextRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == FName(TEXT("TestName")));
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableVector.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableVector Src(FVector(1.0, 2.0, 3.0));
	Src.SetBinding(MakeTestBinding());
	FBindableVector Dst = TextRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == FVector(1.0, 2.0, 3.0));
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableQuat.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableQuat Src(FQuat(1.0, 2.0, 3.0, 4.0));
	Src.SetBinding(MakeTestBinding());
	FBindableQuat Dst = TextRoundTrip(Src);
	CHECK(Dst.GetConstantValue().X == 1.0);
	CHECK(Dst.GetConstantValue().W == 4.0);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableTransform.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableTransform Src(FTransform(FQuat(1.0, 2.0, 3.0, 4.0), FVector(5.0, 6.0, 7.0)));
	Src.SetBinding(MakeTestBinding());
	FBindableTransform Dst = TextRoundTrip(Src);
	CHECK(Dst.GetConstantValue().GetTranslation().X == 5.0);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableEnum.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableEnum Src(EUAFTestEnum::ValueB);
	Src.SetBinding(MakeTestBinding());
	FBindableEnum Dst = TextRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueB));
	CHECK(Dst.GetEnumClass() == StaticEnum<EUAFTestEnum>());
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableStruct.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableStruct Src(FUAFTestVars::StaticStruct());
	Src.SetBinding(MakeTestBinding());
	FBindableStruct Dst = TextRoundTrip(Src);
	CHECK(Dst.GetStructClass() == FUAFTestVars::StaticStruct());
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableObject.TextSerialize.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableObject Src(UObject::StaticClass());
	Src.SetBinding(MakeTestBinding());
	FBindableObject Dst = TextRoundTrip(Src);
	CHECK(Dst.GetObjectClass() == UObject::StaticClass());
	CHECK(Dst.HasBinding());
}

// ===========================================================================
// Editor-style set/clear binding tests (mimics ApplyBindableViaFormattedString)
// ===========================================================================

TEST_CASE("FBindableBool.EditorSetBinding", "[UAF][unit][MustPass]")
{
	FBindableBool Src(true);
	FBindableBool Dst = EditorStyleSetBinding(Src, MakeTestBinding());
	CHECK(Dst.GetConstantValue() == true);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableFloat.EditorSetBinding", "[UAF][unit][MustPass]")
{
	FBindableFloat Src(42.5f);
	FBindableFloat Dst = EditorStyleSetBinding(Src, MakeTestBinding());
	CHECK(Dst.GetConstantValue() == 42.5f);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableDouble.EditorSetBinding", "[UAF][unit][MustPass]")
{
	FBindableDouble Src(99.9);
	FBindableDouble Dst = EditorStyleSetBinding(Src, MakeTestBinding());
	CHECK(Dst.GetConstantValue() == 99.9);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableInt32.EditorSetBinding", "[UAF][unit][MustPass]")
{
	FBindableInt32 Src(123);
	FBindableInt32 Dst = EditorStyleSetBinding(Src, MakeTestBinding());
	CHECK(Dst.GetConstantValue() == 123);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableInt64.EditorSetBinding", "[UAF][unit][MustPass]")
{
	FBindableInt64 Src(9876543210LL);
	FBindableInt64 Dst = EditorStyleSetBinding(Src, MakeTestBinding());
	CHECK(Dst.GetConstantValue() == 9876543210LL);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableByte.EditorSetBinding", "[UAF][unit][MustPass]")
{
	FBindableByte Src(42);
	FBindableByte Dst = EditorStyleSetBinding(Src, MakeTestBinding());
	CHECK(Dst.GetConstantValue() == 42);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableName.EditorSetBinding", "[UAF][unit][MustPass]")
{
	FBindableName Src(FName(TEXT("TestName")));
	FBindableName Dst = EditorStyleSetBinding(Src, MakeTestBinding());
	CHECK(Dst.GetConstantValue() == FName(TEXT("TestName")));
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableVector.EditorSetBinding", "[UAF][unit][MustPass]")
{
	FBindableVector Src(FVector(1.0, 2.0, 3.0));
	FBindableVector Dst = EditorStyleSetBinding(Src, MakeTestBinding());
	CHECK(Dst.GetConstantValue() == FVector(1.0, 2.0, 3.0));
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableQuat.EditorSetBinding", "[UAF][unit][MustPass]")
{
	FBindableQuat Src(FQuat(1.0, 2.0, 3.0, 4.0));
	FBindableQuat Dst = EditorStyleSetBinding(Src, MakeTestBinding());
	CHECK(Dst.GetConstantValue().X == 1.0);
	CHECK(Dst.GetConstantValue().W == 4.0);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableTransform.EditorSetBinding", "[UAF][unit][MustPass]")
{
	FBindableTransform Src(FTransform(FQuat(1.0, 2.0, 3.0, 4.0), FVector(5.0, 6.0, 7.0)));
	FBindableTransform Dst = EditorStyleSetBinding(Src, MakeTestBinding());
	CHECK(Dst.GetConstantValue().GetTranslation().X == 5.0);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableEnum.EditorSetBinding", "[UAF][unit][MustPass]")
{
	FBindableEnum Src(EUAFTestEnum::ValueB);
	FBindableEnum Dst = EditorStyleSetBinding(Src, MakeTestBinding());
	CHECK(Dst.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueB));
	CHECK(Dst.GetEnumClass() == StaticEnum<EUAFTestEnum>());
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableStruct.EditorSetBinding", "[UAF][unit][MustPass]")
{
	FBindableStruct Src(FUAFTestVars::StaticStruct());
	FBindableStruct Dst = EditorStyleSetBinding(Src, MakeTestBinding());
	CHECK(Dst.GetStructClass() == FUAFTestVars::StaticStruct());
	CHECK(Dst.HasBinding());
}

// ===========================================================================
// Self-comparison export tests (simulates FRigVMMemoryStorageStruct::GetDataAsString
// which passes Data as both value and default)
// ===========================================================================

template<typename BindableType>
BindableType SelfComparisonRoundTrip(const BindableType& Source)
{
	// Simulate GetDataAsString(Data, Data): export with self as default
	const FString Text = ExportStructText(Source, Source);

	// Verify the text is well-formed (no leading comma after opening paren)
	CHECK_FALSE(Text.StartsWith(TEXT("(,")));

	// Import into a fresh instance
	BindableType Dest;
	const TCHAR* Buffer = *Text;
	const bool bImported = Dest.ImportTextItem(Buffer, 0, nullptr, nullptr);
	REQUIRE(bImported);
	REQUIRE(Buffer != nullptr);
	return Dest;
}

TEST_CASE("FBindableBool.SelfComparisonExport.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableBool Src(true);
	Src.SetBinding(MakeTestBinding());
	FBindableBool Dst = SelfComparisonRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == true);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableBool.SelfComparisonExport.NoBinding", "[UAF][unit][MustPass]")
{
	FBindableBool Src(true);
	FBindableBool Dst = SelfComparisonRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == true);
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableFloat.SelfComparisonExport.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableFloat Src(42.5f);
	Src.SetBinding(MakeTestBinding());
	FBindableFloat Dst = SelfComparisonRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 42.5f);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableVector.SelfComparisonExport.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableVector Src(FVector(1.0, 2.0, 3.0));
	Src.SetBinding(MakeTestBinding());
	FBindableVector Dst = SelfComparisonRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == FVector(1.0, 2.0, 3.0));
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableTransform.SelfComparisonExport.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableTransform Src(FTransform(FQuat::Identity, FVector(1.0, 2.0, 3.0)));
	Src.SetBinding(MakeTestBinding());
	FBindableTransform Dst = SelfComparisonRoundTrip(Src);
	CHECK(Dst.GetConstantValue().GetTranslation() == FVector(1.0, 2.0, 3.0));
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableEnum.SelfComparisonExport.WithBinding", "[UAF][unit][MustPass]")
{
	FBindableEnum Src(EUAFTestEnum::ValueB);
	Src.SetBinding(MakeTestBinding());
	FBindableEnum Dst = SelfComparisonRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueB));
	CHECK(Dst.GetEnumClass() == StaticEnum<EUAFTestEnum>());
	CHECK(Dst.HasBinding());
}

// Editor-style clear binding
TEST_CASE("FBindableBool.EditorClearBinding", "[UAF][unit][MustPass]")
{
	FBindableBool Src(true);
	Src.SetBinding(MakeTestBinding());
	REQUIRE(Src.HasBinding());
	FBindableBool Dst = EditorStyleClearBinding(Src);
	CHECK(Dst.GetConstantValue() == true);
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableVector.EditorClearBinding", "[UAF][unit][MustPass]")
{
	FBindableVector Src(FVector(1.0, 2.0, 3.0));
	Src.SetBinding(MakeTestBinding());
	REQUIRE(Src.HasBinding());
	FBindableVector Dst = EditorStyleClearBinding(Src);
	CHECK(Dst.GetConstantValue() == FVector(1.0, 2.0, 3.0));
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableTransform.EditorClearBinding", "[UAF][unit][MustPass]")
{
	FBindableTransform Src(FTransform(FQuat::Identity, FVector(1.0, 2.0, 3.0)));
	Src.SetBinding(MakeTestBinding());
	REQUIRE(Src.HasBinding());
	FBindableTransform Dst = EditorStyleClearBinding(Src);
	CHECK(Dst.GetConstantValue().GetTranslation() == FVector(1.0, 2.0, 3.0));
	CHECK_FALSE(Dst.HasBinding());
}

// The editor clears a binding by importing unbound text into memory that already holds a binding.
TEST_CASE("FBindableBool.ImportTextItem.UnboundTextClearsExistingBinding", "[UAF][unit][MustPass]")
{
	const FBindableBool Src(true);
	const FString Text = ExportStructText(Src, Src);
	REQUIRE(Text.Contains(TEXT("Binding=None")));

	FBindableBool Dst(false);
	Dst.SetBinding(MakeTestBinding());
	const TCHAR* Buffer = *Text;
	REQUIRE(Dst.ImportTextItem(Buffer, 0, nullptr, nullptr));
	REQUIRE(Buffer != nullptr);
	CHECK(Dst.GetConstantValue() == true);
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableTransform.ImportTextItem.UnboundTextClearsExistingBinding", "[UAF][unit][MustPass]")
{
	const FBindableTransform Src(FTransform(FQuat::Identity, FVector(1.0, 2.0, 3.0)));
	const FString Text = ExportStructText(Src, Src);
	REQUIRE(Text.Contains(TEXT("Binding=None")));

	FBindableTransform Dst;
	Dst.SetBinding(MakeTestBinding());
	const TCHAR* Buffer = *Text;
	REQUIRE(Dst.ImportTextItem(Buffer, 0, nullptr, nullptr));
	REQUIRE(Buffer != nullptr);
	CHECK(Dst.GetConstantValue().GetTranslation() == FVector(1.0, 2.0, 3.0));
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableBool.ImportTextItem.LegacyUnboundTextClearsExistingBinding", "[UAF][unit][MustPass]")
{
	const FString Legacy = TEXT("(ConstantValue=True,__Binding=())");

	FBindableBool Dst(false);
	Dst.SetBinding(MakeTestBinding());
	const TCHAR* Buffer = *Legacy;
	REQUIRE(Dst.ImportTextItem(Buffer, 0, nullptr, nullptr));
	REQUIRE(Buffer != nullptr);
	CHECK(Dst.GetConstantValue() == true);
	CHECK_FALSE(Dst.HasBinding());
}

// ===========================================================================
// FBindableEnum zero-value tests — validates that enum values whose underlying
// int is 0 survive text serialization. Previously ConstantValue=0 was omitted
// because it matched the default int32 value; the round-trip result would still
// be 0 "by accident" (it is the default), so we directly assert that the
// exported text contains the ConstantValue field.
// ===========================================================================

TEST_CASE("FBindableEnum.TextSerialize.ZeroValueOverwritesNonZero", "[UAF][unit][MustPass]")
{
	// Export ValueA (== 0), then import into a struct that already has ValueB (== 1).
	// If ConstantValue=0 was omitted from the export, the import would leave
	// the destination at ValueB — proving the bug.
	FBindableEnum Src(EUAFTestEnum::ValueA);

	const FString Text = ExportStructText(Src, Src);

	FBindableEnum Dst(EUAFTestEnum::ValueB);
	const TCHAR* Buffer = *Text;
	REQUIRE(Dst.ImportTextItem(Buffer, 0, nullptr, nullptr));
	CHECK(Dst.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueA));
	CHECK(Dst.GetEnumClass() == StaticEnum<EUAFTestEnum>());
}

TEST_CASE("FBindableEnum.SelfComparisonExport.ZeroValueIsExported", "[UAF][unit][MustPass]")
{
	// The RigVM path passes Data as both value and default
	FBindableEnum Src(EUAFTestEnum::ValueA); // ValueA == 0

	const FString Text = ExportStructText(Src, Src);

	CHECK_FALSE(Text.StartsWith(TEXT("(,")));
	CHECK(Text.Contains(TEXT("ConstantValue=0")));
	CHECK(Text.Contains(TEXT("EnumClass=")));

	FBindableEnum Dst;
	const TCHAR* Buffer = *Text;
	REQUIRE(Dst.ImportTextItem(Buffer, 0, nullptr, nullptr));
	CHECK(Dst.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueA));
	CHECK(Dst.GetEnumClass() == StaticEnum<EUAFTestEnum>());
}

// ===========================================================================
// Legacy sibling binding isolation tests — when multiple FBindableXxx members are
// inside the same parent struct, ImportTextItem receives the full remaining
// buffer. A member MUST NOT pick up the legacy __Binding field from a later sibling.
// ===========================================================================

TEST_CASE("FBindableBool.ImportTextItem.DoesNotPickUpSiblingBinding", "[UAF][unit][MustPass]")
{
	// Simulate the buffer that UScriptStruct::ImportText passes when importing
	// BoolVal inside a parent struct where a LATER sibling (Int64Val) has a binding:
	//   (BoolVal=(ConstantValue=True),Int64Val=(ConstantValue=0,__Binding=(...)))
	// When importing BoolVal, the buffer starts at "(ConstantValue=True),Int64Val=..."
	const FString Buffer = TEXT("(ConstantValue=True),Int64Val=(ConstantValue=0,__Binding=(SourceType=Variable,SourceVariable=(Name=\"FloatVal\")))");
	const TCHAR* Ptr = *Buffer;

	FBindableBool Dst;
	const bool bImported = Dst.ImportTextItem(Ptr, 0, nullptr, nullptr);
	REQUIRE(bImported);
	CHECK(Dst.GetConstantValue() == true);
	CHECK_FALSE(Dst.HasBinding()); // Must NOT pick up Int64Val's __Binding
}

TEST_CASE("FBindableFloat.ImportTextItem.DoesNotPickUpSiblingBinding", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("(ConstantValue=42.500000),NextProp=(ConstantValue=0,__Binding=(SourceType=Variable,SourceVariable=(Name=\"FloatVal\")))");
	const TCHAR* Ptr = *Buffer;

	FBindableFloat Dst;
	const bool bImported = Dst.ImportTextItem(Ptr, 0, nullptr, nullptr);
	REQUIRE(bImported);
	CHECK(Dst.GetConstantValue() == 42.5f);
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableInt64.ImportTextItem.PicksUpOwnBinding", "[UAF][unit][MustPass]")
{
	// The member that DOES have the binding should still import it correctly
	const FString Buffer = TEXT("(ConstantValue=99,__Binding=(SourceType=Variable,SourceVariable=(Name=\"FloatVal\")))");
	const TCHAR* Ptr = *Buffer;

	FBindableInt64 Dst;
	const bool bImported = Dst.ImportTextItem(Ptr, 0, nullptr, nullptr);
	REQUIRE(bImported);
	CHECK(Dst.GetConstantValue() == 99);
	CHECK(Dst.HasBinding());
}

TEST_CASE("FBindableVector.ImportTextItem.DoesNotPickUpSiblingBinding", "[UAF][unit][MustPass]")
{
	// FVector has nested parens in its ConstantValue — make sure the struct boundary detection handles this
	const FString Buffer = TEXT("(ConstantValue=(X=1.000000,Y=2.000000,Z=3.000000)),Sibling=(ConstantValue=0,__Binding=(SourceType=Variable,SourceVariable=(Name=\"FloatVal\")))");
	const TCHAR* Ptr = *Buffer;

	FBindableVector Dst;
	const bool bImported = Dst.ImportTextItem(Ptr, 0, nullptr, nullptr);
	REQUIRE(bImported);
	CHECK(Dst.GetConstantValue() == FVector(1.0, 2.0, 3.0));
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableTransform.ImportTextItem.DoesNotPickUpSiblingBinding", "[UAF][unit][MustPass]")
{
	// FTransform has deeply nested parens -- verify struct boundary detection handles it
	const FString Buffer = TEXT("(ConstantValue=(Rotation=(X=0.000000,Y=0.000000,Z=0.000000,W=1.000000),Translation=(X=1.000000,Y=2.000000,Z=3.000000),Scale3D=(X=1.000000,Y=1.000000,Z=1.000000))),Sibling=(ConstantValue=0,__Binding=(SourceType=Variable,SourceVariable=(Name=\"FloatVal\")))");
	const TCHAR* Ptr = *Buffer;

	FBindableTransform Dst;
	const bool bImported = Dst.ImportTextItem(Ptr, 0, nullptr, nullptr);
	REQUIRE(bImported);
	CHECK(Dst.GetConstantValue().GetTranslation() == FVector(1.0, 2.0, 3.0));
	CHECK_FALSE(Dst.HasBinding());
}

// ===========================================================================
// Plain value text import tests -- text saved before a property became a
// bindable holds the bare value, e.g. NextUpdateInterruptMode=DoNotInterrupt.
// ===========================================================================

TEST_CASE("FBindableFloat.ImportTextItem.PlainValue", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("0.200000,NextProp=(ConstantValue=0,__Binding=())");
	const TCHAR* Ptr = *Buffer;

	FBindableFloat Dst;
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Dst.GetConstantValue() == 0.2f);
	CHECK_FALSE(Dst.HasBinding());
	CHECK(FString(Ptr).StartsWith(TEXT(",NextProp=")));
}

TEST_CASE("FBindableFloat.ImportTextItem.BindingFirstIsNotPlainValue", "[UAF][unit][MustPass]")
{
	FBindableFloat Src;
	Src.SetBinding(MakeTestBinding());
	const FString Exported = ExportStructText(Src, FBindableFloat());
	const int32 BindingIndex = Exported.Find(TEXT("Binding="));
	REQUIRE(BindingIndex != INDEX_NONE);

	const FString Buffer = TEXT("(") + Exported.Mid(BindingIndex) + TEXT(",NextProp=(ConstantValue=0)");
	const TCHAR* Ptr = *Buffer;

	FBindableFloat Dst(0.5f);
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Dst.HasBinding());
	CHECK(Dst.GetConstantValue() == 0.5f);
	CHECK(FString(Ptr).StartsWith(TEXT(",NextProp=")));
}

TEST_CASE("FBindableFloat.ImportTextItem.LegacyBindingFirstIsNotPlainValue", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("(__Binding=(SourceType=Variable,SourceVariable=(Name=\"FloatVal\"))),NextProp=(ConstantValue=0)");
	const TCHAR* Ptr = *Buffer;

	FBindableFloat Dst(0.5f);
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Dst.HasBinding());
	CHECK(Dst.GetConstantValue() == 0.5f);
	CHECK(FString(Ptr).StartsWith(TEXT(",NextProp=")));
}

TEST_CASE("FBindableBool.ImportTextItem.PlainValue", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("True,NextProp=(ConstantValue=0)");
	const TCHAR* Ptr = *Buffer;

	FBindableBool Dst;
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Dst.GetConstantValue() == true);
	CHECK(FString(Ptr).StartsWith(TEXT(",NextProp=")));
}

TEST_CASE("FBindableEnum.ImportTextItem.PlainValue", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("ValueC,NextProp=(ConstantValue=0,__Binding=())");
	const TCHAR* Ptr = *Buffer;

	FBindableEnum Dst(EUAFTestEnum::ValueA);
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Dst.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueC));
	CHECK(Dst.GetEnumClass() == StaticEnum<EUAFTestEnum>());
	CHECK(FString(Ptr).StartsWith(TEXT(",NextProp=")));
}

TEST_CASE("FBindableEnum.ImportTextItem.PlainValue.Flags", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("FlagA | FlagC,NextProp=(ConstantValue=0,__Binding=())");
	const TCHAR* Ptr = *Buffer;

	FBindableEnum Dst(StaticEnum<EUAFTestFlagsEnum>());
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Dst.GetConstantValue() == static_cast<int32>(EUAFTestFlagsEnum::FlagA | EUAFTestFlagsEnum::FlagC));
	CHECK(FString(Ptr).StartsWith(TEXT(",NextProp=")));
}

TEST_CASE("FBindableEnum.ImportTextItem.PlainValue.Number", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("2,NextProp=(ConstantValue=0,__Binding=())");
	const TCHAR* Ptr = *Buffer;

	FBindableEnum Dst(EUAFTestEnum::ValueA);
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Dst.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueC));
	CHECK(FString(Ptr).StartsWith(TEXT(",NextProp=")));
}

TEST_CASE("FBindableEnum.ImportTextItem.PlainValue.ClearsBinding", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("ValueB");
	const TCHAR* Ptr = *Buffer;

	FBindableEnum Dst(EUAFTestEnum::ValueA);
	Dst.SetBinding(MakeTestBinding());
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Dst.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueB));
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableEnum.ImportTextItem.PlainValue.UnknownName", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("NotAValue,NextProp=(ConstantValue=0)");
	const TCHAR* Ptr = *Buffer;

	FBindableEnum Dst(EUAFTestEnum::ValueB);
	CHECK_FALSE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Dst.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueB));
	CHECK(Ptr == *Buffer);
}

TEST_CASE("FBindableEnum.ImportTextItem.PlainValue.NoEnumClass", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("ValueC");
	const TCHAR* Ptr = *Buffer;

	FBindableEnum Dst;
	CHECK_FALSE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Ptr == *Buffer);
}

TEST_CASE("FBindableVector.ImportTextItem.PlainValue", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("(X=1.000000,Y=2.000000,Z=3.000000),NextProp=(ConstantValue=0)");
	const TCHAR* Ptr = *Buffer;

	FBindableVector Dst;
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Dst.GetConstantValue() == FVector(1.0, 2.0, 3.0));
	CHECK_FALSE(Dst.HasBinding());
	CHECK(FString(Ptr).StartsWith(TEXT(",NextProp=")));
}

TEST_CASE("FBindableQuat.ImportTextItem.PlainValue", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("(X=0.000000,Y=0.000000,Z=0.707000,W=0.707000)");
	const TCHAR* Ptr = *Buffer;

	FBindableQuat Dst;
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Dst.GetConstantValue().Equals(FQuat(0.0, 0.0, 0.707, 0.707)));
}

TEST_CASE("FBindableTransform.ImportTextItem.PlainValue", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("(Rotation=(X=0.000000,Y=0.000000,Z=0.000000,W=1.000000),Translation=(X=1.000000,Y=2.000000,Z=3.000000),Scale3D=(X=1.000000,Y=1.000000,Z=1.000000)),NextProp=(ConstantValue=0)");
	const TCHAR* Ptr = *Buffer;

	FBindableTransform Dst;
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Dst.GetConstantValue().GetTranslation() == FVector(1.0, 2.0, 3.0));
	CHECK(FString(Ptr).StartsWith(TEXT(",NextProp=")));
}

TEST_CASE("FBindableStruct.ImportTextItem.PlainValue", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("(Vec=(X=4.000000,Y=5.000000,Z=6.000000)),NextProp=(ConstantValue=0)");
	const TCHAR* Ptr = *Buffer;

	FBindableStruct Dst(FUAFNestedTestStruct::StaticStruct());
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	const FUAFNestedTestStruct* Imported = Dst.GetConstantValue().GetPtr<FUAFNestedTestStruct>();
	REQUIRE(Imported != nullptr);
	CHECK(Imported->Vec == FVector(4.0, 5.0, 6.0));
	CHECK(Dst.GetStructClass() == FUAFNestedTestStruct::StaticStruct());
	CHECK(FString(Ptr).StartsWith(TEXT(",NextProp=")));
}

TEST_CASE("FBindableStruct.ImportTextItem.PlainValue.NativeToken", "[UAF][unit][MustPass]")
{
	// FGuid has a native ExportTextItem that writes a bare token with no brackets.
	const FGuid Guid(0x01234567, 0x89ABCDEF, 0x02468ACE, 0x13579BDF);
	FString Buffer;
	TBaseStructure<FGuid>::Get()->ExportText(Buffer, &Guid, nullptr, nullptr, PPF_None, nullptr);
	REQUIRE_FALSE(Buffer.StartsWith(TEXT("(")));
	Buffer += TEXT(",NextProp=(ConstantValue=0)");
	const TCHAR* Ptr = *Buffer;

	FBindableStruct Dst(TBaseStructure<FGuid>::Get());
	REQUIRE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	const FGuid* Imported = Dst.GetConstantValue().GetPtr<FGuid>();
	REQUIRE(Imported != nullptr);
	CHECK(*Imported == Guid);
	CHECK(Dst.GetStructClass() == TBaseStructure<FGuid>::Get());
	CHECK(FString(Ptr).StartsWith(TEXT(",NextProp=")));
}

TEST_CASE("FBindableStruct.ImportTextItem.PlainValue.NoStructClass", "[UAF][unit][MustPass]")
{
	const FString Buffer = TEXT("(Vec=(X=4.000000,Y=5.000000,Z=6.000000))");
	const TCHAR* Ptr = *Buffer;

	FBindableStruct Dst;
	CHECK_FALSE(Dst.ImportTextItem(Ptr, 0, nullptr, nullptr));
	CHECK(Ptr == *Buffer);
}

TEST_CASE("FUAFBindableMismatchNewFormat.ImportText.PlainValues", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.EnumVal = EUAFTestEnum::ValueC;
	Old.ByteEnumVal = EUAFTestByteEnum::ByteC;
	Old.StructVal.Vec = FVector(4.0, 5.0, 6.0);

	FString Text;
	FUAFBindableMismatchOldFormat::StaticStruct()->ExportText(Text, &Old, nullptr, nullptr, PPF_None, nullptr);

	// EnumClass and StructClass come from the owning type's default constructor in real data.
	FUAFBindableMismatchNewFormat New;
	New.EnumVal = FBindableEnum(EUAFTestEnum::ValueA);
	New.ByteEnumVal = FBindableEnum(StaticEnum<EUAFTestByteEnum::Type>());
	New.StructVal = FBindableStruct(FUAFNestedTestStruct::StaticStruct());

	REQUIRE(FUAFBindableMismatchNewFormat::StaticStruct()->ImportText(*Text, &New, nullptr, PPF_None, nullptr, TEXT("FUAFBindableMismatchNewFormat")) != nullptr);
	CHECK(New.bBoolVal.GetConstantValue() == true);
	CHECK(New.FloatVal.GetConstantValue() == 42.5f);
	CHECK(New.DoubleVal.GetConstantValue() == 3.14);
	CHECK(New.Int32Val.GetConstantValue() == 123);
	CHECK(New.Int64Val.GetConstantValue() == 9876543210LL);
	CHECK(New.ByteVal.GetConstantValue() == 7);
	CHECK(New.NameVal.GetConstantValue() == FName(TEXT("TestName")));
	CHECK(New.VectorVal.GetConstantValue() == FVector(1.0, 2.0, 3.0));
	CHECK(New.QuatVal.GetConstantValue().Equals(Old.QuatVal));
	CHECK(New.TransformVal.GetConstantValue().GetTranslation() == FVector(10.0, 20.0, 30.0));
	REQUIRE(New.StructVal.GetConstantValue().GetPtr<FUAFNestedTestStruct>() != nullptr);
	CHECK(New.StructVal.GetConstantValue().GetPtr<FUAFNestedTestStruct>()->Vec == FVector(4.0, 5.0, 6.0));
	CHECK(New.EnumVal.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueC));
	CHECK(New.ByteEnumVal.GetConstantValue() == static_cast<int32>(EUAFTestByteEnum::ByteC));
	CHECK(New.ObjectVal.GetConstantValue() == nullptr);
}

// ===========================================================================
// Binding-clear change detection tests -- verifies that the RigVM controller's
// SetPinDefaultValue text comparison (RigVMController.cpp) can detect when a
// binding is set or cleared.
// ===========================================================================

TEST_CASE("FBindableFloat.TextSerialize.BindingClearProducesDifferentText", "[UAF][unit][MustPass]")
{
	// 1. Export with no binding
	FBindableFloat Unbound(42.5f);
	const FString UnboundText = ExportStructText(Unbound, Unbound);

	// 2. Set a binding and export
	FBindableFloat Bound(42.5f);
	Bound.SetBinding(MakeTestBinding());
	const FString BoundText = ExportStructText(Bound, Bound);

	// 3. Clear the binding and export
	FBindableFloat Cleared(42.5f);
	Cleared.SetBinding(MakeTestBinding());
	Cleared.ClearBinding();
	const FString ClearedText = ExportStructText(Cleared, Cleared);

	// Bound text differs from unbound (binding is visible in exported text)
	CHECK(BoundText != UnboundText);
	// Cleared text differs from bound (clearing is detectable by text comparison)
	CHECK(ClearedText != BoundText);
	// Cleared and unbound are the same state, so they export the same empty binding
	CHECK(ClearedText == UnboundText);
	CHECK(ClearedText.Contains(TEXT("Binding=None")));
	CHECK(BoundText.Contains(TEXT("Binding=/Script/UAF.UAFPropertyBinding(")));
	CHECK_FALSE(BoundText.Contains(TEXT("__Binding")));
}

TEST_CASE("FBindableFloat.TextSerialize.HashStability", "[UAF][unit][MustPass]")
{
	FBindableFloat Src(42.5f);
	FBindableFloat Default;

	const FString Text1 = ExportStructText(Src, Default);
	const FString Text2 = ExportStructText(Src, Default);

	CHECK(GetTypeHash(Text1) == GetTypeHash(Text2));
}

// ===========================================================================
// Binding storage tests -- the binding is a reflected TInstancedStruct property.
// Binary data saved before FUE5MainStreamObjectVersion::UAFBindableValueBindingInstancedStruct
// stores a bool and the binding before the tagged properties. Legacy text stores a __Binding field.
// ===========================================================================

namespace
{

constexpr int32 LegacyBindableVersion = FUE5MainStreamObjectVersion::UAFBindableValueBindingInstancedStruct - 1;

FUAFPropertyBinding MakeTestSubPropertyBinding()
{
	FUAFPropertyBinding Binding = MakeTestBinding();
	Binding.SourceType = EUAFBindingSourceType::SubProperty;
	REQUIRE(Binding.SubPropertyPath.FromString(TEXT("Vec.X")));
	return Binding;
}

FUAFPropertyBinding MakeTestFunctionBinding()
{
	FRigVMGraphFunctionHeader Header;
	Header.Name = TEXT("TestFunction");
	Header.LibraryPointer = FRigVMGraphFunctionIdentifier(FSoftObjectPath(), FString(), FGuid(1, 2, 3, 4));

	FUAFPropertyBinding Binding;
	Binding.SourceType = EUAFBindingSourceType::Function;
	Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromHeader(Header, nullptr));
	return Binding;
}

bool AreBindingsIdentical(const FUAFPropertyBinding* InA, const FUAFPropertyBinding* InB)
{
	return InA != nullptr && InB != nullptr && FUAFPropertyBinding::StaticStruct()->CompareScriptStruct(InA, InB, PPF_None);
}

/** Writes the layout used before the binding became a reflected property: a bool, the binding, then the tagged properties. */
template<typename BindableType>
TArray<uint8> WriteLegacyBinary(const BindableType& InConstant, const FUAFPropertyBinding* InBinding)
{
	TArray<uint8> Buffer;
	FMemoryWriter MemWriter(Buffer);
	FObjectAndNameAsStringProxyArchive Writer(MemWriter, false);

	bool bHasBinding = InBinding != nullptr;
	Writer << bHasBinding;
	if (InBinding != nullptr)
	{
		FUAFPropertyBinding Binding = *InBinding;
		FUAFPropertyBinding::StaticStruct()->SerializeItem(Writer, &Binding, nullptr);
	}

	// Delta against a default instance, so the empty Binding member writes no tag, as in legacy data
	BindableType Constant = InConstant;
	Constant.ClearBinding();
	BindableType Defaults;
	UScriptStruct* Struct = BindableType::StaticStruct();
	Struct->SerializeTaggedProperties(Writer, reinterpret_cast<uint8*>(&Constant), Struct, reinterpret_cast<uint8*>(&Defaults));
	return Buffer;
}

/** Reads a legacy blob, either with an older bindable version or with no bindable version recorded at all. */
template<typename BindableType>
void ReadLegacyBinary(const TArray<uint8>& InBuffer, bool bInHasBindableVersion, BindableType& OutBindable)
{
	FMemoryReader MemReader(InBuffer);
	if (bInHasBindableVersion)
	{
		MemReader.SetCustomVersion(FUE5MainStreamObjectVersion::GUID, LegacyBindableVersion, FName(TEXT("UE5-Main")));
	}
	else
	{
		// Keep every other version current, so only the bindable takes its legacy path
		const FCustomVersionContainer CurrentVersions = FCurrentCustomVersions::GetAll();
		FCustomVersionContainer Versions;
		for (const FCustomVersion& Version : CurrentVersions.GetAllVersions())
		{
			if (Version.Key != FUE5MainStreamObjectVersion::GUID)
			{
				Versions.SetVersion(Version.Key, Version.Version, Version.GetFriendlyName());
			}
		}
		MemReader.SetCustomVersions(Versions);
	}

	FObjectAndNameAsStringProxyArchive Reader(MemReader, false);
	BindableType::StaticStruct()->SerializeItem(Reader, &OutBindable, nullptr);
}

template<typename BindableType>
BindableType ImportTextChecked(const FString& InText)
{
	BindableType Dest;
	const TCHAR* Buffer = *InText;
	Dest.ImportTextItem(Buffer, 0, nullptr, nullptr);
	REQUIRE(Buffer != nullptr);
	return Dest;
}

} // anonymous namespace

TEST_CASE("FBindableFloat.LegacyBinary.OlderVersion.ReadsBinding", "[UAF][unit][MustPass]")
{
	const FUAFPropertyBinding Binding = MakeTestBinding();
	const TArray<uint8> Buffer = WriteLegacyBinary(FBindableFloat(42.5f), &Binding);

	FBindableFloat Dst;
	ReadLegacyBinary(Buffer, /*bInHasBindableVersion*/true, Dst);
	CHECK(Dst.GetConstantValue() == 42.5f);
	CHECK(AreBindingsIdentical(Dst.GetBinding(), &Binding));
}

TEST_CASE("FBindableFloat.LegacyBinary.NoVersion.ReadsBinding", "[UAF][unit][MustPass]")
{
	const FUAFPropertyBinding Binding = MakeTestFunctionBinding();
	const TArray<uint8> Buffer = WriteLegacyBinary(FBindableFloat(42.5f), &Binding);

	FBindableFloat Dst;
	ReadLegacyBinary(Buffer, /*bInHasBindableVersion*/false, Dst);
	CHECK(Dst.GetConstantValue() == 42.5f);
	CHECK(AreBindingsIdentical(Dst.GetBinding(), &Binding));
}

TEST_CASE("FBindableBool.LegacyBinary.Unbound.ClearsExistingBinding", "[UAF][unit][MustPass]")
{
	const TArray<uint8> Buffer = WriteLegacyBinary(FBindableBool(true), nullptr);

	FBindableBool Dst;
	Dst.SetBinding(MakeTestBinding());
	ReadLegacyBinary(Buffer, /*bInHasBindableVersion*/true, Dst);
	CHECK(Dst.GetConstantValue() == true);
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableStruct.LegacyBinary.OlderVersion.ReadsBindingAndConstant", "[UAF][unit][MustPass]")
{
	FUAFNestedTestStruct Constant;
	Constant.Vec = FVector(1.0, 2.0, 3.0);
	const FUAFPropertyBinding Binding = MakeTestSubPropertyBinding();
	const TArray<uint8> Buffer = WriteLegacyBinary(FBindableStruct(Constant), &Binding);

	FBindableStruct Dst;
	ReadLegacyBinary(Buffer, /*bInHasBindableVersion*/true, Dst);
	CHECK(Dst.GetStructClass() == FUAFNestedTestStruct::StaticStruct());
	const FUAFNestedTestStruct* Loaded = Dst.GetConstantValue().GetPtr<FUAFNestedTestStruct>();
	REQUIRE(Loaded != nullptr);
	CHECK(Loaded->Vec.Equals(FVector(1.0, 2.0, 3.0)));
	CHECK(AreBindingsIdentical(Dst.GetBinding(), &Binding));
}

TEST_CASE("FBindableFloat.NewFormat.RoundTripsEachBindingSource", "[UAF][unit][MustPass]")
{
	const FUAFPropertyBinding Bindings[] = { MakeTestBinding(), MakeTestSubPropertyBinding(), MakeTestFunctionBinding() };
	for (const FUAFPropertyBinding& Binding : Bindings)
	{
		FBindableFloat Src(42.5f);
		Src.SetBinding(Binding);

		const FBindableFloat BinaryDst = BinaryRoundTrip(Src);
		CHECK(BinaryDst.GetConstantValue() == 42.5f);
		CHECK(AreBindingsIdentical(BinaryDst.GetBinding(), &Binding));

		const FBindableFloat TextDst = TextRoundTrip(Src);
		CHECK(TextDst.GetConstantValue() == 42.5f);
		CHECK(AreBindingsIdentical(TextDst.GetBinding(), &Binding));
	}
}

TEST_CASE("FBindableStruct.NewFormat.NestedBindableRoundTrips", "[UAF][unit][MustPass]")
{
	const FUAFPropertyBinding OuterBinding = MakeTestFunctionBinding();
	const FUAFPropertyBinding InnerBinding = MakeTestBinding();

	FUAFBindableMismatchNewFormat Inner;
	Inner.FloatVal.SetConstantValue(1.5f);
	Inner.FloatVal.SetBinding(InnerBinding);

	FBindableStruct Src(Inner);
	Src.SetBinding(OuterBinding);

	const FBindableStruct Results[] = { BinaryRoundTrip(Src), TextRoundTrip(Src) };
	for (const FBindableStruct& Dst : Results)
	{
		CHECK(AreBindingsIdentical(Dst.GetBinding(), &OuterBinding));
		const FUAFBindableMismatchNewFormat* DstInner = Dst.GetConstantValue().GetPtr<FUAFBindableMismatchNewFormat>();
		REQUIRE(DstInner != nullptr);
		CHECK(DstInner->FloatVal.GetConstantValue() == 1.5f);
		CHECK(AreBindingsIdentical(DstInner->FloatVal.GetBinding(), &InnerBinding));
		CHECK_FALSE(DstInner->bBoolVal.HasBinding());
	}
}

TEST_CASE("FBindableStruct.LegacyText.NestedBindingStaysWithItsBindable", "[UAF][unit][MustPass]")
{
	// The nested __Binding comes first, so a parser that takes the first match would give it to the outer bindable
	const FString Legacy = TEXT("(ConstantValue=/Script/UAFTestData.UAFBindableMismatchNewFormat(FloatVal=(ConstantValue=1.500000,__Binding=(SourceType=Variable,SourceVariable=(Name=\"InnerVar\")))),__Binding=())");
	const FBindableStruct Dst = ImportTextChecked<FBindableStruct>(Legacy);

	CHECK_FALSE(Dst.HasBinding());
	const FUAFBindableMismatchNewFormat* Inner = Dst.GetConstantValue().GetPtr<FUAFBindableMismatchNewFormat>();
	REQUIRE(Inner != nullptr);
	CHECK(Inner->FloatVal.GetConstantValue() == 1.5f);
	REQUIRE(Inner->FloatVal.GetBinding() != nullptr);
	CHECK(Inner->FloatVal.GetBinding()->SourceVariable.GetName() == FName(TEXT("InnerVar")));
}

TEST_CASE("FBindableStruct.LegacyText.OuterBindingWithNestedMarkerAndSibling", "[UAF][unit][MustPass]")
{
	const FString Legacy = TEXT("(ConstantValue=/Script/UAFTestData.UAFBindableMismatchNewFormat(FloatVal=(ConstantValue=1.500000,__Binding=())),__Binding=(SourceType=Variable,SourceVariable=(Name=\"OuterVar\"))),Sibling=(ConstantValue=0,__Binding=(SourceType=Variable,SourceVariable=(Name=\"SiblingVar\")))");

	FBindableStruct Dst;
	const TCHAR* Buffer = *Legacy;
	Dst.ImportTextItem(Buffer, 0, nullptr, nullptr);
	REQUIRE(Buffer != nullptr);
	CHECK(FCString::Strncmp(Buffer, TEXT(",Sibling="), 9) == 0);

	REQUIRE(Dst.GetBinding() != nullptr);
	CHECK(Dst.GetBinding()->SourceVariable.GetName() == FName(TEXT("OuterVar")));
	const FUAFBindableMismatchNewFormat* Inner = Dst.GetConstantValue().GetPtr<FUAFBindableMismatchNewFormat>();
	REQUIRE(Inner != nullptr);
	CHECK(Inner->FloatVal.GetConstantValue() == 1.5f);
	CHECK_FALSE(Inner->FloatVal.HasBinding());
}

TEST_CASE("FBindableFloat.LegacyText.ReExportsInNewFormat", "[UAF][unit][MustPass]")
{
	const FString Legacy = TEXT("(ConstantValue=42.500000,__Binding=(SourceType=Variable,SourceVariable=(Name=\"FloatVal\")))");
	const FBindableFloat Imported = ImportTextChecked<FBindableFloat>(Legacy);
	REQUIRE(Imported.GetBinding() != nullptr);

	const FString Text = ExportStructText(Imported, Imported);
	CHECK_FALSE(Text.Contains(TEXT("__Binding")));
	CHECK(Text.Contains(TEXT("Binding=/Script/UAF.UAFPropertyBinding(")));

	const FBindableFloat ReImported = ImportTextChecked<FBindableFloat>(Text);
	CHECK(ReImported.GetConstantValue() == 42.5f);
	CHECK(AreBindingsIdentical(ReImported.GetBinding(), Imported.GetBinding()));
}

TEST_CASE("FBindableContainer.LegacyText.ReadsBindingAndValues", "[UAF][unit][MustPass]")
{
	const FString Legacy = TEXT("(ContainerType=Array,ValueType=Float,ValueTypeObject=None,Values=(1.000000,2.000000),__Binding=(SourceType=Variable,SourceVariable=(Name=\"FloatVal\")))");

	FBindableContainer Dst = FBindableContainer::Make<TArray<float>>();
	const TCHAR* Buffer = *Legacy;
	REQUIRE(Dst.ImportTextItem(Buffer, 0, nullptr, nullptr));
	REQUIRE(Dst.GetBinding() != nullptr);
	CHECK(Dst.GetBinding()->SourceVariable.GetName() == FName(TEXT("FloatVal")));

	const TArray<float>* Values = Dst.GetConstantValuePtr<TArray<float>>();
	REQUIRE(Values != nullptr);
	REQUIRE(Values->Num() == 2);
	CHECK((*Values)[0] == 1.0f);
	CHECK((*Values)[1] == 2.0f);
}

TEST_CASE("FBindableContainer.LegacyText.EmptyBindingClearsExistingBinding", "[UAF][unit][MustPass]")
{
	FBindableContainer Source = FBindableContainer::Make<TArray<float>>();
	const FString Text = ExportStructText(Source, Source);
	REQUIRE(Text.Contains(TEXT("Binding=None")));
	const FString Legacy = Text.Replace(TEXT("Binding=None"), TEXT("__Binding=()"));

	FBindableContainer Dst = FBindableContainer::Make<TArray<float>>();
	Dst.SetBinding(MakeTestBinding());
	const TCHAR* Buffer = *Legacy;
	REQUIRE(Dst.ImportTextItem(Buffer, 0, nullptr, nullptr));
	CHECK_FALSE(Dst.HasBinding());
}

// The bag's layout struct name hashes its property IDs, so text from another session or a loaded value can name a struct that doesn't exist here.
TEST_CASE("FBindableContainer.Text.UnresolvableBagStructPath", "[UAF][unit][MustPass]")
{
	FBindableContainer Source = FBindableContainer::Make<TArray<float>>();
	Source.SetConstantValue(TArray<float>{ 1.0f, 2.0f });
	const FString Text = ExportStructText(Source, Source);

	const FString BagPrefix = TEXT("ConstantValue=(Value=");
	const int32 PathStart = Text.Find(BagPrefix);
	REQUIRE(PathStart != INDEX_NONE);
	const int32 PathEnd = Text.Find(TEXT("("), ESearchCase::CaseSensitive, ESearchDir::FromStart, PathStart + BagPrefix.Len());
	REQUIRE(PathEnd != INDEX_NONE);
	const FString Unresolvable = Text.Left(PathStart + BagPrefix.Len()) + TEXT("/Engine/Transient.PropertyBag_0") + Text.Mid(PathEnd);

	FBindableContainer Dst;
	const TCHAR* Buffer = *Unresolvable;
	REQUIRE(Dst.ImportTextItem(Buffer, 0, nullptr, nullptr));
	CHECK(Dst.GetValueType() == Source.GetValueType());
	const TArray<float>* Values = Dst.GetConstantValuePtr<TArray<float>>();
	REQUIRE(Values != nullptr);
	CHECK(*Values == TArray<float>{ 1.0f, 2.0f });
}

// Delta text leaves out a constant that matches the defaults, so the import keeps the current constant.
TEST_CASE("FBindableContainer.Text.OmittedConstantKeepsCurrentValue", "[UAF][unit][MustPass]")
{
	FBindableContainer Default = FBindableContainer::Make<TArray<float>>();
	Default.SetConstantValue(TArray<float>{ 1.0f, 2.0f });
	FBindableContainer Source = Default;
	Source.SetBinding(MakeTestBinding());
	const FString Text = ExportStructText(Source, Default);
	REQUIRE_FALSE(Text.Contains(TEXT("ConstantValue")));

	FBindableContainer Dst = FBindableContainer::Make<TArray<float>>();
	Dst.SetConstantValue(TArray<float>{ 5.0f });
	const TCHAR* Buffer = *Text;
	REQUIRE(Dst.ImportTextItem(Buffer, 0, nullptr, nullptr));
	CHECK(Dst.HasBinding());
	const TArray<float>* Values = Dst.GetConstantValuePtr<TArray<float>>();
	REQUIRE(Values != nullptr);
	CHECK(*Values == TArray<float>{ 5.0f });
}

// A container with no declared type takes the text's type, so it needs a constant of that type even when the text leaves the constant out.
TEST_CASE("FBindableContainer.Text.OmittedConstantBuildsConstantForTextType", "[UAF][unit][MustPass]")
{
	const FString Text = TEXT("(ContainerType=Array,ValueType=Float,ValueTypeObject=None)");

	FBindableContainer Dst;
	const TCHAR* Buffer = *Text;
	REQUIRE(Dst.ImportTextItem(Buffer, 0, nullptr, nullptr));
	CHECK(Dst.GetValueType() == FAnimNextParamType::GetType<TArray<float>>());
	CHECK(Dst.GetValueProperty() != nullptr);
	const TArray<float>* Values = Dst.GetConstantValuePtr<TArray<float>>();
	REQUIRE(Values != nullptr);
	CHECK(Values->IsEmpty());
}

TEST_CASE("FBindableFloat.CopyAndCompare.IncludeBinding", "[UAF][unit][MustPass]")
{
	const UScriptStruct* Struct = FBindableFloat::StaticStruct();

	FBindableFloat Bound(42.5f);
	Bound.SetBinding(MakeTestBinding());

	FBindableFloat Copied(Bound);
	FBindableFloat ReflectedCopy;
	Struct->CopyScriptStruct(&ReflectedCopy, &Bound);
	CHECK(AreBindingsIdentical(Copied.GetBinding(), Bound.GetBinding()));
	CHECK(AreBindingsIdentical(ReflectedCopy.GetBinding(), Bound.GetBinding()));
	CHECK(Copied.GetBinding() != Bound.GetBinding());
	CHECK(Struct->CompareScriptStruct(&Copied, &Bound, PPF_None));
	CHECK(Struct->CompareScriptStruct(&ReflectedCopy, &Bound, PPF_None));

	// Values that only differ in their binding must not compare as identical
	FBindableFloat Unbound(42.5f);
	CHECK_FALSE(Struct->CompareScriptStruct(&Unbound, &Bound, PPF_None));
	FBindableFloat OtherSource(42.5f);
	OtherSource.SetBinding(MakeTestFunctionBinding());
	CHECK_FALSE(Struct->CompareScriptStruct(&OtherSource, &Bound, PPF_None));

	Copied.ClearBinding();
	CHECK(Bound.HasBinding());
}

TEST_CASE("FBindableFloat.DeltaSerialization.KeepsBindingWhenConstantIsDefault", "[UAF][unit][MustPass]")
{
	// The outer struct skips members that match its defaults, so a binding alone must make the bindable differ
	FUAFBindableMismatchNewFormat Src;
	Src.FloatVal.SetBinding(MakeTestBinding());
	FUAFBindableMismatchNewFormat Defaults;
	UScriptStruct* Struct = FUAFBindableMismatchNewFormat::StaticStruct();

	TArray<uint8> Buffer;
	FMemoryWriter MemWriter(Buffer);
	FObjectAndNameAsStringProxyArchive Writer(MemWriter, false);
	Struct->SerializeTaggedProperties(Writer, reinterpret_cast<uint8*>(&Src), Struct, reinterpret_cast<uint8*>(&Defaults));

	FUAFBindableMismatchNewFormat Dst;
	FMemoryReader MemReader(Buffer);
	FObjectAndNameAsStringProxyArchive Reader(MemReader, false);
	Struct->SerializeTaggedProperties(Reader, reinterpret_cast<uint8*>(&Dst), Struct, reinterpret_cast<uint8*>(&Defaults));

	CHECK(AreBindingsIdentical(Dst.FloatVal.GetBinding(), Src.FloatVal.GetBinding()));
	CHECK_FALSE(Dst.bBoolVal.HasBinding());
}

namespace
{

FAnimNextVariableReference MakeNamedReference()
{
	return FAnimNextVariableReference::FromNameUnqualified(FName("Trajectory"), NewObject<UUAFSharedVariables>());
}

FString ExportReferenceText(const FAnimNextVariableReference& Reference)
{
	FString Text;
	FAnimNextVariableReference::StaticStruct()->ExportText(Text, &Reference, nullptr, nullptr, PPF_None, nullptr);
	return Text;
}

} // namespace

TEST_CASE("FBindableStruct.LegacyVariableReference.TextMigration", "[UAF][unit][MustPass]")
{
	const FAnimNextVariableReference Previous = MakeNamedReference();
	const FString Text = ExportReferenceText(Previous);

	FBindableStruct Migrated(TBaseStructure<FVector>::Get());
	REQUIRE(FBindableStruct::StaticStruct()->ImportText(*Text, &Migrated, nullptr, PPF_None, GWarn, TEXT("LegacyTrajectory")));

	REQUIRE(Migrated.HasBinding());
	CHECK(Migrated.GetBinding()->SourceVariable == Previous);
	CHECK(Migrated.GetStructClass() == TBaseStructure<FVector>::Get());
}

TEST_CASE("FBindableStruct.LegacyVariableReference.TextMigration.AllPrefixes", "[UAF][unit][MustPass]")
{
	for (const TCHAR* Text : { TEXT("(Name=None)"), TEXT("  (Name=None)"), TEXT("( Name = None)"), TEXT("(Object=None)"), TEXT("(CachedGuid=00000000000000000000000000000000)") })
	{
		INFO(TCHAR_TO_UTF8(Text));
		FBindableStruct Migrated(TBaseStructure<FVector>::Get());
		REQUIRE(FBindableStruct::StaticStruct()->ImportText(Text, &Migrated, nullptr, PPF_None, GWarn, TEXT("LegacyPrefix")));

		// An empty reference converts to no binding, and the text is not read as a vector constant.
		CHECK_FALSE(Migrated.HasBinding());
		CHECK_FALSE(Migrated.GetConstantValue().IsValid());
		CHECK(Migrated.GetStructClass() == TBaseStructure<FVector>::Get());
	}
}

TEST_CASE("FBindableStruct.LegacyVariableReference.TextMigration.NestedWithSibling", "[UAF][unit][MustPass]")
{
	const FAnimNextVariableReference Previous = MakeNamedReference();
	const FString Text = ExportReferenceText(Previous) + TEXT(",Sibling=1)");
	const TCHAR* Buffer = *Text;

	FBindableStruct Migrated(TBaseStructure<FVector>::Get());
	REQUIRE(Migrated.ImportTextItem(Buffer, PPF_None, nullptr, GWarn));

	CHECK(Migrated.HasBinding());
	// The import stops after the reference so the enclosing struct can read its next field.
	CHECK(FStringView(Buffer) == TEXTVIEW(",Sibling=1)"));
}

TEST_CASE("FBindableStruct.LegacyVariableReference.TextMigration.MalformedFails", "[UAF][unit][MustPass]")
{
	FOutputDeviceNull NullErrorText;
	const FString Text = TEXT("(Name=\"unterminated");
	const TCHAR* Buffer = *Text;

	FBindableStruct Migrated(TBaseStructure<FVector>::Get());
	CHECK_FALSE(Migrated.ImportTextItem(Buffer, PPF_None, nullptr, &NullErrorText));
	CHECK_FALSE(Migrated.HasBinding());
}

TEST_CASE("FBindableStruct.LegacyVariableReference.TextMigration.NullErrorText", "[UAF][unit][MustPass]")
{
	const FAnimNextVariableReference Previous = MakeNamedReference();
	const FString Text = ExportReferenceText(Previous);
	const TCHAR* Buffer = *Text;

	FBindableStruct Migrated(TBaseStructure<FVector>::Get());
	REQUIRE(Migrated.ImportTextItem(Buffer, PPF_None, nullptr, nullptr));
	CHECK(Migrated.HasBinding());
}

TEST_CASE("FBindableStruct.LegacyVariableReference.PlainStructTextStillImports", "[UAF][unit][MustPass]")
{
	FBindableStruct Imported(TBaseStructure<FVector>::Get());
	REQUIRE(FBindableStruct::StaticStruct()->ImportText(TEXT("(X=1.0,Y=2.0,Z=3.0)"), &Imported, nullptr, PPF_None, GWarn, TEXT("PlainVector")));

	CHECK_FALSE(Imported.HasBinding());
	const FVector* Loaded = reinterpret_cast<const FVector*>(Imported.GetConstantValue().GetMemory());
	REQUIRE(Loaded != nullptr);
	CHECK(Loaded->Equals(FVector(1.0, 2.0, 3.0)));
}

TEST_CASE("FBindableStruct.LegacyVariableReference.ReferenceStructClassImportsAsPlainValue", "[UAF][unit][MustPass]")
{
	const FAnimNextVariableReference Previous = MakeNamedReference();
	const FString Text = ExportReferenceText(Previous);

	FBindableStruct Imported(FAnimNextVariableReference::StaticStruct());
	REQUIRE(FBindableStruct::StaticStruct()->ImportText(*Text, &Imported, nullptr, PPF_None, GWarn, TEXT("ReferenceConstant")));

	CHECK_FALSE(Imported.HasBinding());
	const FAnimNextVariableReference* Loaded = reinterpret_cast<const FAnimNextVariableReference*>(Imported.GetConstantValue().GetMemory());
	REQUIRE(Loaded != nullptr);
	CHECK(*Loaded == Previous);
}

TEST_CASE("FBindableStruct.LegacyVariableReference.StructWithNameFirstFieldStaysConstant", "[UAF][unit][MustPass]")
{
	FBindableStruct Imported(FUAFNameFirstTestStruct::StaticStruct());
	REQUIRE(FBindableStruct::StaticStruct()->ImportText(TEXT("(Name=Foo,Value=3)"), &Imported, nullptr, PPF_None, GWarn, TEXT("NameFirst")));

	CHECK_FALSE(Imported.HasBinding());
	const FUAFNameFirstTestStruct* Loaded = reinterpret_cast<const FUAFNameFirstTestStruct*>(Imported.GetConstantValue().GetMemory());
	REQUIRE(Loaded != nullptr);
	CHECK(Loaded->Name == FName("Foo"));
	CHECK(Loaded->Value == 3);
}

TEST_CASE("FBindableStruct.LegacyVariableReference.UnsetStructClassUsesConstantStruct", "[UAF][unit][MustPass]")
{
	FBindableStruct Imported;
	Imported.SetConstantValue(FInstancedStruct::Make(FUAFNameFirstTestStruct()));
	FUAFPropertyBinding Existing;
	Existing.SourceVariable = MakeNamedReference();
	Imported.SetBinding(Existing);
	REQUIRE(Imported.GetStructClass() == nullptr);

	REQUIRE(FBindableStruct::StaticStruct()->ImportText(TEXT("(Name=Foo,Value=3)"), &Imported, nullptr, PPF_None, GWarn, TEXT("NameFirst")));

	// The text is a plain value of the constant's struct, not a legacy reference.
	CHECK_FALSE(Imported.HasBinding());
	const FUAFNameFirstTestStruct* Loaded = reinterpret_cast<const FUAFNameFirstTestStruct*>(Imported.GetConstantValue().GetMemory());
	REQUIRE(Loaded != nullptr);
	CHECK(Loaded->Name == FName("Foo"));
	CHECK(Loaded->Value == 3);
}

TEST_CASE("FBindableStruct.LegacyVariableReference.EmptyStructTextClearsExistingBinding", "[UAF][unit][MustPass]")
{
	FBindableStruct Migrated(TBaseStructure<FVector>::Get());
	FUAFPropertyBinding Existing;
	Existing.SourceVariable = MakeNamedReference();
	Migrated.SetBinding(Existing);
	REQUIRE(Migrated.HasBinding());

	const FString Text = TEXT("(),Sibling=1)");
	const TCHAR* Buffer = *Text;
	REQUIRE(Migrated.ImportTextItem(Buffer, PPF_None, nullptr, GWarn));

	CHECK_FALSE(Migrated.HasBinding());
	CHECK(Migrated.GetStructClass() == TBaseStructure<FVector>::Get());
	// Only the empty struct text is consumed, so the parent can read its next property.
	CHECK(FString(Buffer).StartsWith(TEXT(",Sibling=")));
}

TEST_CASE("FBindableStruct.LegacyVariableReference.EmptyStructTextLeavesDefaults", "[UAF][unit][MustPass]")
{
	// A reference pin default exported against its defaults is "()".
	FBindableStruct Migrated(TBaseStructure<FVector>::Get());
	REQUIRE(FBindableStruct::StaticStruct()->ImportText(TEXT("()"), &Migrated, nullptr, PPF_None, GWarn, TEXT("EmptyReference")));

	CHECK_FALSE(Migrated.HasBinding());
	CHECK_FALSE(Migrated.GetConstantValue().IsValid());
	CHECK(Migrated.GetStructClass() == TBaseStructure<FVector>::Get());
}

// ===========================================================================
// SerializeFromMismatchedTag upgrade tests
// ===========================================================================

#if WITH_SERIALIZE_FROM_MISMATCHED_TAG

namespace
{

/** Serialize OldStruct data, deserialize into NewStruct — triggers SerializeFromMismatchedTag. */
template<typename TOld, typename TNew>
TNew MismatchRoundTrip(const TOld& OldInstance)
{
	FLogScopedVerbosityOverride AnimLogSuppressor(&LogAnimation, ELogVerbosity::Fatal);
	FLogScopedVerbosityOverride ClassLogSuppressor(&LogClass, ELogVerbosity::Error);

	UScriptStruct* OldStruct = TOld::StaticStruct();
	UScriptStruct* NewStruct = TNew::StaticStruct();

	TArray<uint8> Buffer;
	FMemoryWriter MemWriter(Buffer);
	FObjectAndNameAsStringProxyArchive Writer(MemWriter, false);
	OldStruct->SerializeTaggedProperties(Writer, (uint8*)&OldInstance, OldStruct, nullptr);

	TNew NewInstance;
	FMemoryReader MemReader(Buffer);
	FObjectAndNameAsStringProxyArchive Reader(MemReader, false);
	NewStruct->SerializeTaggedProperties(Reader, (uint8*)&NewInstance, NewStruct, nullptr);

	return NewInstance;
}

} /* anonymous namespace */

// ===========================================================================
// 1. POD type upgrades — happy path
// ===========================================================================

TEST_CASE("FBindableBool.MismatchedTag.Upgrade", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.bBoolVal = true;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.bBoolVal.GetConstantValue() == true);
	CHECK_FALSE(New.bBoolVal.HasBinding());
}

TEST_CASE("FBindableFloat.MismatchedTag.Upgrade", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.FloatVal = 42.5f;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.FloatVal.GetConstantValue() == 42.5f);
	CHECK_FALSE(New.FloatVal.HasBinding());
}

TEST_CASE("FBindableDouble.MismatchedTag.Upgrade", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.DoubleVal = 3.14;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.DoubleVal.GetConstantValue() == 3.14);
}

TEST_CASE("FBindableInt32.MismatchedTag.Upgrade", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.Int32Val = -999;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.Int32Val.GetConstantValue() == -999);
}

TEST_CASE("FBindableInt64.MismatchedTag.Upgrade", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.Int64Val = 9876543210LL;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.Int64Val.GetConstantValue() == 9876543210LL);
}

TEST_CASE("FBindableByte.MismatchedTag.Upgrade", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.ByteVal = 255;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.ByteVal.GetConstantValue() == 255);
}

TEST_CASE("FBindableName.MismatchedTag.Upgrade", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.NameVal = FName(TEXT("SomeTestName"));
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.NameVal.GetConstantValue() == FName(TEXT("SomeTestName")));
}

TEST_CASE("FBindableName.MismatchedTag.Upgrade.EmptyName", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.NameVal = NAME_None;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.NameVal.GetConstantValue() == NAME_None);
	CHECK_FALSE(New.NameVal.HasBinding());
}

// ===========================================================================
// 2. Struct-value type upgrades — happy path
// ===========================================================================

TEST_CASE("FBindableVector.MismatchedTag.Upgrade", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.VectorVal = FVector(1.0, 2.0, 3.0);
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.VectorVal.GetConstantValue().Equals(FVector(1.0, 2.0, 3.0)));
}

TEST_CASE("FBindableQuat.MismatchedTag.Upgrade", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.QuatVal = FQuat(0.0, 0.0, 0.707, 0.707);
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.QuatVal.GetConstantValue().Equals(FQuat(0.0, 0.0, 0.707, 0.707), KINDA_SMALL_NUMBER));
}

TEST_CASE("FBindableTransform.MismatchedTag.Upgrade", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.TransformVal = FTransform(FQuat::Identity, FVector(10.0, 20.0, 30.0), FVector(2.0));
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.TransformVal.GetConstantValue().GetTranslation().Equals(FVector(10.0, 20.0, 30.0)));
	CHECK(New.TransformVal.GetConstantValue().GetRotation().Equals(FQuat::Identity, KINDA_SMALL_NUMBER));
	CHECK(New.TransformVal.GetConstantValue().GetScale3D().Equals(FVector(2.0)));
}

// ===========================================================================
// 3. Struct-value LWC cross-precision upgrades
// ===========================================================================

TEST_CASE("FBindableVector.MismatchedTag.Upgrade.FromVector3f", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchLWCFloat Old;
	Old.VectorVal = FVector3f(4.0f, 5.0f, 6.0f);
	auto New = MismatchRoundTrip<FUAFBindableMismatchLWCFloat, FUAFBindableMismatchLWCNewFormat>(Old);
	CHECK(New.VectorVal.GetConstantValue().Equals(FVector(4.0, 5.0, 6.0), KINDA_SMALL_NUMBER));
}

TEST_CASE("FBindableVector.MismatchedTag.Upgrade.FromVector3d", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchLWCDouble Old;
	Old.VectorVal = FVector3d(7.0, 8.0, 9.0);
	auto New = MismatchRoundTrip<FUAFBindableMismatchLWCDouble, FUAFBindableMismatchLWCNewFormat>(Old);
	CHECK(New.VectorVal.GetConstantValue().Equals(FVector(7.0, 8.0, 9.0), KINDA_SMALL_NUMBER));
}

TEST_CASE("FBindableQuat.MismatchedTag.Upgrade.FromQuat4f", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchLWCFloat Old;
	Old.QuatVal = FQuat4f(0.0f, 1.0f, 0.0f, 0.0f);
	auto New = MismatchRoundTrip<FUAFBindableMismatchLWCFloat, FUAFBindableMismatchLWCNewFormat>(Old);
	CHECK(New.QuatVal.GetConstantValue().Equals(FQuat(0.0, 1.0, 0.0, 0.0), KINDA_SMALL_NUMBER));
}

TEST_CASE("FBindableQuat.MismatchedTag.Upgrade.FromQuat4d", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchLWCDouble Old;
	Old.QuatVal = FQuat4d(0.0, 0.0, 1.0, 0.0);
	auto New = MismatchRoundTrip<FUAFBindableMismatchLWCDouble, FUAFBindableMismatchLWCNewFormat>(Old);
	CHECK(New.QuatVal.GetConstantValue().Equals(FQuat(0.0, 0.0, 1.0, 0.0), KINDA_SMALL_NUMBER));
}

TEST_CASE("FBindableTransform.MismatchedTag.Upgrade.FromTransform3f", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchLWCFloat Old;
	Old.TransformVal = FTransform3f(FQuat4f::Identity, FVector3f(11.0f, 22.0f, 33.0f), FVector3f(2.0f));
	auto New = MismatchRoundTrip<FUAFBindableMismatchLWCFloat, FUAFBindableMismatchLWCNewFormat>(Old);
	CHECK(New.TransformVal.GetConstantValue().GetTranslation().Equals(FVector(11.0, 22.0, 33.0), KINDA_SMALL_NUMBER));
	CHECK(New.TransformVal.GetConstantValue().GetScale3D().Equals(FVector(2.0), KINDA_SMALL_NUMBER));
}

TEST_CASE("FBindableTransform.MismatchedTag.Upgrade.FromTransform3d", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchLWCDouble Old;
	Old.TransformVal = FTransform3d(FQuat4d::Identity, FVector3d(44.0, 55.0, 66.0), FVector3d(3.0));
	auto New = MismatchRoundTrip<FUAFBindableMismatchLWCDouble, FUAFBindableMismatchLWCNewFormat>(Old);
	CHECK(New.TransformVal.GetConstantValue().GetTranslation().Equals(FVector(44.0, 55.0, 66.0), KINDA_SMALL_NUMBER));
	CHECK(New.TransformVal.GetConstantValue().GetScale3D().Equals(FVector(3.0), KINDA_SMALL_NUMBER));
}

// ===========================================================================
// 4. Enum upgrades — type recovery
// ===========================================================================

TEST_CASE("FBindableEnum.MismatchedTag.Upgrade", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.EnumVal = EUAFTestEnum::ValueC;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.EnumVal.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueC));
	CHECK(New.EnumVal.GetEnumClass() == StaticEnum<EUAFTestEnum>());
}

TEST_CASE("FBindableEnum.MismatchedTag.Upgrade.ZeroValue", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.EnumVal = EUAFTestEnum::ValueA;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.EnumVal.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueA));
	CHECK(New.EnumVal.GetEnumClass() != nullptr);
}

TEST_CASE("FBindableEnum.MismatchedTag.Upgrade.ByteProperty", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.ByteEnumVal = EUAFTestByteEnum::ByteC;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.ByteEnumVal.GetConstantValue() == static_cast<int32>(EUAFTestByteEnum::ByteC));
	CHECK(New.ByteEnumVal.GetEnumClass() != nullptr);
	CHECK_FALSE(New.ByteEnumVal.HasBinding());
}

// ===========================================================================
// 5. Struct upgrade — type and value recovery
// ===========================================================================

TEST_CASE("FBindableStruct.MismatchedTag.Upgrade", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.StructVal.Vec = FVector(100.0, 200.0, 300.0);
	Old.StructVal.Quat = FQuat(0.0, 1.0, 0.0, 0.0);
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);

	CHECK(New.StructVal.GetStructClass() == FUAFNestedTestStruct::StaticStruct());
	CHECK_FALSE(New.StructVal.HasBinding());

	const FUAFNestedTestStruct* Loaded = reinterpret_cast<const FUAFNestedTestStruct*>(New.StructVal.GetConstantValue().GetMemory());
	REQUIRE(Loaded != nullptr);
	CHECK(Loaded->Vec.Equals(FVector(100.0, 200.0, 300.0)));
	CHECK(Loaded->Quat.Equals(FQuat(0.0, 1.0, 0.0, 0.0), KINDA_SMALL_NUMBER));
}

TEST_CASE("FBindableStruct.MismatchedTag.Upgrade.DefaultValues", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	/* StructVal keeps defaults */
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);

	CHECK(New.StructVal.GetStructClass() == FUAFNestedTestStruct::StaticStruct());
	const FUAFNestedTestStruct* Loaded = reinterpret_cast<const FUAFNestedTestStruct*>(New.StructVal.GetConstantValue().GetMemory());
	REQUIRE(Loaded != nullptr);
	CHECK(Loaded->Vec.Equals(FVector::ZeroVector));
	CHECK(Loaded->Transform.Equals(FTransform::Identity));
}

// ===========================================================================
// 6. Object upgrade — null, non-null, and class recovery
// ===========================================================================

TEST_CASE("FBindableObject.MismatchedTag.Upgrade.Null", "[UAF][unit][MustPass]")
{
	FUAFBindableMismatchOldFormat Old;
	Old.ObjectVal = nullptr;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);
	CHECK(New.ObjectVal.GetConstantValue() == nullptr);
	CHECK_FALSE(New.ObjectVal.HasBinding());
}

TEST_CASE("FBindableObject.MismatchedTag.Upgrade.NonNull", "[UAF][unit][MustPass]")
{
	/* Use a statically-available UObject — no NewObject needed. */
	UObject* TestObj = FUAFTestVars::StaticStruct();
	REQUIRE(TestObj != nullptr);

	FUAFBindableMismatchOldFormat Old;
	Old.ObjectVal = TestObj;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);

	CHECK(New.ObjectVal.GetConstantValue() == TestObj);
	CHECK_FALSE(New.ObjectVal.HasBinding());
}

TEST_CASE("FBindableObject.MismatchedTag.Upgrade.NonNull.ClassRecovery", "[UAF][unit][MustPass]")
{
	/* Verify ObjectClass is recovered — either from the tag type parameter or from the object itself. */
	UObject* TestObj = FUAFTestVars::StaticStruct();
	REQUIRE(TestObj != nullptr);

	FUAFBindableMismatchOldFormat Old;
	Old.ObjectVal = TestObj;
	auto New = MismatchRoundTrip<FUAFBindableMismatchOldFormat, FUAFBindableMismatchNewFormat>(Old);

	/* ObjectClass should be recovered — either from the tag's type parameter
	 * or from the loaded object's GetClass(). Either way it should not be null. */
	CHECK(New.ObjectVal.GetObjectClass() != nullptr);
}

// ===========================================================================
// 7. Failure cases — incompatible type conversions
// ===========================================================================

TEST_CASE("FBindableStruct.MismatchedTag.Fail.FromFloat", "[UAF][unit][MustPass]")
{
	/* Old struct has float StructVal — FBindableStruct expects NAME_StructProperty, gets NAME_FloatProperty.
	 * SerializeFromMismatchedTag should return false, property keeps default. */
	FUAFBindableMismatchIncompatible Old;
	Old.StructVal = 99.f;
	auto New = MismatchRoundTrip<FUAFBindableMismatchIncompatible, FUAFBindableMismatchNewFormat>(Old);

    /* FBindableStruct should remain default-constructed (empty FInstancedStruct, null StructClass) */
	CHECK(New.StructVal.GetConstantValue().GetMemory() == nullptr);
	CHECK(New.StructVal.GetStructClass() == nullptr);
	CHECK_FALSE(New.StructVal.HasBinding());
}

TEST_CASE("FBindableObject.MismatchedTag.Fail.FromInt", "[UAF][unit][MustPass]")
{
	/* Old struct has int32 ObjectVal — FBindableObject expects NAME_ObjectProperty, gets NAME_IntProperty. */
	FUAFBindableMismatchIncompatible Old;
	Old.ObjectVal = 42;
	auto New = MismatchRoundTrip<FUAFBindableMismatchIncompatible, FUAFBindableMismatchNewFormat>(Old);

	CHECK(New.ObjectVal.GetConstantValue() == nullptr);
	CHECK(New.ObjectVal.GetObjectClass() == nullptr);
	CHECK_FALSE(New.ObjectVal.HasBinding());
}

TEST_CASE("FBindableEnum.MismatchedTag.Fail.FromBool", "[UAF][unit][MustPass]")
{
	/* Old struct has bool EnumVal — FBindableEnum expects NAME_EnumProperty/NAME_ByteProperty, gets NAME_BoolProperty. */
	FUAFBindableMismatchIncompatible Old;
	Old.EnumVal = true;
	auto New = MismatchRoundTrip<FUAFBindableMismatchIncompatible, FUAFBindableMismatchNewFormat>(Old);

	CHECK(New.EnumVal.GetConstantValue() == 0);
	CHECK(New.EnumVal.GetEnumClass() == nullptr);
}

// ===========================================================================
// 8. Unresolvable type — direct call with hand-crafted tags
// ===========================================================================

TEST_CASE("FBindableStruct.MismatchedTag.Fail.UnresolvableStruct", "[UAF][unit][MustPass]")
{
	FLogScopedVerbosityOverride AnimLogSuppressor(&LogAnimation, ELogVerbosity::Fatal);

    /* Hand-craft a FPropertyTag with a struct type that doesn't exist. */
	FPropertyTag FakeTag;
	FakeTag.Type = NAME_StructProperty;
	UE::FPropertyTypeNameBuilder Builder;
	Builder.AddName(NAME_StructProperty);
	Builder.BeginParameters();
	Builder.AddName(FName(TEXT("FDeletedNonExistentStruct")));
	Builder.EndParameters();
	FakeTag.SetType(Builder.Build());
	FakeTag.Name = FName(TEXT("StructVal"));

    /* Create a buffer with some dummy data — the handler should fail before reading. */
	TArray<uint8> DummyBuffer;
	DummyBuffer.SetNumZeroed(64);
	FMemoryReader MemReader(DummyBuffer);
	FStructuredArchiveFromArchive Archive(MemReader);
	FStructuredArchive::FSlot Slot = Archive.GetSlot();

	FBindableStruct Dest;
	const bool bConverted = Dest.SerializeFromMismatchedTag(FakeTag, Slot);

	CHECK_FALSE(bConverted);
	CHECK(Dest.GetStructClass() == nullptr);
	CHECK(Dest.GetConstantValue().GetMemory() == nullptr);
}

TEST_CASE("FBindableEnum.MismatchedTag.Fail.UnresolvableEnum", "[UAF][unit][MustPass]")
{
	FLogScopedVerbosityOverride AnimLogSuppressor(&LogAnimation, ELogVerbosity::Fatal);

    /* Hand-craft a FPropertyTag with an enum type that doesn't exist. */
	FPropertyTag FakeTag;
	FakeTag.Type = NAME_EnumProperty;
	UE::FPropertyTypeNameBuilder Builder;
	Builder.AddName(NAME_EnumProperty);
	Builder.BeginParameters();
	Builder.AddName(FName(TEXT("EDeletedNonExistentEnum")));
	Builder.EndParameters();
	FakeTag.SetType(Builder.Build());
	FakeTag.Name = FName(TEXT("EnumVal"));

    /* Write an FName into a buffer — that's what EnumProperty serializes. */
	TArray<uint8> Buffer;
	FMemoryWriter MemWriter(Buffer);
	FName FakeEnumValueName(TEXT("SomeValue"));
	MemWriter << FakeEnumValueName;

	FMemoryReader MemReader(Buffer);
	FStructuredArchiveFromArchive Archive(MemReader);
	FStructuredArchive::FSlot Slot = Archive.GetSlot();

	FBindableEnum Dest;
	const bool bConverted = Dest.SerializeFromMismatchedTag(FakeTag, Slot);

    /* Should still return true (data was consumed), but EnumClass is null
     * and ConstantValue is 0 (GetValueByName fails → INDEX_NONE → fallback to 0). */
	CHECK(bConverted == true);
	CHECK(Dest.GetEnumClass() == nullptr);
	CHECK(Dest.GetConstantValue() == 0);
}

TEST_CASE("FBindableObject.MismatchedTag.Upgrade.UnresolvableClass", "[UAF][unit][MustPass]")
{
	FLogScopedVerbosityOverride AnimLogSuppressor(&LogAnimation, ELogVerbosity::Fatal);

	/* Hand-craft a tag with an object class that doesn't exist.
	 * The object itself is null, so GetClass() fallback also returns null. */
	FPropertyTag FakeTag;
	FakeTag.Type = NAME_ObjectProperty;
	UE::FPropertyTypeNameBuilder Builder;
	Builder.AddName(NAME_ObjectProperty);
	Builder.BeginParameters();
	Builder.AddName(FName(TEXT("UDeletedNonExistentClass")));
	Builder.EndParameters();
	FakeTag.SetType(Builder.Build());
	FakeTag.Name = FName(TEXT("ObjectVal"));

	/* Write a null UObject* to the buffer. */
	TArray<uint8> Buffer;
	FMemoryWriter MemWriter(Buffer);
	FObjectAndNameAsStringProxyArchive Writer(MemWriter, false);
	UObject* NullObj = nullptr;
	Writer << NullObj;

	FMemoryReader MemReader(Buffer);
	FObjectAndNameAsStringProxyArchive Reader(MemReader, false);
	FStructuredArchiveFromArchive Archive(Reader);
	FStructuredArchive::FSlot Slot = Archive.GetSlot();

	FBindableObject Dest;
	const bool bConverted = Dest.SerializeFromMismatchedTag(FakeTag, Slot);

	CHECK(bConverted == true);
	CHECK(Dest.GetConstantValue() == nullptr);
	CHECK(Dest.GetObjectClass() == nullptr);
}

// ===========================================================================
// 9. Same-type round-trip regression — ensure mismatch trait doesn't break normal serialization
// ===========================================================================

TEST_CASE("FBindableFloat.MismatchedTag.SameTypeRoundTrip", "[UAF][unit][MustPass]")
{
	FBindableFloat Src(42.5f);
	FBindableFloat Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == 42.5f);
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableEnum.MismatchedTag.SameTypeRoundTrip", "[UAF][unit][MustPass]")
{
	FBindableEnum Src(EUAFTestEnum::ValueC);
	FBindableEnum Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == static_cast<int32>(EUAFTestEnum::ValueC));
	CHECK(Dst.GetEnumClass() == StaticEnum<EUAFTestEnum>());
}

TEST_CASE("FBindableStruct.MismatchedTag.SameTypeRoundTrip", "[UAF][unit][MustPass]")
{
	FUAFNestedTestStruct Inner;
	Inner.Vec = FVector(1.0, 2.0, 3.0);
	FBindableStruct Src(Inner);
	FBindableStruct Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetStructClass() == FUAFNestedTestStruct::StaticStruct());
	const FUAFNestedTestStruct* Loaded = reinterpret_cast<const FUAFNestedTestStruct*>(Dst.GetConstantValue().GetMemory());
	REQUIRE(Loaded != nullptr);
	CHECK(Loaded->Vec.Equals(FVector(1.0, 2.0, 3.0)));
}

namespace
{

// Saves Previous as a FAnimNextVariableReference property, then loads it into a FBindableStruct property of the same name.
FBindableStruct LoadLegacyReferenceAsBindableStruct(const FAnimNextVariableReference& Previous, const FBindableStruct& Initial)
{
	const FName PropertyName("Trajectory");
	FInstancedPropertyBag OldLayout;
	OldLayout.AddProperty(PropertyName, EPropertyBagPropertyType::Struct, FAnimNextVariableReference::StaticStruct());
	OldLayout.SetValueStruct(PropertyName, Previous);
	FInstancedPropertyBag NewLayout;
	NewLayout.AddProperty(PropertyName, EPropertyBagPropertyType::Struct, FBindableStruct::StaticStruct());
	NewLayout.SetValueStruct(PropertyName, Initial);

	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive Save(Writer, false);
	const_cast<UPropertyBag*>(OldLayout.GetPropertyBagStruct())->SerializeItem(Save, OldLayout.GetMutableValue().GetMemory(), nullptr);
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive Load(Reader, false);
	const_cast<UPropertyBag*>(NewLayout.GetPropertyBagStruct())->SerializeItem(Load, NewLayout.GetMutableValue().GetMemory(), nullptr);

	const FPropertyBagPropertyDesc* Desc = NewLayout.FindPropertyDescByName(PropertyName);
	REQUIRE(Desc != nullptr);
	return *Desc->CachedProperty->ContainerPtrToValuePtr<FBindableStruct>(NewLayout.GetValue().GetMemory());
}

} // namespace

TEST_CASE("FBindableStruct.LegacyVariableReference.TaggedPropertyMigration", "[UAF][unit][MustPass]")
{
	const FAnimNextVariableReference Previous = MakeNamedReference();
	REQUIRE_FALSE(Previous.IsNone());

	const FBindableStruct Migrated = LoadLegacyReferenceAsBindableStruct(Previous, FBindableStruct(TBaseStructure<FVector>::Get()));

	REQUIRE(Migrated.HasBinding());
	CHECK(Migrated.GetBinding()->SourceType == EUAFBindingSourceType::Variable);
	CHECK(Migrated.GetBinding()->SourceVariable == Previous);
	// The generic struct path would have replaced the declared type with FAnimNextVariableReference.
	CHECK(Migrated.GetStructClass() == TBaseStructure<FVector>::Get());
}

TEST_CASE("FBindableStruct.LegacyVariableReference.EmptyReferenceClearsExistingBinding", "[UAF][unit][MustPass]")
{
	FBindableStruct Initial(TBaseStructure<FVector>::Get());
	FUAFPropertyBinding Existing;
	Existing.SourceVariable = MakeNamedReference();
	Initial.SetBinding(Existing);
	REQUIRE(Initial.HasBinding());

	const FBindableStruct Migrated = LoadLegacyReferenceAsBindableStruct(FAnimNextVariableReference(), Initial);

	CHECK_FALSE(Migrated.HasBinding());
	CHECK(Migrated.GetStructClass() == TBaseStructure<FVector>::Get());
}

TEST_CASE("FBindableStruct.LegacyVariableReference.TaggedReferenceStructClassStaysConstant", "[UAF][unit][MustPass]")
{
	const FAnimNextVariableReference Previous = MakeNamedReference();

	const FBindableStruct Migrated = LoadLegacyReferenceAsBindableStruct(Previous, FBindableStruct(FAnimNextVariableReference::StaticStruct()));

	CHECK_FALSE(Migrated.HasBinding());
	CHECK(Migrated.GetStructClass() == FAnimNextVariableReference::StaticStruct());
	const FAnimNextVariableReference* Loaded = reinterpret_cast<const FAnimNextVariableReference*>(Migrated.GetConstantValue().GetMemory());
	REQUIRE(Loaded != nullptr);
	CHECK(*Loaded == Previous);
}

TEST_CASE("FBindableStruct.LegacyVariableReference.TaggedUnsetStructClassUsesConstantStruct", "[UAF][unit][MustPass]")
{
	const FAnimNextVariableReference Previous = MakeNamedReference();
	FBindableStruct Initial;
	Initial.SetConstantValue(FInstancedStruct::Make(FAnimNextVariableReference()));
	REQUIRE(Initial.GetStructClass() == nullptr);

	const FBindableStruct Migrated = LoadLegacyReferenceAsBindableStruct(Previous, Initial);

	// The constant holds the reference itself, so the saved reference stays the constant.
	CHECK_FALSE(Migrated.HasBinding());
	const FAnimNextVariableReference* Loaded = reinterpret_cast<const FAnimNextVariableReference*>(Migrated.GetConstantValue().GetMemory());
	REQUIRE(Loaded != nullptr);
	CHECK(*Loaded == Previous);
}

TEST_CASE("FBindableObject.MismatchedTag.SameTypeRoundTrip", "[UAF][unit][MustPass]")
{
	FBindableObject Src((UObject*)nullptr);
	FBindableObject Dst = BinaryRoundTrip(Src);
	CHECK(Dst.GetConstantValue() == nullptr);
	CHECK_FALSE(Dst.HasBinding());
}

TEST_CASE("FBindableObject.MismatchedTag.SameTypeRoundTrip.NonNull", "[UAF][unit][MustPass]")
{
	/* Verify normal FBindableObject serialization still works with a non-null value. */
	UObject* TestObj = FUAFTestVars::StaticStruct();
	REQUIRE(TestObj != nullptr);

	FBindableObject Src(TestObj);
	FBindableObject Dst = BinaryRoundTrip(Src);

	CHECK(Dst.GetConstantValue() == TestObj);
	CHECK_FALSE(Dst.HasBinding());
}

#endif /* WITH_SERIALIZE_FROM_MISMATCHED_TAG */
