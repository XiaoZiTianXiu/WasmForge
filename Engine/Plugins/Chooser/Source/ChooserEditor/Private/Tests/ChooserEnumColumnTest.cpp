// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chooser.h"
#include "ChooserTableEditorLibrary.h"
#include "EnumColumn.h"
#include "Misc/AutomationTest.h"
#include "OutputEnumColumn.h"
#include "VerseVM/VVMVerseEffectSet.h"

#if WITH_DEV_AUTOMATION_TESTS

// Enum cells store the enumerator name alongside the value, and PostLoad/EnumChanged restore the value from the name.  Every way of
// setting a cell has to keep the name in sync, or the edit is reverted the next time the chooser is loaded.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChooserEnumCellValueTest, "Chooser.Editing.EnumCellValues", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FChooserEnumCellValueTest::RunTest(const FString& Parameters)
{
	using FLib = UChooserTableEditorLibrary;

	UChooserTable* Chooser = NewObject<UChooserTable>(GetTransientPackage(), NAME_None, RF_Transactional);
	FLib::SetResultClass(Chooser, UObject::StaticClass());
	const int32 EnumColumnIndex = FLib::AddColumn(Chooser, TEXT("EnumColumn"));
	const int32 OutputColumnIndex = FLib::AddColumn(Chooser, TEXT("OutputEnumColumn"));
	FLib::AddRow(Chooser, TEXT("AssetChooser"));
	FLib::SetFallbackResultType(Chooser, TEXT("AssetChooser"));
	if (!TestEqual(TEXT("Columns added"), FLib::GetNumColumns(Chooser), 2))
	{
		return false;
	}

	auto GetEnumColumn = [Chooser, EnumColumnIndex]() -> FEnumColumn&
	{
		return Chooser->ColumnsStructs[EnumColumnIndex].GetMutable<FEnumColumn>();
	};
	auto GetOutputColumn = [Chooser, OutputColumnIndex]() -> FOutputEnumColumn&
	{
		return Chooser->ColumnsStructs[OutputColumnIndex].GetMutable<FOutputEnumColumn>();
	};

	// Regular enum: both columns
	const UEnum* Enum = StaticEnum<EEnumColumnCellValueComparison>();
	GetEnumColumn().InputValue.GetMutable<FEnumContextProperty>().Binding.Enum = Enum;
	GetOutputColumn().InputValue.GetMutable<FEnumContextProperty>().Binding.Enum = Enum;

	// store names for the initial values, so that a stale name would restore the old value
	GetEnumColumn().PostLoad();
	GetOutputColumn().PostLoad();

	TestTrue(TEXT("SetCellValue enum"), FLib::SetCellValue(Chooser, EnumColumnIndex, 0, TEXT("(Value=MatchAny,Comparison=MatchEqual)")));
	TestTrue(TEXT("SetCellValue output enum"), FLib::SetCellValue(Chooser, OutputColumnIndex, 0, TEXT("MatchAny")));
	TestTrue(TEXT("SetFallbackCellValue output enum"), FLib::SetFallbackCellValue(Chooser, OutputColumnIndex, TEXT("MatchNotEqual")));

	const uint8 MatchAny = static_cast<uint8>(EEnumColumnCellValueComparison::MatchAny);
	const uint8 MatchNotEqual = static_cast<uint8>(EEnumColumnCellValueComparison::MatchNotEqual);

	GetEnumColumn().PostLoad();
	GetOutputColumn().PostLoad();
	TestEqual(TEXT("Enum cell keeps its value after PostLoad"), GetEnumColumn().RowValues[0].Value, MatchAny);
	TestEqual(TEXT("Output enum cell keeps its value after PostLoad"), GetOutputColumn().RowValues[0].Value, MatchAny);
	TestEqual(TEXT("Output enum fallback keeps its value after PostLoad"), GetOutputColumn().FallbackValue.Value, MatchNotEqual);

	GetEnumColumn().EnumChanged(Enum);
	GetOutputColumn().EnumChanged(Enum);
	TestEqual(TEXT("Enum cell keeps its value after EnumChanged"), GetEnumColumn().RowValues[0].Value, MatchAny);
	TestEqual(TEXT("Output enum cell keeps its value after EnumChanged"), GetOutputColumn().RowValues[0].Value, MatchAny);
	TestEqual(TEXT("Output enum fallback keeps its value after EnumChanged"), GetOutputColumn().FallbackValue.Value, MatchNotEqual);

	// Bitflags enum: output column cells hold masks, so must not store or restore from a name.  EVerseEffectSet is used since it's a
	// UENUM(Flags) with uint8 values, which accepts "A|B" masks as text.
	const UEnum* FlagsEnum = StaticEnum<EVerseEffectSet>();
	GetOutputColumn().InputValue.GetMutable<FEnumContextProperty>().Binding.Enum = FlagsEnum;

	const uint8 Mask = static_cast<uint8>(EVerseEffectSet::Suspends | EVerseEffectSet::Decides);
	TestTrue(TEXT("SetCellValue bitflags mask"), FLib::SetCellValue(Chooser, OutputColumnIndex, 0, TEXT("Suspends|Decides")));
	TestEqual(TEXT("Bitflags cell value is the mask"), GetOutputColumn().RowValues[0].Value, Mask);
	TestTrue(TEXT("Bitflags cell stores no name"), GetOutputColumn().RowValues[0].ValueName.IsNone());

	// names saved by older versions are discarded, rather than overwriting the mask
	const FName StaleName = FlagsEnum->GetNameByValue(static_cast<int64>(EVerseEffectSet::Writes));
	GetOutputColumn().RowValues[0].ValueName = StaleName;
	GetOutputColumn().FallbackValue.Value = Mask;
	GetOutputColumn().FallbackValue.ValueName = StaleName;

	GetOutputColumn().PostLoad();
	TestEqual(TEXT("Bitflags cell keeps its mask after PostLoad"), GetOutputColumn().RowValues[0].Value, Mask);
	TestEqual(TEXT("Bitflags fallback keeps its mask after PostLoad"), GetOutputColumn().FallbackValue.Value, Mask);
	TestTrue(TEXT("Bitflags cell name cleared by PostLoad"), GetOutputColumn().RowValues[0].ValueName.IsNone());
	TestTrue(TEXT("Bitflags fallback name cleared by PostLoad"), GetOutputColumn().FallbackValue.ValueName.IsNone());

	GetOutputColumn().RowValues[0].ValueName = StaleName;
	GetOutputColumn().EnumChanged(FlagsEnum);
	TestEqual(TEXT("Bitflags cell keeps its mask after EnumChanged"), GetOutputColumn().RowValues[0].Value, Mask);

	return true;
}

#endif
