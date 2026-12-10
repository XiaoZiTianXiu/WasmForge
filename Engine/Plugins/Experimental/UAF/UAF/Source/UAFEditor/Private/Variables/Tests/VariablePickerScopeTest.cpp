// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/VariablePickerArgs.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::UAF::Editor
{

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVariablePickerExcludeScopeTest, "Animation.UAF.Editor.VariablePicker.ExcludeScope",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVariablePickerExcludeScopeTest::RunTest(const FString& InParameters)
{
	struct FScopeCase
	{
		const TCHAR* Metadata;
		bool bInput;
		bool bInternal;
		bool bLocal;
		bool bOutput;
	};
	const FScopeCase Cases[] =
	{
		{ TEXT("Input"), false, true, true, true },
		{ TEXT("Internal"), true, false, true, true },
		{ TEXT("Local"), true, true, false, true },
		{ TEXT("Output"), true, true, true, false },
		{ TEXT("Input,Internal"), false, false, true, true },
		{ TEXT("Input,Local"), false, true, false, true },
		{ TEXT("Internal,Local"), true, false, false, true },
		{ TEXT("Internal,Output"), true, false, true, false },
		{ TEXT("Input,Internal,Local"), false, false, false, true },
		{ TEXT(" Local, Input, Local , "), false, true, false, true },
		{ TEXT(""), true, true, true, true },
	};
	const EAnimNextExportedVariableFlags InputFlags = EAnimNextExportedVariableFlags::Declared | EAnimNextExportedVariableFlags::Public | EAnimNextExportedVariableFlags::Input;
	const EAnimNextExportedVariableFlags InternalFlags = EAnimNextExportedVariableFlags::Declared | EAnimNextExportedVariableFlags::Public;
	const EAnimNextExportedVariableFlags LocalFlags = EAnimNextExportedVariableFlags::Declared;
	const EAnimNextExportedVariableFlags OutputFlags = EAnimNextExportedVariableFlags::Declared | EAnimNextExportedVariableFlags::Public | EAnimNextExportedVariableFlags::Output;

	FVariablePickerArgs Args;
	for (const FScopeCase& ScopeCase : Cases)
	{
		Args.SetExcludedScopesFromMetadata(ScopeCase.Metadata);
		TestEqual(FString::Printf(TEXT("'%s': Input"), ScopeCase.Metadata), Args.IsScopeAllowed(InputFlags), ScopeCase.bInput);
		TestEqual(FString::Printf(TEXT("'%s': Internal"), ScopeCase.Metadata), Args.IsScopeAllowed(InternalFlags), ScopeCase.bInternal);
		TestEqual(FString::Printf(TEXT("'%s': Local"), ScopeCase.Metadata), Args.IsScopeAllowed(LocalFlags), ScopeCase.bLocal);
		TestEqual(FString::Printf(TEXT("'%s': Output"), ScopeCase.Metadata), Args.IsScopeAllowed(OutputFlags), ScopeCase.bOutput);
		TestEqual(FString::Printf(TEXT("'%s': requires scope flags"), ScopeCase.Metadata), Args.RequiresScopeFlags(),
			ScopeCase.bInput != ScopeCase.bInternal || ScopeCase.bOutput != ScopeCase.bInternal);
		TestEqual(FString::Printf(TEXT("'%s': requires Output flags"), ScopeCase.Metadata), Args.RequiresOutputFlags(), ScopeCase.bOutput != ScopeCase.bInternal);

		Args.SetExcludedScopesFromMetadata(ScopeCase.Metadata, true);
		TestTrue(TEXT("Input references ignore ExcludeScope metadata"), Args.ExcludedScopes.IsEmpty());
		TestFalse(TEXT("Ignored metadata does not require scope flags"), Args.RequiresScopeFlags());
		// Input-only selection is enforced by the existing inclusion filter, not the metadata.
		const EAnimNextExportedVariableFlags InputInclusionFilter = EAnimNextExportedVariableFlags::Declared | EAnimNextExportedVariableFlags::Input;
		auto IsInputSelectable = [&Args, InputInclusionFilter](EAnimNextExportedVariableFlags Flags)
		{
			return EnumHasAllFlags(Flags, InputInclusionFilter) && Args.IsScopeAllowed(Flags);
		};
		TestTrue(TEXT("Input references always allow Input"), IsInputSelectable(InputFlags));
		TestFalse(TEXT("Input references never allow Internal"), IsInputSelectable(InternalFlags));
		TestFalse(TEXT("Input references never allow Local"), IsInputSelectable(LocalFlags));
	}

	return true;
}

}

#endif // WITH_DEV_AUTOMATION_TESTS
