// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "MassMovementEditorSubsystem.h"
#include "MassMovementFragments.h"
#include "MassMovementSettings.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMassMovementEditorSubsystemTest, "System.Mass.Editor.MovementStyles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMassMovementEditorSubsystemTest::RunTest(const FString& Parameters)
{
	UMassMovementEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UMassMovementEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	// Scripts reach the styles a Movement trait uses through these, with the references MakeMovementStyleRef returns
	for (const UScriptStruct* Struct : { FMassMovementStyleRef::StaticStruct(), FMassMovementStyle::StaticStruct(), FMassMovementStyleParameters::StaticStruct(),
		FMassMovementStyleSpeedParameters::StaticStruct(), FMassMovementParameters::StaticStruct() })
	{
		TestTrue(FString::Printf(TEXT("%s is a Python type"), *Struct->GetName()), Struct->HasMetaData(TEXT("PythonType")));
	}

	// The tests edit the project's settings object, so put its style list back afterward
	FArrayProperty* StylesProperty = FindFProperty<FArrayProperty>(UMassMovementSettings::StaticClass(), TEXT("MovementStyles"));
	TArray<FMassMovementStyle>& Styles = *StylesProperty->ContainerPtrToValuePtr<TArray<FMassMovementStyle>>(GetMutableDefault<UMassMovementSettings>());
	const TArray<FMassMovementStyle> SavedStyles = Styles;
	ON_SCOPE_EXIT { Styles = SavedStyles; };

	// Names no project defines
	const FName StyleName(*(TEXT("PATT_TestWalk_") + FGuid::NewGuid().ToString()));
	const FName UnknownName(*(TEXT("PATT_NoSuchStyle_") + FGuid::NewGuid().ToString()));
	Subsystem->AddMovementStyle(StyleName);
	TestTrue(TEXT("Style listed"), Subsystem->GetMovementStyleNames().Contains(StyleName));
	const FMassMovementStyle* Added = GetDefault<UMassMovementSettings>()->GetMovementStyles().FindByPredicate([StyleName](const FMassMovementStyle& Style)
	{
		return Style.Name == StyleName;
	});
	TestTrue(TEXT("Style has a new ID"), Added && Added->ID.IsValid());

	const FMassMovementStyleRef StyleRef = Subsystem->MakeMovementStyleRef(StyleName);
	TestTrue(TEXT("Reference names the style"), StyleRef.Name == StyleName && Added && StyleRef.ID == Added->ID);
	TestEqual(TEXT("Reference resolves by ID"), Subsystem->GetMovementStyleName(StyleRef), StyleName);

	FMassMovementStyleRef UnknownRef;
	UnknownRef.Name = StyleName;
	UnknownRef.ID = FGuid::NewGuid();
	TestEqual(TEXT("An unknown ID resolves to nothing, whatever the name"), Subsystem->GetMovementStyleName(UnknownRef), FName());
	TestEqual(TEXT("An unset reference resolves to nothing"), Subsystem->GetMovementStyleName(FMassMovementStyleRef()), FName());

	TestTrue(TEXT("Undo the add"), GEditor->UndoTransaction());
	TestFalse(TEXT("Add undone"), Subsystem->GetMovementStyleNames().Contains(StyleName));
	TestTrue(TEXT("Redo the add"), GEditor->RedoTransaction());
	TestTrue(TEXT("Add redone"), Subsystem->GetMovementStyleNames().Contains(StyleName));

	Subsystem->RemoveMovementStyle(StyleName);
	TestFalse(TEXT("Style removed"), Subsystem->GetMovementStyleNames().Contains(StyleName));
	TestEqual(TEXT("A removed style's reference no longer resolves"), Subsystem->GetMovementStyleName(StyleRef), FName());

	// Refusals
	AddExpectedErrorPlain(TEXT("AddMovementStyle: needs a style name"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("AddMovementStyle: the project already defines"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("MakeMovementStyleRef: the project defines no movement style"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("RemoveMovementStyle: the project defines no movement style"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("movement styles are named"), EAutomationExpectedErrorFlags::Contains, 2);
	Subsystem->AddMovementStyle(StyleName);
	const int32 StyleCount = Subsystem->GetMovementStyleNames().Num();
	Subsystem->AddMovementStyle(NAME_None);
	Subsystem->AddMovementStyle(StyleName);
	Subsystem->MakeMovementStyleRef(UnknownName);
	Subsystem->RemoveMovementStyle(UnknownName);
	TestEqual(TEXT("Refusals changed nothing"), Subsystem->GetMovementStyleNames().Num(), StyleCount);

	// Project Settings doesn't keep names unique; a name two styles share picks neither
	FMassMovementStyle& Duplicate = Styles.AddDefaulted_GetRef();
	Duplicate.Name = StyleName;
	Duplicate.ID = FGuid::NewGuid();
	TestFalse(TEXT("An ambiguous name gives no reference"), Subsystem->MakeMovementStyleRef(StyleName).ID.IsValid());
	Subsystem->RemoveMovementStyle(StyleName);
	TestEqual(TEXT("An ambiguous name removes nothing"), Subsystem->GetMovementStyleNames().Num(), StyleCount + 1);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
