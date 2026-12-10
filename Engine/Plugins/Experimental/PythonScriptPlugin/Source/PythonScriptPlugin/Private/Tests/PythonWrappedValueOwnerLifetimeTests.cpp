// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_PYTHON && WITH_EDITOR

#include "Containers/Array.h"
#include "IPythonScriptPlugin.h"
#include "Misc/ScopeExit.h"
#include "PyGIL.h"
#include "PyPtr.h"
#include "PyReferenceCollector.h"
#include "PyTest.h"
#include "PyUtil.h"
#include "PyWrapperObject.h"
#include "PyWrapperTypeRegistry.h"
#include "UObject/GarbageCollection.h"
#include "UObject/UObjectGlobals.h"

namespace PythonWrappedValueOwnerLifetimeTests
{
	struct FWrappedValue
	{
		const char* AttributePath;
		FPyObjectPtr Reference;
		FPyObjectPtr Copy;
	};

	FPyObjectPtr GetAttributePath(PyObject* InPyObj, const char* InAttributePath)
	{
		FPyObjectPtr Result = FPyObjectPtr::NewReference(InPyObj);
		TArray<FString> AttributeNames;
		FString(InAttributePath).ParseIntoArray(AttributeNames, TEXT("."));
		for (const FString& AttributeName : AttributeNames)
		{
			Result = FPyObjectPtr::StealReference(PyObject_GetAttrString(Result, TCHAR_TO_UTF8(*AttributeName)));
			if (!Result)
			{
				break;
			}
		}
		return Result;
	}

	/** Whether calling copy on the given value succeeds, which requires the value to pass validation */
	bool CanCopy(PyObject* InPyObj)
	{
		FPyObjectPtr Copy = FPyObjectPtr::StealReference(PyObject_CallMethod(InPyObj, "copy", nullptr));
		PyErr_Clear();
		return Copy.IsValid();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPythonWrappedValueOwnerLifetimeTest, "System.Plugins.PythonScriptPlugin.WrappedValueOwnerLifetime", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FPythonWrappedValueOwnerLifetimeTest::RunTest(const FString& Parameters)
{
	using namespace PythonWrappedValueOwnerLifetimeTests;

	IPythonScriptPlugin* Python = IPythonScriptPlugin::Get();
	if (!Python || !Python->IsPythonInitialized())
	{
		AddError(TEXT("Python must be initialized to validate wrapped value owner lifetime behavior"));
		return false;
	}

	FPyObjectPtr PyOwner;
	TArray<FWrappedValue> WrappedValues = {
		{ "delegate" },
		{ "multicast_delegate" },
		{ "struct" },
		{ "string_array" },
		{ "string_set" },
		{ "string_int_map" },
		{ "struct.string_array" },
	};
	ON_SCOPE_EXIT
	{
		FPyScopedGIL GIL;
		WrappedValues.Reset();
		PyOwner.Reset();
	};

	UPyTestObject* Owner = NewObject<UPyTestObject>();
	{
		FPyScopedGIL GIL;

		PyOwner = FPyObjectPtr::StealReference((PyObject*)FPyWrapperObjectFactory::Get().CreateInstance(Owner));
		for (FWrappedValue& WrappedValue : WrappedValues)
		{
			WrappedValue.Reference = GetAttributePath(PyOwner, WrappedValue.AttributePath);
			WrappedValue.Copy = WrappedValue.Reference ? FPyObjectPtr::StealReference(PyObject_CallMethod(WrappedValue.Reference, "copy", nullptr)) : FPyObjectPtr();
			if (!WrappedValue.Reference || !WrappedValue.Copy)
			{
				PyErr_Clear();
				AddError(FString::Printf(TEXT("Failed to get and copy '%hs' from the test object"), WrappedValue.AttributePath));
				return false;
			}

			TestFalse(FString::Printf(TEXT("'%hs' is a reference"), WrappedValue.AttributePath), PyUtil::IsWrappedCopy(WrappedValue.Reference));
			TestTrue(FString::Printf(TEXT("'%hs' is valid while its owner is alive"), WrappedValue.AttributePath), PyUtil::IsWrappedValueMemoryValid(WrappedValue.Reference));
		}
	}

	// Forcibly purge the owner as a forced delete does, which clears the Python references to it without relying on the GC
	// eliminating references to garbage (which projects can disable). The GC worker threads acquire the GIL to collect Python
	// references, so it can't be held here.
	FPyReferenceCollector::Get().PurgeUnrealObjectReferences(Owner, /*bIncludeInnerObjects*/true);
	Owner->MarkAsGarbage();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, /*bPerformFullPurge*/true);

	{
		FPyScopedGIL GIL;

		if (!TestNull(TEXT("Owner wrapper was cleared by the purge"), ((FPyWrapperObject*)PyOwner.Get())->ObjectInstance.Get()))
		{
			return false;
		}

		for (const FWrappedValue& WrappedValue : WrappedValues)
		{
			TestFalse(FString::Printf(TEXT("'%hs' is invalid once its owner is destroyed"), WrappedValue.AttributePath), PyUtil::IsWrappedValueMemoryValid(WrappedValue.Reference));
			TestFalse(FString::Printf(TEXT("'%hs' fails validation once its owner is destroyed"), WrappedValue.AttributePath), CanCopy(WrappedValue.Reference));
			TestTrue(FString::Printf(TEXT("A copy of '%hs' outlives its source's owner"), WrappedValue.AttributePath), PyUtil::IsWrappedValueMemoryValid(WrappedValue.Copy));
			TestTrue(FString::Printf(TEXT("A copy of '%hs' passes validation"), WrappedValue.AttributePath), CanCopy(WrappedValue.Copy));
		}
	}

	// Collecting references from the invalid delegates would read the destroyed owner's memory
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, /*bPerformFullPurge*/true);

	return true;
}

#endif	// WITH_DEV_AUTOMATION_TESTS && WITH_PYTHON && WITH_EDITOR
