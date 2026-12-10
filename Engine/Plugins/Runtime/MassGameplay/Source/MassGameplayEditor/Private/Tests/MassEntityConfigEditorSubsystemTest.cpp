// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassEntityConfigEditorTestTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "MassAssortedFragmentsTrait.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityConfigEditorSubsystem.h"
#include "Misc/AutomationTest.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMassEntityConfigEditorSubsystemAssortedTest, "System.Mass.Editor.EntityConfigSubsystem.AssortedFragments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMassEntityConfigEditorSubsystemAssortedTest::RunTest(const FString& Parameters)
{
	UMassEntityConfigEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UMassEntityConfigEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}
	const UFunction* AddFunction = UMassEntityConfigEditorSubsystem::StaticClass()->FindFunctionByName(TEXT("AddAssortedFragment"));
	TestTrue(TEXT("Python only"), AddFunction && AddFunction->HasMetaData(TEXT("PythonCallable")) && !AddFunction->HasAnyFunctionFlags(FUNC_BlueprintCallable));

	TStrongObjectPtr<UMassEntityConfigAsset> Config(NewObject<UMassEntityConfigAsset>(GetTransientPackage()));
	UMassEntityTraitBase* Trait = Config->AddTrait(UMassAssortedFragmentsTrait::StaticClass());
	UScriptStruct* FragmentType = FMassEntityConfigEditorTestFragment::StaticStruct();
	UScriptStruct* TagType = FMassEntityConfigEditorTestTag::StaticStruct();

	Subsystem->AddAssortedFragment(Trait, FragmentType, TEXT("(Value=7)"));
	TestEqual(TEXT("Fragment added"), Subsystem->GetAssortedFragmentTypes(Trait), TArray<UScriptStruct*>({ FragmentType }));
	TestTrue(TEXT("Fragment value set"), Subsystem->GetAssortedFragmentText(Trait, FragmentType).Contains(TEXT("Value=7")));

	Subsystem->SetAssortedFragmentText(Trait, FragmentType, TEXT("  (Scale=2.5)  "));
	const FString Text = Subsystem->GetAssortedFragmentText(Trait, FragmentType);
	TestTrue(TEXT("Fragment value changed"), Text.Contains(TEXT("Scale=2.5")));
	TestTrue(TEXT("Fields left out keep their values"), Text.Contains(TEXT("Value=7")));

	Subsystem->SetAssortedFragmentText(Trait, FragmentType, TEXT("(Values[0]=4)"));
	TestTrue(TEXT("The index after the last element adds one"), Subsystem->GetAssortedFragmentText(Trait, FragmentType).Contains(TEXT("Values=(4)")));
	const FString ObjectText = FString::Printf(TEXT("(Object=\"%s\")"), *Config->GetPathName());
	Subsystem->SetAssortedFragmentText(Trait, FragmentType, ObjectText);
	TestTrue(TEXT("An object path that resolves is set"), Subsystem->GetAssortedFragmentText(Trait, FragmentType).Contains(Config->GetName()));
	Subsystem->SetAssortedFragmentText(Trait, FragmentType, TEXT("(Object=None)"));
	TestFalse(TEXT("None clears the object"), Subsystem->GetAssortedFragmentText(Trait, FragmentType).Contains(Config->GetName()));

	Subsystem->AddAssortedTag(Trait, TagType);
	TestEqual(TEXT("Tag added"), Subsystem->GetAssortedTagTypes(Trait), TArray<UScriptStruct*>({ TagType }));

	TestTrue(TEXT("Undo the tag"), GEditor->UndoTransaction());
	TestEqual(TEXT("Tag undone"), Subsystem->GetAssortedTagTypes(Trait).Num(), 0);
	TestTrue(TEXT("Redo the tag"), GEditor->RedoTransaction());
	TestEqual(TEXT("Tag redone"), Subsystem->GetAssortedTagTypes(Trait).Num(), 1);

	TestTrue(TEXT("The config validates"), Config->GetMutableConfig().ValidateEntityTemplate(*GEditor->GetEditorWorldContext().World()));

	Subsystem->RemoveAssortedElement(Trait, TagType);
	Subsystem->RemoveAssortedElement(Trait, FragmentType);
	TestEqual(TEXT("Fragment removed"), Subsystem->GetAssortedFragmentTypes(Trait).Num(), 0);
	TestEqual(TEXT("Tag removed"), Subsystem->GetAssortedTagTypes(Trait).Num(), 0);

	// Refusals, each changing nothing
	Subsystem->AddAssortedFragment(Trait, FragmentType, FString());
	AddExpectedErrorPlain(TEXT("needs an Assorted Fragments trait"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("needs a fragment struct (a child of FMassFragment)"), EAutomationExpectedErrorFlags::Contains, 3);
	AddExpectedErrorPlain(TEXT("needs a tag struct (a child of FMassTag)"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("already adds"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("MassEntityConfigEditorTestFragment has no field 'NoSuchField'"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("is not in the struct's text form"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("does not add"), EAutomationExpectedErrorFlags::Contains, 3);
	AddExpectedErrorPlain(TEXT("is not a valid MassEntityConfigEditorTestFragment value"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("Values[1] is past the end of Values's 0 elements"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("no object '/Script/MassGameplayEditor.PATT_NoSuchObject' exists"), EAutomationExpectedErrorFlags::Contains, 1);

	UMassEntityTraitBase* MovementlessTrait = NewObject<UMassEntityTraitBase>(Config.Get(), UMassAssortedFragmentsTrait::StaticClass());
	Subsystem->AddAssortedFragment(nullptr, FragmentType, FString());
	Subsystem->AddAssortedFragment(Trait, TagType, FString());
	Subsystem->AddAssortedFragment(Trait, FMassFragment::StaticStruct(), FString());
	Subsystem->AddAssortedFragment(Trait, TBaseStructure<FVector>::Get(), FString());
	Subsystem->AddAssortedTag(Trait, FragmentType);
	Subsystem->AddAssortedFragment(Trait, FragmentType, FString());
	Subsystem->SetAssortedFragmentText(Trait, FragmentType, TEXT("(NoSuchField=1)"));
	Subsystem->SetAssortedFragmentText(Trait, FragmentType, TEXT("Value=3"));
	Subsystem->RemoveAssortedElement(Trait, TBaseStructure<FVector>::Get());
	Subsystem->GetAssortedFragmentText(Trait, TagType);
	Subsystem->GetAssortedFragmentText(Trait, nullptr);
	Subsystem->SetAssortedFragmentText(Trait, FragmentType, TEXT("(Value=3)(Value=9)"));
	Subsystem->SetAssortedFragmentText(Trait, FragmentType, TEXT("(Values[1]=4)"));
	Subsystem->SetAssortedFragmentText(Trait, FragmentType, ObjectText);
	Subsystem->SetAssortedFragmentText(Trait, FragmentType, TEXT("(Value=3,Object=\"/Script/MassGameplayEditor.PATT_NoSuchObject\")"));
	TestTrue(TEXT("A refused value changes nothing"), Subsystem->GetAssortedFragmentText(Trait, FragmentType).Contains(TEXT("Value=1")));
	TestTrue(TEXT("An unresolved object path keeps the reference"), Subsystem->GetAssortedFragmentText(Trait, FragmentType).Contains(Config->GetName()));
	TestEqual(TEXT("Refusals added no fragment"), Subsystem->GetAssortedFragmentTypes(Trait).Num(), 1);
	TestEqual(TEXT("Refusals added no tag"), Subsystem->GetAssortedTagTypes(Trait).Num(), 0);
	TestEqual(TEXT("Another trait is untouched"), Subsystem->GetAssortedFragmentTypes(MovementlessTrait).Num(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
