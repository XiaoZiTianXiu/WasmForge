// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "AnimNextTest.h"
#include "CQTest.h"
#include "Chooser.h"
#include "ChooserPlayerTraitData.h"
#include "ChooserTableEditorLibrary.h"
#include "NativeInputVariableTestTypes.h"
#include "ObjectTools.h"
#include "UAFChooserEditorLibrary.h"

TEST_CLASS(FUAFChooserEditorLibraryTests, "Animation.UAF.Chooser")
{
	UChooserTable* Chooser = nullptr;

	AFTER_EACH()
	{
		// Deleting doesn't collect garbage, and a chooser still in memory blocks creating one with its name on the next run
		UE::UAF::Tests::FUtils::CleanupAfterTests();
		if (Chooser)
		{
			ObjectTools::DeleteSingleObject(Chooser);
			Chooser = nullptr;
		}
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// Creates a UAF chooser with one float column and no Shared Variables assets.
	bool CreateChooser(const FString& InAssetName)
	{
		Chooser = UUAFChooserEditorLibrary::CreateUAFChooser(TEXT("/Game/UAFChooserEditorLibraryTests"), InAssetName, {});
		if (Chooser == nullptr)
		{
			return false;
		}

		// The chooser reports the new column as unbound until the test binds it.
		TestRunner->AddExpectedError(TEXT("Missing property binding"), EAutomationExpectedErrorFlags::Contains, 0);
		return UChooserTableEditorLibrary::AddColumn(Chooser, TEXT("/Script/Chooser.FloatRangeColumn")) == 0;
	}

	static UScriptStruct* GetInputStruct()
	{
		return const_cast<UScriptStruct*>(FUAFTestNativeInputSharedVariables::StaticStruct());
	}

	TEST_METHOD(SetColumnInputVariableBinding_NativeStructProvider_Binds)
	{
		ASSERT_THAT(IsTrue(CreateChooser(TEXT("CT_NativeStructProvider"))));
		ASSERT_THAT(IsTrue(UUAFChooserEditorLibrary::AddSharedVariablesStruct(Chooser, GetInputStruct())));

		const FName InputName = GET_MEMBER_NAME_CHECKED(FUAFTestNativeInputSharedVariables, NativeInput);
		ASSERT_THAT(IsTrue(UUAFChooserEditorLibrary::SetColumnInputVariableBinding(Chooser, 0, InputName, {}, GetInputStruct())));

		FName BoundName;
		TArray<FName> BoundSubPropertyPath;
		ASSERT_THAT(IsTrue(UUAFChooserEditorLibrary::GetColumnInputVariableBinding(Chooser, 0, BoundName, BoundSubPropertyPath)));
		ASSERT_THAT(AreEqual(InputName, BoundName));
	}

	TEST_METHOD(SharedVariablesStructs_AddGetRemove)
	{
		ASSERT_THAT(IsTrue(CreateChooser(TEXT("CT_SharedVariablesStructs"))));
		ASSERT_THAT(IsTrue(UUAFChooserEditorLibrary::AddSharedVariablesStruct(Chooser, GetInputStruct())));
		const TArray<UScriptStruct*> Structs = UUAFChooserEditorLibrary::GetSharedVariablesStructs(Chooser);
		ASSERT_THAT(AreEqual(1, Structs.Num()));
		ASSERT_THAT(IsTrue(Structs[0] == GetInputStruct()));

		TestRunner->AddExpectedMessagePlain(TEXT("is already referenced"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		ASSERT_THAT(IsFalse(UUAFChooserEditorLibrary::AddSharedVariablesStruct(Chooser, GetInputStruct())));

		ASSERT_THAT(IsTrue(UUAFChooserEditorLibrary::RemoveSharedVariablesStruct(Chooser, GetInputStruct())));
		ASSERT_THAT(IsTrue(UUAFChooserEditorLibrary::GetSharedVariablesStructs(Chooser).IsEmpty()));
	}

	// A struct the variables outliner can't add, here one without BlueprintType, can't be added.
	TEST_METHOD(AddSharedVariablesStruct_NonBlueprintTypeStruct_IsRejected)
	{
		ASSERT_THAT(IsTrue(CreateChooser(TEXT("CT_NonBlueprintTypeStruct"))));

		TestRunner->AddExpectedMessagePlain(TEXT("must be native, BlueprintType and not Hidden"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		ASSERT_THAT(IsFalse(UUAFChooserEditorLibrary::AddSharedVariablesStruct(Chooser, const_cast<UScriptStruct*>(FUAFTestNativeInternalSharedVariables::StaticStruct()))));
		ASSERT_THAT(IsTrue(UUAFChooserEditorLibrary::GetSharedVariablesStructs(Chooser).IsEmpty()));
	}

	// The chooser has the parameter, so the warning doesn't send the user to CreateUAFChooser.
	TEST_METHOD(SetColumnInputVariableBinding_NoVariableSources_Warns)
	{
		ASSERT_THAT(IsTrue(CreateChooser(TEXT("CT_NoVariableSources"))));

		TestRunner->AddExpectedMessagePlain(TEXT("has no variable sources"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		ASSERT_THAT(IsFalse(UUAFChooserEditorLibrary::SetColumnInputVariableBinding(Chooser, 0, TEXT("Missing"), {})));
	}

	// A struct that reaches the array without the picker, as a paste or a script can, is skipped and the warning names it.
	TEST_METHOD(SetColumnInputVariableBinding_SkippedStruct_IsNamed)
	{
		ASSERT_THAT(IsTrue(CreateChooser(TEXT("CT_SkippedStruct"))));
		for (FInstancedStruct& ContextEntry : Chooser->ContextData)
		{
			if (FUAFSharedVariablesContext* SharedVariablesContext = ContextEntry.GetMutablePtr<FUAFSharedVariablesContext>())
			{
				SharedVariablesContext->SharedVariablesStructs.Add(FUAFTestNativeInternalSharedVariables::StaticStruct());
			}
		}

		TestRunner->AddExpectedMessagePlain(TEXT("Skipped native structs, which must be native, BlueprintType and not Hidden: UAFTestNativeInternalSharedVariables"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		const FName InternalName = GET_MEMBER_NAME_CHECKED(FUAFTestNativeInternalSharedVariables, NativeInternal);
		ASSERT_THAT(IsFalse(UUAFChooserEditorLibrary::SetColumnInputVariableBinding(Chooser, 0, InternalName, {})));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
