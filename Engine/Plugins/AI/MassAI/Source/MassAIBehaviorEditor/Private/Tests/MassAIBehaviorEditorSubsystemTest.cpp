// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Editor.h"
#include "MassAIBehaviorEditorSubsystem.h"
#include "MassLookAtSettings.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMassAIBehaviorEditorSubsystemLookAtTest, "System.Mass.Editor.LookAtPriorities",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMassAIBehaviorEditorSubsystemLookAtTest::RunTest(const FString& Parameters)
{
	UMassAIBehaviorEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UMassAIBehaviorEditorSubsystem>() : nullptr;
	if (!TestNotNull(TEXT("Subsystem"), Subsystem))
	{
		return false;
	}

	// The tests name a priority slot on the project's settings object, so put the slot back afterward
	const FStructProperty* PrioritiesProperty = FindFProperty<FStructProperty>(UMassLookAtSettings::StaticClass(), TEXT("Priorities"));
	if (!TestNotNull(TEXT("Priorities property"), PrioritiesProperty))
	{
		return false;
	}
	const int32 Slot = PrioritiesProperty->ArrayDim - 1;
	FMassLookAtPriorityInfo& Info = *PrioritiesProperty->ContainerPtrToValuePtr<FMassLookAtPriorityInfo>(GetMutableDefault<UMassLookAtSettings>(), Slot);
	FMassLookAtPriorityInfo& OtherInfo = *PrioritiesProperty->ContainerPtrToValuePtr<FMassLookAtPriorityInfo>(GetMutableDefault<UMassLookAtSettings>(), Slot - 1);
	const FMassLookAtPriorityInfo SavedInfo = Info;
	const FMassLookAtPriorityInfo SavedOtherInfo = OtherInfo;
	ON_SCOPE_EXIT { Info = SavedInfo; OtherInfo = SavedOtherInfo; };

	// Names no project defines
	const FName PriorityName(*(TEXT("PATT_TestPriority_") + FGuid::NewGuid().ToString()));
	const FName UnknownName(*(TEXT("PATT_NoSuchPriority_") + FGuid::NewGuid().ToString()));
	Info.Name = PriorityName;
	Info.Priority.Set(static_cast<uint8>(Slot));

	TestTrue(TEXT("Priority listed"), Subsystem->GetLookAtPriorityNames().Contains(PriorityName));
	const FMassLookAtPriority Priority = Subsystem->MakeLookAtPriority(PriorityName);
	TestTrue(TEXT("Priority value"), Priority.IsValid() && Priority.Get() == Slot);
	TestEqual(TEXT("Priority name read back"), Subsystem->GetLookAtPriorityName(Priority), PriorityName);
	TestEqual(TEXT("An unset priority has no name"), Subsystem->GetLookAtPriorityName(FMassLookAtPriority()), FName());

	AddExpectedErrorPlain(TEXT("MakeLookAtPriority: the project defines no look-at priority"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("An unknown name gives an unset priority"), Subsystem->MakeLookAtPriority(UnknownName).IsValid());

	// Project Settings doesn't keep names unique; a name two priorities share picks neither
	OtherInfo.Name = PriorityName;
	OtherInfo.Priority.Set(static_cast<uint8>(Slot - 1));
	AddExpectedErrorPlain(TEXT("look-at priorities are named"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("An ambiguous name gives an unset priority"), Subsystem->MakeLookAtPriority(PriorityName).IsValid());
	OtherInfo = SavedOtherInfo;

	Info.Name = NAME_None;
	TestFalse(TEXT("An unnamed slot is not listed"), Subsystem->GetLookAtPriorityNames().Contains(PriorityName));
	TestFalse(TEXT("No unnamed entry is listed"), Subsystem->GetLookAtPriorityNames().Contains(NAME_None));
	TestEqual(TEXT("An unnamed slot's priority has no name"), Subsystem->GetLookAtPriorityName(Priority), FName());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
