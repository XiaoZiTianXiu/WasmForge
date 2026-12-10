// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "CQTest.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNextTest.h"
#include "EditorUtils.h"
#include "ObjectTools.h"
#include "ScopedTransaction.h"
#include "UncookedOnlyUtils.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"

// UE-407248: renaming a UAF System variable to an empty name must be rejected, not committed as None
TEST_CLASS(FUAFVariableRenameEmptyNameTests, "Animation.UAF.Functional")
{
	UUAFSystem* System = nullptr;
	UAnimNextVariableEntry* VariableEntry = nullptr;

	BEFORE_EACH()
	{
		System = Cast<UUAFSystem>(UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("SYS_RenameEmptyName")));
		ASSERT_THAT(IsNotNull(System));
		VariableEntry = UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<bool>(), TEXT("V1"), TEXT("false"));
		ASSERT_THAT(IsNotNull(VariableEntry));
	}

	AFTER_EACH()
	{
		if (IsValid(System))
		{
			ObjectTools::DeleteSingleObject(System, /*bPerformReferenceCheck*/ false);
		}
		System = nullptr;
		VariableEntry = nullptr;
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// The Variables outliner label verifies the typed text with IsValidParameterNameForEntry before committing it
	TEST_METHOD(ValidateName_EmptyOrNoneName_IsRejected)
	{
		FText ErrorText;
		ASSERT_THAT(IsFalse(UE::UAF::Editor::FUtils::IsValidParameterNameForEntry(VariableEntry, FText::GetEmpty(), ErrorText), TEXT("An empty variable name must be rejected")));
		ASSERT_THAT(IsFalse(ErrorText.IsEmpty(), TEXT("Rejecting an empty name must give an error message")));

		const FText EmptyNameErrorText = ErrorText;

		ErrorText = FText::GetEmpty();
		ASSERT_THAT(IsFalse(UE::UAF::Editor::FUtils::IsValidParameterNameForEntry(VariableEntry, FText::FromName(NAME_None), ErrorText), TEXT("A name that resolves to NAME_None must be rejected")));
		ASSERT_THAT(IsFalse(ErrorText.IsEmpty(), TEXT("Rejecting a None name must give an error message")));
		ASSERT_THAT(IsFalse(ErrorText.EqualTo(EmptyNameErrorText), TEXT("A typed None must not be reported as an empty name")));

		// Control: a regular name is still accepted
		ErrorText = FText::GetEmpty();
		ASSERT_THAT(IsTrue(UE::UAF::Editor::FUtils::IsValidParameterNameForEntry(VariableEntry, FText::FromString(TEXT("V2")), ErrorText), TEXT("A valid name must be accepted")));
	}

	// The outliner commit path (FVariablesOutlinerEntryItem::Rename) calls RenameVariable; NAME_None must not be committed
	TEST_METHOD(RenameVariable_ToNone_IsRefused)
	{
		TestRunner->AddExpectedError(TEXT("FUtils::RenameVariable: Invalid name supplied"), EAutomationExpectedErrorFlags::Contains, 1);
		bool bRenamed = true;
		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFVariableRenameEmptyNameTests", "RenameToNone", "Rename variable"));
			bRenamed = UE::UAF::UncookedOnly::FUtils::RenameVariable(VariableEntry, NAME_None, true, false);
		}

		ASSERT_THAT(IsFalse(bRenamed, TEXT("RenameVariable must report a refused rename")));
		const IUAFRigVMVariableInterface* Variable = VariableEntry;
		ASSERT_THAT(AreEqual(FName(TEXT("V1")), Variable->GetVariableName(), TEXT("Renaming to NAME_None must keep the old name")));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::FindEntryByName(System, TEXT("V1"))));
	}

	// A script can skip the editor name check, so RenameVariable must refuse a name that another entry already uses
	TEST_METHOD(RenameVariable_ToExistingName_IsRefused)
	{
		UAnimNextVariableEntry* OtherEntry = UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<bool>(), TEXT("V2"), TEXT("true"));
		ASSERT_THAT(IsNotNull(OtherEntry));

		TestRunner->AddExpectedError(TEXT("FUtils::RenameVariable: Name 'V2' is already used by another entry"), EAutomationExpectedErrorFlags::Contains, 1, /*IsRegex*/ false);
		bool bRenamed = true;
		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFVariableRenameEmptyNameTests", "RenameToExisting", "Rename variable"));
			bRenamed = UE::UAF::UncookedOnly::FUtils::RenameVariable(VariableEntry, TEXT("V2"), true, false);
		}

		ASSERT_THAT(IsFalse(bRenamed, TEXT("RenameVariable must refuse a name that another entry uses")));
		const IUAFRigVMVariableInterface* Variable = VariableEntry;
		const IUAFRigVMVariableInterface* OtherVariable = OtherEntry;
		ASSERT_THAT(AreEqual(FName(TEXT("V1")), Variable->GetVariableName(), TEXT("A refused rename must keep the old name")));
		ASSERT_THAT(AreEqual(FName(TEXT("V2")), OtherVariable->GetVariableName(), TEXT("A refused rename must not change the other entry")));

		// Control: a rename to the current name is not a collision
		ASSERT_THAT(IsTrue(UE::UAF::UncookedOnly::FUtils::RenameVariable(VariableEntry, TEXT("V1"), true, false), TEXT("A rename to the current name must be accepted")));
	}

	// The scripting library returns the RenameVariable result to Python callers
	TEST_METHOD(LibraryRenameVariable_ToNone_ReturnsFalse)
	{
		TestRunner->AddExpectedError(TEXT("FUtils::RenameVariable: Invalid name supplied"), EAutomationExpectedErrorFlags::Contains, 1);
		bool bRenamed = true;
		{
			FScopedTransaction Transaction(NSLOCTEXT("UAFVariableRenameEmptyNameTests", "LibraryRenameToNone", "Rename variable"));
			bRenamed = UUAFRigVMAssetLibrary::RenameVariable(System, TEXT("V1"), NAME_None, true, false);
		}

		ASSERT_THAT(IsFalse(bRenamed, TEXT("The library must return false when the rename is refused")));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::FindEntryByName(System, TEXT("V1"))));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
