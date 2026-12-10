// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ReferenceConverterTest.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#include "ToolsetRegistry/JsonSchema.h"
#include "ToolsetRegistry/Module.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "Tests/ToolCallTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "ClassViewerFilter.h"
#include "ClassViewerModule.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/EditorEngine.h"
#include "Engine/Blueprint.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"

#include <atomic>

namespace
{
	// Rejects exactly one class (a throwaway created per test).
	class FRejectSpecificClassFilter : public IClassViewerFilter
	{
	public:
		explicit FRejectSpecificClassFilter(const UClass* InRejectedClass) : RejectedClass(InRejectedClass) {}

		virtual bool IsClassAllowed(
			const FClassViewerInitializationOptions&, const UClass* InClass,
			TSharedRef<FClassViewerFilterFuncs>) override
		{
			return InClass != RejectedClass;
		}

		virtual bool IsUnloadedClassAllowed(
			const FClassViewerInitializationOptions&, const TSharedRef<const IUnloadedBlueprintData>,
			TSharedRef<FClassViewerFilterFuncs>) override
		{
			return true;
		}

	private:
		const UClass* RejectedClass;
	};

	// Stands in for "no filter registered", since FClassViewerModule has no way to unregister one.
	class FAlwaysAllowClassFilter : public IClassViewerFilter
	{
	public:
		virtual bool IsClassAllowed(
			const FClassViewerInitializationOptions&, const UClass*, TSharedRef<FClassViewerFilterFuncs>) override
		{
			return true;
		}

		virtual bool IsUnloadedClassAllowed(
			const FClassViewerInitializationOptions&, const TSharedRef<const IUnloadedBlueprintData>,
			TSharedRef<FClassViewerFilterFuncs>) override
		{
			return true;
		}
	};

	// Installs Filter as the global Class Viewer filter for the guard's lifetime, restoring
	// whatever was registered before (or an always-allow stand-in, if nothing was) on destruction.
	struct FScopedGlobalClassViewerFilter
	{
		explicit FScopedGlobalClassViewerFilter(const TSharedRef<IClassViewerFilter>& Filter)
			: Module(FModuleManager::LoadModuleChecked<FClassViewerModule>("ClassViewer"))
			, Previous(Module.GetGlobalClassViewerFilter())
		{
			Module.RegisterGlobalClassViewerFilter(Filter);
		}
		~FScopedGlobalClassViewerFilter()
		{
			Module.RegisterGlobalClassViewerFilter(
				Previous.IsValid() ? Previous.ToSharedRef() : MakeShared<FAlwaysAllowClassFilter>());
		}

		FClassViewerModule& Module;
		TSharedPtr<IClassViewerFilter> Previous;
	};

	// Minimal IAssetReferenceFilter that always returns a fixed verdict, so the tests below can
	// exercise FToolsetReferenceConverter's asset-reference-filter integration without depending
	// on a real filter plugin (e.g. AssetReferenceRestrictions) being enabled in this test target.
	class FFixedVerdictAssetReferenceFilter : public IAssetReferenceFilter
	{
	public:
		explicit FFixedVerdictAssetReferenceFilter(bool bInPasses) : bPasses(bInPasses) {}

		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			return bPasses;
		}

	private:
		bool bPasses = true;
	};

	// Binds a fixed-verdict filter as GEditor's asset reference filter for the guard's lifetime,
	// restoring whatever was bound before on destruction. OnMakeAssetReferenceFilter() is a
	// single (non-multicast) delegate, so binding it always replaces any existing binding.
	struct FScopedAssetReferenceFilter
	{
		explicit FScopedAssetReferenceFilter(bool bPasses)
			: Original(GEditor->OnMakeAssetReferenceFilter())
		{
			GEditor->OnMakeAssetReferenceFilter().BindLambda(
				[bPasses](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
				{
					return MakeShared<FFixedVerdictAssetReferenceFilter>(bPasses);
				});
		}
		~FScopedAssetReferenceFilter()
		{
			GEditor->OnMakeAssetReferenceFilter() = Original;
		}

		UEditorEngine::FOnMakeAssetReferenceFilter Original;
	};

	// Creates a fresh UReferenceConverterTestObject in its own package, unrooting it when the
	// guard goes out of scope. Not registered with the Asset Registry: CheckAssetReferenceFilter
	// doesn't require registration on either side, so this just needs to be a real, distinct,
	// resolvable object.
	struct FScopedTestAsset
	{
		explicit FScopedTestAsset(const TCHAR* NamePrefix)
		{
			const FString PackagePath = FString::Printf(TEXT("/Temp/%s_%s"), NamePrefix, *FGuid::NewGuid().ToString());
			UPackage* Package = CreatePackage(*PackagePath);
			Object = NewObject<UReferenceConverterTestObject>(
				Package, *FPackageName::GetShortName(PackagePath), RF_Public | RF_Standalone);
			Object->AddToRoot();
		}
		~FScopedTestAsset()
		{
			Object->RemoveFromRoot();
		}

		// Still used directly by tests that register their own separate asset fixtures (e.g. a
		// sibling UBlueprint for class-reference tests).
		static IAssetRegistry& GetAssetRegistry()
		{
			return FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		}

		UReferenceConverterTestObject* Object = nullptr;
	};

	// Counts the "not found in Asset Registry" warnings logged while in scope.
	class FScopedSoftPathNotFoundWarningCounter : public FOutputDevice
	{
	public:
		FScopedSoftPathNotFoundWarningCounter()
		{
			GLog->AddOutputDevice(this);
		}

		virtual ~FScopedSoftPathNotFoundWarningCounter() override
		{
			GLog->RemoveOutputDevice(this);
		}

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Category == LogToolsetRegistry.GetCategoryName() && (Verbosity & ELogVerbosity::VerbosityMask) == ELogVerbosity::Warning && FCString::Strstr(Message, TEXT("not found in Asset Registry")) != nullptr)
			{
				++NumWarnings;
			}
		}

		virtual bool CanBeUsedOnAnyThread() const override
		{
			return true;
		}

		virtual bool CanBeUsedOnMultipleThreads() const override
		{
			return true;
		}

		int32 GetNumWarnings() const
		{
			return NumWarnings;
		}

	private:
		std::atomic<int32> NumWarnings = 0;
	};
}

BEGIN_DEFINE_SPEC(FToolsetReferenceConverterSpec, "AIAssistant.ToolsetRegistry.ReferenceConverterSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	void TestObjectRefSchema(
		const TSharedPtr<FJsonObject>& Schema, UClass* Class, bool IsClass, bool bRefPathRequired = false);
	void TestObjectRefData(const TSharedPtr<FJsonObject>& Schema, const FString& Expected);
END_DEFINE_SPEC(FToolsetReferenceConverterSpec)

void FToolsetReferenceConverterSpec::TestObjectRefSchema(
	const TSharedPtr<FJsonObject>& Schema, UClass* Class, bool IsClass, bool bRefPathRequired)
{
	if (!TestTrue("Schema", Schema.IsValid())) return;

	FString Type;
	TestTrue("Type", Schema->TryGetStringField(TEXT("type"), Type));
	TestEqual("Type", Type, FString(TEXT("object")));

	if (Class)
	{
		FString Title;
		TestTrue("Title", Schema->TryGetStringField(TEXT("title"), Title));
		FString ClassPrefix(IsClass ? TEXT("Class@") : TEXT(""));
		TestEqual("Title", Title, ClassPrefix + Class->GetPathName());
	}

	const TSharedPtr<FJsonObject>* Properties = nullptr;
	if (!(TestTrue("Properties", Schema->TryGetObjectField(TEXT("properties"), Properties)) &&
		Properties))
	{
		return;
	}
	const TSharedPtr<FJsonObject>* RefPath = nullptr;
	if (!(TestTrue("RefPath", Properties->Get()->TryGetObjectField(TEXT("refPath"), RefPath)) &&
		RefPath))
	{
		return;
	}
	TestTrue("RefPath", RefPath->Get()->TryGetStringField(TEXT("type"), Type));
	TestEqual("RefPath", Type, FString(TEXT("string")));

	// An empty string is never a meaningful refPath value, so it must never be advertised as one.
	TestFalse("RefPath has no default", RefPath->Get()->HasField(TEXT("default")));

	TArray<FString> Required;
	Schema->TryGetStringArrayField(TEXT("required"), Required);
	TestEqual("RefPath requiredness", Required.Contains(TEXT("refPath")), bRefPathRequired);

	// The reference schema describes a type, so it must not carry a description of its own:
	// sitting in a property's slot, that would shadow what the property documents about itself.
	TestFalse("No type-level description", Schema->HasField(TEXT("description")));
}

void FToolsetReferenceConverterSpec::TestObjectRefData(
	const TSharedPtr<FJsonObject>& Schema, const FString& Expected)
{
	if (!TestTrue("Schema", Schema.IsValid())) return;

	FString RefPath;
	TestTrue("Unpack", Schema->TryGetStringField(TEXT("refPath"), RefPath));
	TestEqual("RefPath", RefPath, Expected);
}

void FToolsetReferenceConverterSpec::Define()
{
	using namespace UE::ToolsetRegistry::Internal;
	using namespace UE::ToolsetRegistry::Internal::ToolsetJson;

	It("Converts UObject* property to reference schema", [this]()
	{
		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Prop = Struct->FindPropertyByName("TestObject");
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Prop);
		// A struct member's refPath is never required: JsonDataToProperty() treats a missing one
		// as a no-op for any property that isn't a UFunction param.
		TestObjectRefSchema(Schema, UReferenceConverterTestObject::StaticClass(), false, /*bRefPathRequired=*/false);
	});

	It("Marks refPath required for a plain non-instanced function param", [this]()
	{
		// TestObjectParam takes a plain UObject*, unlike TestSpecObjectParam's narrower type.
		UFunction* Function = UReferenceConverterTestObject::StaticClass()->FindFunctionByName("TestObjectParam");
		if (!TestNotNull("Function", Function)) return;
		FProperty* Prop = Function->FindPropertyByName("TestObject");
		if (!TestNotNull("Property", Prop)) return;
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Prop);
		TestObjectRefSchema(Schema, UObject::StaticClass(), false, /*bRefPathRequired=*/true);
	});

	It("Does not mark refPath required for an instanced UObject class member", [this]()
	{
		// TestInstancedObject is a plain UCLASS member, not a UFunction param, so this alone
		// exercises the non-function-member exclusion, not the CPF_PersistentInstance one --
		// see "an instanced object function param" below for that.
		FProperty* Prop = UReferenceConverterTestObject::StaticClass()->FindPropertyByName("TestInstancedObject");
		if (!TestNotNull("Property", Prop)) return;
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Prop);
		TestObjectRefSchema(Schema, UReferenceConverterTestObject::StaticClass(), false, /*bRefPathRequired=*/false);
	});

	It("Does not mark refPath required for an instanced object function param", [this]()
	{
		// Isolates the CPF_PersistentInstance exclusion: this is the same property the "Marks
		// refPath required..." test above proves is otherwise required, so flagging it instanced
		// here -- and nothing else -- must be what suppresses the requirement.
		UFunction* Function = UReferenceConverterTestObject::StaticClass()->FindFunctionByName("TestObjectParam");
		if (!TestNotNull("Function", Function)) return;
		FProperty* Prop = Function->FindPropertyByName("TestObject");
		if (!TestNotNull("Property", Prop)) return;

		Prop->SetPropertyFlags(CPF_PersistentInstance);
		ON_SCOPE_EXIT { Prop->ClearPropertyFlags(CPF_PersistentInstance); };

		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Prop);
		TestObjectRefSchema(Schema, UObject::StaticClass(), false, /*bRefPathRequired=*/false);
	});

	It("Keeps a documented reference property's own description in the generated schema", [this]()
	{
		const TSharedPtr<FJsonObject> Schema =
			StructToJsonSchema(FReferenceConverterTest::StaticStruct(), false);
		if (!TestTrue("Schema", Schema.IsValid())) return;

		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!(TestTrue("properties", Schema->TryGetObjectField(TEXT("properties"), Properties)) &&
			Properties))
		{
			return;
		}

		const TSharedPtr<FJsonObject>* Documented = nullptr;
		if (TestTrue("testDocumentedObject",
			(*Properties)->TryGetObjectField(TEXT("testDocumentedObject"), Documented)) && Documented)
		{
			FString Description;
			TestTrue("Has description", (*Documented)->TryGetStringField(TEXT("description"), Description));
			TestEqual("Description", Description, FString(TEXT("TestDocumentedObjectDesc")));
		}

		// An undocumented reference property gets no description at all rather than falling back to
		// FToolsetReference's struct tooltip; "title" already names the referenced type.
		const TSharedPtr<FJsonObject>* Undocumented = nullptr;
		if (TestTrue("testObject",
			(*Properties)->TryGetObjectField(TEXT("testObject"), Undocumented)) && Undocumented)
		{
			TestFalse("No description", (*Undocumented)->HasField(TEXT("description")));
		}
	});

	It("Converts UObject* property to and from JSON", [this]()
	{
		FReferenceConverterTest TestIn;
		TObjectPtr<UReferenceConverterTestObject> TestOther = NewObject<UReferenceConverterTestObject>();
		TestIn.TestObject = TestOther;

		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestObject");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestObject);
		TestObjectRefData(OutJson->AsObject(), TestOther->GetPathName());

		FReferenceConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestObject));
		TestEqual("RefCheck", TestIn.TestObject, TestOut.TestObject);
	});

	It("Serializes a null UObject* property as JSON null", [this]()
	{
		// Without this, a null UObject reference falls through to
		// FObjectProperty::ExportTextItem and serializes as the literal
		// string "None", which is then indistinguishable from a UObject
		// whose path actually happens to be "None".
		FReferenceConverterTest TestIn;
		TestIn.TestObject = nullptr;

		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestObject");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestObject);
		if (!TestTrue("OutJson valid", OutJson.IsValid())) return;
		TestEqual("OutJson type is null", OutJson->Type, EJson::Null);
	});

	It("Ensures refs can be set from all forms of null", [this]()
	{
		FReferenceConverterTest Test;
		TObjectPtr<UReferenceConverterTestObject> TestOther = NewObject<UReferenceConverterTestObject>();
		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestObject");
		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();

		// Null Json type.
		Test.TestObject = TestOther;
		TestEqual("RefCheck", Test.TestObject, TestOther);
		JsonRef->SetField(FString(TEXT("refPath")), MakeShared<FJsonValueNull>());
		TestTrue("Output", JsonDataToProperty(
			MakeShared<FJsonValueObject>(JsonRef), Property, &Test.TestObject));
		TestEqual("RefCheck", Test.TestObject, TObjectPtr<UReferenceConverterTestObject>());

		// None is the UE standard.
		Test.TestObject = TestOther;
		TestEqual("RefCheck", Test.TestObject, TestOther);
		JsonRef->SetStringField(FString(TEXT("refPath")), FString(TEXT("None")));
		TestTrue("Output", JsonDataToProperty(
			MakeShared<FJsonValueObject>(JsonRef), Property, &Test.TestObject));
		TestEqual("RefCheck", Test.TestObject, TObjectPtr<UReferenceConverterTestObject>());

		// Empty string also means null.
		Test.TestObject = TestOther;
		TestEqual("RefCheck", Test.TestObject, TestOther);
		JsonRef->SetStringField(FString(TEXT("refPath")), FString(TEXT("")));
		TestTrue("Output", JsonDataToProperty(
			MakeShared<FJsonValueObject>(JsonRef), Property, &Test.TestObject));
		TestEqual("RefCheck", Test.TestObject, TObjectPtr<UReferenceConverterTestObject>());

		// And we also support null just in case.
		Test.TestObject = TestOther;
		TestEqual("RefCheck", Test.TestObject, TestOther);
		JsonRef->SetStringField(FString(TEXT("refPath")), FString(TEXT("null")));
		TestTrue("Output", JsonDataToProperty(
			MakeShared<FJsonValueObject>(JsonRef), Property, &Test.TestObject));
		TestEqual("RefCheck", Test.TestObject, TObjectPtr<UReferenceConverterTestObject>());
	});

	It("Accepts null for optional parameter", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestOptionalObject"), TEXT(R"({"testObject": {"refPath": ""}})"));
		TestFalse("Should not have error", Result.HasError());
	});

	It("Rejects null for non-optional object properties", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestObjectParam"),
				TEXT(R"({"testObject": {"refPath": ""}})"));

		if (!TestTrue("Should have error", Result.HasError()))
		{
			return;
		}
		TestTrue("Error message", Result.GetError().Contains(TEXT("None is not valid value for property")));
	});

	It("Rejects a value that is neither a path nor a refPath object, naming it", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestObjectParam"), TEXT(R"({"testObject": 42})"));

		if (!TestTrue("Should have error", Result.HasError()))
		{
			return;
		}
		TestTrue("Error names the value passed", Result.GetError().Contains(TEXT("42 is not valid value for property")));
		TestTrue("And what was expected", Result.GetError().Contains(TEXT("expected an object path or {\"refPath\": path}")));
		TestFalse("Rather than reporting None", Result.GetError().Contains(TEXT("None")));
	});

	It("Rejects invalid object path in object properties", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestObjectParam"),
				TEXT(R"({"testObject": {"refPath": "/Invalid/Path/DoesNotExist.DoesNotExist"}})"));
		if (!TestTrue("Should have error", Result.HasError()))
		{
			return;
		}
		TestTrue("Error contains validation message",
				 Result.GetError().Contains(TEXT("is not valid Object for property")));
	});

	It("Rejects package path for FSoftObjectPath property", [this]()
	{
		// Previously this silently stored the wrong path without raising an error.
		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestSoftObjectPathParam"),
				TEXT(R"({"testObjectPath": {"refPath": "/Game/SomeFolder/SomeAsset"}})"));
		if (!TestTrue("Should have error", Result.HasError()))
		{
			return;
		}
		TestTrue("Error identifies invalid path",
				 Result.GetError().Contains(TEXT("is not a valid object path for property")));
	});

	It("Does not warn for an unloaded Blueprint generated class in an FSoftObjectPath property", [this]()
	{
		// FActorDesc::Class holds a Blueprint actor's generated class path, which the Asset Registry
		// only resolves while the class is loaded. The class is never created here, so it isn't.
		UPackage* BlueprintPackage = CreatePackage(
			*FString::Printf(TEXT("/Temp/SoftPathBlueprintClass_%s"), *FGuid::NewGuid().ToString()));
		UBlueprint* BlueprintAsset = NewObject<UBlueprint>(BlueprintPackage, TEXT("BP_SoftPathTest"), RF_Public | RF_Standalone);
		BlueprintAsset->AddToRoot();
		FScopedTestAsset::GetAssetRegistry().AssetCreated(BlueprintAsset);
		ON_SCOPE_EXIT
		{
			FScopedTestAsset::GetAssetRegistry().AssetDeleted(BlueprintAsset);
			BlueprintAsset->RemoveFromRoot();
		};

		const FString GeneratedClassPath = BlueprintAsset->GetPathName() + TEXT("_C");
		FProperty* Property = FReferenceConverterTest::StaticStruct()->FindPropertyByName("TestObjectPath");
		FReferenceConverterTest TestOut;

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), GeneratedClassPath);

		FScopedSoftPathNotFoundWarningCounter WarningCounter;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = false;
		Handler.CaptureErrorsIn([&bImportResult, &JsonRef, Property, &TestOut]()
		{
			bImportResult = JsonDataToProperty(MakeShared<FJsonValueObject>(JsonRef), Property, &TestOut.TestObjectPath);
		});

		TestTrue("Import succeeds", bImportResult);
		TestEqual("Path written", TestOut.TestObjectPath.ToString(), GeneratedClassPath);
		TestEqual("Not-found warnings", WarningCounter.GetNumWarnings(), 0);
	});

	It("Warns for an FSoftObjectPath property naming a generated class whose Blueprint doesn't exist", [this]()
	{
		// Fails the test unless the warning is logged exactly once.
		AddExpectedMessagePlain(TEXT("not found in Asset Registry"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		const FString MissingClassPath =
			FString::Printf(TEXT("/Temp/SoftPathMissingBlueprint_%s.BP_Missing_C"), *FGuid::NewGuid().ToString());
		FProperty* Property = FReferenceConverterTest::StaticStruct()->FindPropertyByName("TestObjectPath");
		FReferenceConverterTest TestOut;

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), MissingClassPath);

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = false;
		Handler.CaptureErrorsIn([&bImportResult, &JsonRef, Property, &TestOut]()
		{
			bImportResult = JsonDataToProperty(MakeShared<FJsonValueObject>(JsonRef), Property, &TestOut.TestObjectPath);
		});

		TestTrue("Import still succeeds", bImportResult);
	});

	It("Rejects wrong object type in object properties", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestSpecObjectParam"),
				FString::Printf(
					TEXT(R"({"testObject": {"refPath": "%s"}})"), *UObject::StaticClass()->GetPathName()));
		if (!TestTrue("Should have error", Result.HasError()))
		{
			return;
		}
		TestTrue("Error contains validation message",
				 Result.GetError().Contains(TEXT("is not valid ReferenceConverterTestObject for property")));
	});

	It("Rejects a destroyed object in object properties", [this]()
	{
		// FindObject still resolves an object that is destroyed but not yet collected, so without this
		// rejection the property would be left pointing at an object GC is about to reclaim.
		UReferenceConverterTestObject* Destroyed = NewObject<UReferenceConverterTestObject>();
		const FString DestroyedPath = Destroyed->GetPathName();
		Destroyed->MarkAsGarbage();

		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestSpecObjectParam"),
				FString::Printf(TEXT(R"({"testObject": {"refPath": "%s"}})"), *DestroyedPath));
		if (!TestTrue("Should have error", Result.HasError()))
		{
			return;
		}
		TestTrue("Error identifies the object as destroyed",
				 Result.GetError().Contains(TEXT("has been destroyed and cannot be used for property")));
	});

	It("Rejects invalid path for class properties", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestClassParam"),
				TEXT(R"({"testClass": {"refPath": "/Invalid/Class/Path.Path"}})"));
		if (!TestTrue("Should have error", Result.HasError()))
		{
			return;
		}
		TestTrue("Error contains validation message",
				 Result.GetError().Contains(TEXT("is not valid Class for property")));
	});

	It("Rejects non-class object for class properties", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> TestObj = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestClassParam"),
				FString::Printf(TEXT(R"({"testClass": {"refPath": "%s"}})"), *TestObj->GetPathName()));
		if (!TestTrue("Should have error", Result.HasError()))
		{
			return;
		}
		TestTrue("Error contains validation message",
				 Result.GetError().Contains(TEXT("is not valid Class for property")));
	});

	It("Rejects a destroyed object for class properties", [this]()
	{
		// The destroyed check runs ahead of the type check, so a stale path is reported as stale rather
		// than as the type mismatch it would also have been.
		UReferenceConverterTestObject* Destroyed = NewObject<UReferenceConverterTestObject>();
		const FString DestroyedPath = Destroyed->GetPathName();
		Destroyed->MarkAsGarbage();

		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestClassParam"),
				FString::Printf(TEXT(R"({"testClass": {"refPath": "%s"}})"), *DestroyedPath));
		if (!TestTrue("Should have error", Result.HasError()))
		{
			return;
		}
		TestTrue("Error identifies the object as destroyed",
				 Result.GetError().Contains(TEXT("has been destroyed and cannot be used for property")));
	});

	It("Rejects class not matching metaclass constraint in properties", [this]()
	{
		FString WrongClassPath = UObject::StaticClass()->GetPathName();
		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestSubClassParam"),
				FString::Printf(TEXT(R"({"testClass": {"refPath": "%s"}})"), *WrongClassPath));
		if (!TestTrue("Should have error", Result.HasError()))
		{
			return;
		}
		TestTrue("Error contains validation message",
				 Result.GetError().Contains(TEXT("is not valid ReferenceConverterTestObject for property")));
	});

	It("Rejects wrong type for soft object reference", [this]()
	{
		FString InvalidJson = FString::Printf(
			TEXT(R"({"testObject": {"refPath": "%s"}})"),
			*UObject::StaticClass()->GetPathName());

		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestSoftObjectParam"), InvalidJson);

		if (!TestTrue("Should have error", Result.HasError())) return;
		TestTrue("Error message",
			Result.GetError().Contains(TEXT("is not valid ReferenceConverterTestObject")));
	});

	It("Allows valid soft object reference", [this]()
	{
		UReferenceConverterTestObject* TestObj = NewObject<UReferenceConverterTestObject>();
		FString ValidJson = FString::Printf(
			TEXT(R"({"testObject": {"refPath": "%s"}})"),
			*TestObj->GetPathName());

		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestSoftObjectParam"), ValidJson);

		TestFalse("Should not have error", Result.HasError());
	});

	It("Accepts Blueprint asset path for FSoftClassPath parameter", [this]()
	{
		// Regression test: before the fix, FSoftClassPath validation called AssetData.GetClass()
		// which returns UBlueprint for Blueprint assets. Since UBlueprint is not a child of UClass,
		// it incorrectly raised a script error. The fix adds an explicit check for UBlueprint.

		// Create a transient Blueprint and register it with the Asset Registry so that
		// AssetData.IsValid() is true, which is required to exercise the validation branch.
		UBlueprint* Blueprint = NewObject<UBlueprint>(
			GetTransientPackage(), TEXT("TestBlueprintForSoftClassPathValidation"), RF_Transient);
		Blueprint->AddToRoot();

		FAssetRegistryModule& AssetRegistryModule =
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
		IAssetRegistry& AssetRegistry = AssetRegistryModule.Get();
		AssetRegistry.AssetCreated(Blueprint);

		ON_SCOPE_EXIT
		{
			AssetRegistry.AssetDeleted(Blueprint);
			Blueprint->RemoveFromRoot();
		};

		FString BlueprintPath = Blueprint->GetPathName();
		FString Json = FString::Printf(
			TEXT(R"({"testClassPath": {"refPath": "%s"}})"), *BlueprintPath);

		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestSoftClassPathParam"), Json);

		TestFalse("Blueprint asset path should be accepted for FSoftClassPath", Result.HasError());
	});

	It("Rejects non-class for soft class reference", [this]()
	{
		UReferenceConverterTestObject* TestObj = NewObject<UReferenceConverterTestObject>();
		FString InvalidJson = FString::Printf(
			TEXT(R"({"testClass": {"refPath": "%s"}})"),
			*TestObj->GetPathName());

		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestSoftClassParam"), InvalidJson);
		if (!TestTrue("Should have error", Result.HasError())) return;
		TestTrue("Error message",
			Result.GetError().Contains(TEXT("is not valid Class for property")));
	});

	It("Rejects wrong class type for soft class reference", [this]()
	{
		FString InvalidJson = FString::Printf(
			TEXT(R"({"testClass": {"refPath": "%s"}})"),
			*UObject::StaticClass()->GetPathName());

		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestSoftClassParam"), InvalidJson);

		if (!TestTrue("Should have error", Result.HasError())) return;
		TestTrue("Error message",
			Result.GetError().Contains(TEXT("is not valid ReferenceConverterTestObject")));
	});

	It("Allows valid soft class reference", [this]()
	{
		FString ValidJson = FString::Printf(
			TEXT(R"({"testClass": {"refPath": "%s"}})"),
			*UReferenceConverterTestObject::StaticClass()->GetPathName());

		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestSoftClassParam"), ValidJson);

		TestFalse("Should not have error", Result.HasError());
	});

	It("Converts SoftPath property to reference schema", [this]()
	{
		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Prop = Struct->FindPropertyByName("TestObjectPath");
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Prop);
		TestObjectRefSchema(Schema, UObject::StaticClass(), false);
	});

	It("Converts SoftPath property to and from JSON", [this]()
	{
		FReferenceConverterTest TestIn;
		TObjectPtr<UReferenceConverterTestObject> TestOther = NewObject<UReferenceConverterTestObject>();
		TestIn.TestObjectPath = TestOther;

		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestObjectPath");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestObjectPath);
		TestObjectRefData(OutJson->AsObject(), TestOther->GetPathName());

		FReferenceConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestObjectPath));
		TestEqual("RefCheck", TestIn.TestObjectPath, TestOut.TestObjectPath);
	});

	It("Converts SoftPtr property to reference schema", [this]()
	{
		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Prop = Struct->FindPropertyByName("TestObjectSoft");
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Prop);
		TestObjectRefSchema(Schema, UReferenceConverterTestObject::StaticClass(), false);
	});

	It("Converts SoftPtr property to and from JSON", [this]()
	{
		FReferenceConverterTest TestIn;
		TObjectPtr<UReferenceConverterTestObject> TestOther = NewObject<UReferenceConverterTestObject>();
		TestIn.TestObjectSoft = TestOther;

		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestObjectSoft");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestObjectSoft);
		TestObjectRefData(OutJson->AsObject(), TestOther->GetPathName());

		FReferenceConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestObjectSoft));
		TestEqual("RefCheck", TestIn.TestObjectSoft, TestOut.TestObjectSoft);
	});

	It("Serializes SoftPtr path when target is not loaded", [this]()
	{
		// A soft pointer to an unloaded asset must still serialize its path. The
		// underlying GetObjectPropertyValue returns null for an unloaded target, so
		// resolving through it would drop the path and emit JSON null instead.
		const FString UnloadedPath = TEXT("/Game/ToolsetRegistry/DoesNotExist.DoesNotExist");
		FReferenceConverterTest TestIn;
		TestIn.TestObjectSoft = TSoftObjectPtr<UReferenceConverterTestObject>(FSoftObjectPath(UnloadedPath));
		TestTrue("Unloaded", TestIn.TestObjectSoft.Get() == nullptr);

		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestObjectSoft");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestObjectSoft);
		TestFalse("NotNull", OutJson->IsNull());
		TestObjectRefData(OutJson->AsObject(), UnloadedPath);

		FReferenceConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestObjectSoft));
		TestEqual("RefCheck", TestIn.TestObjectSoft, TestOut.TestObjectSoft);
	});

	It("Converts WeakPtr property to reference schema", [this]()
	{
		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Prop = Struct->FindPropertyByName("TestObjectWeak");
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Prop);
		TestObjectRefSchema(Schema, UReferenceConverterTestObject::StaticClass(), false);
	});

	It("Converts WeakPtr property to and from JSON", [this]()
	{
		FReferenceConverterTest TestIn;
		TObjectPtr<UReferenceConverterTestObject> TestOther = NewObject<UReferenceConverterTestObject>();
		TestIn.TestObjectWeak = TestOther;

		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestObjectWeak");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestObjectWeak);
		TestObjectRefData(OutJson->AsObject(), TestOther->GetPathName());

		FReferenceConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestObjectWeak));
		TestEqual("RefCheck", TestIn.TestObjectWeak, TestOut.TestObjectWeak);
	});

	It("Converts UClass* property to reference schema", [this]()
	{
		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Prop = Struct->FindPropertyByName("TestClass");
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Prop);
		TestObjectRefSchema(Schema, UReferenceConverterTestObject::StaticClass(), true);
	});

	It("Converts UClass* property to and from JSON", [this]()
	{
		FReferenceConverterTest TestIn;
		TestIn.TestClass = UReferenceConverterTestObject::StaticClass();

		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestClass");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestClass);
		TestObjectRefData(OutJson->AsObject(), UReferenceConverterTestObject::StaticClass()->GetPathName());

		FReferenceConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestClass));
		TestEqual("RefCheck", TestIn.TestClass, TestOut.TestClass);
	});

	It("Converts SoftClassPath property to reference schema", [this]()
	{
		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Prop = Struct->FindPropertyByName("TestClassPath");
		const TSharedPtr<FJsonObject> Schema = PropertyToJsonSchema(Prop);
		TestObjectRefSchema(Schema, UObject::StaticClass(), true);
	});

	It("Converts SoftClassPath property to and from JSON", [this]()
	{
		FReferenceConverterTest TestIn;
		TestIn.TestClassPath = UReferenceConverterTestObject::StaticClass();

		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestClassPath");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestClassPath);
		TestObjectRefData(OutJson->AsObject(), UReferenceConverterTestObject::StaticClass()->GetPathName());

		FReferenceConverterTest TestOut;
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestClassPath));
		TestEqual("RefCheck", TestIn.TestClassPath, TestOut.TestClassPath);
	});

	It("Imports from old string style path", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> TestOther = NewObject<UReferenceConverterTestObject>();
		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestObject");

		FReferenceConverterTest TestOut;
		TSharedPtr<FJsonValue> OutJson = MakeShared<TJsonValueString<TCHAR>>(TestOther->GetPathName());
		TestTrue("Output", JsonDataToProperty(OutJson, Property, &TestOut.TestObject));
		TestEqual("RefCheck", TestOut.TestObject, TestOther);
	});

	It("Converts bracket-named UObject* to and from JSON", [this]()
	{
		// Systems like UMG auto-generate bracket-prefixed names for non-variable widgets
		// (e.g. "[Overlay] Camera Mode Content"). ImportText_Direct truncates at '['
		// because FPropertyHelpers::ReadToken defines valid chars as a-zA-Z0-9_-+./:
		// The ReferenceConverter fix bypasses ImportText_Direct by using
		// FSoftObjectPath::ResolveObject() + SetObjectPropertyValue() directly.

		UObject* Outer = NewObject<UReferenceConverterTestObject>(
			GetTransientPackage(), TEXT("BracketNameTestOuter"));

		UReferenceConverterTestObject* BracketObj = NewObject<UReferenceConverterTestObject>(
			Outer, FName("[Overlay] Test Content"));

		FReferenceConverterTest TestIn;
		TestIn.TestObject = BracketObj;

		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestObject");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestObject);
		TestObjectRefData(OutJson->AsObject(), BracketObj->GetPathName());

		FReferenceConverterTest TestOut;
		TestTrue("Bracket name round-trips through JSON",
			JsonDataToProperty(OutJson, Property, &TestOut.TestObject));
		TestEqual("Resolved to same object", TestIn.TestObject, TestOut.TestObject);
	});

	It("Resolves bracket-named object via ExecuteTool", [this]()
	{
		UObject* Outer = NewObject<UReferenceConverterTestObject>(
			GetTransientPackage(), TEXT("BracketNameTestOuter2"));

		UReferenceConverterTestObject* BracketObj = NewObject<UReferenceConverterTestObject>(
			Outer, FName("[TestClass] My Content"));

		TObjectPtr<UReferenceConverterTestObject> TestObject = NewObject<UReferenceConverterTestObject>();
		UE::ToolsetRegistry::FJsonValueOrError Result =
			UE::ToolsetRegistry::TestHelpers::ExecuteToolCallWithJson(
				TestObject, TEXT("TestObjectParam"),
				FString::Printf(TEXT(R"({"testObject": {"refPath": "%s"}})"),
					*BracketObj->GetPathName()));

		TestFalse("Bracket-named refPath should resolve without error", Result.HasError());
	});

	It("Resolves space-named object via JSON round-trip", [this]()
	{
		// Control test: spaces without brackets should also work
		UObject* Outer = NewObject<UReferenceConverterTestObject>(
			GetTransientPackage(), TEXT("SpaceNameTestOuter"));

		UReferenceConverterTestObject* SpaceObj = NewObject<UReferenceConverterTestObject>(
			Outer, FName("Camera Mode Content"));

		FReferenceConverterTest TestIn;
		TestIn.TestObject = SpaceObj;

		UStruct* Struct = FReferenceConverterTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName("TestObject");

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, &TestIn.TestObject);
		TestObjectRefData(OutJson->AsObject(), SpaceObj->GetPathName());

		FReferenceConverterTest TestOut;
		TestTrue("Space name round-trips through JSON",
			JsonDataToProperty(OutJson, Property, &TestOut.TestObject));
		TestEqual("Resolved to same object", TestIn.TestObject, TestOut.TestObject);
	});

	It("Creates instanced sub-object from class refPath", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), UReferenceConverterTestObject::StaticClass()->GetPathName());
		TestTrue("Import", JsonDataToProperty(MakeShared<FJsonValueObject>(JsonRef), Property, PropPtr, Outer.Get()));

		UObject* Created = CastField<FObjectProperty>(Property)->GetObjectPropertyValue(PropPtr);
		if (!TestNotNull("Instance created", Created)) return;
		TestTrue("Correct class", Created->IsA(UReferenceConverterTestObject::StaticClass()));
		TestTrue("Outer is correct", Created->GetOuter() == Outer.Get());
	});

	It("Reuses existing instanced object when class matches", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), UReferenceConverterTestObject::StaticClass()->GetPathName());

		TestTrue("First import", JsonDataToProperty(MakeShared<FJsonValueObject>(JsonRef), Property, PropPtr, Outer.Get()));
		UObject* First = CastField<FObjectProperty>(Property)->GetObjectPropertyValue(PropPtr);
		TestTrue("Second import", JsonDataToProperty(MakeShared<FJsonValueObject>(JsonRef), Property, PropPtr, Outer.Get()));
		UObject* Second = CastField<FObjectProperty>(Property)->GetObjectPropertyValue(PropPtr);
		TestEqual("Same instance reused", First, Second);
	});

	It("Creates a new instance instead of reusing a foreign object of the same class", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		// Foreign has a different outer (transient package), so it is not a subobject of Outer,
		// even though its class matches the requested refPath class.
		TObjectPtr<UReferenceConverterTestObject> Foreign = NewObject<UReferenceConverterTestObject>();
		Foreign->TestValue = 1;
		Outer->TestInstancedObject = Foreign;

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("refPath"), UReferenceConverterTestObject::StaticClass()->GetPathName());
		Json->SetNumberField(TEXT("testValue"), 9);
		TestTrue("Import", JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, PropPtr, Outer.Get()));

		UObject* NewValue = CastField<FObjectProperty>(Property)->GetObjectPropertyValue(PropPtr);
		TestFalse("Not the foreign instance", NewValue == static_cast<UObject*>(Foreign.Get()));
		if (TestNotNull("New instance created", NewValue))
		{
			TestTrue("Owned by Outer", NewValue->IsIn(Outer.Get()));
		}
		TestEqual("Foreign object untouched", Foreign->TestValue, 1);
	});

	It("Does not create instance for invalid class path", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), TEXT("/Invalid/Path/DoesNotExist"));
		// CaptureErrorsIn sets up a stack frame so RaiseScriptError is observable; without it
		// JsonDataToProperty's RaiseScriptError calls are silent.
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(MakeShared<FJsonValueObject>(JsonRef), Property, PropPtr, Outer.Get());
		});
		TestFalse("Import reports failure", bImportResult);
		TestNull("No instance created", CastField<FObjectProperty>(Property)->GetObjectPropertyValue(PropPtr));
		TestTrue("Raises a validation error",
			Handler.GetException().Contains(TEXT("is not a valid object path"))
			|| Handler.GetException().Contains(TEXT("is not a valid subclass of")));
	});

	It("Does not create instance for wrong class type", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		// UObject is not a subclass of UReferenceConverterTestObject
		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), UObject::StaticClass()->GetPathName());
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(MakeShared<FJsonValueObject>(JsonRef), Property, PropPtr, Outer.Get());
		});
		TestFalse("Import reports failure", bImportResult);
		TestNull("No instance created", CastField<FObjectProperty>(Property)->GetObjectPropertyValue(PropPtr));
		TestTrue("Raises subclass validation error",
			Handler.GetException().Contains(TEXT("is not a valid subclass of")));
	});

	It("Rejects foreign object for instanced property", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		// Foreign has a different outer (transient package), so it is not a subobject of Outer.
		TObjectPtr<UReferenceConverterTestObject> Foreign = NewObject<UReferenceConverterTestObject>();

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), Foreign->GetPathName());
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(MakeShared<FJsonValueObject>(JsonRef), Property, PropPtr, Outer.Get());
		});
		TestFalse("Import reports failure", bImportResult);
		TestNull("Foreign object not assigned", CastField<FObjectProperty>(Property)->GetObjectPropertyValue(PropPtr));
		TestTrue("Raises subobject validation error",
			Handler.GetException().Contains(TEXT("is not a subobject of the property owner")));
	});

	It("Rejects a destroyed sub-object for instanced property", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		UReferenceConverterTestObject* Destroyed = NewObject<UReferenceConverterTestObject>(Outer.Get());
		const FString DestroyedPath = Destroyed->GetPathName();
		Destroyed->MarkAsGarbage();

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), DestroyedPath);
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&bImportResult, JsonRef, Property, PropPtr, Outer]()
		{
			bImportResult = JsonDataToProperty(MakeShared<FJsonValueObject>(JsonRef), Property, PropPtr, Outer.Get());
		});
		TestFalse("Import reports failure", bImportResult);
		TestNull("Destroyed object not assigned", CastField<FObjectProperty>(Property)->GetObjectPropertyValue(PropPtr));
		TestTrue("Raises destroyed-object error",
			Handler.GetException().Contains(TEXT("has been destroyed and cannot be used for property")));
	});

	It("Round-trips instanced sub-object via subobject path", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Sub = NewObject<UReferenceConverterTestObject>(Outer.Get());
		Outer->TestInstancedObject = Sub;

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, PropPtr);

		Outer->TestInstancedObject = nullptr;
		TestTrue("Import", JsonDataToProperty(OutJson, Property, PropPtr, Outer.Get()));

		TestEqual("Same object", Outer->TestInstancedObject.Get(), Sub.Get());
	});

	It("Applies inline fields when refPath resolves to an existing subobject", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Sub = NewObject<UReferenceConverterTestObject>(Outer.Get());
		Sub->TestValue = 1;
		Outer->TestInstancedObject = Sub;

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		// refPath names the existing subobject directly (as get_properties would return it),
		// alongside a field to apply -- symmetric with the class-path case.
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("refPath"), Sub->GetPathName());
		Json->SetNumberField(TEXT("testValue"), 9);
		TestTrue("Import", JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, PropPtr, Outer.Get()));

		TestEqual("Same instance", Outer->TestInstancedObject.Get(), Sub.Get());
		TestEqual("Inline field applied", Sub->TestValue, 9);
	});

	It("Round-trips instanced array element via subobject path", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Sub = NewObject<UReferenceConverterTestObject>(Outer.Get());
		Outer->TestInstancedArray.Add(Sub);

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedArray"));
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonValue> OutJson = PropertyToJsonData(Property, PropPtr);

		Outer->TestInstancedArray.Empty();
		TestTrue("Import", JsonDataToProperty(OutJson, Property, PropPtr, Outer.Get()));

		if (!TestEqual("Array size", Outer->TestInstancedArray.Num(), 1)) return;
		TestEqual("Same object", Outer->TestInstancedArray[0].Get(), Sub.Get());
	});

	It("Creates instanced array element from class path with correct outer", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedArray"));
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonObject> ElemJson = MakeShared<FJsonObject>();
		ElemJson->SetStringField(TEXT("refPath"), UReferenceConverterTestObject::StaticClass()->GetPathName());
		TArray<TSharedPtr<FJsonValue>> ArrayValues;
		ArrayValues.Add(MakeShared<FJsonValueObject>(ElemJson));
		TestTrue("Import", JsonDataToProperty(MakeShared<FJsonValueArray>(ArrayValues), Property, PropPtr, Outer.Get()));

		if (!TestEqual("Array size", Outer->TestInstancedArray.Num(), 1)) return;
		UReferenceConverterTestObject* Created = Outer->TestInstancedArray[0].Get();
		if (!TestNotNull("Element created", Created)) return;
		TestTrue("Correct class", Created->IsA(UReferenceConverterTestObject::StaticClass()));
		TestEqual("Correct outer", Created->GetOuter(), static_cast<UObject*>(Outer.Get()));
	});

	It("Applies inline fields when creating an instanced array element", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedArray"));
		if (!TestNotNull("TestInstancedArray property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonObject> ElemJson = MakeShared<FJsonObject>();
		ElemJson->SetStringField(TEXT("refPath"), UReferenceConverterTestObject::StaticClass()->GetPathName());
		ElemJson->SetNumberField(TEXT("testValue"), 42);
		TArray<TSharedPtr<FJsonValue>> ArrayValues;
		ArrayValues.Add(MakeShared<FJsonValueObject>(ElemJson));
		TestTrue("Import", JsonDataToProperty(MakeShared<FJsonValueArray>(ArrayValues), Property, PropPtr, Outer.Get()));

		if (!TestEqual("Array size", Outer->TestInstancedArray.Num(), 1))
		{
			return;
		}
		UReferenceConverterTestObject* Created = Outer->TestInstancedArray[0].Get();
		if (!TestNotNull("Element created", Created))
		{
			return;
		}
		TestEqual("Inline field applied", Created->TestValue, 42);
	});

	It("Applies inline fields when creating a scalar instanced object", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("refPath"), UReferenceConverterTestObject::StaticClass()->GetPathName());
		Json->SetNumberField(TEXT("testValue"), 7);
		TestTrue("Import", JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, PropPtr, Outer.Get()));

		UReferenceConverterTestObject* Created = Outer->TestInstancedObject.Get();
		if (!TestNotNull("Object created", Created))
		{
			return;
		}
		TestEqual("Inline field applied", Created->TestValue, 7);
	});

	It("Rejects an instanced object with no refPath", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedArray"));
		if (!TestNotNull("TestInstancedArray property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		// Object element carrying fields but no "refPath" — used to silently drop to null.
		TSharedPtr<FJsonObject> ElemJson = MakeShared<FJsonObject>();
		ElemJson->SetNumberField(TEXT("testValue"), 5);
		TArray<TSharedPtr<FJsonValue>> ArrayValues;
		ArrayValues.Add(MakeShared<FJsonValueObject>(ElemJson));

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(MakeShared<FJsonValueArray>(ArrayValues), Property, PropPtr, Outer.Get());
		});
		TestFalse("Import reports failure", bImportResult);
		TestTrue("Names the required refPath", Handler.GetException().Contains(TEXT("refPath")));
		TestTrue("Names the base class", Handler.GetException().Contains(TEXT("ReferenceConverterTestObject")));
		TestTrue("Mentions there's no existing instance to edit",
			Handler.GetException().Contains(TEXT("has no existing instance to edit")));
	});

	It("Allows explicit null for an instanced object property", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Sub = NewObject<UReferenceConverterTestObject>(Outer.Get());
		Outer->TestInstancedObject = Sub;

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TestTrue("Import", JsonDataToProperty(MakeShared<FJsonValueNull>(), Property, PropPtr, Outer.Get()));
		TestNull("Cleared to null", Outer->TestInstancedObject.Get());
	});

	It("Applies inline fields to a reused instanced object", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Sub = NewObject<UReferenceConverterTestObject>(Outer.Get());
		Sub->TestValue = 1;
		Outer->TestInstancedObject = Sub;

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		// Same class as the existing instance, so it is reused rather than recreated.
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("refPath"), UReferenceConverterTestObject::StaticClass()->GetPathName());
		Json->SetNumberField(TEXT("testValue"), 9);
		TestTrue("Import", JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, PropPtr, Outer.Get()));

		TestEqual("Reused same instance", Outer->TestInstancedObject.Get(), Sub.Get());
		TestEqual("Inline field applied", Sub->TestValue, 9);
	});

	It("Writes fields through to an existing instanced object with no refPath at all", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Sub = NewObject<UReferenceConverterTestObject>(Outer.Get());
		Sub->TestValue = 1;
		Outer->TestInstancedObject = Sub;

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("testValue"), 9);
		TestTrue("Import", JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, PropPtr, Outer.Get()));

		TestEqual("Same instance untouched", Outer->TestInstancedObject.Get(), Sub.Get());
		TestEqual("Inline field applied", Sub->TestValue, 9);
	});

	It("Rejects writing through to a foreign nested instanced object one level deep", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Sub = NewObject<UReferenceConverterTestObject>(Outer.Get());
		// Foreign has a different outer, so it is not transitively within Sub's or Outer's hierarchy.
		TObjectPtr<UReferenceConverterTestObject> Foreign = NewObject<UReferenceConverterTestObject>();
		Foreign->TestValue = 1;
		Sub->TestInstancedObject = Foreign;
		Outer->TestInstancedObject = Sub;

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonObject> NestedJson = MakeShared<FJsonObject>();
		NestedJson->SetNumberField(TEXT("testValue"), 9);
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetField(TEXT("testInstancedObject"), MakeShared<FJsonValueObject>(NestedJson));

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, PropPtr, Outer.Get());
		});

		TestFalse("Import reports failure", bImportResult);
		TestTrue("Raises subobject validation error",
			Handler.GetException().Contains(TEXT("is not a subobject of the property owner")));
		TestEqual("Foreign object untouched", Foreign->TestValue, 1);
		TestEqual("Sub's reference to Foreign untouched", Sub->TestInstancedObject.Get(), Foreign.Get());
	});

	It("Rejects a no-refPath write through to a foreign existing instance", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		// Foreign has a different outer (transient package), so it is not a subobject of Outer.
		// Directly assigned (bypassing the converter) to simulate a malformed/legacy property
		// value that was never validated as owned by Outer.
		TObjectPtr<UReferenceConverterTestObject> Foreign = NewObject<UReferenceConverterTestObject>();
		Foreign->TestValue = 1;
		Outer->TestInstancedObject = Foreign;

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		// A live Context.Outer means the write-through path rejects a foreign object, same as
		// the refPath-resolved path.
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("testValue"), 9);

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, PropPtr, Outer.Get());
		});
		TestFalse("Import reports failure", bImportResult);
		TestTrue("Raises subobject validation error",
			Handler.GetException().Contains(TEXT("is not a subobject of the property owner")));
		TestEqual("Foreign object untouched", Foreign->TestValue, 1);
	});

	It("Rejects a reference that lacks the interface an ObjectMustImplement property requires, plain and instanced", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Unrelated = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestInterfaceObject> Implementer = NewObject<UReferenceConverterTestInterfaceObject>();

		struct FInterfaceCase
		{
			const TCHAR* PropertyName;
			FString RejectedRefPath;
			FString AcceptedRefPath;
		};
		const FInterfaceCase Cases[] =
		{
			{ TEXT("TestInterfaceObject"), Unrelated->GetPathName(), Implementer->GetPathName() },
			{ TEXT("TestInstancedInterfaceObject"), UReferenceConverterTestObject::StaticClass()->GetPathName(), UReferenceConverterTestInterfaceObject::StaticClass()->GetPathName() },
		};

		for (const FInterfaceCase& Case : Cases)
		{
			FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(Case.PropertyName);
			const FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property);
			if (Property == nullptr || ObjectProperty == nullptr)
			{
				AddError(FString::Printf(TEXT("%s property not found"), Case.PropertyName));
				return;
			}
			void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

			TSharedPtr<FJsonObject> AcceptedJson = MakeShared<FJsonObject>();
			AcceptedJson->SetStringField(TEXT("refPath"), Case.AcceptedRefPath);
			TestTrue(FString::Printf(TEXT("%s: import of an implementer"), Case.PropertyName),
				JsonDataToProperty(MakeShared<FJsonValueObject>(AcceptedJson), Property, PropPtr, Outer.Get()));
			const UObject* Held = ObjectProperty->GetObjectPropertyValue(PropPtr);
			TestTrue(FString::Printf(TEXT("%s: holds an implementer"), Case.PropertyName),
				Held != nullptr && Held->IsA<UReferenceConverterTestInterfaceObject>());

			TSharedPtr<FJsonObject> RejectedJson = MakeShared<FJsonObject>();
			RejectedJson->SetStringField(TEXT("refPath"), Case.RejectedRefPath);
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			bool bImportResult = true;
			Handler.CaptureErrorsIn([&bImportResult, &RejectedJson, &Outer, Property, PropPtr]()
			{
				bImportResult = JsonDataToProperty(MakeShared<FJsonValueObject>(RejectedJson), Property, PropPtr, Outer.Get());
			});
			TestFalse(FString::Printf(TEXT("%s: import reports failure"), Case.PropertyName), bImportResult);
			TestTrue(FString::Printf(TEXT("%s: error names the missing interface"), Case.PropertyName),
				Handler.GetException().Contains(TEXT("does not implement ReferenceConverterTestInterface, which property")));
			TestTrue(FString::Printf(TEXT("%s: keeps the previous value"), Case.PropertyName), ObjectProperty->GetObjectPropertyValue(PropPtr) == Held);
		}
	});

	It("Rejects an array element that lacks the interface the array's ObjectMustImplement requires", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Unrelated = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestInterfaceObject> Implementer = NewObject<UReferenceConverterTestInterfaceObject>();

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInterfaceArray"));
		if (Property == nullptr)
		{
			AddError(TEXT("TestInterfaceArray property not found"));
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		auto MakeArrayJson = [](const FString& RefPath) -> TSharedPtr<FJsonValue>
		{
			TSharedPtr<FJsonObject> ElementJson = MakeShared<FJsonObject>();
			ElementJson->SetStringField(TEXT("refPath"), RefPath);
			TArray<TSharedPtr<FJsonValue>> ArrayValues;
			ArrayValues.Add(MakeShared<FJsonValueObject>(ElementJson));
			return MakeShared<FJsonValueArray>(ArrayValues);
		};

		TestTrue("Import of an implementer", JsonDataToProperty(MakeArrayJson(Implementer->GetPathName()), Property, PropPtr, Outer.Get()));
		TestTrue("Holds the implementer", Outer->TestInterfaceArray.Num() == 1 && Outer->TestInterfaceArray[0].Get() == Implementer.Get());

		TSharedPtr<FJsonValue> RejectedJson = MakeArrayJson(Unrelated->GetPathName());
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&bImportResult, &RejectedJson, &Outer, Property, PropPtr]()
		{
			bImportResult = JsonDataToProperty(RejectedJson, Property, PropPtr, Outer.Get());
		});
		TestFalse("Import reports failure", bImportResult);
		TestTrue("Error names the missing interface",
			Handler.GetException().Contains(TEXT("does not implement ReferenceConverterTestInterface, which property")));
		TestFalse("Rejected object is not stored", Outer->TestInterfaceArray.Contains(static_cast<UObject*>(Unrelated.Get())));
	});

	It("Checks the interface of an ObjectMustImplement map on its value only, not on a key typed to a class", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Key = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestInterfaceObject> Implementer = NewObject<UReferenceConverterTestInterfaceObject>();

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInterfaceMap"));
		if (Property == nullptr)
		{
			AddError(TEXT("TestInterfaceMap property not found"));
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		auto MakeMapJson = [&Key](const FString& ValueRefPath) -> TSharedPtr<FJsonValue>
		{
			TSharedPtr<FJsonObject> ValueJson = MakeShared<FJsonObject>();
			ValueJson->SetStringField(TEXT("refPath"), ValueRefPath);
			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetObjectField(Key->GetPathName(), ValueJson);
			return MakeShared<FJsonValueObject>(MapJson);
		};

		TestTrue("Import of a key that lacks the interface with a value that has it",
			JsonDataToProperty(MakeMapJson(Implementer->GetPathName()), Property, PropPtr, Outer.Get()));
		const TObjectPtr<UObject>* Held = Outer->TestInterfaceMap.Find(Key);
		TestTrue("Holds the implementer under the key", Held != nullptr && Held->Get() == Implementer.Get());

		TSharedPtr<FJsonValue> RejectedJson = MakeMapJson(Key->GetPathName());
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&bImportResult, &RejectedJson, &Outer, Property, PropPtr]()
		{
			bImportResult = JsonDataToProperty(RejectedJson, Property, PropPtr, Outer.Get());
		});
		TestFalse("Import of a value that lacks the interface reports failure", bImportResult);
		TestTrue("Error names the missing interface",
			Handler.GetException().Contains(TEXT("does not implement ReferenceConverterTestInterface, which property")));
	});

	It("Clears an instanced object from a null-ish refPath with no other fields", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Sub = NewObject<UReferenceConverterTestObject>(Outer.Get());
		Outer->TestInstancedObject = Sub;

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("refPath"), TEXT(""));
		TestTrue("Import", JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, PropPtr, Outer.Get()));
		TestNull("Cleared to null", Outer->TestInstancedObject.Get());
	});

	It("Leaves an existing instanced object untouched given a bare object with no refPath", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Sub = NewObject<UReferenceConverterTestObject>(Outer.Get());
		Sub->TestValue = 1;
		Outer->TestInstancedObject = Sub;

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		// A bare {} (no refPath, no fields) expresses no intent about this property at all --
		// unlike an explicit null-ish refPath, it must not clear the existing instance.
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		TestTrue("Import", JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, PropPtr, Outer.Get()));

		TestEqual("Same instance untouched", Outer->TestInstancedObject.Get(), Sub.Get());
		TestEqual("Value unchanged", Sub->TestValue, 1);
	});

	It("Rejects an instanced object whose null-ish refPath carries fields", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		// Explicit null-ish refPath (a clear request) alongside config fields (a configure
		// request) is contradictory.
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("refPath"), TEXT(""));
		Json->SetNumberField(TEXT("testValue"), 42);

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, PropPtr, Outer.Get());
		});
		TestFalse("Import reports failure", bImportResult);
		TestTrue("Names the required refPath", Handler.GetException().Contains(TEXT("refPath")));
		TestTrue("Explains the contradiction", Handler.GetException().Contains(TEXT("contradictory")));
		TestTrue("Mentions editing the existing instance in place",
			Handler.GetException().Contains(TEXT("existing instance")));
		TestNull("No instance created", Outer->TestInstancedObject.Get());
	});

	It("Rejects a null-ish refPath with fields even when an instance already exists", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Sub = NewObject<UReferenceConverterTestObject>(Outer.Get());
		Sub->TestValue = 1;
		Outer->TestInstancedObject = Sub;

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		// An existing instance doesn't resolve the contradiction: an explicit null-ish
		// refPath still means "clear", which can't be reconciled with fields to configure.
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("refPath"), TEXT(""));
		Json->SetNumberField(TEXT("testValue"), 42);

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, PropPtr, Outer.Get());
		});
		TestFalse("Import reports failure", bImportResult);
		TestTrue("Explains the contradiction", Handler.GetException().Contains(TEXT("contradictory")));
		TestEqual("Existing instance untouched", Outer->TestInstancedObject.Get(), Sub.Get());
		TestEqual("Field not modified", Sub->TestValue, 1);
	});

	It("Rejects a JSON null refPath with fields", [this]()
	{
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		TObjectPtr<UReferenceConverterTestObject> Sub = NewObject<UReferenceConverterTestObject>(Outer.Get());
		Sub->TestValue = 1;
		Outer->TestInstancedObject = Sub;

		FProperty* Property = UReferenceConverterTestObject::StaticClass()->FindPropertyByName(TEXT("TestInstancedObject"));
		if (!TestNotNull("TestInstancedObject property", Property))
		{
			return;
		}
		void* PropPtr = Property->ContainerPtrToValuePtr<void>(Outer.Get());

		// A JSON null value is stored as a valid (present) FJsonValueNull, not an absent
		// field, so HasField("refPath") must still see it as present here -- same
		// contradiction as the empty-string form, via a different literal JSON shape.
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetField(TEXT("refPath"), MakeShared<FJsonValueNull>());
		Json->SetNumberField(TEXT("testValue"), 42);

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(MakeShared<FJsonValueObject>(Json), Property, PropPtr, Outer.Get());
		});
		TestFalse("Import reports failure", bImportResult);
		TestTrue("Explains the contradiction", Handler.GetException().Contains(TEXT("contradictory")));
		TestEqual("Existing instance untouched", Outer->TestInstancedObject.Get(), Sub.Get());
		TestEqual("Field not modified", Sub->TestValue, 1);
	});

	It("Can read null default for object reference", [this]()
	{
		UFunction* FunctionPtr = UReferenceConverterTestObject::StaticClass()->FindFunctionByName("TestDefault");
		const TSharedPtr<FJsonObject> Schema = StructToJsonSchema(FunctionPtr);
		if (!TestTrue("Schema", Schema.IsValid())) return;

		const TSharedPtr<FJsonObject>* InputSchema = nullptr;
		if (!(TestTrue("Input", Schema->TryGetObjectField(TEXT("inputSchema"), InputSchema)) &&
			InputSchema))
		{
			return;
		}

		TestFalse("NoRequired", InputSchema->Get()->HasField(TEXT("required")));

		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!(TestTrue("Properties", InputSchema->Get()->TryGetObjectField(TEXT("properties"), Properties)) &&
			Properties))
		{
			return;
		}
		
		const TSharedPtr<FJsonObject>* TestObject = nullptr;
		if (!(TestTrue("testObject", Properties->Get()->TryGetObjectField(TEXT("testObject"), TestObject)) &&
			TestObject))
		{
			return;
		}
		TestTrue("Default", TestObject->Get()->GetField(TEXT("default"), EJson::Null)->IsNull());
	});

	It("Rejects a hard object reference refused by the registered asset reference filter", [this]()
	{
		if (!TestNotNull("GEditor", GEditor)) return;

		FScopedTestAsset Referencing(TEXT("RefFilterTest_Referencing_Hard"));
		FScopedTestAsset Referenced(TEXT("RefFilterTest_Referenced_Hard"));
		FScopedAssetReferenceFilter Filter(/*bPasses=*/false);

		FProperty* Property = FReferenceConverterTest::StaticStruct()->FindPropertyByName("TestObject");
		FReferenceConverterTest TestOut;

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), Referenced.Object->GetPathName());

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(
				MakeShared<FJsonValueObject>(JsonRef), Property, &TestOut.TestObject, Referencing.Object);
		});

		TestFalse("Import reports failure", bImportResult);
		TestNull("Reference not written", TestOut.TestObject.Get());
		TestTrue("Raises the asset reference policy error",
			Handler.GetException().Contains(TEXT("asset reference policy")));
	});

	It("Allows a hard object reference the registered asset reference filter permits", [this]()
	{
		if (!TestNotNull("GEditor", GEditor)) return;

		FScopedTestAsset Referencing(TEXT("RefFilterTest_Referencing_Allow"));
		FScopedTestAsset Referenced(TEXT("RefFilterTest_Referenced_Allow"));
		FScopedAssetReferenceFilter Filter(/*bPasses=*/true);

		FProperty* Property = FReferenceConverterTest::StaticStruct()->FindPropertyByName("TestObject");
		FReferenceConverterTest TestOut;

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), Referenced.Object->GetPathName());

		TestTrue("Import succeeds", JsonDataToProperty(
			MakeShared<FJsonValueObject>(JsonRef), Property, &TestOut.TestObject, Referencing.Object));
		TestEqual("Reference written", static_cast<UObject*>(TestOut.TestObject.Get()), static_cast<UObject*>(Referenced.Object));
	});

	It("Applies the asset reference filter even when the referencing outer isn't a registered asset", [this]()
	{
		if (!TestNotNull("GEditor", GEditor)) return;

		// Outer is a bare transient object, never registered with the Asset Registry. The filter
		// is still consulted (built directly from Outer) rather than skipped, so a project filter
		// that knows how to evaluate transient/runtime objects gets the chance to.
		TObjectPtr<UReferenceConverterTestObject> Outer = NewObject<UReferenceConverterTestObject>();
		FScopedTestAsset Referenced(TEXT("RefFilterTest_Referenced_NonAssetOuter"));
		FScopedAssetReferenceFilter Filter(/*bPasses=*/false);

		FProperty* Property = FReferenceConverterTest::StaticStruct()->FindPropertyByName("TestObject");
		FReferenceConverterTest TestOut;

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), Referenced.Object->GetPathName());

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(
				MakeShared<FJsonValueObject>(JsonRef), Property, &TestOut.TestObject, Outer.Get());
		});

		TestFalse("Import reports failure", bImportResult);
		TestNull("Reference not written", TestOut.TestObject.Get());
		TestTrue("Raises the asset reference policy error",
			Handler.GetException().Contains(TEXT("asset reference policy")));
	});

	It("Rejects a soft object reference refused by the registered asset reference filter", [this]()
	{
		if (!TestNotNull("GEditor", GEditor)) return;

		FScopedTestAsset Referencing(TEXT("RefFilterTest_Referencing_Soft"));
		FScopedTestAsset Referenced(TEXT("RefFilterTest_Referenced_Soft"));
		FScopedAssetReferenceFilter Filter(/*bPasses=*/false);

		FProperty* Property = FReferenceConverterTest::StaticStruct()->FindPropertyByName("TestObjectSoft");
		FReferenceConverterTest TestOut;

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), Referenced.Object->GetPathName());

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(
				MakeShared<FJsonValueObject>(JsonRef), Property, &TestOut.TestObjectSoft, Referencing.Object);
		});

		TestFalse("Import reports failure", bImportResult);
		TestTrue("Reference not written", TestOut.TestObjectSoft.IsNull());
		TestTrue("Raises the asset reference policy error",
			Handler.GetException().Contains(TEXT("asset reference policy")));
	});

	It("Rejects a weak object reference refused by the registered asset reference filter", [this]()
	{
		if (!TestNotNull("GEditor", GEditor)) return;

		FScopedTestAsset Referencing(TEXT("RefFilterTest_Referencing_Weak"));
		FScopedTestAsset Referenced(TEXT("RefFilterTest_Referenced_Weak"));
		FScopedAssetReferenceFilter Filter(/*bPasses=*/false);

		FProperty* Property = FReferenceConverterTest::StaticStruct()->FindPropertyByName("TestObjectWeak");
		FReferenceConverterTest TestOut;

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), Referenced.Object->GetPathName());

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(
				MakeShared<FJsonValueObject>(JsonRef), Property, &TestOut.TestObjectWeak, Referencing.Object);
		});

		TestFalse("Import reports failure", bImportResult);
		TestTrue("Reference not written", !TestOut.TestObjectWeak.IsValid());
		TestTrue("Raises the asset reference policy error",
			Handler.GetException().Contains(TEXT("asset reference policy")));
	});

	It("Rejects a class reference refused by the registered asset reference filter", [this]()
	{
		if (!TestNotNull("GEditor", GEditor)) return;

		FScopedTestAsset Referencing(TEXT("RefFilterTest_Referencing_Class"));
		FScopedAssetReferenceFilter Filter(/*bPasses=*/false);

		// UClass::IsAsset() is always false, so register a sibling UBlueprint as the asset instead.
		UPackage* ClassPackage = CreatePackage(
			*FString::Printf(TEXT("/Temp/RefFilterTest_Class_%s"), *FGuid::NewGuid().ToString()));
		UBlueprint* BlueprintAsset = NewObject<UBlueprint>(
			ClassPackage, TEXT("BP_RefFilterTest"), RF_Public | RF_Standalone);
		UClass* ReferencedClass = NewObject<UClass>(
			ClassPackage, TEXT("BP_RefFilterTest_C"), RF_Public | RF_Standalone);
		ReferencedClass->SetSuperStruct(UReferenceConverterTestObject::StaticClass());
		BlueprintAsset->AddToRoot();
		ReferencedClass->AddToRoot();
		FScopedTestAsset::GetAssetRegistry().AssetCreated(BlueprintAsset);
		ON_SCOPE_EXIT
		{
			FScopedTestAsset::GetAssetRegistry().AssetDeleted(BlueprintAsset);
			BlueprintAsset->RemoveFromRoot();
			ReferencedClass->RemoveFromRoot();
		};

		FProperty* Property = FReferenceConverterTest::StaticStruct()->FindPropertyByName("TestClass");
		FReferenceConverterTest TestOut;

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), ReferencedClass->GetPathName());

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(
				MakeShared<FJsonValueObject>(JsonRef), Property, &TestOut.TestClass, Referencing.Object);
		});

		TestFalse("Import reports failure", bImportResult);
		TestNull("Reference not written", TestOut.TestClass.Get());
		TestTrue("Raises the asset reference policy error",
			Handler.GetException().Contains(TEXT("asset reference policy")));
	});

	It("Rejects a raw FSoftObjectPath reference refused by the registered asset reference filter", [this]()
	{
		if (!TestNotNull("GEditor", GEditor)) return;

		FScopedTestAsset Referencing(TEXT("RefFilterTest_Referencing_Path"));
		FScopedTestAsset Referenced(TEXT("RefFilterTest_Referenced_Path"));
		FScopedAssetReferenceFilter Filter(/*bPasses=*/false);

		FProperty* Property = FReferenceConverterTest::StaticStruct()->FindPropertyByName("TestObjectPath");
		FReferenceConverterTest TestOut;

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), Referenced.Object->GetPathName());

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(
				MakeShared<FJsonValueObject>(JsonRef), Property, &TestOut.TestObjectPath, Referencing.Object);
		});

		TestFalse("Import reports failure", bImportResult);
		TestTrue("Reference not written", TestOut.TestObjectPath.IsNull());
		TestTrue("Raises the asset reference policy error",
			Handler.GetException().Contains(TEXT("asset reference policy")));
	});

	It("Rejects a raw FSoftClassPath reference excluded by the class viewer filter", [this]()
	{
		// A Blueprint's own path resolves to the UBlueprint instance, not its generated class,
		// so this exercises the FSoftClassPath branch's Blueprint -> GeneratedClass lookup.
		UPackage* ClassPackage = CreatePackage(
			*FString::Printf(TEXT("/Temp/RefFilterTest_SoftClassPath_%s"), *FGuid::NewGuid().ToString()));
		UBlueprint* BlueprintAsset = NewObject<UBlueprint>(
			ClassPackage, TEXT("BP_RefFilterTest_SCP"), RF_Public | RF_Standalone);
		UClass* ReferencedClass = NewObject<UClass>(
			ClassPackage, TEXT("BP_RefFilterTest_SCP_C"), RF_Public | RF_Standalone);
		ReferencedClass->SetSuperStruct(UReferenceConverterTestObject::StaticClass());
		BlueprintAsset->GeneratedClass = ReferencedClass;
		BlueprintAsset->AddToRoot();
		ReferencedClass->AddToRoot();
		FScopedTestAsset::GetAssetRegistry().AssetCreated(BlueprintAsset);
		ON_SCOPE_EXIT
		{
			FScopedTestAsset::GetAssetRegistry().AssetDeleted(BlueprintAsset);
			BlueprintAsset->RemoveFromRoot();
			ReferencedClass->RemoveFromRoot();
		};

		FScopedGlobalClassViewerFilter ClassFilter(MakeShared<FRejectSpecificClassFilter>(ReferencedClass));

		FProperty* Property = FReferenceConverterTest::StaticStruct()->FindPropertyByName("TestClassPath");
		FReferenceConverterTest TestOut;

		TSharedPtr<FJsonObject> JsonRef = MakeShared<FJsonObject>();
		JsonRef->SetStringField(TEXT("refPath"), BlueprintAsset->GetPathName());

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		bool bImportResult = true;
		Handler.CaptureErrorsIn([&]()
		{
			bImportResult = JsonDataToProperty(
				MakeShared<FJsonValueObject>(JsonRef), Property, &TestOut.TestClassPath);
		});

		TestFalse("Import reports failure", bImportResult);
		TestTrue("Reference not written", TestOut.TestClassPath.IsNull());
		TestTrue("Raises the class filter error", Handler.GetException().Contains(TEXT("class filter")));
	});
}

#endif
