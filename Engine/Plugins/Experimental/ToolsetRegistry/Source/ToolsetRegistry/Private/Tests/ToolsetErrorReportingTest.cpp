// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "ToolsetRegistry/ToolsetErrorReporting.h"
#include "Tests/ReferenceConverterTest.h"
#include "Tests/ToolsetJsonTest.h"
#include "UObject/UnrealType.h"
#include "Dom/JsonValue.h"
#include "Dom/JsonObject.h"
#if WITH_EDITOR
#include "PropertyPermissionList.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FToolsetErrorReportingSpec, "AIAssistant.ToolsetRegistry.ToolsetErrorReportingSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FToolsetErrorReportingSpec)

void FToolsetErrorReportingSpec::Define()
{
	using namespace UE::ToolsetRegistry::Internal;

	Describe(TEXT("TOptionSummarizer"), [this]()
	{
		It(TEXT("lists every item closest-first when at or below the threshold"), [this]()
		{
			// Input deliberately out of order; "color" (edit distance 1 from "colour") must sort
			// ahead of "size", and no truncation suffix appears below the threshold.
			FStringSimilaritySummarizer Summarizer(TEXT("colour"));
			TArray<FString> Items = {TEXT("size"), TEXT("color")};
			const FString Out = Summarizer.Summarize(Items, TEXT("call list_x"), /*Threshold*/10, /*Show*/5);
			TestEqual(TEXT("output"), Out, TEXT("color, size"));
		});

		It(TEXT("truncates above the threshold, closest-first, with the how-to-list hint"), [this]()
		{
			// Edit distances to "a" are 1..6 and all distinct, forcing a unique closest-first order
			// regardless of the (unstable) sort and the shuffled input.
			FStringSimilaritySummarizer Summarizer(TEXT("a"));
			TArray<FString> Items = {TEXT("xxxxxx"), TEXT("xxx"), TEXT("x"), TEXT("xxxxx"), TEXT("xx"), TEXT("xxxx")};
			const FString Out = Summarizer.Summarize(Items, TEXT("call list_x"), /*Threshold*/3, /*Show*/2);
			TestEqual(TEXT("output"), Out, TEXT("x, xx (+4 more; call list_x)"));
		});
	});

	Describe(TEXT("BuildExemplarJson"), [this]()
	{
		It(TEXT("emits a one-element array for an array-of-structs property"), [this]()
		{
			FProperty* Prop = FindFProperty<FProperty>(UToolsetContainerTestObject::StaticClass(), TEXT("OuterArray"));
			TestNotNull(TEXT("found OuterArray"), Prop);
			const TSharedPtr<FJsonValue> Exemplar = BuildExemplarJson(Prop);
			TestTrue(TEXT("valid"), Exemplar.IsValid());
			const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
			TestTrue(TEXT("is array"), Exemplar.IsValid() && Exemplar->TryGetArray(Arr));
			TestEqual(TEXT("one element"), Arr ? Arr->Num() : 0, 1);
			const TSharedPtr<FJsonObject>* ElemObj = nullptr;
			TestTrue(TEXT("element is an object with the struct's field"),
				Arr && Arr->Num() == 1 && (*Arr)[0]->TryGetObject(ElemObj) && (*ElemObj)->HasField(TEXT("innerItems")));
		});

		It(TEXT("emits an object for a scalar struct property"), [this]()
		{
			FProperty* Prop = FindFProperty<FProperty>(UToolsetContainerTestObject::StaticClass(), TEXT("StructProp"));
			TestNotNull(TEXT("found StructProp"), Prop);
			const TSharedPtr<FJsonValue> Exemplar = BuildExemplarJson(Prop);
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			TestTrue(TEXT("is object"), Exemplar.IsValid() && Exemplar->TryGetObject(Obj));
		});

		It(TEXT("BuildStructExemplarJson emits an object with the struct's fields"), [this]()
		{
			const TSharedPtr<FJsonValue> Exemplar = BuildStructExemplarJson(FToolsetLibraryInnerStruct::StaticStruct());
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			TestTrue(TEXT("is object"), Exemplar.IsValid() && Exemplar->TryGetObject(Obj));
			TestTrue(TEXT("has innerItems"), Exemplar.IsValid() && Exemplar->TryGetObject(Obj) && (*Obj)->HasField(TEXT("innerItems")));
		});

		It(TEXT("shows a refPath placeholder named by the referenced class for an object reference"), [this]()
		{
			// The default of a reference is null, which would otherwise be printed as the expected shape.
			FProperty* Property = FindFProperty<FProperty>(UToolsetContainerTestObject::StaticClass(), TEXT("RefObj"));
			TestNotNull(TEXT("found RefObj"), Property);
			const TSharedPtr<FJsonValue> Exemplar = BuildExemplarJson(Property);
			const TSharedPtr<FJsonObject>* Object = nullptr;
			TestTrue(TEXT("is object"), Exemplar.IsValid() && Exemplar->TryGetObject(Object));
			TestEqual(TEXT("refPath placeholder"), Object ? (*Object)->GetStringField(TEXT("refPath")) : FString(), TEXT("<object path of existing Object>"));
		});

		It(TEXT("fills each element of an array of references with the placeholder"), [this]()
		{
			// Instanced slots take a class to create rather than an existing object, and the placeholder says so.
			FProperty* Property = FindFProperty<FProperty>(UToolsetInstancedOwnerTestObject::StaticClass(), TEXT("InstancedArray"));
			TestNotNull(TEXT("found InstancedArray"), Property);
			const TSharedPtr<FJsonValue> Exemplar = BuildExemplarJson(Property);
			const TArray<TSharedPtr<FJsonValue>>* Elements = nullptr;
			const bool bIsArray = Exemplar.IsValid() && Exemplar->TryGetArray(Elements) && Elements != nullptr;
			TestTrue(TEXT("is a one-element array"), bIsArray && Elements->Num() == 1);
			if (!Elements || Elements->Num() != 1)
			{
				return;
			}
			const TSharedPtr<FJsonObject>* Element = nullptr;
			TestTrue(TEXT("element is a placeholder"), (*Elements)[0]->TryGetObject(Element) &&
				(*Element)->GetStringField(TEXT("refPath")) == TEXT("<class path of ToolsetInstancedTestObject subclass, or existing sub-object path>"));
		});

		It(TEXT("fills an optional reference with the placeholder of its value property"), [this]()
		{
			// The built-in converter does not look through an option, so the option has to be unwrapped before asking it.
			FProperty* Property = FindFProperty<FProperty>(UToolsetInstancedOwnerTestObject::StaticClass(), TEXT("OptionalInstancedObject"));
			TestNotNull(TEXT("found OptionalInstancedObject"), Property);
			const TSharedPtr<FJsonValue> Exemplar = BuildExemplarJson(Property);
			const TSharedPtr<FJsonObject>* Object = nullptr;
			TestTrue(TEXT("is a placeholder"), Exemplar.IsValid() && Exemplar->TryGetObject(Object) &&
				(*Object)->GetStringField(TEXT("refPath")) == TEXT("<class path of ToolsetInstancedTestObject subclass, or existing sub-object path>"));
		});

		It(TEXT("shows the placeholder inside a struct that holds a reference"), [this]()
		{
			const TSharedPtr<FJsonValue> Exemplar = BuildStructExemplarJson(FToolsetInstancedHolderTestStruct::StaticStruct());
			const TSharedPtr<FJsonObject>* Object = nullptr;
			const TSharedPtr<FJsonObject>* Reference = nullptr;
			TestTrue(TEXT("instancedObject is a placeholder"),
				Exemplar.IsValid() && Exemplar->TryGetObject(Object) && (*Object)->TryGetObjectField(TEXT("instancedObject"), Reference) &&
				(*Reference)->GetStringField(TEXT("refPath")) == TEXT("<class path of ToolsetInstancedTestObject subclass, or existing sub-object path>"));
		});

		It(TEXT("words the placeholder by reference kind: existing object, or subclass"), [this]()
		{
			// One struct holding every reference kind the built-in converter handles. A soft class path's schema does not
			// name the base class, so it falls back to Object.
			const TSharedPtr<FJsonValue> Exemplar = BuildStructExemplarJson(FReferenceConverterTest::StaticStruct());
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!TestTrue(TEXT("is object"), Exemplar.IsValid() && Exemplar->TryGetObject(Object)) || !Object)
			{
				return;
			}
			const TPair<const TCHAR*, const TCHAR*> Expected[] = {
				{ TEXT("testObject"), TEXT("<object path of existing ReferenceConverterTestObject>") },
				{ TEXT("testObjectSoft"), TEXT("<object path of existing ReferenceConverterTestObject>") },
				{ TEXT("testObjectWeak"), TEXT("<object path of existing ReferenceConverterTestObject>") },
				{ TEXT("testObjectPath"), TEXT("<object path of existing Object>") },
				{ TEXT("testClass"), TEXT("<class path of ReferenceConverterTestObject subclass>") },
				{ TEXT("testClassPath"), TEXT("<class path of Object subclass>") },
			};
			for (const TPair<const TCHAR*, const TCHAR*>& Pair : Expected)
			{
				const TSharedPtr<FJsonObject>* Reference = nullptr;
				const FString Placeholder = (*Object)->TryGetObjectField(Pair.Key, Reference) ? (*Reference)->GetStringField(TEXT("refPath")) : FString();
				TestEqual(Pair.Key, Placeholder, Pair.Value);
			}
		});
	});

	Describe(TEXT("DescribeUnmatchedKeysOnStruct"), [this]()
	{
		It(TEXT("names a single key with the singular noun"), [this]()
		{
			const FString Line = DescribeUnmatchedKeysOnStruct(FToolsetLibraryInnerStruct::StaticStruct(), {TEXT("nope")});
			TestTrue(TEXT("singular, quoted, named struct"),
				Line.StartsWith(TEXT("no such field on ToolsetLibraryInnerStruct: 'nope'")));
		});

		It(TEXT("names several keys with the plural noun, quoted and comma separated"), [this]()
		{
			const FString Line = DescribeUnmatchedKeysOnStruct(
				FToolsetLibraryInnerStruct::StaticStruct(), {TEXT("one"), TEXT("two")});
			TestTrue(TEXT("plural, in the order given"),
				Line.StartsWith(TEXT("no such fields on ToolsetLibraryInnerStruct: 'one', 'two'")));
		});

		It(TEXT("appends an example naming the fields the struct does accept"), [this]()
		{
			// The example stands in for a separate list of valid fields, so it has to name a real one.
			const FString Line = DescribeUnmatchedKeysOnStruct(FToolsetLibraryInnerStruct::StaticStruct(), {TEXT("nope")});
			TestTrue(TEXT("example present"), Line.Contains(TEXT(". Example: ")));
			TestTrue(TEXT("example names a real field"), Line.Contains(TEXT("innerItems")));
		});

		It(TEXT("names a class but offers no example, since only a script struct has one"), [this]()
		{
			// The example comes from a UScriptStruct; a UStruct that is not one still has a name worth printing.
			const FString Line = DescribeUnmatchedKeysOnStruct(UToolsetJsonTestObject::StaticClass(), {TEXT("nope")});
			TestEqual(TEXT("line"), Line, TEXT("no such field on ToolsetJsonTestObject: 'nope'"));
		});

		It(TEXT("keeps the diagnostic on one line"), [this]()
		{
			// The example is embedded in the sentence, so a pretty-printing writer would silently
			// break the line in two and spoil every log that greps for it.
			const FString Line = DescribeUnmatchedKeysOnStruct(FToolsetLibraryInnerStruct::StaticStruct(), {TEXT("nope")});
			TestFalse(TEXT("no newline"), Line.Contains(TEXT("\n")));
		});
	});

	Describe(TEXT("CheckCanSetProperty"), [this]()
	{
		It(TEXT("allows an ungated property"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			FProperty* Prop = FindFProperty<FProperty>(Obj->GetClass(), TEXT("AlwaysEditable"));
			TestFalse(TEXT("permitted"), CheckCanSetProperty(Obj, Prop).HasError());
		});

		It(TEXT("rejects via CanEditChange with a reason"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			FProperty* Prop = FindFProperty<FProperty>(Obj->GetClass(), TEXT("GatedByCanEditChange"));
			const TValueOrError<void, FString> Check = CheckCanSetProperty(Obj, Prop);
			TestTrue(TEXT("denied"), Check.HasError());
			TestTrue(TEXT("CanEditChange reason"), Check.HasError() && Check.GetError().Contains(TEXT("CanEditChange")));
		});

		It(TEXT("rejects a bool EditCondition that is false"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			FProperty* Prop = FindFProperty<FProperty>(Obj->GetClass(), TEXT("GatedByBool"));
			const TValueOrError<void, FString> Check = CheckCanSetProperty(Obj, Prop);
			TestTrue(TEXT("denied"), Check.HasError());
			TestTrue(TEXT("EditCondition reason"), Check.HasError() && Check.GetError().Contains(TEXT("EditCondition")));
		});

		It(TEXT("allows a bool EditCondition that is true"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = true;
			FProperty* Prop = FindFProperty<FProperty>(Obj->GetClass(), TEXT("GatedByBool"));
			TestFalse(TEXT("permitted"), CheckCanSetProperty(Obj, Prop).HasError());
		});

		It(TEXT("rejects an enum EditCondition that is false and allows when true"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			FProperty* Prop = FindFProperty<FProperty>(Obj->GetClass(), TEXT("GatedByEnum"));
			Obj->Mode = EToolsetEditCondMode::Off;
			TestTrue(TEXT("denied when Off"), CheckCanSetProperty(Obj, Prop).HasError());
			Obj->Mode = EToolsetEditCondMode::On;
			TestFalse(TEXT("permitted when On"), CheckCanSetProperty(Obj, Prop).HasError());
		});

		It(TEXT("reports a read-only property"), [this]()
		{
			UToolsetJsonTestObject* Obj = NewObject<UToolsetJsonTestObject>();
			FProperty* Prop = FindFProperty<FProperty>(Obj->GetClass(), TEXT("ReadOnlyProperty"));
			const TValueOrError<void, FString> Check = CheckCanSetProperty(Obj, Prop);
			TestTrue(TEXT("denied"), Check.HasError());
			TestTrue(TEXT("read-only reason"), Check.HasError() && Check.GetError().Contains(TEXT("read-only")));
		});

		It(TEXT("reports an access-protected property"), [this]()
		{
			UToolsetJsonTestObject* Obj = NewObject<UToolsetJsonTestObject>();
			FProperty* Prop = FindFProperty<FProperty>(Obj->GetClass(), TEXT("HiddenProperty"));
			const TValueOrError<void, FString> Check = CheckCanSetProperty(Obj, Prop);
			TestTrue(TEXT("denied"), Check.HasError());
			TestTrue(TEXT("access-protected reason"), Check.HasError() && Check.GetError().Contains(TEXT("Blueprint or editor access")));
		});

		It(TEXT("reports a template-only property edited on a template (CDO)"), [this]()
		{
			// EditInstanceOnly -> CPF_DisableEditOnTemplate; the CDO is a template, so it is rejected.
			UToolsetJsonTestObject* Cdo = GetMutableDefault<UToolsetJsonTestObject>();
			FProperty* Prop = FindFProperty<FProperty>(Cdo->GetClass(), TEXT("InstanceOnlyProperty"));
			const TValueOrError<void, FString> Check = CheckCanSetProperty(Cdo, Prop);
			TestTrue(TEXT("denied"), Check.HasError());
			TestTrue(TEXT("templates reason"), Check.HasError() && Check.GetError().Contains(TEXT("templates")));
		});

		It(TEXT("reports a defaults-only property edited on an instance"), [this]()
		{
			// EditDefaultsOnly -> CPF_DisableEditOnInstance; a spawned instance is not a template.
			UToolsetJsonTestObject* Obj = NewObject<UToolsetJsonTestObject>();
			FProperty* Prop = FindFProperty<FProperty>(Obj->GetClass(), TEXT("DefaultsOnlyProperty"));
			const TValueOrError<void, FString> Check = CheckCanSetProperty(Obj, Prop);
			TestTrue(TEXT("denied"), Check.HasError());
			TestTrue(TEXT("instances reason"), Check.HasError() && Check.GetError().Contains(TEXT("instances")));
		});

#if WITH_EDITOR
		It(TEXT("denies a property filtered out by the property editor permission list"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			FProperty* Prop = FindFProperty<FProperty>(Obj->GetClass(), TEXT("AlwaysEditable"));

			// Restore the process-global permission list on every exit path, and save the enable predicate
			// rather than a bool - SetEnabled(bool) replaces the predicate with a constant, so a bool
			// round-trip would silently drop a dynamic one.
			FPropertyEditorPermissionList& List = FPropertyEditorPermissionList::Get();
			const FDelegateEnablePathFilter SavedEnable = List.DelegateEnablePathFilter();
			const FName TestOwner = TEXT("ToolsetErrorReportingTest");
			ON_SCOPE_EXIT
			{
				List.UnregisterOwner(TestOwner);
				List.SetEnabled(SavedEnable, false);
				List.ClearCache();
			};
			List.AddToAllowList(Obj->GetClass(), FName(TEXT("__NoSuchProperty__")), TestOwner);
			List.SetEnabled(true, false);
			List.ClearCache();

			const TValueOrError<void, FString> Check = CheckCanSetProperty(Obj, Prop);
			TestTrue(TEXT("denied"), Check.HasError());
			TestTrue(TEXT("permission-list reason"),
				Check.HasError() && Check.GetError().Contains(TEXT("allow-list")));
		});
#endif
	});
}

#endif
