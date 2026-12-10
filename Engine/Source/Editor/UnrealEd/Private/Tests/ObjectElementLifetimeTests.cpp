// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "Curves/CurveFloat.h"
#include "Editor.h"
#include "Elements/Framework/EngineElementsLibrary.h"
#include "Elements/Framework/TypedElementRegistry.h"
#include "Elements/Object/ObjectElementData.h"
#include "Engine/Selection.h"
#include "Misc/ScopeExit.h"
#include "ObjectTools.h"
#include "Tests/TestAssetSandbox.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

// An object element can outlive its object when something (e.g. a selection set) still holds a handle to it.
// Garbage collection destroys the element, but the registry only removes its data later, and that removal
// builds a debug id from the element's object. The element must not keep pointing at the collected object.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FObjectElementOfCollectedObjectIsClearedTest, "System.Editor.UnrealEd.TypedElements.ObjectElementOfCollectedObjectIsCleared", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FObjectElementOfCollectedObjectIsClearedTest::RunTest(const FString& Parameters)
{
	UTypedElementRegistry* Registry = UTypedElementRegistry::GetInstance();
	UTEST_NOT_NULL(TEXT("Typed element registry"), Registry);

	FString CurveFullName;
	FTypedElementHandle Handle;
	{
		UCurveFloat* Curve = NewObject<UCurveFloat>(GetTransientPackage(), NAME_None, RF_Transient);
		CurveFullName = Curve->GetFullName();
		Handle = UEngineElementsLibrary::AcquireEditorObjectElementHandle(Curve);
	}
	UTEST_TRUE(TEXT("Acquired an object element handle"), Handle.IsSet());

#if DO_CHECK
	// Match this curve only: the GC may also collect other objects whose elements are still referenced.
	AddExpectedMessagePlain(FString::Printf(TEXT("Object element for '%s' is still externally referenced while its object is garbage collected"), *CurveFullName), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
#endif

	{
		// Keep the destroyed element's data alive until it has been checked, as it is within a frame.
		UTypedElementRegistry::FDisableElementDestructionOnGC DisableElementDestruction(Registry);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, /*bPerformFullPurge=*/true);

		// A null object is also what keeps the debug id built on data removal from reading the collected object.
		UTEST_NULL(TEXT("The element no longer points at the collected object"), ObjectElementDataUtil::GetObjectFromHandle(Handle));
	}

	// Release before the end-of-frame removal: a handle released after its data was reset would release a reference it no longer owns.
	Handle.Release();

	return true;
}

// Duplicating an asset must not change whether the source is selected. Selecting a source nobody had selected
// leaves an element handle in the global selection that outlives the source once it is collected.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDuplicateSingleObjectPreservesSelectionTest, "System.Editor.UnrealEd.ObjectTools.DuplicateSingleObjectPreservesSelection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDuplicateSingleObjectPreservesSelectionTest::RunTest(const FString& Parameters)
{
	UTEST_NOT_NULL(TEXT("GEditor"), GEditor);
	USelection* Selection = GEditor->GetSelectedObjects();
	UTEST_NOT_NULL(TEXT("Global object selection"), Selection);

	FTestAssetSandbox Sandbox(TEXT("DuplicateSingleObjectSelection"));
	TStrongObjectPtr<UCurveFloat> Source(NewObject<UCurveFloat>(GetTransientPackage(), NAME_None, RF_Transient));
	ON_SCOPE_EXIT
	{
		Selection->Deselect(Source.Get());
	};

	auto DuplicateSource = [&Sandbox, &Source]() -> UObject*
	{
		const FString Name = FTestAssetSandbox::UniqueName(TEXT("DuplicatedCurve"));
		ObjectTools::FPackageGroupName Destination;
		Destination.PackageName = Sandbox.Folder() / Name;
		Destination.ObjectName = Name;
		TSet<UPackage*> PackagesUserRefusedToFullyLoad;
		return ObjectTools::DuplicateSingleObject(Source.Get(), Destination, PackagesUserRefusedToFullyLoad, /*bPromptToOverwrite=*/false);
	};

	UTEST_FALSE(TEXT("Source starts unselected"), Selection->IsSelected(Source.Get()));
	UTEST_NOT_NULL(TEXT("Duplicated the unselected source"), DuplicateSource());
	UTEST_FALSE(TEXT("Duplicating an unselected source leaves it unselected"), Selection->IsSelected(Source.Get()));
	UTEST_FALSE(TEXT("Duplicating an unselected source creates no element for it"), UEngineElementsLibrary::AcquireEditorObjectElementHandle(Source.Get(), /*bAllowCreate=*/false).IsSet());

	Selection->Select(Source.Get());
	UTEST_TRUE(TEXT("Source is selected"), Selection->IsSelected(Source.Get()));
	UTEST_NOT_NULL(TEXT("Duplicated the selected source"), DuplicateSource());
	UTEST_TRUE(TEXT("Duplicating a selected source leaves it selected"), Selection->IsSelected(Source.Get()));

	return true;
}

#endif // WITH_AUTOMATION_TESTS
