// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_PYTHON && WITH_EDITOR

#include "CoreGlobals.h"
#include "Containers/UnrealString.h"
#include "PyGenUtil.h"
#include "Templates/UniquePtr.h"
#include "UObject/Package.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/UnrealType.h"

namespace PythonPropertyMetaDataTests
{
	/** Builds a standalone property, as declaring an invalid combination in a UPROPERTY would report a generation error each time the type is generated */
	TUniquePtr<FIntProperty> MakeProperty(const EPropertyFlags InFlags, const TConstArrayView<FName> InMetaDataKeys)
	{
		TUniquePtr<FIntProperty> Property = MakeUnique<FIntProperty>(GetTransientPackage(), FName(TEXT("TestProperty")));
		Property->PropertyFlags |= InFlags;
		for (const FName& MetaDataKey : InMetaDataKeys)
		{
			Property->SetMetaData(MetaDataKey, TEXT(""));
		}
		return Property;
	}

	void ExpectValid(FAutomationTestBase& InTest, const EPropertyFlags InFlags, const TConstArrayView<FName> InMetaDataKeys)
	{
		FString Error;
		InTest.TestTrue(TEXT("Is valid"), PyGenUtil::ValidatePythonPropertyMetaData(MakeProperty(InFlags, InMetaDataKeys).Get(), &Error));
		InTest.TestTrue(TEXT("Has no error"), Error.IsEmpty());
	}

	void ExpectInvalid(FAutomationTestBase& InTest, const EPropertyFlags InFlags, const TConstArrayView<FName> InMetaDataKeys)
	{
		FString Error;
		InTest.TestFalse(TEXT("Is invalid"), PyGenUtil::ValidatePythonPropertyMetaData(MakeProperty(InFlags, InMetaDataKeys).Get(), &Error));
		InTest.TestFalse(TEXT("Has an error"), Error.IsEmpty());
		// The error is optional
		InTest.TestFalse(TEXT("Is invalid without an error"), PyGenUtil::ValidatePythonPropertyMetaData(MakeProperty(InFlags, InMetaDataKeys).Get()));
	}
}

BEGIN_DEFINE_SPEC(
	FPythonPropertyMetaDataSpec,
	"Python.PropertyMetaData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FPythonPropertyMetaDataSpec)

void FPythonPropertyMetaDataSpec::Define()
{
	using namespace PythonPropertyMetaDataTests;

	Describe(TEXT("Validation"), [this]()
	{
		It(TEXT("Accepts a property without the meta-data"), [this]()
		{
			ExpectValid(*this, CPF_None, {});
		});

		It(TEXT("Accepts editor/Blueprint flags without the meta-data"), [this]()
		{
			ExpectValid(*this, CPF_Edit | CPF_BlueprintVisible, {});
		});

		It(TEXT("Accepts PythonReadOnly"), [this]()
		{
			ExpectValid(*this, CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey });
		});

		It(TEXT("Accepts PythonReadWrite"), [this]()
		{
			ExpectValid(*this, CPF_None, { PyGenUtil::PythonReadWriteMetaDataKey });
		});

		It(TEXT("Rejects PythonReadOnly and PythonReadWrite together"), [this]()
		{
			ExpectInvalid(*this, CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey, PyGenUtil::PythonReadWriteMetaDataKey });
		});

		It(TEXT("Rejects PythonReadOnly with CPF_Edit"), [this]()
		{
			ExpectInvalid(*this, CPF_Edit, { PyGenUtil::PythonReadOnlyMetaDataKey });
		});

		It(TEXT("Rejects PythonReadWrite with CPF_Edit"), [this]()
		{
			ExpectInvalid(*this, CPF_Edit, { PyGenUtil::PythonReadWriteMetaDataKey });
		});

		It(TEXT("Rejects PythonReadOnly with VisibleAnywhere (CPF_Edit and CPF_EditConst)"), [this]()
		{
			ExpectInvalid(*this, CPF_Edit | CPF_EditConst, { PyGenUtil::PythonReadOnlyMetaDataKey });
		});

		It(TEXT("Rejects PythonReadWrite with CPF_BlueprintVisible"), [this]()
		{
			ExpectInvalid(*this, CPF_BlueprintVisible, { PyGenUtil::PythonReadWriteMetaDataKey });
		});

		It(TEXT("Rejects PythonReadWrite with BlueprintReadOnly (CPF_BlueprintVisible and CPF_BlueprintReadOnly)"), [this]()
		{
			ExpectInvalid(*this, CPF_BlueprintVisible | CPF_BlueprintReadOnly, { PyGenUtil::PythonReadWriteMetaDataKey });
		});

		It(TEXT("Rejects PythonReadOnly with CPF_BlueprintAssignable"), [this]()
		{
			ExpectInvalid(*this, CPF_BlueprintAssignable, { PyGenUtil::PythonReadOnlyMetaDataKey });
		});

		It(TEXT("Rejects PythonReadOnly with ScriptNoExport"), [this]()
		{
			ExpectInvalid(*this, CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey, PyGenUtil::ScriptNoExportMetaDataKey });
		});

		It(TEXT("Rejects PythonReadWrite with ScriptNoExport"), [this]()
		{
			ExpectInvalid(*this, CPF_None, { PyGenUtil::PythonReadWriteMetaDataKey, PyGenUtil::ScriptNoExportMetaDataKey });
		});
	});

	Describe(TEXT("Access"), [this]()
	{
		BeforeEach([this]()
		{
			TestTrue(TEXT("Running in the editor"), GIsEditor);
		});

		Describe(TEXT("IsPythonMetaDataOnlyProperty"), [this]()
		{
			It(TEXT("Is true for PythonReadOnly"), [this]()
			{
				TestTrue(TEXT("PythonReadOnly"), PyGenUtil::IsPythonMetaDataOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey }).Get()));
			});

			It(TEXT("Is true for PythonReadWrite"), [this]()
			{
				TestTrue(TEXT("PythonReadWrite"), PyGenUtil::IsPythonMetaDataOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadWriteMetaDataKey }).Get()));
			});

			It(TEXT("Is false without the meta-data"), [this]()
			{
				TestFalse(TEXT("Untagged"), PyGenUtil::IsPythonMetaDataOnlyProperty(MakeProperty(CPF_None, {}).Get()));
			});

			It(TEXT("Ignores both tags together"), [this]()
			{
				TestFalse(TEXT("Both tags"), PyGenUtil::IsPythonMetaDataOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey, PyGenUtil::PythonReadWriteMetaDataKey }).Get()));
			});

			It(TEXT("Ignores a tag with CPF_Edit"), [this]()
			{
				TestFalse(TEXT("CPF_Edit"), PyGenUtil::IsPythonMetaDataOnlyProperty(MakeProperty(CPF_Edit, { PyGenUtil::PythonReadWriteMetaDataKey }).Get()));
			});

			It(TEXT("Ignores a tag with ScriptNoExport"), [this]()
			{
				TestFalse(TEXT("ScriptNoExport"), PyGenUtil::IsPythonMetaDataOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadWriteMetaDataKey, PyGenUtil::ScriptNoExportMetaDataKey }).Get()));
			});
		});

		Describe(TEXT("ShouldExportProperty"), [this]()
		{
			It(TEXT("Exports PythonReadOnly, like CPF_BlueprintVisible"), [this]()
			{
				TestTrue(TEXT("PythonReadOnly"), PyGenUtil::ShouldExportProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey }).Get()));
			});

			It(TEXT("Exports PythonReadWrite, like CPF_BlueprintVisible"), [this]()
			{
				TestTrue(TEXT("PythonReadWrite"), PyGenUtil::ShouldExportProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadWriteMetaDataKey }).Get()));
			});

			It(TEXT("Exports CPF_BlueprintVisible"), [this]()
			{
				TestTrue(TEXT("CPF_BlueprintVisible"), PyGenUtil::ShouldExportProperty(MakeProperty(CPF_BlueprintVisible, {}).Get()));
			});

			It(TEXT("Doesn't export a property without the meta-data"), [this]()
			{
				TestFalse(TEXT("Untagged"), PyGenUtil::ShouldExportProperty(MakeProperty(CPF_None, {}).Get()));
			});

			It(TEXT("Doesn't export both tags together"), [this]()
			{
				TestFalse(TEXT("Both tags"), PyGenUtil::ShouldExportProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey, PyGenUtil::PythonReadWriteMetaDataKey }).Get()));
			});

			It(TEXT("Doesn't export a tag with ScriptNoExport"), [this]()
			{
				TestFalse(TEXT("ScriptNoExport"), PyGenUtil::ShouldExportProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadWriteMetaDataKey, PyGenUtil::ScriptNoExportMetaDataKey }).Get()));
			});

			It(TEXT("Doesn't export a tag with CPF_Edit"), [this]()
			{
				TestFalse(TEXT("CPF_Edit"), PyGenUtil::ShouldExportProperty(MakeProperty(CPF_Edit, { PyGenUtil::PythonReadWriteMetaDataKey }).Get()));
			});
		});

		Describe(TEXT("ShouldExportEditorOnlyProperty"), [this]()
		{
			It(TEXT("Exports CPF_Edit"), [this]()
			{
				TestTrue(TEXT("CPF_Edit"), PyGenUtil::ShouldExportEditorOnlyProperty(MakeProperty(CPF_Edit, {}).Get()));
			});

			It(TEXT("Doesn't export a property without the meta-data"), [this]()
			{
				TestFalse(TEXT("Untagged"), PyGenUtil::ShouldExportEditorOnlyProperty(MakeProperty(CPF_None, {}).Get()));
			});

			It(TEXT("Doesn't export PythonReadOnly, as it is a script property instead"), [this]()
			{
				TestFalse(TEXT("PythonReadOnly"), PyGenUtil::ShouldExportEditorOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey }).Get()));
			});

			It(TEXT("Doesn't export PythonReadWrite, as it is a script property instead"), [this]()
			{
				TestFalse(TEXT("PythonReadWrite"), PyGenUtil::ShouldExportEditorOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadWriteMetaDataKey }).Get()));
			});
		});

		// PythonReadOnly is the meta-data form of CPF_EditConst
		Describe(TEXT("IsPythonReadOnlyProperty"), [this]()
		{
			It(TEXT("Makes PythonReadOnly read-only with the editor flags"), [this]()
			{
				TestTrue(TEXT("PythonReadOnly"), PyGenUtil::IsPythonReadOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey }).Get(), PropertyAccessUtil::EditorReadOnlyFlags));
			});

			It(TEXT("Makes PythonReadOnly read-only with the runtime flags"), [this]()
			{
				TestTrue(TEXT("PythonReadOnly"), PyGenUtil::IsPythonReadOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey }).Get(), PropertyAccessUtil::RuntimeReadOnlyFlags));
			});

			It(TEXT("Leaves PythonReadOnly writable without read-only flags"), [this]()
			{
				TestFalse(TEXT("PythonReadOnly"), PyGenUtil::IsPythonReadOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey }).Get(), 0));
			});

			It(TEXT("Leaves PythonReadWrite writable"), [this]()
			{
				TestFalse(TEXT("PythonReadWrite"), PyGenUtil::IsPythonReadOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadWriteMetaDataKey }).Get(), PropertyAccessUtil::EditorReadOnlyFlags));
			});

			It(TEXT("Leaves an editable property without the meta-data writable"), [this]()
			{
				TestFalse(TEXT("CPF_Edit"), PyGenUtil::IsPythonReadOnlyProperty(MakeProperty(CPF_Edit, {}).Get(), PropertyAccessUtil::EditorReadOnlyFlags));
			});

			It(TEXT("Makes CPF_EditConst read-only without the meta-data"), [this]()
			{
				TestTrue(TEXT("CPF_EditConst"), PyGenUtil::IsPythonReadOnlyProperty(MakeProperty(CPF_Edit | CPF_EditConst, {}).Get(), PropertyAccessUtil::EditorReadOnlyFlags));
			});

			It(TEXT("Makes CPF_BlueprintReadOnly read-only at runtime without the meta-data"), [this]()
			{
				TestTrue(TEXT("CPF_BlueprintReadOnly"), PyGenUtil::IsPythonReadOnlyProperty(MakeProperty(CPF_BlueprintVisible | CPF_BlueprintReadOnly, {}).Get(), PropertyAccessUtil::RuntimeReadOnlyFlags));
			});

			It(TEXT("Ignores invalid meta-data"), [this]()
			{
				TestFalse(TEXT("CPF_Edit with PythonReadOnly"), PyGenUtil::IsPythonReadOnlyProperty(MakeProperty(CPF_Edit, { PyGenUtil::PythonReadOnlyMetaDataKey }).Get(), PropertyAccessUtil::EditorReadOnlyFlags));
			});
		});

		// For a property that is already known to be meta-data only
		Describe(TEXT("IsPythonMetaDataReadOnlyProperty"), [this]()
		{
			It(TEXT("Makes PythonReadOnly read-only with the editor flags"), [this]()
			{
				TestTrue(TEXT("PythonReadOnly"), PyGenUtil::IsPythonMetaDataReadOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey }).Get(), PropertyAccessUtil::EditorReadOnlyFlags));
			});

			It(TEXT("Leaves PythonReadOnly writable without read-only flags"), [this]()
			{
				TestFalse(TEXT("PythonReadOnly"), PyGenUtil::IsPythonMetaDataReadOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadOnlyMetaDataKey }).Get(), 0));
			});

			It(TEXT("Leaves PythonReadWrite writable"), [this]()
			{
				TestFalse(TEXT("PythonReadWrite"), PyGenUtil::IsPythonMetaDataReadOnlyProperty(MakeProperty(CPF_None, { PyGenUtil::PythonReadWriteMetaDataKey }).Get(), PropertyAccessUtil::EditorReadOnlyFlags));
			});
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_PYTHON && WITH_EDITOR
