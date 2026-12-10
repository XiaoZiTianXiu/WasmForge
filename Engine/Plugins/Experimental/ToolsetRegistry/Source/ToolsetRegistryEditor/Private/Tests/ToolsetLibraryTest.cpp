// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetRegistry/AssetRegistryModule.h"
#include "CoreMinimal.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "Editor/EditorEngine.h"
#include "Editor/TransBuffer.h"
#include "EditorAssetLibrary.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "IAssetTools.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "PropertyPermissionList.h"
#include "Settings/ContentBrowserSettings.h"

#include "Animation/AnimNode_Root.h"
#include "Components/ChildActorComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/DataAsset.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Runtime/CoreUObject/Internal/UObject/UObjectArchetypeHelper.h"
#include "StructUtils/UserDefinedStruct.h"
#include "Tests/EnumConverterTest.h"
#include "Tests/FunctionLibraryToolsetTest.h"
#include "Tests/InterfaceToolsetTest.h"
#include "Tests/ToolsetJsonTest.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "ToolsetRegistry/ToolsetJsonConverter.h"
#include "ToolsetRegistry/ToolsetLibrary.h"
#include "ToolsetRegistry/ToolsetLibraryImpl.h"
#include "ToolsetRegistry/ToolsetPropertyListing.h"
#include "ToolsetRegistry/ToolsetPropertyPath.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "ToolsetRegistry/ToolsetRegistrySettings.h"
#include "ToolsetRegistry/ToolsetRegistrySubsystem.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/OverridableManager.h"
#include "UObject/OverrideEventHelper.h"
#include "UObject/Package.h"
#include "UObject/PropertyVisitor.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"
#include "VerseVM/VVMVerseStruct.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// Supplies a real UClass the destroyed-object tests can mark garbage; a native one cannot be, because
	// MarkAsGarbage asserts the object is not rooted. The name must be unique per call: a fixed one trips
	// CreateBlueprint's collision check on a second spec run in the same editor, since the Blueprint it
	// creates is RF_Standalone and the editor never collects those.
	UBlueprint* CreateTransientTestBlueprint(const TCHAR* NamePrefix)
	{
		const FName UniqueName =
			MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), NamePrefix);
		return FKismetEditorUtilities::CreateBlueprint(
			UObject::StaticClass(), GetTransientPackage(), UniqueName, BPTYPE_Normal);
	}

	// Names the keys through which a schema node describes fields, so a pruned node can be checked
	// for having none rather than for lacking each one by name. A node cut off at the depth limit
	// keeps its identity - type, title, description - and must carry neither of these: one still
	// listing names it no longer describes reads to a caller as "these exist, supply them".
	FString FindFieldBearingKeys(const TSharedPtr<FJsonObject>& Node)
	{
		if (!Node.IsValid())
		{
			return TEXT("(invalid node)");
		}
		TArray<FString> Found;
		for (const TCHAR* Key : { TEXT("properties"), TEXT("required") })
		{
			if (Node->HasField(Key))
			{
				Found.Add(Key);
			}
		}
		return FString::Join(Found, TEXT(", "));
	}

	// Imports the JSON object Json into Out as a tool parameter of type T is imported.
	template <typename T>
	bool ImportAsParameter(const FString& Json, T& Out)
	{
		const TSharedPtr<FJsonObject> JsonObject = UE::ToolsetRegistry::Internal::JsonStringToJsonObject(Json);
		if (!JsonObject.IsValid())
		{
			return false;
		}
		const TUniquePtr<FStructProperty> Property = MakeUnique<FStructProperty>(FFieldVariant(), NAME_None);
		Property->Struct = TBaseStructure<T>::Get();
		Property->SetElementSize(sizeof(T));
		return UE::ToolsetRegistry::Internal::ToolsetJson::JsonDataToProperty(
			MakeShared<FJsonValueObject>(JsonObject), Property.Get(), &Out);
	}

	bool HasElementContaining(const TArray<FString>& Listing, const TCHAR* Fragment)
	{
		return Listing.ContainsByPredicate([Fragment](const FString& Element)
		{
			return Element.Contains(Fragment);
		});
	}

	// Walks the owner chain of every property it is offered, as a converter outside this plugin may.
	// GetOwnerClass casts the owner with a check, so a property without an owner takes the editor down.
	// It converts nothing itself.
	class FOwnerWalkingConverter : public UE::ToolsetRegistry::FToolsetJsonConverter
	{
	public:
		int32 NumOffered = 0;

		virtual FString GetName() const override { return TEXT("OwnerWalkingConverter"); }

		virtual bool CanConvertProperty(TNotNull<const FProperty*> Property) override
		{
			++NumOffered;
			Property->GetOwnerClass();
			return false;
		}

		virtual TSharedPtr<FJsonObject> PropertyToJsonSchema(TNotNull<const FProperty*>) override { return nullptr; }
		virtual TSharedPtr<FJsonValue> PropertyToDefault(TNotNull<const FProperty*>, const FString&) override { return nullptr; }
		virtual TSharedPtr<FJsonValue> PropertyToJsonData(TNotNull<FProperty*>, const void*) override { return nullptr; }

		virtual UE::ToolsetRegistry::FToolsetJsonImportResult JsonDataToProperty(
			const TSharedPtr<FJsonValue>&, TNotNull<FProperty*>, void*,
			const UE::ToolsetRegistry::FToolsetJsonImportContext&) override
		{
			return UE::ToolsetRegistry::FToolsetJsonImportResult::Unhandled();
		}
	};

	// The visitor path FOverridableManager records an override under, walking MemberNames down from Struct through struct members.
	FPropertyVisitorPath MakeOverridePath(const UStruct* Struct, std::initializer_list<const TCHAR*> MemberNames)
	{
		FPropertyVisitorPath Path;
		for (const TCHAR* MemberName : MemberNames)
		{
			const FProperty* Property = FindFieldChecked<FProperty>(Struct, FName(MemberName));
			Path.Push(FPropertyVisitorInfo(Property));
			if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
			{
				Struct = StructProperty->Struct;
			}
		}
		return Path;
	}

	EOverriddenPropertyOperation GetOverrideOperation(const UObject* Object, std::initializer_list<const TCHAR*> MemberNames)
	{
		return FOverridableManager::Get().GetOverriddenPropertyOperation(Object, MakeOverridePath(Object->GetClass(), MemberNames));
	}
}

BEGIN_DEFINE_SPEC(FToolsetLibrarySpec, "AIAssistant.ToolsetRegistry.ToolsetLibrarySpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FToolsetLibrarySpec)

void FToolsetLibrarySpec::Define()
{
	using namespace UE::ToolsetRegistry;
	using namespace UE::ToolsetRegistry::Internal;

	Describe(TEXT("ListStructProperties"), [this]()
	{
		It(TEXT("generates schema from properties."), [this]()
		{
			FString PropertiesJson = UToolsetLibrary::ListStructProperties(
				UToolsetJsonTestObject::StaticClass());
			TSharedPtr<FJsonObject> JsonObject = JsonStringToJsonObject(PropertiesJson);
			TestTrue("Schema", JsonObject.IsValid());
			if (!JsonObject.IsValid())
			{
				return;
			}
			TestTrue("Schema", JsonObject->HasField(TEXT("visibleProperty")));
			TestFalse("Schema", JsonObject->HasField(TEXT("hiddenProperty")));
		});

		It(TEXT("omits properties filtered by the property editor permission list"), [this]()
		{
			UClass* Class = UToolsetJsonTestObject::StaticClass();

			// This test mutates the process-global permission list; restore it no matter how the test
			// exits so a leaked enabled+near-empty allow-list can't cascade into every later spec. The
			// enable state is saved as the predicate, not a bool: SetEnabled(bool) replaces the predicate
			// with a constant, so a bool round-trip would silently drop a dynamic one.
			FPropertyEditorPermissionList& List = FPropertyEditorPermissionList::Get();
			const FDelegateEnablePathFilter SavedEnable = List.DelegateEnablePathFilter();
			const FName TestOwner = TEXT("ToolsetLibraryListTest");
			ON_SCOPE_EXIT
			{
				List.UnregisterOwner(TestOwner);
				List.SetEnabled(SavedEnable, false);
				List.ClearCache();
			};

			// Baseline with the list explicitly disabled (don't rely on ambient state): visibleProperty listed.
			List.SetEnabled(false, false);
			List.ClearCache();
			const FString Baseline = UToolsetLibrary::ListStructProperties(Class);
			TestTrue(TEXT("baseline lists visibleProperty"), Baseline.Contains(TEXT("visibleProperty")));

			// Allow-list one real, readable property so the filtering is provably selective: asserting only
			// that visibleProperty vanished would also pass if the schema came back empty for another reason.
			List.AddToAllowList(Class, FName(TEXT("ReadOnlyProperty")), TestOwner);
			List.SetEnabled(true, false);
			List.ClearCache();

			const FString Filtered = UToolsetLibrary::ListStructProperties(Class);
			TestTrue(TEXT("allow-listed readOnlyProperty survives the permission list"),
				Filtered.Contains(TEXT("readOnlyProperty")));
			TestFalse(TEXT("visibleProperty omitted under permission list"),
				Filtered.Contains(TEXT("visibleProperty")));

			// A full-property request is not subject to the permission list.
			const FString FullView = UToolsetLibrary::ListStructProperties(Class, /*bUserVisiblePropertiesOnly=*/false);
			TestTrue(TEXT("visibleProperty present in full-property view despite permission list"),
				FullView.Contains(TEXT("visibleProperty")));
		});

		It(TEXT("raises error with destroyed struct."), [this]()
		{
			UUserDefinedStruct* Struct = NewObject<UUserDefinedStruct>(GetTransientPackage());
			const FString StructPath = Struct->GetPathName();
			Struct->MarkAsGarbage();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[this, Struct]()
				{
					TestTrue(TEXT("No properties"),
						UToolsetLibrary::ListStructProperties(Struct).IsEmpty());
				});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("Reports the struct as destroyed"), Exception.Contains(TEXT("has been destroyed")));
			TestTrue(TEXT("Names the struct"), Exception.Contains(StructPath));
		});
	});

	Describe(TEXT("ListStructProperties root and depth"), [this]()
	{
		It(TEXT("proves the default call is genuinely unbounded, not just different from a bounded one"), [this]()
		{
			// Comparing the defaults against themselves spelled out would be tautological, so this
			// proves the short-circuit gates something instead: the unbounded output must disagree
			// with a bounded call, and must still carry a key two levels down that MaxDepth=1 prunes.
			UClass* Class = UToolsetContainerTestObject::StaticClass();
			const FString Default = UToolsetLibrary::ListStructProperties(Class);
			const FString Depth1 = UToolsetLibrary::ListStructProperties(Class, true, TEXT(""), 1);
			TestNotEqual(TEXT("default output differs from a bounded call"), Default, Depth1);

			// Navigate to "properties"."innerItems" structurally rather than doing a raw substring
			// search on the whole JSON string: the schema generator writes each struct node's field
			// names in several places (its own "required" array, and "properties" at every other
			// depth), so a substring search can find the name somewhere unrelated and false-pass or
			// false-fail regardless of what pruning did at this node.
			auto HasInnerItemsUnderOuterArrayElement = [](const FString& Json) -> bool
			{
				TSharedPtr<FJsonObject> Root = JsonStringToJsonObject(Json);
				const TSharedPtr<FJsonObject>* OuterArray = nullptr;
				const TSharedPtr<FJsonObject>* Items = nullptr;
				const TSharedPtr<FJsonObject>* Properties = nullptr;
				return Root.IsValid()
					&& Root->TryGetObjectField(TEXT("outerArray"), OuterArray)
					&& (*OuterArray)->TryGetObjectField(TEXT("items"), Items)
					&& (*Items)->TryGetObjectField(TEXT("properties"), Properties)
					&& (*Properties)->HasField(TEXT("innerItems"));
			};
			TestTrue(TEXT("default output reaches two levels down"),
				HasInnerItemsUnderOuterArrayElement(Default));
			TestFalse(TEXT("depth-1 output does not"),
				HasInnerItemsUnderOuterArrayElement(Depth1));
		});

		It(TEXT("extracts a subtree at the root"), [this]()
		{
			UClass* Class = UToolsetContainerTestObject::StaticClass();
			const FString Subtree = UToolsetLibrary::ListStructProperties(Class, true, TEXT("StructProp"), 0);
			TSharedPtr<FJsonObject> Json = JsonStringToJsonObject(Subtree);
			if (TestTrue(TEXT("parsed"), Json.IsValid()))
			{
				TestTrue(TEXT("root's own fields"), Json->HasField(TEXT("name")));
				TestFalse(TEXT("no siblings of the root"), Json->HasField(TEXT("intArray")));
			}
		});

		It(TEXT("refuses every subscripted root, because a schema has no element to address"), [this]()
		{
			// A subscript selects one element, which needs an instance to select it in, and this walk
			// never has one. Disregarding it returned the same answer as omitting it, so a caller who
			// narrowed a bracket got no signal that the narrowing did nothing.
			//
			// Each handler is scoped and read out before the next exists: one records every script
			// error raised during its lifetime, so two alive together would let an assertion pass on
			// a different call's error.
			auto SchemaRoot = [](const TCHAR* Root)
			{
				FToolCallExceptionHandler Handler;
				Handler.CaptureErrorsIn([Root]()
				{
					UToolsetLibrary::ListStructProperties(
						UToolsetContainerTestObject::StaticClass(), true, Root, 0);
				});
				return Handler.GetException();
			};

			// Every container kind, plus a non-container and a mismatched subscript: one rule now
			// covers what used to be four separate outcomes.
			for (const TCHAR* Root : { TEXT("StructProp[5]"), TEXT("OuterArray[0]"),
				TEXT("OuterArray[\"a\"]"), TEXT("IntMap[\"Alpha\"]"), TEXT("StructSet[0]") })
			{
				TestTrue(FString::Printf(TEXT("refused: %s"), Root),
					SchemaRoot(Root).Contains(TEXT("omit the subscript")));
			}

			// Omitting it is the recovery the message names, so it has to work.
			TestTrue(TEXT("the same root without a subscript resolves"),
				SchemaRoot(TEXT("OuterArray")).IsEmpty());
		});

		It(TEXT("names both recoveries when a class is listed with a subscripted root"), [this]()
		{
			// A class carries no memory, so the instance walk cannot apply the subscript either - but
			// unlike a schema this caller can supply an object, so both escapes are named. An error
			// offering only the one the caller cannot take is what sends an agent round a loop.
			FToolCallExceptionHandler Handler;
			Handler.CaptureErrorsIn([]()
			{
				UToolsetLibrary::ListObjectPropertyNames(
					UToolsetContainerTestObject::StaticClass(), true, TEXT("OuterArray[0]"), TEXT(""), 1);
			});
			const FString Error = Handler.GetException();
			TestTrue(TEXT("says no instance was listed"), Error.Contains(TEXT("no instance was listed")));
			TestTrue(TEXT("offers supplying an object"), Error.Contains(TEXT("list an object")));
			TestTrue(TEXT("offers omitting the subscript"), Error.Contains(TEXT("omit the subscript")));
		});

		It(TEXT("refuses a bare set root in both listings, with the same reason"), [this]()
		{
			// Unlike an array, a set has no addressable element even given an instance, so neither
			// listing has anything to describe under one. The whole sentence is compared, not a
			// fragment, but only the reason: each entry point prefixes its own call context.
			auto ErrorFrom = [](TFunction<void()> Call)
			{
				FToolCallExceptionHandler Handler;
				Handler.CaptureErrorsIn(MoveTemp(Call));
				return Handler.GetException();
			};
			const FString SchemaError = ErrorFrom([]()
			{
				UToolsetLibrary::ListStructProperties(
					UToolsetContainerTestObject::StaticClass(), true, TEXT("StructSet"), 0);
			});
			const FString InstanceError = ErrorFrom([]()
			{
				UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
				UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT("StructSet"), TEXT(""), 1);
			});

			const FString SetReason = TEXT("'StructSet' is a set: its elements cannot be addressed "
				"individually, so there is nothing to list under it");
			TestTrue(TEXT("schema listing refuses it"), SchemaError.Contains(SetReason));
			TestTrue(TEXT("instance listing gives that same reason"), InstanceError.Contains(SetReason));
		});

		It(TEXT("bounds depth from the root"), [this]()
		{
			UClass* Class = UToolsetContainerTestObject::StaticClass();
			const FString Depth1 = UToolsetLibrary::ListStructProperties(Class, true, TEXT(""), 1);
			TSharedPtr<FJsonObject> Json = JsonStringToJsonObject(Depth1);
			if (TestTrue(TEXT("parsed"), Json.IsValid()))
			{
				const TSharedPtr<FJsonObject>* StructProp = nullptr;
				if (TestTrue(TEXT("top level present"), Json->TryGetObjectField(TEXT("structProp"), StructProp)))
				{
					TestEqual(TEXT("describes no fields at depth 1"),
						FindFieldBearingKeys(*StructProp), FString());
				}
			}
		});

		It(TEXT("resolves a container root through to its element type"), [this]()
		{
			// Rooted at NestedStructArray rather than OuterArray: its element has a nested struct of
			// its own, so eliding the container hop and charging it against MaxDepth produce visibly
			// different output. OuterArray's scalar-array element looks the same either way.
			UClass* Class = UToolsetContainerTestObject::StaticClass();
			const FString Depth1 = UToolsetLibrary::ListStructProperties(Class, true, TEXT("NestedStructArray"), 1);
			TSharedPtr<FJsonObject> Json = JsonStringToJsonObject(Depth1);
			if (TestTrue(TEXT("parsed"), Json.IsValid()))
			{
				TestTrue(TEXT("element's own scalar field present"), Json->HasField(TEXT("name")));
				const TSharedPtr<FJsonObject>* Inner = nullptr;
				if (TestTrue(TEXT("element's own struct field present"), Json->TryGetObjectField(TEXT("inner"), Inner)))
				{
					TestEqual(TEXT("inner present but describes no fields"),
						FindFieldBearingKeys(*Inner), FString());
				}
			}
		});

		It(TEXT("resolves a root crossing two containers down to a leaf, walking both elisions"), [this]()
		{
			// OuterArray (array, elided) -> InnerItems (array of int, elided again) lands on a scalar,
			// which has no properties to list. The point is that the second segment gets the same
			// container elision as the first: a bug that only special-cased the outermost segment
			// would instead fail to find "InnerItems" as a key at all, or fail differently.
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this]()
			{
				UToolsetLibrary::ListStructProperties(
					UToolsetContainerTestObject::StaticClass(), true, TEXT("OuterArray.InnerItems"), 0);
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("names the leaf segment"), Exception.Contains(TEXT("InnerItems")));
			TestTrue(TEXT("reports it as not listable"), Exception.Contains(TEXT("does not contain properties")));
		});

		It(TEXT("reports rooting at a leaf scalar rather than returning an empty or malformed schema"), [this]()
		{
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this]()
			{
				UToolsetLibrary::ListStructProperties(
					UToolsetContainerTestObject::StaticClass(), true, TEXT("BoolFlag"), 0);
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("names the leaf"), Exception.Contains(TEXT("BoolFlag")));
			TestTrue(TEXT("reports it as not listable"), Exception.Contains(TEXT("does not contain properties")));
		});

		It(TEXT("counts an elided container hop as a level during ordinary traversal"), [this]()
		{
			// OuterArray -> element -> InnerItems is two levels from the class root, not one: the
			// container hop itself counts as a level even though root resolution (above) elides it.
			UClass* Class = UToolsetContainerTestObject::StaticClass();
			const FString Depth1 = UToolsetLibrary::ListStructProperties(Class, true, TEXT(""), 1);
			TSharedPtr<FJsonObject> Json = JsonStringToJsonObject(Depth1);
			if (TestTrue(TEXT("parsed"), Json.IsValid()))
			{
				const TSharedPtr<FJsonObject>* OuterArray = nullptr;
				if (TestTrue(TEXT("top level present"), Json->TryGetObjectField(TEXT("outerArray"), OuterArray)))
				{
					const TSharedPtr<FJsonObject>* Items = nullptr;
					if (TestTrue(TEXT("element type present"), (*OuterArray)->TryGetObjectField(TEXT("items"), Items)))
					{
						TestEqual(TEXT("innerItems does not surface a level too shallow"),
							FindFieldBearingKeys(*Items), FString());
					}
				}
			}
		});

		It(TEXT("reports an unknown root segment with suggestions"), [this]()
		{
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this]()
			{
				UToolsetLibrary::ListStructProperties(
					UToolsetContainerTestObject::StaticClass(), true, TEXT("StructPrp"), 0);
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("names the bad segment"), Exception.Contains(TEXT("StructPrp")));
			TestTrue(TEXT("suggests the real one"), Exception.Contains(TEXT("structProp")));
		});
	});

	Describe(TEXT("PropertyPath::Parse"), [this]()
	{
		using namespace UE::ToolsetRegistry::Internal::PropertyPath;

		It(TEXT("parses a dotted path with no subscripts"), [this]()
		{
			TValueOrError<TArray<FSegment>, FString> Result = Parse(TEXT("BodyInstance.DOFConstraint"));
			if (!TestTrue(TEXT("parsed"), Result.HasValue()))
			{
				return;
			}
			const TArray<FSegment>& Segments = Result.GetValue();
			TestEqual(TEXT("segment count"), Segments.Num(), 2);
			TestEqual(TEXT("first name"), Segments[0].Name, FString(TEXT("BodyInstance")));
			TestTrue(TEXT("first has no subscript"), Segments[0].Subscript == ESubscriptKind::None);
			TestEqual(TEXT("second name"), Segments[1].Name, FString(TEXT("DOFConstraint")));
		});

		It(TEXT("parses an index subscript"), [this]()
		{
			TValueOrError<TArray<FSegment>, FString> Result = Parse(TEXT("OuterArray[3].InnerItems"));
			if (!TestTrue(TEXT("parsed"), Result.HasValue()))
			{
				return;
			}
			TestTrue(TEXT("index kind"), Result.GetValue()[0].Subscript == ESubscriptKind::Index);
			TestEqual(TEXT("index value"), Result.GetValue()[0].Index, 3);
		});

		It(TEXT("parses quoted and bare map keys identically"), [this]()
		{
			TValueOrError<TArray<FSegment>, FString> Quoted = Parse(TEXT("IntMap[\"Alpha\"]"));
			TValueOrError<TArray<FSegment>, FString> Bare = Parse(TEXT("IntMap[Alpha]"));
			const bool bQuotedOk = TestTrue(TEXT("quoted parsed"), Quoted.HasValue());
			const bool bBareOk = TestTrue(TEXT("bare parsed"), Bare.HasValue());
			if (!bQuotedOk || !bBareOk)
			{
				return;
			}
			TestEqual(TEXT("quoted key"), Quoted.GetValue()[0].Key, FString(TEXT("Alpha")));
			TestEqual(TEXT("bare key"), Bare.GetValue()[0].Key, FString(TEXT("Alpha")));
		});

		It(TEXT("parses a key containing a dot only when quoted"), [this]()
		{
			TValueOrError<TArray<FSegment>, FString> Result = Parse(TEXT("IntMap[\"a.b\"].Weight"));
			if (!TestTrue(TEXT("parsed"), Result.HasValue()))
			{
				return;
			}
			TestEqual(TEXT("segment count"), Result.GetValue().Num(), 2);
			TestEqual(TEXT("key keeps its dot"), Result.GetValue()[0].Key, FString(TEXT("a.b")));
		});

		It(TEXT("round-trips through Render"), [this]()
		{
			const TArray<FString> Paths = {
				TEXT("Simple"),
				TEXT("A.B.C"),
				TEXT("OuterArray[3].InnerItems"),
				TEXT("IntMap[\"a.b\"].Weight"),
				TEXT("IntMap[Alpha]"),
				TEXT("A[\"A\\\"B\"]"), // key containing a literal quote
				TEXT("A[\"A\\\\B\"]"), // key containing a literal backslash
			};
			for (const FString& Path : Paths)
			{
				TValueOrError<TArray<FSegment>, FString> Result = Parse(Path);
				if (TestTrue(*FString::Printf(TEXT("parsed %s"), *Path), Result.HasValue()))
				{
					// A bare key renders quoted, so compare against the canonical form.
					const FString Expected = Path == TEXT("IntMap[Alpha]") ? TEXT("IntMap[\"Alpha\"]") : Path;
					TestEqual(*FString::Printf(TEXT("round-trip %s"), *Path),
						Render(Result.GetValue()), Expected);
				}
			}
		});

		It(TEXT("rejects each listing-only bracket form by name"), [this]()
		{
			// The listing is dense and its brackets are not all completable; each form gets its own
			// message because the recovery differs.
			TValueOrError<TArray<FSegment>, FString> Range = Parse(TEXT("OuterArray[0..2]"));
			TestTrue(TEXT("range rejected"), Range.HasError());
			TestTrue(TEXT("range names the range form"), Range.GetError().Contains(TEXT("0..2")));

			TValueOrError<TArray<FSegment>, FString> Keys = Parse(TEXT("IntMap[\"Alpha\", \"Beta\"]"));
			TestTrue(TEXT("key list rejected"), Keys.HasError());
			TestTrue(TEXT("key list says supply one key"), Keys.GetError().Contains(TEXT("one key")));

			TValueOrError<TArray<FSegment>, FString> Empty = Parse(TEXT("OuterArray[]"));
			TestTrue(TEXT("empty rejected"), Empty.HasError());
			TestTrue(TEXT("empty says the container is empty"), Empty.GetError().Contains(TEXT("empty")));

			TValueOrError<TArray<FSegment>, FString> Unknown = Parse(TEXT("OuterArray[?]"));
			TestTrue(TEXT("unknown rejected"), Unknown.HasError());
			TestTrue(TEXT("unknown mentions no instance"), Unknown.GetError().Contains(TEXT("no instance")));
		});

		It(TEXT("distinguishes a quoted key carrying ',' or '..' from the listing forms they resemble"), [this]()
		{
			// A single quoted key legally contains "," or "..", e.g. a TMap<FString, ...> key "a,b";
			// only an un-quoted or multi-token bracket body is a listing paste.
			TValueOrError<TArray<FSegment>, FString> CommaKey = Parse(TEXT("IntMap[\"a,b\"]"));
			if (TestTrue(TEXT("comma key parsed"), CommaKey.HasValue()))
			{
				TestEqual(TEXT("comma key value"), CommaKey.GetValue()[0].Key, FString(TEXT("a,b")));
			}

			TValueOrError<TArray<FSegment>, FString> DotDotKey = Parse(TEXT("IntMap[\"a..b\"]"));
			if (TestTrue(TEXT("dotdot key parsed"), DotDotKey.HasValue()))
			{
				TestEqual(TEXT("dotdot key value"), DotDotKey.GetValue()[0].Key, FString(TEXT("a..b")));
			}

			// The multi-key listing form also starts and ends with '"', so it must still be rejected.
			TValueOrError<TArray<FSegment>, FString> Keys = Parse(TEXT("IntMap[\"A\", \"B\"]"));
			TestTrue(TEXT("key list still rejected"), Keys.HasError());
			TestTrue(TEXT("key list still says supply one key"), Keys.GetError().Contains(TEXT("one key")));
		});

		It(TEXT("rejects malformed brackets"), [this]()
		{
			TestTrue(TEXT("unclosed"), Parse(TEXT("A[3")).HasError());
			TestTrue(TEXT("negative index"), Parse(TEXT("A[-1]")).HasError());
			TestTrue(TEXT("empty segment"), Parse(TEXT("A..B")).HasError());
			TestTrue(TEXT("trailing dot"), Parse(TEXT("A.")).HasError());
			TestTrue(TEXT("leading dot"), Parse(TEXT(".A")).HasError());
			TestTrue(TEXT("unterminated quote"), Parse(TEXT("A[\"x]")).HasError());
			TestTrue(TEXT("fractional index"), Parse(TEXT("A[1.5]")).HasError());
		});

		It(TEXT("detects subscripts without a full parse"), [this]()
		{
			TestTrue(TEXT("index"), HasSubscript(TEXT("A[0].B")));
			TestTrue(TEXT("key"), HasSubscript(TEXT("A[\"k\"]")));
			TestFalse(TEXT("plain"), HasSubscript(TEXT("A.B.C")));
		});
	});

	Describe(TEXT("PropertyListing::IsPropertyListable"), [this]()
	{
		using namespace UE::ToolsetRegistry::Internal::PropertyListing;

		It(TEXT("agrees with the schema listing about which properties exist"), [this]()
		{
			// Drift between the predicate and ListStructProperties is the failure this exists to
			// prevent: a name the agent reads from one tool that the other denies exists.
			UClass* Class = UToolsetJsonTestObject::StaticClass();
			const FString Schema = UToolsetLibrary::ListStructProperties(Class);
			TSharedPtr<FJsonObject> SchemaObject = JsonStringToJsonObject(Schema);
			if (!TestTrue(TEXT("schema parses"), SchemaObject.IsValid()))
			{
				return;
			}

			for (TFieldIterator<FProperty> It(Class); It; ++It)
			{
				const bool bListable = IsPropertyListable(Class, *It, /*bUserVisiblePropertiesOnly=*/true);
				const bool bInSchema = SchemaObject->HasField(ToWireKey(*It));
				TestEqual(*FString::Printf(TEXT("%s agreement"), *It->GetName()), bListable, bInSchema);
			}
		});

		It(TEXT("excludes a property the read gate refuses"), [this]()
		{
			UClass* Class = UToolsetJsonTestObject::StaticClass();
			FProperty* Hidden = Class->FindPropertyByName(TEXT("HiddenProperty"));
			if (TestNotNull(TEXT("fixture has HiddenProperty"), Hidden))
			{
				TestFalse(TEXT("hidden excluded"),
					IsPropertyListable(Class, Hidden, /*bUserVisiblePropertiesOnly=*/true));
				TestTrue(TEXT("hidden included in the full view"),
					IsPropertyListable(Class, Hidden, /*bUserVisiblePropertiesOnly=*/false));
			}
		});
	});

	Describe(TEXT("PropertyListing::FindPropertyByName"), [this]()
	{
		using namespace UE::ToolsetRegistry::Internal::PropertyListing;

		It(TEXT("resolves every wire key back to its own property"), [this]()
		{
			UClass* Class = UToolsetJsonTestObject::StaticClass();
			for (TFieldIterator<FProperty> It(Class); It; ++It)
			{
				TestTrue(*FString::Printf(TEXT("%s round trip"), *It->GetName()), FindPropertyByName(Class, ToWireKey(*It)) == *It);
			}
		});

		It(TEXT("matches regardless of case and misses an unknown one"), [this]()
		{
			UClass* Class = UToolsetJsonTestObject::StaticClass();
			FProperty* Hidden = Class->FindPropertyByName(TEXT("HiddenProperty"));
			if (TestNotNull(TEXT("fixture has HiddenProperty"), Hidden))
			{
				TestTrue(TEXT("upper case"), FindPropertyByName(Class, TEXT("HIDDENPROPERTY")) == Hidden);
			}
			TestNull(TEXT("unknown"), FindPropertyByName(Class, TEXT("NoSuchProperty")));
		});

		It(TEXT("resolves a Verse field by its authored name in any case, and by its mangled FName"), [this]()
		{
			// UVerseStruct reports a field's DisplayName metadata as its authored name.
			UVerseStruct* Struct = NewObject<UVerseStruct>(GetTransientPackage(), NAME_None, RF_Transient);
			FIntProperty* Speed = new FIntProperty(Struct, FName("__verse_0x0000CAFE_speed"));
			Speed->SetMetaData(TEXT("DisplayName"), TEXT("speed"));
			Struct->AddCppProperty(Speed);
			Struct->Bind();
			Struct->StaticLink(/*bRelinkExistingProperties=*/true);

			TestEqual(TEXT("wire key is the authored name"), ToWireKey(Speed), FString(TEXT("speed")));
			TestTrue(TEXT("authored name"), FindPropertyByName(Struct, TEXT("speed")) == Speed);
			TestTrue(TEXT("authored name, other case"), FindPropertyByName(Struct, TEXT("SPEED")) == Speed);
			TestTrue(TEXT("mangled FName"), FindPropertyByName(Struct, TEXT("__verse_0x0000CAFE_speed")) == Speed);
		});
	});

	Describe(TEXT("ListObjectPropertyNames"), [this]()
	{
		It(TEXT("lists one element per property as a path relative to the root"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntArray = {10, 20, 30};
			const TArray<FString> Lines = UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT(""), TEXT(""), 2);
			TestTrue(TEXT("a leaf is one element"), Lines.Contains(TEXT("intArray[0..2]")));
			TestTrue(TEXT("an expanded struct is one element"), Lines.Contains(TEXT("structProp")));
			TestTrue(TEXT("its field is another, under its path"), Lines.Contains(TEXT("structProp.name")));
			TestTrue(TEXT("its container keeps its bracket"), Lines.Contains(TEXT("structProp.items[]")));
			TestTrue(TEXT("the parent precedes its fields"),
				Lines.IndexOfByKey(TEXT("structProp")) < Lines.IndexOfByKey(TEXT("structProp.name")));
			TestFalse(TEXT("nothing nests in braces"), HasElementContaining(Lines, TEXT("{ ")));
		});

		It(TEXT("reports the legal index range of a populated array"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntArray = {10, 20, 30};
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(Object);
			TestTrue(TEXT("range"), Listing.Contains(TEXT("intArray[0..2]")));
		});

		It(TEXT("reports a one-element array as a directly usable index"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntArray = {10};
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(Object);
			TestTrue(TEXT("single"), Listing.Contains(TEXT("intArray[0]")));
			TestFalse(TEXT("not a range"), HasElementContaining(Listing, TEXT("intArray[0..")));
		});

		It(TEXT("reports an empty container with no legal subscript"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntArray.Reset();
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(Object);
			TestTrue(TEXT("empty"), Listing.Contains(TEXT("intArray[]")));
		});

		It(TEXT("reports map keys rather than a count"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntMap.Add(TEXT("Alpha"), 1);
			Object->IntMap.Add(TEXT("Beta"), 2);
			Object->IntMap.Add(TEXT("Gamma"), 3);
			// Removing a key leaves a hole in the map's sparse storage, so this also exercises the
			// GetMaxIndex()/IsValidIndex() iteration rather than only ever walking a dense Num().
			Object->IntMap.Remove(TEXT("Beta"));
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(Object);
			TestTrue(TEXT("Alpha listed"), HasElementContaining(Listing, TEXT("\"Alpha\"")));
			TestTrue(TEXT("Gamma listed"), HasElementContaining(Listing, TEXT("\"Gamma\"")));
			TestFalse(TEXT("removed key not listed"), HasElementContaining(Listing, TEXT("\"Beta\"")));
		});

		It(TEXT("renders a single-key map bracket exactly"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntMap.Add(TEXT("Alpha"), 1);
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(Object);
			TestTrue(TEXT("exact one-key bracket"), Listing.Contains(TEXT("intMap[\"Alpha\"]")));
		});

		It(TEXT("truncates map keys past the cap of 8"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			for (int32 Index = 0; Index < 12; ++Index)
			{
				Object->IntMap.Add(FString::Printf(TEXT("Key%02d"), Index), Index);
			}
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(Object);
			TestTrue(TEXT("truncation marker"), HasElementContaining(Listing, TEXT("+4 more")));
		});

		It(TEXT("reports a set as a bare count because no subscript is legal"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntSet = {1, 2, 3, 4};
			// Removing an element leaves a hole in the set's sparse storage, exercising the
			// GetMaxIndex()/IsValidIndex() iteration rather than only ever walking a dense Num().
			Object->IntSet.Remove(2);
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(Object);
			TestTrue(TEXT("count"), Listing.Contains(TEXT("intSet[3]")));
			TestFalse(TEXT("no range"), HasElementContaining(Listing, TEXT("intSet[0..")));
		});

		It(TEXT("rejects indexing into a set"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntSet = {1, 2, 3};
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Object]()
			{
				UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT("IntSet[0]"), TEXT(""), 1);
			});
			TestTrue(TEXT("index access rejected"),
				ExceptionHandler.GetException().Contains(TEXT("does not support index access")));
		});

		It(TEXT("surfaces a RootPath parse failure"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Object]()
			{
				UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT("IntArray["), TEXT(""), 1);
			});
			TestTrue(TEXT("unclosed bracket reported"),
				ExceptionHandler.GetException().Contains(TEXT("unclosed '['")));
		});

		It(TEXT("reports unknown occupancy when handed a class"), [this]()
		{
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(
				UToolsetContainerTestObject::StaticClass());
			TestTrue(TEXT("unknown"), Listing.Contains(TEXT("intArray[?]")));
		});

		It(TEXT("bounds depth from the root and marks what it cut off"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			const TArray<FString> Depth1 = UToolsetLibrary::ListObjectPropertyNames(
				Object, true, TEXT(""), TEXT(""), /*MaxDepth=*/1);
			TestTrue(TEXT("struct marked as having children"), Depth1.Contains(TEXT("structProp {...}")));
			TestFalse(TEXT("children not expanded"), HasElementContaining(Depth1, TEXT("structProp.")));

			const TArray<FString> Depth2 = UToolsetLibrary::ListObjectPropertyNames(
				Object, true, TEXT(""), TEXT(""), /*MaxDepth=*/2);
			TestTrue(TEXT("children expanded"), Depth2.Contains(TEXT("structProp.name")));
			TestFalse(TEXT("expanded struct carries no marker"), Depth2.Contains(TEXT("structProp {...}")));
		});

		It(TEXT("counts depth from the root, not from the object"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->StructProp.Items = {1, 2};
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(
				Object, true, TEXT("StructProp"), TEXT(""), /*MaxDepth=*/1);
			TestTrue(TEXT("root's direct children"), Listing.Contains(TEXT("items[0..1]")));
			TestFalse(TEXT("no ancestor prefix"), HasElementContaining(Listing, TEXT("structProp")));
		});

		It(TEXT("honors a subscript in the root and rejects one out of range"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.SetNum(2);
			Object->OuterArray[1].InnerItems = {7, 8, 9};
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(
				Object, true, TEXT("OuterArray[1]"), TEXT(""), /*MaxDepth=*/1);
			TestTrue(TEXT("element's own occupancy"), Listing.Contains(TEXT("innerItems[0..2]")));

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Object]()
			{
				UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT("OuterArray[5]"), TEXT(""), 1);
			});
			TestTrue(TEXT("out of range reported"),
				ExceptionHandler.GetException().Contains(TEXT("0..1")));
		});

		It(TEXT("lists an unsubscripted container root by type alone"), [this]()
		{
			// Crossing a container without naming an element leaves nothing to read occupancy from,
			// so the shape is still listed and the counts under it are withheld rather than borrowed
			// from whichever element happened to be first.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.SetNum(1);
			Object->OuterArray[0].InnerItems = {7, 8, 9};
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(
				Object, true, TEXT("OuterArray"), TEXT(""), /*MaxDepth=*/1);
			TestTrue(TEXT("element type listed"), Listing.Contains(TEXT("innerItems[?]")));
			TestFalse(TEXT("first element's occupancy not borrowed"),
				HasElementContaining(Listing, TEXT("innerItems[0..2]")));
		});

		It(TEXT("escapes a line break in a map key rather than emitting it"), [this]()
		{
			// A raw newline inside an element would split that property for anything reading the
			// listing joined by line, so the break is escaped in place.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntMap.Add(TEXT("a\nb"), 1);
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT(""), TEXT(""), 1);
			TestFalse(TEXT("no element carries a raw break"), HasElementContaining(Listing, TEXT("\n")));
			TestTrue(TEXT("the break is escaped in place"), HasElementContaining(Listing, TEXT("\"a\\nb\"")));
		});

		It(TEXT("refuses a set root rather than crossing it like an array"), [this]()
		{
			// A set accepts neither an index nor a key, so nothing under one is ever addressable and
			// there is no subtree to list - unlike an array, whose element type is reachable without
			// naming an element. An implementation that crossed every container alike would reach the
			// generic "does not contain properties to list" here instead.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntSet = {1, 2};
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Object]()
			{
				UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT("IntSet"), TEXT(""), 1);
			});
			TestTrue(TEXT("says elements are not addressable"),
				ExceptionHandler.GetException().Contains(TEXT("cannot be addressed individually")));
		});

		It(TEXT("withholds occupancy below a container whether or not it is populated"), [this]()
		{
			// Occupancy is withheld because no element was named, not because there was none to name,
			// so a populated container and an empty one report the same "[?]".
			//
			// The populated half asserts the absence of the borrowed counts, not the presence of
			// "[?]": empty StructMap emits an "innerItems[?]" of its own into the same listing, which
			// would satisfy a Contains check while outerArray borrowed element 0's counts beside it.
			UToolsetContainerTestObject* Populated = NewObject<UToolsetContainerTestObject>();
			Populated->OuterArray.SetNum(2);
			Populated->OuterArray[0].InnerItems = {1, 2, 3};
			const TArray<FString> PopulatedListing = UToolsetLibrary::ListObjectPropertyNames(
				Populated, true, TEXT(""), TEXT(""), /*MaxDepth=*/2);
			TestTrue(TEXT("the container's own occupancy is still read"),
				HasElementContaining(PopulatedListing, TEXT("outerArray[0..1]")));
			TestFalse(TEXT("its first element's occupancy is not borrowed"),
				HasElementContaining(PopulatedListing, TEXT("innerItems[0..2]")));

			UToolsetContainerTestObject* Empty = NewObject<UToolsetContainerTestObject>();
			Empty->OuterArray.Reset();
			const TArray<FString> EmptyListing = UToolsetLibrary::ListObjectPropertyNames(
				Empty, true, TEXT(""), TEXT(""), /*MaxDepth=*/2);
			// Matched under outerArray's path for the same reason: a bare "innerItems[?]" would be
			// satisfied by StructMap whether or not the empty array expanded at all.
			TestTrue(TEXT("empty container expands its element type"),
				EmptyListing.Contains(TEXT("outerArray.innerItems[?]")));
		});

		It(TEXT("names an unknown root segment the same way the resolver does"), [this]()
		{
			// The listing used to be the odd one out: the same typo reported its position and a
			// suggestion through get_properties but neither through here, so a caller learning the
			// message shape from one entry point could not carry it to the other.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Object]()
			{
				UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT("StructProp.Nme"), TEXT(""), 1);
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("names the failing segment's position"),
				Exception.Contains(TEXT("segment 2 of 'StructProp.Nme'")));
			TestTrue(TEXT("suggests the real field"), Exception.Contains(TEXT("closest matches: name")));
		});

		It(TEXT("raises a clear error for a null object"), [this]()
		{
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this]()
			{
				TestTrue(TEXT("No names"), UToolsetLibrary::ListObjectPropertyNames(nullptr).IsEmpty());
			});
			TestTrue(TEXT("Reports the null object"),
				ExceptionHandler.GetException().Contains(TEXT("Null object provided")));
		});

		It(TEXT("treats object references and converter-owned structs as leaves"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT(""), TEXT(""), 0);
			// FTransform has a registered converter; descending would expose fields it does not accept.
			TestFalse(TEXT("transform not expanded"), HasElementContaining(Listing, TEXT("transformProp.")));
			TestFalse(TEXT("object ref not expanded"), HasElementContaining(Listing, TEXT("refObj.")));
		});

		It(TEXT("raises error with destroyed object."), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			const FString ObjectPath = Object->GetPathName();
			Object->MarkAsGarbage();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Object]()
			{
				TestTrue(TEXT("No names"),
					UToolsetLibrary::ListObjectPropertyNames(Object).IsEmpty());
			});
			TestTrue(TEXT("Reports the object as destroyed"),
				ExceptionHandler.GetException().Contains(TEXT("has been destroyed")));
			TestTrue(TEXT("Names the object"), ExceptionHandler.GetException().Contains(ObjectPath));
		});
	});

	Describe(TEXT("ListObjectPropertyNames name filter"), [this]()
	{
		auto FilteredListing = [](const TCHAR* Pattern, int32 MaxDepth = 1)
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			return UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT(""), Pattern, MaxDepth);
		};

		It(TEXT("keeps the properties whose name contains the expression, ignoring case"), [this, FilteredListing]()
		{
			const TArray<FString> Listing = FilteredListing(TEXT("intarr"));
			TestTrue(TEXT("matching element kept"), Listing.Contains(TEXT("intArray[]")));
			TestFalse(TEXT("other element dropped"), HasElementContaining(Listing, TEXT("structProp")));
		});

		It(TEXT("keeps a non-matching struct only as the prefix of the match"), [this, FilteredListing]()
		{
			const TArray<FString> Listing = FilteredListing(TEXT("name"), 2);
			TestTrue(TEXT("matching field kept under its path"), Listing.Contains(TEXT("structProp.name")));
			TestFalse(TEXT("ancestor gets no element of its own"), Listing.Contains(TEXT("structProp")));
			TestFalse(TEXT("sibling dropped"), HasElementContaining(Listing, TEXT("structProp.items")));
		});

		It(TEXT("lists a matching struct's fields unfiltered"), [this, FilteredListing]()
		{
			const TArray<FString> Listing = FilteredListing(TEXT("structprop"), 2);
			TestTrue(TEXT("struct listed"), Listing.Contains(TEXT("structProp")));
			TestTrue(TEXT("non-matching field listed under it"), Listing.Contains(TEXT("structProp.items[]")));
		});

		It(TEXT("filters below RootPath"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT("StructProp"), TEXT("name"), 1);
			TestTrue(TEXT("matching field kept"), Listing.Contains(TEXT("name")));
			TestFalse(TEXT("sibling dropped"), HasElementContaining(Listing, TEXT("items")));
		});

		It(TEXT("applies anchors and alternation to each name on its own"), [this, FilteredListing]()
		{
			const TArray<FString> Listing = FilteredListing(TEXT("^(intArray|structProp)$"));
			TestTrue(TEXT("first alternative kept"), HasElementContaining(Listing, TEXT("intArray")));
			TestTrue(TEXT("second alternative kept"), HasElementContaining(Listing, TEXT("structProp")));
			TestFalse(TEXT("other element dropped"), HasElementContaining(Listing, TEXT("nestedStruct")));
			TestTrue(TEXT("no property matches"), FilteredListing(TEXT("zzz")).IsEmpty());
		});

		It(TEXT("sees only what MaxDepth expands"), [this, FilteredListing]()
		{
			TestTrue(TEXT("a field below the depth limit is not found"), FilteredListing(TEXT("innerItems"), 1).IsEmpty());
			TestTrue(TEXT("unbounded depth reaches it through its container"),
				FilteredListing(TEXT("innerItems"), 0).Contains(TEXT("outerArray.innerItems[?]")));
		});

		It(TEXT("matches the Keywords metadata as well as the name"), [this, FilteredListing]()
		{
			const TArray<FString> Listing = FilteredListing(TEXT("magnitude"));
			TestTrue(TEXT("keyword owner kept"), HasElementContaining(Listing, TEXT("floatField")));
			TestFalse(TEXT("other element dropped"), HasElementContaining(Listing, TEXT("intField")));
		});

		It(TEXT("never matches across the name and the Keywords"), [this, FilteredListing]()
		{
			// floatField carries Keywords "Magnitude": an expression spanning the two names belongs to neither.
			TestTrue(TEXT("expression across the two names misses"), FilteredListing(TEXT("field.*magnitude")).IsEmpty());
			TestTrue(TEXT("expression inside one name hits"),
				HasElementContaining(FilteredListing(TEXT("^floatfield$")), TEXT("floatField")));
		});

		It(TEXT("applies no filter for an empty expression"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			TestTrue(TEXT("same as the unfiltered call"),
				UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT(""), TEXT(""), 0) ==
				UToolsetLibrary::ListObjectPropertyNames(Object));
		});

		It(TEXT("raises on an expression that does not compile"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Object]()
			{
				TestTrue(TEXT("No names"),
					UToolsetLibrary::ListObjectPropertyNames(Object, true, TEXT(""), TEXT("intArray ("), 1).IsEmpty());
			});
			TestTrue(TEXT("Reports the filter"), ExceptionHandler.GetException().Contains(TEXT("NameFilter 'intArray (' is not a valid regular expression")));
		});
	});

	Describe(TEXT("StructToJsonSchema skip set"), [this]()
	{
		It(TEXT("omits skipped authored names from the schema properties"), [this]()
		{
			UClass* Class = UToolsetJsonTestObject::StaticClass();

			// Baseline: visibleProperty is present.
			TSharedPtr<FJsonObject> Full = ToolsetJson::StructToJsonSchema(Class, true);
			const TSharedPtr<FJsonObject>* FullProps = nullptr;
			TestTrue(TEXT("baseline has properties"), Full.IsValid() && Full->TryGetObjectField(TEXT("properties"), FullProps));
			TestTrue(TEXT("visibleProperty present by default"), FullProps && (*FullProps)->HasField(TEXT("visibleProperty")));

			// With VisibleProperty in the skip set: its key is omitted.
			TSharedPtr<FJsonObject> Skipped = ToolsetJson::StructToJsonSchema(
				Class, true, TSet<FString>{ TEXT("VisibleProperty") });
			const TSharedPtr<FJsonObject>* SkipProps = nullptr;
			// Bail rather than TestFalse(SkipProps && ...): that form also passes when there is no
			// properties object at all, turning a missing schema into a green result.
			if (!TestTrue(TEXT("skipped has properties"),
				Skipped.IsValid() && Skipped->TryGetObjectField(TEXT("properties"), SkipProps) && SkipProps && (*SkipProps)))
			{
				return;
			}
			check(SkipProps && *SkipProps);
			TestFalse(TEXT("visibleProperty omitted when skipped"), (*SkipProps)->HasField(TEXT("visibleProperty")));
		});
	});

	Describe(TEXT("JsonImportDiagnostics"), [this]()
	{
		It(TEXT("collects no diagnostics for a fully-valid import, and import still succeeds."), [this]()
		{
			FToolsetLibraryTestStruct Dest;
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetStringField(TEXT("name"), TEXT("ok"));
			Obj->SetArrayField(TEXT("items"), TArray<TSharedPtr<FJsonValue>>{ MakeShared<FJsonValueNumber>(1) });

			TArray<FJsonImportDiagnostic> Diagnostics;
			const bool bOk = FJsonObjectConverter::JsonObjectToUStruct(
				Obj.ToSharedRef(), FToolsetLibraryTestStruct::StaticStruct(), &Dest,
				0, 0, false, nullptr, nullptr, &Diagnostics);

			TestTrue(TEXT("import ok"), bOk);
			TestEqual(TEXT("no diagnostics for valid input"), Diagnostics.Num(), 0);
			TestEqual(TEXT("name applied"), Dest.Name, FString(TEXT("ok")));
		});

		It(TEXT("emits an UnmatchedKey diagnostic for a JSON key with no FProperty."), [this]()
		{
			FToolsetLibraryTestStruct Dest;
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetStringField(TEXT("name"), TEXT("ok"));
			Obj->SetStringField(TEXT("bogus"), TEXT("x"));

			TArray<FJsonImportDiagnostic> Diags;
			FJsonObjectConverter::JsonObjectToUStruct(
				Obj.ToSharedRef(), FToolsetLibraryTestStruct::StaticStruct(), &Dest,
				0, 0, false, nullptr, nullptr, &Diags);

			int32 Unmatched = 0;
			FString FoundKey;
			for (const FJsonImportDiagnostic& Diagnostic : Diags)
			{
				if (Diagnostic.Kind == EJsonImportDiagnosticKind::UnmatchedKey)
				{
					++Unmatched;
					FoundKey = Diagnostic.JsonKey;
				}
			}
			TestEqual(TEXT("one unmatched key"), Unmatched, 1);
			TestEqual(TEXT("the bogus key"), FoundKey, FString(TEXT("bogus")));
			TestEqual(TEXT("name still applied"), Dest.Name, FString(TEXT("ok")));
		});

		It(TEXT("does not flag reserved underscore keys as unmatched."), [this]()
		{
			FToolsetLibraryTestStruct Dest;
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetStringField(TEXT("name"), TEXT("ok"));
			Obj->SetStringField(TEXT("_structType"), TEXT("/Script/Whatever"));

			TArray<FJsonImportDiagnostic> Diags;
			FJsonObjectConverter::JsonObjectToUStruct(
				Obj.ToSharedRef(), FToolsetLibraryTestStruct::StaticStruct(), &Dest,
				0, 0, false, nullptr, nullptr, &Diags);

			TestEqual(TEXT("reserved key ignored"), Diags.Num(), 0);
		});

		auto CountTypeMismatch = [](const TArray<FJsonImportDiagnostic>& Diags)
		{
			int32 Count = 0;
			for (const FJsonImportDiagnostic& Diagnostic : Diags)
			{
				if (Diagnostic.Kind == EJsonImportDiagnosticKind::TypeMismatch)
				{
					++Count;
				}
			}
			return Count;
		};

		It(TEXT("emits TypeMismatch when a bool property is given an object."), [this, CountTypeMismatch]()
		{
			FToolsetBScalarStruct Dest;
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetObjectField(TEXT("boolProp"), MakeShared<FJsonObject>());
			TArray<FJsonImportDiagnostic> Diags;
			// AsBool() on the mismatched value logs a LogJson Error; this engine-level call has no
			// LogJson verbosity override (unlike the toolset path), so mark it expected.
			AddExpectedErrorPlain(TEXT("used as a 'Boolean'"), EAutomationExpectedErrorFlags::Contains, 1);
			FJsonObjectConverter::JsonObjectToUStruct(Obj.ToSharedRef(),
				FToolsetBScalarStruct::StaticStruct(), &Dest, 0, 0, false, nullptr, nullptr, &Diags);
			TestEqual(TEXT("one type mismatch"), CountTypeMismatch(Diags), 1);
		});

		It(TEXT("does NOT flag accepted coercions (numeric-from-string, number-to-string)."),
			[this, CountTypeMismatch]()
		{
			FToolsetBScalarStruct Dest;
			TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
			Obj->SetStringField(TEXT("intProp"), TEXT("42"));      // string->int is intentional
			Obj->SetNumberField(TEXT("strProp"), 7);               // number->string stringifies
			TArray<FJsonImportDiagnostic> Diags;
			FJsonObjectConverter::JsonObjectToUStruct(Obj.ToSharedRef(),
				FToolsetBScalarStruct::StaticStruct(), &Dest, 0, 0, false, nullptr, nullptr, &Diags);
			TestEqual(TEXT("no false positives"), CountTypeMismatch(Diags), 0);
			TestEqual(TEXT("string parsed to int"), Dest.IntProp, 42);
		});
	});

	Describe(TEXT("StructToJson"), [this]()
	{
		It(TEXT("names fields as a tool's schema does, at any depth."), [this]()
		{
			FToolsetLibraryNestedStruct Value;
			Value.Name = TEXT("Outer");
			Value.Inner.Name = TEXT("Inner");
			Value.Inner.Items = { 1, 2 };
			const TSharedPtr<FJsonObject> Json =
				JsonStringToJsonObject(UToolsetLibrary::StructToJson(FInstancedStruct::Make(Value)));
			if (!TestTrue(TEXT("Is an object"), Json.IsValid()))
			{
				return;
			}
			TestEqual(TEXT("name"), Json->GetStringField(TEXT("name")), TEXT("Outer"));
			const TSharedPtr<FJsonObject>* Inner = nullptr;
			if (TestTrue(TEXT("inner"), Json->TryGetObjectField(TEXT("inner"), Inner)) && Inner)
			{
				TestEqual(TEXT("inner.name"), (*Inner)->GetStringField(TEXT("name")), TEXT("Inner"));
				TestEqual(TEXT("inner.items"), (*Inner)->GetArrayField(TEXT("items")).Num(), 2);
			}
		});

		It(TEXT("keeps a bool's b prefix."), [this]()
		{
			FMeshBuildSettings Value;
			Value.bUseMikkTSpace = false;
			const TSharedPtr<FJsonObject> Json =
				JsonStringToJsonObject(UToolsetLibrary::StructToJson(FInstancedStruct::Make(Value)));
			bool bUseMikkTSpace = true;
			TestTrue(TEXT("Has bUseMikkTSpace"),
				Json.IsValid() && Json->TryGetBoolField(TEXT("bUseMikkTSpace"), bUseMikkTSpace));
			TestFalse(TEXT("bUseMikkTSpace"), bUseMikkTSpace);
		});

		It(TEXT("converts a type with a registered converter whole."), [this]()
		{
			const FTransform Value(FRotator(10.0, 20.0, 30.0), FVector(1.0, 2.0, 3.0));
			const TSharedPtr<FJsonObject> Json =
				JsonStringToJsonObject(UToolsetLibrary::StructToJson(FInstancedStruct::Make(Value)));
			const TSharedPtr<FJsonObject>* Rotation = nullptr;
			if (TestTrue(TEXT("rotation"), Json.IsValid() && Json->TryGetObjectField(TEXT("rotation"), Rotation)) && Rotation)
			{
				TestTrue(TEXT("rotation is a rotator"), (*Rotation)->HasField(TEXT("pitch")));
			}
		});

		It(TEXT("returns what imports back to the same value."), [this]()
		{
			const FTransform Transform(FRotator(10.0, 20.0, 30.0), FVector(1.0, 2.0, 3.0), FVector(2.0));
			FTransform ImportedTransform;
			TestTrue(TEXT("Imports the transform"), ImportAsParameter(
				UToolsetLibrary::StructToJson(FInstancedStruct::Make(Transform)), ImportedTransform));
			TestTrue(TEXT("Same transform"), ImportedTransform.Equals(Transform, UE_KINDA_SMALL_NUMBER));

			FToolsetLibraryNestedStruct Nested;
			Nested.Name = TEXT("Outer");
			Nested.Inner.Items = { 3 };
			FToolsetLibraryNestedStruct ImportedNested;
			TestTrue(TEXT("Imports the nested struct"), ImportAsParameter(
				UToolsetLibrary::StructToJson(FInstancedStruct::Make(Nested)), ImportedNested));
			TestEqual(TEXT("Same name"), ImportedNested.Name, Nested.Name);
			TestTrue(TEXT("Same items"), ImportedNested.Inner.Items == Nested.Inner.Items);
		});

		It(TEXT("keeps transient members, at any depth, through a round trip."), [this]()
		{
			FToolsetTransientStruct Value;
			Value.Value = 1;
			Value.TransientValue = 2;
			Value.Inner.TransientValue = 3;
			FToolsetTransientStruct Imported;
			TestTrue(TEXT("Imports the struct"), ImportAsParameter(
				UToolsetLibrary::StructToJson(FInstancedStruct::Make(Value)), Imported));
			TestEqual(TEXT("Same value"), Imported.Value, Value.Value);
			TestEqual(TEXT("Same transientValue"), Imported.TransientValue, Value.TransientValue);
			TestEqual(TEXT("Same inner.transientValue"), Imported.Inner.TransientValue, Value.Inner.TransientValue);
		});

		It(TEXT("raises an error for an empty value."), [this]()
		{
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[this]()
				{
					TestTrue(TEXT("Returns nothing"), UToolsetLibrary::StructToJson(FInstancedStruct()).IsEmpty());
				});
			TestNotEqual(TEXT("Raised error"), *ExceptionHandler.GetException(), TEXT(""));
		});

		It(TEXT("offers converters a property whose owner chain can be walked."), [this]()
		{
			UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			if (!TestNotNull(TEXT("Registry"), Registry))
			{
				return;
			}
			const TSharedPtr<FOwnerWalkingConverter> Converter = MakeShared<FOwnerWalkingConverter>();
			Registry->RegisterConverter(Converter);
			ON_SCOPE_EXIT
			{
				Registry->UnregisterConverter(Converter);
			};

			const TSharedPtr<FJsonObject> Json =
				JsonStringToJsonObject(UToolsetLibrary::StructToJson(FInstancedStruct::Make(FVector(1.0, 2.0, 3.0))));
			TestTrue(TEXT("Converter was offered the property"), Converter->NumOffered > 0);
			if (TestTrue(TEXT("Is an object"), Json.IsValid()))
			{
				TestEqual(TEXT("z"), Json->GetNumberField(TEXT("z")), 3.0);
			}
		});
	});

	Describe(TEXT("GetObjectProperties"), [this]()
	{
		It(TEXT("gets values from properties."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TestObject->VisibleProperty = true;
			FString PropertiesJson = UToolsetLibrary::GetObjectProperties(
				TestObject, TArray<FName>({ FName("visibleProperty") }));
			TSharedPtr<FJsonObject> JsonObject = JsonStringToJsonObject(PropertiesJson);
			TestTrue("Schema", JsonObject.IsValid());
			if (!JsonObject.IsValid())
			{
				return;
			}
			bool IsVisible = false;
			TestTrue("GetProp", JsonObject->TryGetBoolField(TEXT("visibleProperty"), IsVisible));
			TestTrue("GetProp", IsVisible);
		});

		It(TEXT("raises error with null object."), [this]()
		{
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[this]()
				{
					FString PropertiesJson = UToolsetLibrary::GetObjectProperties(
						nullptr, TArray<FName>());
					TestTrue(TEXT("No properties"), PropertiesJson.IsEmpty());
				});
			TestNotEqual(TEXT("Raised error"), *ExceptionHandler.GetException(), TEXT(""));
		});

		It(TEXT("raises error with destroyed object."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			const FString ObjectPath = TestObject->GetPathName();
			TestObject->MarkAsGarbage();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[this, TestObject]()
				{
					FString PropertiesJson = UToolsetLibrary::GetObjectProperties(
						TestObject, TArray<FName>({ FName("visibleProperty") }));
					TestTrue(TEXT("No properties"), PropertiesJson.IsEmpty());
				});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("Reports the object as destroyed"), Exception.Contains(TEXT("has been destroyed")));
			TestTrue(TEXT("Names the object"), Exception.Contains(ObjectPath));
		});

		It(TEXT("omits missing properties from result."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TestObject->VisibleProperty = true;
			FString PropertiesJson = UToolsetLibrary::GetObjectProperties(
				TestObject, { FName("visibleProperty"), FName("doesNotExist") });
			TSharedPtr<FJsonObject> JsonObject = JsonStringToJsonObject(PropertiesJson);
			TestTrue("Accessible property is present", JsonObject->HasField(TEXT("visibleProperty")));
			TestFalse("Missing property is absent", JsonObject->HasField(TEXT("doesNotExist")));
		});

		It(TEXT("omits access-protected properties from result."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TestObject->VisibleProperty = true;
			FString PropertiesJson = UToolsetLibrary::GetObjectProperties(
				TestObject, { FName("visibleProperty"), FName("hiddenProperty") });
			TSharedPtr<FJsonObject> JsonObject = JsonStringToJsonObject(PropertiesJson);
			TestTrue("Accessible property is present", JsonObject->HasField(TEXT("visibleProperty")));
			TestFalse("Protected property is absent", JsonObject->HasField(TEXT("hiddenProperty")));
		});

		It(TEXT("lists one entry per unreadable property and says the others can be requested again."), [this]()
		{
			UToolsetContainerTestObject* TestObject = NewObject<UToolsetContainerTestObject>();
			// The missing key's reason lists this key, whose line break must not read as another entry.
			TestObject->IntMap.Add(TEXT("First\n  - 'Injected'"), 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([TestObject]()
			{
				UToolsetLibrary::GetObjectProperties(
					TestObject, { FName("IntMap"), FName("doesNotExist"), FName("IntMap[Missing]") });
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("Names the unreadable ones"),
				Exception.Contains(TEXT("the following properties could not be read:\n  - 'doesNotExist'\n  - 'IntMap[Missing]': ")));
			TestTrue(TEXT("Key listed with its line break escaped"), Exception.Contains(TEXT("First\\n  - 'Injected'")));
			TestFalse(TEXT("No extra entry"), Exception.Contains(TEXT("\n  - 'Injected'")));
			TestTrue(TEXT("Retry hint"), Exception.Contains(TEXT("request them again without the ones listed above")));
		});

		It(TEXT("gives no retry hint when no requested property can be read."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([TestObject]()
			{
				UToolsetLibrary::GetObjectProperties(TestObject, { FName("hiddenProperty"), FName("doesNotExist") });
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("Raised"), Exception.EndsWith(TEXT("the following properties could not be read:\n  - 'hiddenProperty'\n  - 'doesNotExist'")));
			TestFalse(TEXT("No retry hint"), Exception.Contains(TEXT("request them again")));
		});
	});

	Describe(TEXT("GetObjectProperties by path"), [this]()
	{
		It(TEXT("reads a nested struct field"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->NestedStruct.Inner.Name = TEXT("deep");
			const FString Json = UToolsetLibrary::GetObjectProperties(
				Object, {TEXT("NestedStruct.Inner.Name")});
			TSharedPtr<FJsonObject> Parsed = JsonStringToJsonObject(Json);
			if (TestTrue(TEXT("parsed"), Parsed.IsValid()))
			{
				// Keyed by the path exactly as written, so output feeds back into set_properties.
				TestEqual(TEXT("value"), Parsed->GetStringField(TEXT("NestedStruct.Inner.Name")),
					FString(TEXT("deep")));
			}
		});

		It(TEXT("reads an array element field"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.SetNum(2);
			Object->OuterArray[1].InnerItems = {7, 8};
			const FString Json = UToolsetLibrary::GetObjectProperties(
				Object, {TEXT("OuterArray[1].InnerItems")});
			TestTrue(TEXT("element read"), Json.Contains(TEXT("7")) && Json.Contains(TEXT("8")));
		});

		It(TEXT("reads a map value by key"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntMap.Add(TEXT("Alpha"), 42);
			const FString Json = UToolsetLibrary::GetObjectProperties(Object, {TEXT("IntMap[\"Alpha\"]")});
			TestTrue(TEXT("value read"), Json.Contains(TEXT("42")));
		});

		It(TEXT("refuses to index a set"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntSet = {1, 2, 3};
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("IntSet[0]")});
			});
			TestTrue(TEXT("explains sets are not indexable"),
				ExceptionHandler.GetException().Contains(TEXT("not indexable")));
		});

		It(TEXT("reads a static C-array element"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->FixedArray[2] = 99;
			TestTrue(TEXT("element read"),
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("FixedArray[2]")}).Contains(TEXT("99")));

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("FixedArray[9]")});
			});
			TestTrue(TEXT("bounded by ArrayDim"),
				ExceptionHandler.GetException().Contains(TEXT("0..3")));
		});

		It(TEXT("does not misread a name-colliding static-array leaf as an outer subscript element"), [this]()
		{
			// The leaf shares its short name with the outer array, whose subscript already recorded
			// ElementIndices["Codes"] = 1. The final segment carries no subscript, so the whole array
			// must come back; detection keyed off the name would return a scalar from a wrong address.
			// Values are distinct in every slot so a wrong base cannot look right by coincidence.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->Codes.SetNum(2);
			Object->Codes[0].Codes[0] = 1;
			Object->Codes[0].Codes[1] = 2;
			Object->Codes[0].Codes[2] = 3;
			Object->Codes[0].Codes[3] = 4;
			Object->Codes[1].Codes[0] = 10;
			Object->Codes[1].Codes[1] = 20;
			Object->Codes[1].Codes[2] = 30;
			Object->Codes[1].Codes[3] = 40;

			TSharedPtr<FJsonObject> Result =
				JsonStringToJsonObject(UToolsetLibrary::GetObjectProperties(Object, {TEXT("Codes[1].Codes")}));
			const TArray<TSharedPtr<FJsonValue>>* ResultArray = nullptr;
			if (TestTrue(TEXT("leaf is a JSON array, not a single scalar"),
				Result->TryGetArrayField(TEXT("Codes[1].Codes"), ResultArray)))
			{
				TestEqual(TEXT("array has all 4 elements"), ResultArray->Num(), 4);
				if (ResultArray->Num() == 4)
				{
					TestEqual(TEXT("element 0"), (int32)(*ResultArray)[0]->AsNumber(), 10);
					TestEqual(TEXT("element 1"), (int32)(*ResultArray)[1]->AsNumber(), 20);
					TestEqual(TEXT("element 2"), (int32)(*ResultArray)[2]->AsNumber(), 30);
					TestEqual(TEXT("element 3"), (int32)(*ResultArray)[3]->AsNumber(), 40);
				}
			}
		});

		It(TEXT("refuses a bracket on something that is not a container"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("IntField[0]")});
			});
			TestTrue(TEXT("names the actual type"),
				ExceptionHandler.GetException().Contains(TEXT("int32")));
		});

		It(TEXT("refuses to descend past a leaf"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("RefObj.Anything")});
			});
			TestTrue(TEXT("explains paths stop at object references"),
				ExceptionHandler.GetException().Contains(TEXT("do not cross object references")));
		});

		It(TEXT("names the failing segment and suggests a replacement"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("NestedStruct.Inner.Nme")});
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("names the bad segment"), Exception.Contains(TEXT("Nme")));
			TestTrue(TEXT("names the struct it was matched against"),
				Exception.Contains(TEXT("ToolsetLibraryTestStruct")));
			// Anchored to the labeled list: "no property named" already contains "name", so a bare
			// Contains would pass with an empty suggestion list.
			TestTrue(TEXT("suggests the real field"), Exception.Contains(TEXT("closest matches: name")));
		});

		It(TEXT("suggests only names a listing would have disclosed"), [this]()
		{
			// The suggestion list walks the container's fields, so an unfiltered walk offers
			// HiddenProperty - which every list and get entry point withholds - as the closest match
			// to a near-miss typo, disclosing through an error what the API refuses to return.
			// "HiddenProperti" is deliberately not a superstring of "hiddenProperty", so the
			// case-insensitive Contains below cannot match the caller's own typo.
			UToolsetJsonTestObject* Object = NewObject<UToolsetJsonTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("HiddenProperti.X")});
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("names the bad segment"), Exception.Contains(TEXT("HiddenProperti")));
			TestTrue(TEXT("still suggests something"), Exception.Contains(TEXT("closest matches:")));
			TestFalse(TEXT("does not suggest a property no listing shows"),
				Exception.Contains(TEXT("hiddenProperty")));
		});

		It(TEXT("reports the legal index range when out of range"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.SetNum(2);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("OuterArray[5].InnerItems")});
			});
			TestTrue(TEXT("states the legal range"),
				ExceptionHandler.GetException().Contains(TEXT("0..1")));
		});

		It(TEXT("rejects a listing bracket pasted verbatim"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("OuterArray[0..1]")});
			});
			TestTrue(TEXT("explains it is a listing range"),
				ExceptionHandler.GetException().Contains(TEXT("supply one index")));
		});

		It(TEXT("resolves a one-element listing bracket verbatim"), [this]()
		{
			// A one-element array lists [0] and a one-key map lists ["Alpha"]; both are pasteable
			// and must mean the same thing on either side.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.SetNum(1);
			Object->OuterArray[0].InnerItems = {5};
			Object->IntMap.Add(TEXT("Alpha"), 42);

			const TArray<FString> Listing = UToolsetLibrary::ListObjectPropertyNames(Object);
			TestTrue(TEXT("listing shows [0]"), HasElementContaining(Listing, TEXT("outerArray[0]")));
			TestTrue(TEXT("listing shows the key"), HasElementContaining(Listing, TEXT("\"Alpha\"")));

			TestTrue(TEXT("array element resolves"),
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("OuterArray[0].InnerItems")})
					.Contains(TEXT("5")));
			TestTrue(TEXT("map key resolves"),
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("IntMap[\"Alpha\"]")})
					.Contains(TEXT("42")));
		});

		It(TEXT("still applies the top-level read gate"), [this]()
		{
			// A genuine path (not a bare name) is required to exercise this: a bare name takes the
			// plain-name fast path above and never reaches PropertyPath::ResolveOnObject at all, so it
			// cannot prove the path branch gates before resolving.
			UToolsetJsonTestObject* Object = NewObject<UToolsetJsonTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("HiddenProperty.Anything")});
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("refused"), Exception.Contains(TEXT("could not be read")));
			// Gating after a failed resolve (rather than before) would leak HiddenProperty's actual
			// type and the descend-past-a-leaf wording through the resolve error instead of the opaque
			// refusal; neither may appear.
			TestFalse(TEXT("does not leak the property's type"), Exception.Contains(TEXT("bool")));
			TestFalse(TEXT("does not leak the resolve-failure wording"),
				Exception.Contains(TEXT("has no fields to address further")));
		});

		It(TEXT("names a missing map key and suggests a replacement"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntMap.Add(TEXT("Alpha"), 42);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("IntMap[\"Alph\"]")});
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("names the missing key"), Exception.Contains(TEXT("Alph")));
			TestTrue(TEXT("names the map"), Exception.Contains(TEXT("IntMap")));
			TestTrue(TEXT("suggests the real key"), Exception.Contains(TEXT("Alpha")));
		});

		It(TEXT("refuses to descend into a converter-owned struct"), [this]()
		{
			// FTransform has a registered FToolsetJsonConverter, so its fields are not addressable by
			// path even though FTransform is itself an FStructProperty with real Translation/Rotation/
			// Scale3D members.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("TransformProp.Translation")});
			});
			TestTrue(TEXT("explains the converter owns its fields"),
				ExceptionHandler.GetException().Contains(TEXT("converter")));
		});

		It(TEXT("records a map subscript's logical index, not its sparse storage slot"), [this]()
		{
			// ElementIndices carries FindLogicalIndex's result, not FindMapIndexWithKey's raw slot.
			// UE_USE_COMPACT_SET_AS_DEFAULT makes the two identical in this target, so this documents
			// the convention rather than verifying it - it would bite in a build where they differ.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->IntMap.Add(TEXT("Alpha"), 1);
			Object->IntMap.Add(TEXT("Bravo"), 2);
			Object->IntMap.Add(TEXT("Charlie"), 3);
			Object->IntMap.Remove(TEXT("Alpha"));

			const FMapProperty* MapProp = CastField<FMapProperty>(
				UToolsetContainerTestObject::StaticClass()->FindPropertyByName(TEXT("IntMap")));
			if (!TestNotNull(TEXT("found IntMap property"), MapProp))
			{
				return;
			}
			FScriptMapHelper Helper(MapProp, MapProp->ContainerPtrToValuePtr<void>(Object));
			// FindMapIndexWithKey reads only the leading (key) bytes of the "pair" it is handed, so a
			// key-sized buffer works exactly as it does in ToolsetPropertyPath.cpp's own map lookup.
			const FString CharlieKey = TEXT("Charlie");
			const int32 GroundTruthLogicalIndex = Helper.FindLogicalIndex(Helper.FindMapIndexWithKey(&CharlieKey));

			using namespace UE::ToolsetRegistry::Internal;
			TValueOrError<PropertyPath::FResolved, FString> Resolved =
				PropertyPath::ResolveOnObject(Object, TEXT("IntMap[\"Charlie\"]"));
			if (TestTrue(TEXT("resolved"), Resolved.HasValue()))
			{
				TestEqual(TEXT("records the logical index"),
					Resolved.GetValue().ElementIndices.FindRef(TEXT("IntMap")), GroundTruthLogicalIndex);
			}
		});
	});

	Describe(TEXT("SetObjectProperties"), [this]()
	{
		// Helper lambda: build a JSON string with one array field.
		auto ArrayJson = [](const FString& FieldName, TArray<int32> Values) -> FString
		{
			TArray<TSharedPtr<FJsonValue>> Items;
			for (int32 V : Values)
			{
				Items.Add(MakeShared<FJsonValueNumber>(V));
			}
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetArrayField(FieldName, Items);
			return UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef());
		};

		// ---------------------------------------------------------------------
		// Basic property setting
		// ---------------------------------------------------------------------

		It(TEXT("sets values on properties."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TestFalse("SetProp", TestObject->VisibleProperty);
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetBoolField(TEXT("visibleProperty"), true);
			FString PropertiesJson = JsonToString(JsonObject.ToSharedRef());
			TestTrue("SetProp", UToolsetLibrary::SetObjectProperties(TestObject, PropertiesJson));
			TestTrue("SetProp", TestObject->VisibleProperty);
		});

		It(TEXT("returns false when setting values on non-existent properties."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetBoolField(TEXT("doesNotExist"), true);
			FString PropertiesJson = JsonToString(JsonObject.ToSharedRef());
			TestFalse("SetProp", UToolsetLibrary::SetObjectProperties(TestObject, PropertiesJson));
		});

		It(TEXT("reports an unparseable properties argument."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[this, TestObject]()
				{
					TestFalse("SetProp", UToolsetLibrary::SetObjectProperties(
						TestObject, TEXT("not json at all")));
				});
			TestFalse("Property not modified", TestObject->VisibleProperty);
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("Reports the parse failure"),
				Exception.Contains(TEXT("is not a JSON object")));
			TestTrue(TEXT("Echoes the received value"), Exception.Contains(TEXT("not json at all")));
		});

		It(TEXT("distinguishes an empty properties argument."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[this, TestObject]()
				{
					TestFalse("SetProp", UToolsetLibrary::SetObjectProperties(TestObject, FString()));
				});
			TestTrue(TEXT("Names the empty argument"),
				ExceptionHandler.GetException().Contains(TEXT("an empty string")));
		});

		It(TEXT("returns false when the object has been destroyed."), [this]()
		{
			// A destroyed object is still reachable through a pointer or an object path until it is
			// collected, and writing to one runs PostEditChange against it.
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			const FString ObjectPath = TestObject->GetPathName();
			TestObject->MarkAsGarbage();
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetBoolField(TEXT("visibleProperty"), true);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[this, TestObject, JsonObject]()
				{
					TestFalse("SetProp", UToolsetLibrary::SetObjectProperties(
						TestObject, JsonToString(JsonObject.ToSharedRef())));
				});
			TestFalse("Property not modified", TestObject->VisibleProperty);
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("Reports the object as destroyed"), Exception.Contains(TEXT("has been destroyed")));
			TestTrue(TEXT("Names the object"), Exception.Contains(ObjectPath));
		});

		It(TEXT("returns false when setting access-protected properties."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetBoolField(TEXT("hiddenProperty"), true);
			TestFalse("SetProp", UToolsetLibrary::SetObjectProperties(TestObject, JsonToString(JsonObject.ToSharedRef())));
			TestFalse("Property not modified", TestObject->HiddenProperty);
		});

		It(TEXT("returns false when setting read-only properties."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetBoolField(TEXT("readOnlyProperty"), true);
			TestFalse("SetProp", UToolsetLibrary::SetObjectProperties(TestObject, JsonToString(JsonObject.ToSharedRef())));
			TestFalse("Property not modified", TestObject->ReadOnlyProperty);
		});

		It(TEXT("returns false when setting defaults-only properties on instances."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetBoolField(TEXT("defaultsOnlyProperty"), true);
			TestFalse("SetProp", UToolsetLibrary::SetObjectProperties(TestObject, JsonToString(JsonObject.ToSharedRef())));
			TestFalse("Property not modified", TestObject->DefaultsOnlyProperty);
		});

		It(TEXT("returns false when property value cannot be deserialized."), [this]()
		{
			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetStringField(TEXT("structProperty"), TEXT("not-a-vector"));
			// ToolsetJson now wraps the FJsonObjectConverter calls in a LogJson verbosity
			// override, so the generic "Unable to import" log no longer fires when a
			// converter fails. The only user-visible signal for this case is now the
			// top-level "could not be set" script error and the false return value -
			// both are asserted below.
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[&]()
				{
					TestFalse("SetProp", UToolsetLibrary::SetObjectProperties(
						TestObject, JsonToString(JsonObject.ToSharedRef())));
				});
			TestEqual("Property not modified", TestObject->StructProperty, FVector::ZeroVector);
			TestNotEqual(TEXT("Raised error"), *ExceptionHandler.GetException(), TEXT(""));
			TestTrue(TEXT("Error mentions the failing property"),
				ExceptionHandler.GetException().Contains(TEXT("structProperty")));
		});

		It(TEXT("returns false when setting instance-only properties on templates."), [this]()
		{
			UToolsetJsonTestObject* TestObject =
				UToolsetJsonTestObject::StaticClass()->GetDefaultObject<UToolsetJsonTestObject>();
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetBoolField(TEXT("instanceOnlyProperty"), true);
			TestFalse("SetProp", UToolsetLibrary::SetObjectProperties(TestObject, JsonToString(JsonObject.ToSharedRef())));
			TestFalse("Property not modified", TestObject->InstanceOnlyProperty);
		});

		// ---------------------------------------------------------------------
		// Nested struct key validation: ImportStructFieldsWithNotify previously
		// `continue`d past unknown JSON keys, causing typos like "shake_class" vs
		// "ShakeClass" to silently succeed. The fix accumulates unmatched keys
		// in FPropertyImportContext::OutUnmatchedKeys and surfaces them through
		// the same InaccessibleProperties error path as top-level mismatches.
		// ---------------------------------------------------------------------

		It(TEXT("returns false and reports nested unknown keys when struct contains a misspelled field."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->StructProp.Name = TEXT("original");

			// "name" matches FToolsetLibraryTestStruct::Name; "doesNotExist" is bogus.
			// At least one matching field is required for ImportStructFieldsWithNotify to
			// descend (otherwise the struct falls through to ValueSet as a custom-format opt-in).
			TSharedPtr<FJsonObject> Inner = MakeShared<FJsonObject>();
			Inner->SetStringField(TEXT("name"), TEXT("updated"));
			Inner->SetStringField(TEXT("doesNotExist"), TEXT("ignored"));

			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("structProp"), Inner);

			AddExpectedErrorPlain(TEXT("structProp.doesNotExist"),
				EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			TestTrue(TEXT("Raised error mentions nested key"),
				ExceptionHandler.GetException().Contains(TEXT("structProp.doesNotExist")));
			// Matching field still applied — partial-update semantics, with the
			// failure reported via the bool return so callers can react.
			TestEqual(TEXT("Matching field applied"), Obj->StructProp.Name, FString(TEXT("updated")));
		});

		It(TEXT("returns true when struct contains only known fields."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();

			TSharedPtr<FJsonObject> Inner = MakeShared<FJsonObject>();
			Inner->SetStringField(TEXT("name"), TEXT("new name"));

			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("structProp"), Inner);

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			TestEqual(TEXT("Name set"), Obj->StructProp.Name, FString(TEXT("new name")));
		});

		It(TEXT("reports multiple unknown keys within the same nested struct."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();

			// "name" matches; "bogusOne" and "bogusTwo" do not.
			TSharedPtr<FJsonObject> Inner = MakeShared<FJsonObject>();
			Inner->SetStringField(TEXT("name"), TEXT("ok"));
			Inner->SetStringField(TEXT("bogusOne"), TEXT("nope"));
			Inner->SetStringField(TEXT("bogusTwo"), TEXT("nope"));

			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("structProp"), Inner);

			AddExpectedErrorPlain(TEXT("StructProp.bogusOne"),
				EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			const FString Msg = ExceptionHandler.GetException();
			// Both misses are on the same struct, so they aggregate into one line that names the
			// struct once and carries one exemplar (which enumerates the valid fields). Asserting the
			// whole line keeps the format visible and proves the single-line aggregation directly.
			TestTrue(FString::Printf(TEXT("aggregated nested miss, got: %s"), *Msg),
				Msg.Contains(TEXT("no such fields on ToolsetLibraryTestStruct:")));
			TestTrue(TEXT("mentions first unknown key"), Msg.Contains(TEXT("StructProp.bogusOne")));
			TestTrue(TEXT("mentions second unknown key"), Msg.Contains(TEXT("StructProp.bogusTwo")));
			TestTrue(TEXT("one exemplar enumerates the valid fields"),
				Msg.Contains(TEXT("Example: {\"name\":\"\",\"items\":[]}")));
			TestEqual(TEXT("Matching field still applied"),
				Obj->StructProp.Name, FString(TEXT("ok")));
		});

		It(TEXT("reports unknown keys with array element index in the dotted path."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->OuterArray.AddDefaulted();
			Obj->OuterArray[0].InnerItems = {1, 2, 3};

			// Same array length so element-recursion path runs (no size change); element [0]
			// is a struct whose JSON contains both a matching key and an unknown key.
			TSharedPtr<FJsonObject> ElemJson = MakeShared<FJsonObject>();
			ElemJson->SetArrayField(TEXT("innerItems"), TArray<TSharedPtr<FJsonValue>>{
				MakeShared<FJsonValueNumber>(1), MakeShared<FJsonValueNumber>(2),
				MakeShared<FJsonValueNumber>(3) });
			ElemJson->SetStringField(TEXT("notARealField"), TEXT("ignored"));

			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetArrayField(TEXT("outerArray"),
				TArray<TSharedPtr<FJsonValue>>{ MakeShared<FJsonValueObject>(ElemJson) });

			AddExpectedErrorPlain(TEXT("OuterArray[0].notARealField"),
				EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			TestTrue(TEXT("Dotted path includes container index"),
				ExceptionHandler.GetException().Contains(TEXT("OuterArray[0].notARealField")));
		});

		It(TEXT("imports a valid transform via the converter with no diagnostics (migration guard)."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			TSharedPtr<FJsonObject> Loc = MakeShared<FJsonObject>();
			Loc->SetNumberField(TEXT("x"), 1.0);
			Loc->SetNumberField(TEXT("y"), 2.0);
			Loc->SetNumberField(TEXT("z"), 3.0);
			TSharedPtr<FJsonObject> Xform = MakeShared<FJsonObject>();
			Xform->SetObjectField(TEXT("translation"), Loc);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("transformProp"), Xform);

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			TestEqual(TEXT("location applied"), Obj->TransformProp.GetTranslation(), FVector(1.0, 2.0, 3.0));
		});

		It(TEXT("reports an unknown key inside a custom-converter shape with an elision sentinel."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			TSharedPtr<FJsonObject> Xform = MakeShared<FJsonObject>();
			TSharedPtr<FJsonObject> Loc = MakeShared<FJsonObject>();
			Loc->SetNumberField(TEXT("x"), 1.0);
			Xform->SetObjectField(TEXT("translation"), Loc);
			Xform->SetStringField(TEXT("translaton"), TEXT("typo"));   // unknown key in FTransform
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("transformProp"), Xform);

			AddExpectedErrorPlain(TEXT("TransformProp.(...).translaton"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("sentinel path present, got: %s"), *Msg),
				Msg.Contains(TEXT("TransformProp.(...).translaton")));
			TestTrue(TEXT("uses no-such-field form"), Msg.Contains(TEXT("no such field")));
		});

		It(TEXT("reports an unknown key inside a color converter shape with an elision sentinel."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			TSharedPtr<FJsonObject> Color = MakeShared<FJsonObject>();
			Color->SetNumberField(TEXT("r"), 1.0);
			Color->SetNumberField(TEXT("g"), 0.0);
			Color->SetNumberField(TEXT("b"), 0.0);
			Color->SetNumberField(TEXT("a"), 1.0);
			Color->SetNumberField(TEXT("rr"), 1.0);   // unknown key on FLinearColor
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("linearColorProp"), Color);

			AddExpectedErrorPlain(TEXT("LinearColorProp.(...).rr"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("sentinel path present, got: %s"), *Msg),
				Msg.Contains(TEXT("LinearColorProp.(...).rr")));
			TestTrue(TEXT("uses no-such-field form"), Msg.Contains(TEXT("no such field")));
		});

		It(TEXT("imports a valid color via the converter with no diagnostics."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			TSharedPtr<FJsonObject> Color = MakeShared<FJsonObject>();
			Color->SetNumberField(TEXT("r"), 1.0);
			Color->SetNumberField(TEXT("g"), 0.0);
			Color->SetNumberField(TEXT("b"), 0.0);
			Color->SetNumberField(TEXT("a"), 1.0);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("linearColorProp"), Color);

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			TestEqual(TEXT("color applied"), Obj->LinearColorProp, FLinearColor(1.0f, 0.0f, 0.0f, 1.0f));
		});

		It(TEXT("reports a non-object color value as a conversion failure."), [this]()
		{
			// A non-object value is a TypeMismatch, so the key fails before the previous color is touched.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			const FLinearColor PreviousColor(0.25f, 0.5f, 0.75f, 1.0f);
			Obj->LinearColorProp = PreviousColor;
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetStringField(TEXT("linearColorProp"), TEXT("not a color"));

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(TEXT("names the property"), Msg.Contains(TEXT("LinearColorProp")));
			TestEqual(TEXT("previous color kept"), Obj->LinearColorProp, PreviousColor);
		});

		It(TEXT("reports a non-object transform value as a conversion failure."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			const FVector PreviousLocation(1.0, 2.0, 3.0);
			Obj->TransformProp.SetTranslation(PreviousLocation);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetStringField(TEXT("transformProp"), TEXT("not a transform"));

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			TestTrue(TEXT("names the property"),
				ExceptionHandler.GetException().Contains(TEXT("TransformProp")));
			TestEqual(TEXT("previous transform kept"), Obj->TransformProp.GetTranslation(), PreviousLocation);
		});

		It(TEXT("does not mark engine-emitted (non-converter) paths with the elision sentinel."), [this]()
		{
			// A plain struct property is handled by the engine path, not a custom converter, so its
			// unmatched-key diagnostic must NOT carry the (...) sentinel. This proves the sentinel
			// scopes strictly to converter-sourced paths.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			TSharedPtr<FJsonObject> Inner = MakeShared<FJsonObject>();
			Inner->SetStringField(TEXT("nothing"), TEXT("x"));
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("structProp"), Inner);

			AddExpectedErrorPlain(TEXT("StructProp.nothing"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("engine path present, got: %s"), *Msg),
				Msg.Contains(TEXT("StructProp.nothing")));
			TestFalse(TEXT("engine path carries no sentinel"), Msg.Contains(TEXT("(...)")));
		});

		It(TEXT("reports unknown keys inside map value structs."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FToolsetLibraryInnerStruct Existing;
			Existing.InnerItems = {1, 2, 3};
			Obj->StructMap.Add(TEXT("A"), Existing);

			// Keep key "A" with unchanged InnerItems so we go through the element-recursion
			// path rather than triggering an ambiguous mixed-change rejection.
			TSharedPtr<FJsonObject> ValueJson = MakeShared<FJsonObject>();
			ValueJson->SetArrayField(TEXT("innerItems"), TArray<TSharedPtr<FJsonValue>>{
				MakeShared<FJsonValueNumber>(1), MakeShared<FJsonValueNumber>(2),
				MakeShared<FJsonValueNumber>(3) });
			ValueJson->SetStringField(TEXT("misspelled"), TEXT("ignored"));

			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetObjectField(TEXT("A"), ValueJson);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("structMap"), MapJson);

			// Tightened assertion: verify the full dotted path "StructMap[A].misspelled"
			// — not just that StructMap and misspelled appear somewhere. The map key "A"
			// must surface between brackets (M1 fix); a bare logical iteration index would
			// have been meaningless to the caller.
			AddExpectedErrorPlain(TEXT("StructMap[A].misspelled"),
				EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			TestTrue(TEXT("Dotted path includes map key in brackets and the unmatched key"),
				ExceptionHandler.GetException().Contains(TEXT("StructMap[A].misspelled")));
		});

		It(TEXT("reports unknown keys two levels deep with full dotted path."), [this]()
		{
			// Verify the path builder accumulates correctly across two struct descents:
			// path should be "NestedStruct.Inner.bogusKey", not "Inner.bogusKey" or
			// "NestedStruct.bogusKey". Also verifies that field names appearing at multiple
			// levels ("name" exists on both outer and inner) don't collide in the path.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();

			TSharedPtr<FJsonObject> InnerJson = MakeShared<FJsonObject>();
			InnerJson->SetStringField(TEXT("name"), TEXT("inner name"));
			InnerJson->SetStringField(TEXT("bogusKey"), TEXT("nope"));

			TSharedPtr<FJsonObject> OuterJson = MakeShared<FJsonObject>();
			OuterJson->SetStringField(TEXT("name"), TEXT("outer name"));
			OuterJson->SetObjectField(TEXT("inner"), InnerJson);

			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("nestedStruct"), OuterJson);

			AddExpectedErrorPlain(TEXT("NestedStruct.Inner.bogusKey"),
				EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			TestTrue(TEXT("Full dotted path"),
				ExceptionHandler.GetException().Contains(TEXT("NestedStruct.Inner.bogusKey")));
			TestEqual(TEXT("Outer name applied"),
				Obj->NestedStruct.Name, FString(TEXT("outer name")));
			TestEqual(TEXT("Inner name applied"),
				Obj->NestedStruct.Inner.Name, FString(TEXT("inner name")));
		});

		It(TEXT("does not leak the GConverterRejectedInput thread-local across calls."), [this]()
		{
			// Direct exercise of the FRejectionScope RAII guard: a call that triggers our
			// ReferenceConverter to reject (sets GConverterRejectedInput=true mid-call, which
			// the outer wrapper reads, then the RAII dtor must restore the saved prior value
			// — otherwise the next call's wrapper would observe a stale true and incorrectly
			// fail valid input). Sequence: reject → accept → reject.
			UToolsetContainerTestObject* ObjA = NewObject<UToolsetContainerTestObject>();
			UToolsetContainerTestObject* ObjB = NewObject<UToolsetContainerTestObject>();

			// Bad: a bare UObject reference path that doesn't resolve to anything. Goes through
			// ReferenceConverter's "Object is not valid" rejection branch, which raises a script
			// error and returns false — translating into GConverterRejectedInput = true inside
			// our CustomImport callback.
			TSharedPtr<FJsonObject> BadRef = MakeShared<FJsonObject>();
			BadRef->SetStringField(TEXT("refPath"), TEXT("/Game/NotAValid.Class"));
			TSharedPtr<FJsonObject> BadRoot = MakeShared<FJsonObject>();
			BadRoot->SetObjectField(TEXT("refObj"), BadRef);

			// Good: a path that resolves to an actual UObject (any loaded UClass works since
			// UClass IS-A UObject and the property has no specific subclass constraint).
			TSharedPtr<FJsonObject> GoodRef = MakeShared<FJsonObject>();
			GoodRef->SetStringField(TEXT("refPath"),
				UToolsetContainerTestObject::StaticClass()->GetPathName());
			TSharedPtr<FJsonObject> GoodRoot = MakeShared<FJsonObject>();
			GoodRoot->SetObjectField(TEXT("refObj"), GoodRef);

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("First rejecting call returns false"),
					UToolsetLibrary::SetObjectProperties(ObjA, JsonToString(BadRoot.ToSharedRef())));
				TestTrue(TEXT("Subsequent valid call is not poisoned by prior rejection"),
					UToolsetLibrary::SetObjectProperties(ObjB, JsonToString(GoodRoot.ToSharedRef())));
				TestNotNull(TEXT("Valid call set the property"), ObjB->RefObj.Get());
				TestFalse(TEXT("Second rejecting call still rejects"),
					UToolsetLibrary::SetObjectProperties(ObjA, JsonToString(BadRoot.ToSharedRef())));
			});
		});

		It(TEXT("reports unmatched keys for struct JSON with no matching field properties."),
			[this]()
		{
			// A struct whose JSON keys resolve to ZERO FProperty fields falls through to a
			// whole-struct ValueSet; the converter reports each unmatched key and the set fails.
			// Data is still untouched (nothing matched -> nothing written). IJsonObjectStructConverter-
			// style structs and ToolsetJson custom-converter types are unaffected - they don't reach
			// this generic field-matching loop.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->StructProp.Name = TEXT("original");
			Obj->StructProp.Items = {1, 2, 3};

			TSharedPtr<FJsonObject> Inner = MakeShared<FJsonObject>();
			Inner->SetStringField(TEXT("nothing"), TEXT("matches"));
			Inner->SetStringField(TEXT("anywhere"), TEXT("either"));

			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("structProp"), Inner);

			AddExpectedErrorPlain(TEXT("StructProp.nothing"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("reports unmatched keys, got: %s"), *Msg),
				Msg.Contains(TEXT("no such field")));
			TestTrue(TEXT("names first unknown key"), Msg.Contains(TEXT("StructProp.nothing")));
			TestTrue(TEXT("names second unknown key"), Msg.Contains(TEXT("StructProp.anywhere")));
			TestEqual(TEXT("Name unchanged (no field matched)"),
				Obj->StructProp.Name, FString(TEXT("original")));
			TestEqual(TEXT("Items unchanged (no field matched)"),
				Obj->StructProp.Items, TArray<int32>{1, 2, 3});
		});

		// ---------------------------------------------------------------------
		// TArray container notifications
		// ---------------------------------------------------------------------

		It(TEXT("emits ArrayAdd when appending to an array."), [this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intArray"), {1, 2, 3, 4})));

			TestEqual(TEXT("Array value"), Obj->IntArray, TArray<int32>{1, 2, 3, 4});
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType"), Evt.ChangeType, EPropertyChangeType::ArrayAdd);
			TestEqual(TEXT("ActiveProperty"), Evt.ActivePropertyName, FString(TEXT("IntArray")));
			TestEqual(TEXT("ElementIndex"), Evt.ElementIndices.FindRef(TEXT("IntArray")), 3);
		});

		It(TEXT("reports the innermost index when one name repeats at two chain depths."), [this]()
		{
			// "Codes[0].Codes[1]" crosses two containers sharing a name, which the name-keyed
			// ElementIndices cannot both hold; ToolsetLibraryImpl.h settles that the inner wins.
			// Pinned because that was only a comment, and no other path in the suite repeats a name
			// across depths - a switch to outer-wins would pass every other notification test, and
			// the write itself would still be correct, so only a listener would ever see it.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->Codes.SetNum(2);
			Obj->ResetNotifications();

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"Codes[0].Codes[1]": 7})json")));

			TestEqual(TEXT("wrote through to the inner element"), Obj->Codes[0].Codes[1], 7);
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;
			TestEqual(TEXT("reports the inner index, not the outer 0"),
				Obj->RecordedNotifications[0].ElementIndices.FindRef(TEXT("Codes")), 1);
		});

		It(TEXT("emits ArrayAdd with correct index when inserting mid-array."), [this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 3};

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intArray"), {1, 2, 3})));

			TestEqual(TEXT("Array value"), Obj->IntArray, TArray<int32>{1, 2, 3});
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType"), Evt.ChangeType, EPropertyChangeType::ArrayAdd);
			TestEqual(TEXT("ElementIndex"), Evt.ElementIndices.FindRef(TEXT("IntArray")), 1);
		});

		It(TEXT("emits ArrayRemove with correct index."), [this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intArray"), {1, 3})));

			TestEqual(TEXT("Array value"), Obj->IntArray, TArray<int32>{1, 3});
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType"), Evt.ChangeType, EPropertyChangeType::ArrayRemove);
			TestEqual(TEXT("ElementIndex"), Evt.ElementIndices.FindRef(TEXT("IntArray")), 1);
		});

		It(TEXT("emits ArrayClear when array is emptied."), [this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intArray"), {})));

			TestTrue(TEXT("Array empty"), Obj->IntArray.IsEmpty());
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType"), Evt.ChangeType, EPropertyChangeType::ArrayClear);
		});

		It(TEXT("emits ValueSet with element index when an array element changes."),
			[this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intArray"), {1, 99, 3})));

			TestEqual(TEXT("Array value"), Obj->IntArray, TArray<int32>{1, 99, 3});
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType"), Evt.ChangeType, EPropertyChangeType::ValueSet);
			TestEqual(TEXT("ElementIndex"), Evt.ElementIndices.FindRef(TEXT("IntArray")), 1);
		});

		It(TEXT("emits no notifications when array contents are unchanged."),
			[this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intArray"), {1, 2, 3})));

			TestEqual(TEXT("Array value"), Obj->IntArray, TArray<int32>{1, 2, 3});
			TestEqual(TEXT("No notifications"), Obj->RecordedNotifications.Num(), 0);
		});

		It(TEXT("emits N ArrayAdd notifications when appending multiple elements."),
			[this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1};

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intArray"), {1, 2, 3})));

			TestEqual(TEXT("Array value"), Obj->IntArray, TArray<int32>{1, 2, 3});
			if (!TestEqual(TEXT("Two notifications"), Obj->RecordedNotifications.Num(), 2)) return;

			TestEqual(TEXT("First ChangeType"), Obj->RecordedNotifications[0].ChangeType,
				EPropertyChangeType::ArrayAdd);
			TestEqual(TEXT("First index"), Obj->RecordedNotifications[0].ElementIndices.FindRef(TEXT("IntArray")), 1);
			TestEqual(TEXT("Second ChangeType"), Obj->RecordedNotifications[1].ChangeType,
				EPropertyChangeType::ArrayAdd);
			TestEqual(TEXT("Second index"), Obj->RecordedNotifications[1].ElementIndices.FindRef(TEXT("IntArray")), 2);
		});

		It(TEXT("emits N ArrayAdd notifications when inserting multiple elements mid-array."),
			[this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 4};

			// Insert 2 and 3 between 1 and 4.
			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intArray"), {1, 2, 3, 4})));

			TestEqual(TEXT("Array value"), Obj->IntArray, TArray<int32>{1, 2, 3, 4});
			if (!TestEqual(TEXT("Two notifications"), Obj->RecordedNotifications.Num(), 2)) return;

			TestEqual(TEXT("First ChangeType"), Obj->RecordedNotifications[0].ChangeType,
				EPropertyChangeType::ArrayAdd);
			TestEqual(TEXT("First index"), Obj->RecordedNotifications[0].ElementIndices.FindRef(TEXT("IntArray")), 1);
			TestEqual(TEXT("Second ChangeType"), Obj->RecordedNotifications[1].ChangeType,
				EPropertyChangeType::ArrayAdd);
			TestEqual(TEXT("Second index"), Obj->RecordedNotifications[1].ElementIndices.FindRef(TEXT("IntArray")), 2);
		});

		It(TEXT("emits N ArrayRemove notifications when removing multiple elements."),
			[this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3, 4};

			// Remove 2 and 3.
			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intArray"), {1, 4})));

			TestEqual(TEXT("Array value"), Obj->IntArray, TArray<int32>{1, 4});
			if (!TestEqual(TEXT("Two notifications"), Obj->RecordedNotifications.Num(), 2)) return;

			// Removes are processed right to left (highest old index first) so lower indices
			// are never shifted by earlier removals: old[2]=3 removed first, then old[1]=2.
			TestEqual(TEXT("First ChangeType"), Obj->RecordedNotifications[0].ChangeType,
				EPropertyChangeType::ArrayRemove);
			TestEqual(TEXT("First index"), Obj->RecordedNotifications[0].ElementIndices.FindRef(TEXT("IntArray")), 2);
			TestEqual(TEXT("Second ChangeType"), Obj->RecordedNotifications[1].ChangeType,
				EPropertyChangeType::ArrayRemove);
			TestEqual(TEXT("Second index"), Obj->RecordedNotifications[1].ElementIndices.FindRef(TEXT("IntArray")), 1);
		});

		It(TEXT("rejects mixed changes alongside multi-element size increase."),
			[this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};

			// Size increases by 2 but element 2 was also changed to 99 — old array is not a
			// subsequence of the new array, so this is not a pure add.
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set rejected"),
					UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intArray"), {1, 99, 3, 4, 5})));
			});

			TestEqual(TEXT("Array unchanged"), Obj->IntArray, TArray<int32>{1, 2, 3});
			TestTrue(TEXT("Error message"), ExceptionHandler.GetException().Contains(TEXT("insertion points are ambiguous")));
		});

		It(TEXT("rejects ambiguous array add."), [this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2};

			// Size increases by 1 but both existing elements also changed — insertion is ambiguous.
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set rejected"),
					UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intArray"), {9, 2, 9})));
			});

			TestEqual(TEXT("Array unchanged"), Obj->IntArray, TArray<int32>{1, 2});
			TestEqual(TEXT("No notifications"), Obj->RecordedNotifications.Num(), 0);
			TestTrue(TEXT("Error message"), ExceptionHandler.GetException().Contains(TEXT("insertion points are ambiguous")));
		});

		It(TEXT("rejects ambiguous array remove."), [this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};

			// Size decreases by 1 but a remaining element also changed — removed index is ambiguous.
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set rejected"),
					UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intArray"), {9, 3})));
			});

			TestEqual(TEXT("Array unchanged"), Obj->IntArray, TArray<int32>{1, 2, 3});
			TestEqual(TEXT("No notifications"), Obj->RecordedNotifications.Num(), 0);
			TestTrue(TEXT("Error message"), ExceptionHandler.GetException().Contains(TEXT("removed elements are ambiguous")));
		});

		// ---------------------------------------------------------------------
		// TMap container notifications
		// ---------------------------------------------------------------------

		It(TEXT("rejects mixed map change (adds and removes in same operation)."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);
			Obj->IntMap.Add(TEXT("B"), 2);

			// Remove "B" and add "C" at the same time — ambiguous mixed change.
			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetNumberField(TEXT("A"), 1);
			MapJson->SetNumberField(TEXT("C"), 3);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intMap"), MapJson);

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set rejected"), UToolsetLibrary::SetObjectProperties(
					Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));
			});

			TestEqual(TEXT("Map unchanged"), Obj->IntMap.Num(), 2);
			TestEqual(TEXT("No notifications"), Obj->RecordedNotifications.Num(), 0);
			TestTrue(TEXT("Error message"), ExceptionHandler.GetException().Contains(TEXT("ambiguous")));
		});

		It(TEXT("rejects map add when keys are also being removed (non-zero delta)."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);
			Obj->IntMap.Add(TEXT("B"), 2);

			// Delta = +1, but B removed and C+D added — mixed change.
			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetNumberField(TEXT("A"), 1);
			MapJson->SetNumberField(TEXT("C"), 3);
			MapJson->SetNumberField(TEXT("D"), 4);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intMap"), MapJson);

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set rejected"), UToolsetLibrary::SetObjectProperties(
					Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));
			});

			TestEqual(TEXT("Map unchanged"), Obj->IntMap.Num(), 2);
			TestEqual(TEXT("No notifications"), Obj->RecordedNotifications.Num(), 0);
			TestTrue(TEXT("Error message"), ExceptionHandler.GetException().Contains(TEXT("keys removed alongside")));
		});

		It(TEXT("rejects map remove when keys are also being added (non-zero delta)."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);
			Obj->IntMap.Add(TEXT("B"), 2);
			Obj->IntMap.Add(TEXT("C"), 3);

			// Delta = -1, but B+C removed and D added — mixed change.
			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetNumberField(TEXT("A"), 1);
			MapJson->SetNumberField(TEXT("D"), 4);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intMap"), MapJson);

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set rejected"), UToolsetLibrary::SetObjectProperties(
					Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));
			});

			TestEqual(TEXT("Map unchanged"), Obj->IntMap.Num(), 3);
			TestEqual(TEXT("No notifications"), Obj->RecordedNotifications.Num(), 0);
			TestTrue(TEXT("Error message"), ExceptionHandler.GetException().Contains(TEXT("keys added alongside")));
		});

		It(TEXT("emits N ArrayAdd notifications when adding multiple map entries."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);

			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetNumberField(TEXT("A"), 1);
			MapJson->SetNumberField(TEXT("B"), 2);
			MapJson->SetNumberField(TEXT("C"), 3);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intMap"), MapJson);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestEqual(TEXT("Map size"), Obj->IntMap.Num(), 3);
			TestEqual(TEXT("Two notifications"), Obj->RecordedNotifications.Num(), 2);
			for (const FRecordedChangeEvent& Evt : Obj->RecordedNotifications)
			{
				TestEqual(TEXT("ChangeType ArrayAdd"), Evt.ChangeType, EPropertyChangeType::ArrayAdd);
				TestTrue(TEXT("LogicalIndex present"), Evt.ElementIndices.Contains(TEXT("IntMap")));
			}
		});

		It(TEXT("emits N ArrayRemove notifications when removing multiple map entries."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);
			Obj->IntMap.Add(TEXT("B"), 2);
			Obj->IntMap.Add(TEXT("C"), 3);

			// Remove "B" and "C", keeping only "A".
			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetNumberField(TEXT("A"), 1);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intMap"), MapJson);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestEqual(TEXT("Map size"), Obj->IntMap.Num(), 1);
			TestTrue(TEXT("A kept"), Obj->IntMap.Contains(TEXT("A")));
			TestEqual(TEXT("Two notifications"), Obj->RecordedNotifications.Num(), 2);
			for (const FRecordedChangeEvent& Evt : Obj->RecordedNotifications)
			{
				TestEqual(TEXT("ChangeType ArrayRemove"), Evt.ChangeType, EPropertyChangeType::ArrayRemove);
				TestTrue(TEXT("LogicalIndex present"), Evt.ElementIndices.Contains(TEXT("IntMap")));
			}
		});

		It(TEXT("emits ValueSet for kept keys with changed values (same-size map)."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);
			Obj->IntMap.Add(TEXT("B"), 2);

			// Change only "A"'s value. "B" stays the same.
			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetNumberField(TEXT("A"), 99);
			MapJson->SetNumberField(TEXT("B"), 2);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intMap"), MapJson);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestEqual(TEXT("A updated"), Obj->IntMap[TEXT("A")], 99);
			TestEqual(TEXT("B unchanged"), Obj->IntMap[TEXT("B")], 2);
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType ValueSet"), Evt.ChangeType, EPropertyChangeType::ValueSet);
			TestEqual(TEXT("ActiveProperty"), Evt.ActivePropertyName, FString(TEXT("IntMap")));
			TestTrue(TEXT("LogicalIndex present"), Evt.ElementIndices.Contains(TEXT("IntMap")));
		});

		It(TEXT("emits ValueSet for kept keys plus ArrayAdd for new keys."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);
			Obj->IntMap.Add(TEXT("B"), 2);

			// Change "A"'s value AND add "C" in the same call.
			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetNumberField(TEXT("A"), 99);
			MapJson->SetNumberField(TEXT("B"), 2);
			MapJson->SetNumberField(TEXT("C"), 3);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intMap"), MapJson);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestEqual(TEXT("A updated"), Obj->IntMap[TEXT("A")], 99);
			TestEqual(TEXT("C added"), Obj->IntMap[TEXT("C")], 3);
			if (!TestEqual(TEXT("Two notifications"), Obj->RecordedNotifications.Num(), 2)) return;

			const FRecordedChangeEvent* ValueSetEvt = Obj->RecordedNotifications.FindByPredicate(
				[](const FRecordedChangeEvent& E) { return E.ChangeType == EPropertyChangeType::ValueSet; });
			const FRecordedChangeEvent* AddEvt = Obj->RecordedNotifications.FindByPredicate(
				[](const FRecordedChangeEvent& E) { return E.ChangeType == EPropertyChangeType::ArrayAdd; });
			TestNotNull(TEXT("ValueSet for kept-key A"), ValueSetEvt);
			TestNotNull(TEXT("ArrayAdd for new key C"), AddEvt);
		});

		It(TEXT("emits multiple ValueSets for kept keys plus multiple ArrayAdds for new keys."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);
			Obj->IntMap.Add(TEXT("B"), 2);

			// Change both A and B values AND add C and D in the same call.
			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetNumberField(TEXT("A"), 99);
			MapJson->SetNumberField(TEXT("B"), 88);
			MapJson->SetNumberField(TEXT("C"), 3);
			MapJson->SetNumberField(TEXT("D"), 4);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intMap"), MapJson);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestEqual(TEXT("Map size"), Obj->IntMap.Num(), 4);
			TestEqual(TEXT("A updated"), Obj->IntMap[TEXT("A")], 99);
			TestEqual(TEXT("B updated"), Obj->IntMap[TEXT("B")], 88);
			TestEqual(TEXT("C added"), Obj->IntMap[TEXT("C")], 3);
			TestEqual(TEXT("D added"), Obj->IntMap[TEXT("D")], 4);
			if (!TestEqual(TEXT("Four notifications"), Obj->RecordedNotifications.Num(), 4)) return;

			int32 ValueSetCount = 0;
			int32 ArrayAddCount = 0;
			for (const FRecordedChangeEvent& Evt : Obj->RecordedNotifications)
			{
				TestTrue(TEXT("Has IntMap logical index"), Evt.ElementIndices.Contains(TEXT("IntMap")));
				if (Evt.ChangeType == EPropertyChangeType::ValueSet)
				{
					++ValueSetCount;
				}
				else if (Evt.ChangeType == EPropertyChangeType::ArrayAdd)
				{
					++ArrayAddCount;
				}
			}
			TestEqual(TEXT("Two ValueSets (kept keys A,B)"), ValueSetCount, 2);
			TestEqual(TEXT("Two ArrayAdds (new keys C,D)"), ArrayAddCount, 2);
		});

		It(TEXT("emits ArrayRemove for removed keys plus ValueSet for remaining keys."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);
			Obj->IntMap.Add(TEXT("B"), 2);
			Obj->IntMap.Add(TEXT("C"), 3);

			// Remove "C" AND change "A"'s value.
			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetNumberField(TEXT("A"), 99);
			MapJson->SetNumberField(TEXT("B"), 2);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intMap"), MapJson);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestEqual(TEXT("Map size"), Obj->IntMap.Num(), 2);
			TestEqual(TEXT("A updated"), Obj->IntMap[TEXT("A")], 99);
			TestFalse(TEXT("C removed"), Obj->IntMap.Contains(TEXT("C")));
			if (!TestEqual(TEXT("Two notifications"), Obj->RecordedNotifications.Num(), 2)) return;

			const FRecordedChangeEvent* RemoveEvt = Obj->RecordedNotifications.FindByPredicate(
				[](const FRecordedChangeEvent& E) { return E.ChangeType == EPropertyChangeType::ArrayRemove; });
			const FRecordedChangeEvent* ValueSetEvt = Obj->RecordedNotifications.FindByPredicate(
				[](const FRecordedChangeEvent& E) { return E.ChangeType == EPropertyChangeType::ValueSet; });
			TestNotNull(TEXT("ArrayRemove for removed key C"), RemoveEvt);
			TestNotNull(TEXT("ValueSet for kept-key A"), ValueSetEvt);
		});

		It(TEXT("recurses into struct-valued map entries for kept keys."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FToolsetLibraryInnerStruct A;
			A.InnerItems = {1, 2, 3};
			Obj->StructMap.Add(TEXT("A"), A);

			// Same key, but its struct's InnerItems grows: {1,2,3} → {1,2,3,4}.
			TSharedPtr<FJsonObject> StructJson = MakeShared<FJsonObject>();
			StructJson->SetArrayField(TEXT("innerItems"), TArray<TSharedPtr<FJsonValue>>{
				MakeShared<FJsonValueNumber>(1), MakeShared<FJsonValueNumber>(2),
				MakeShared<FJsonValueNumber>(3), MakeShared<FJsonValueNumber>(4) });
			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetObjectField(TEXT("A"), StructJson);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("structMap"), MapJson);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestEqual(TEXT("InnerItems grew"), Obj->StructMap[TEXT("A")].InnerItems.Num(), 4);
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType ArrayAdd"), Evt.ChangeType, EPropertyChangeType::ArrayAdd);
			TestEqual(TEXT("ActiveProperty"), Evt.ActivePropertyName, FString(TEXT("InnerItems")));
			TestEqual(TEXT("MemberProperty"), Evt.MemberPropertyName, FString(TEXT("StructMap")));
			TestTrue(TEXT("StructMap index present"), Evt.ElementIndices.Contains(TEXT("StructMap")));
			TestEqual(TEXT("InnerItems insertion idx"), Evt.ElementIndices.FindRef(TEXT("InnerItems")), 3);
		});

		It(TEXT("emits per-field events for struct sibling properties."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->StructProp.Name = TEXT("");
			Obj->StructProp.Items = {1, 2, 3};

			TArray<TSharedPtr<FJsonValue>> NewItems = {
				MakeShared<FJsonValueNumber>(1), MakeShared<FJsonValueNumber>(2),
				MakeShared<FJsonValueNumber>(3), MakeShared<FJsonValueNumber>(4) };
			TSharedPtr<FJsonObject> StructJson = MakeShared<FJsonObject>();
			StructJson->SetStringField(TEXT("name"), TEXT("hello"));
			StructJson->SetArrayField(TEXT("items"), NewItems);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("structProp"), StructJson);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestEqual(TEXT("Name set"), Obj->StructProp.Name, FString(TEXT("hello")));
			TestEqual(TEXT("Items size"), Obj->StructProp.Items.Num(), 4);
			TestEqual(TEXT("Two notifications"), Obj->RecordedNotifications.Num(), 2);

			// Events may arrive in any order (TMap iteration is unordered); find by property name.
			const FRecordedChangeEvent* NameEvt = Obj->RecordedNotifications.FindByPredicate(
				[](const FRecordedChangeEvent& E){ return E.ActivePropertyName == TEXT("Name"); });
			const FRecordedChangeEvent* ItemsEvt = Obj->RecordedNotifications.FindByPredicate(
				[](const FRecordedChangeEvent& E){ return E.ActivePropertyName == TEXT("Items"); });

			if (TestNotNull(TEXT("Name event"), NameEvt))
			{
				TestEqual(TEXT("Name ChangeType"), NameEvt->ChangeType, EPropertyChangeType::ValueSet);
				TestEqual(TEXT("Name MemberProperty"), NameEvt->MemberPropertyName, FString(TEXT("StructProp")));
			}
			if (TestNotNull(TEXT("Items event"), ItemsEvt))
			{
				TestEqual(TEXT("Items ChangeType"), ItemsEvt->ChangeType, EPropertyChangeType::ArrayAdd);
				TestEqual(TEXT("Items MemberProperty"), ItemsEvt->MemberPropertyName, FString(TEXT("StructProp")));
				TestEqual(TEXT("Items index"), ItemsEvt->ElementIndices.FindRef(TEXT("Items")), 3);
			}
		});

		It(TEXT("emits ArrayAdd with logical index when adding a map entry."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			// Start from empty so we know the added entry will be at logical index 0.

			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetNumberField(TEXT("OnlyKey"), 42);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intMap"), MapJson);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestTrue(TEXT("Map entry present"), Obj->IntMap.Contains(TEXT("OnlyKey")));
			TestEqual(TEXT("Map value"), Obj->IntMap[TEXT("OnlyKey")], 42);
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType"), Evt.ChangeType, EPropertyChangeType::ArrayAdd);
			TestEqual(TEXT("ActiveProperty"), Evt.ActivePropertyName, FString(TEXT("IntMap")));
			TestEqual(TEXT("LogicalIndex"), Evt.ElementIndices.FindRef(TEXT("IntMap")), 0);
		});

		It(TEXT("emits ArrayRemove with logical index when removing a map entry."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);
			Obj->IntMap.Add(TEXT("B"), 2);

			// Remove "B" by importing a map with only "A".
			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetNumberField(TEXT("A"), 1);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intMap"), MapJson);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestFalse(TEXT("B removed"), Obj->IntMap.Contains(TEXT("B")));
			TestTrue(TEXT("A kept"), Obj->IntMap.Contains(TEXT("A")));
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType"), Evt.ChangeType, EPropertyChangeType::ArrayRemove);
			TestTrue(TEXT("LogicalIndex valid"), Evt.ElementIndices.Contains(TEXT("IntMap")));
		});

		It(TEXT("emits ArrayClear when a map is emptied."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);
			Obj->IntMap.Add(TEXT("B"), 2);

			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intMap"), MakeShared<FJsonObject>());

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestTrue(TEXT("Map empty"), Obj->IntMap.IsEmpty());
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			TestEqual(TEXT("ChangeType"),
				Obj->RecordedNotifications[0].ChangeType, EPropertyChangeType::ArrayClear);
		});

		It(TEXT("emits ArrayAdd with outer and inner indices for nested containers."),
			[this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->OuterArray.AddDefaulted();
			Obj->OuterArray[0].InnerItems = {1, 2, 3};

			TArray<TSharedPtr<FJsonValue>> InnerItems = {
				MakeShared<FJsonValueNumber>(1), MakeShared<FJsonValueNumber>(2),
				MakeShared<FJsonValueNumber>(3), MakeShared<FJsonValueNumber>(4) };
			TSharedPtr<FJsonObject> ElemJson = MakeShared<FJsonObject>();
			ElemJson->SetArrayField(TEXT("innerItems"), InnerItems);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetArrayField(TEXT("outerArray"),
				TArray<TSharedPtr<FJsonValue>>{ MakeShared<FJsonValueObject>(ElemJson) });

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestEqual(TEXT("InnerItems size"), Obj->OuterArray[0].InnerItems.Num(), 4);
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType"), Evt.ChangeType, EPropertyChangeType::ArrayAdd);
			TestEqual(TEXT("ActiveProperty"), Evt.ActivePropertyName, FString(TEXT("InnerItems")));
			TestEqual(TEXT("MemberProperty"), Evt.MemberPropertyName, FString(TEXT("OuterArray")));
			TestEqual(TEXT("OuterArray index"), Evt.ElementIndices.FindRef(TEXT("OuterArray")), 0);
			TestEqual(TEXT("InnerItems index"), Evt.ElementIndices.FindRef(TEXT("InnerItems")), 3);
		});

		// ---------------------------------------------------------------------
		// TSet container (routes through the array path)
		// ---------------------------------------------------------------------

		It(TEXT("emits ArrayAdd when appending to a TSet."), [this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntSet.Append({1, 2, 3});

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intSet"), {1, 2, 3, 4})));

			TestTrue(TEXT("Set contains 4"), Obj->IntSet.Contains(4));
			TestEqual(TEXT("Set size"), Obj->IntSet.Num(), 4);
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType"), Evt.ChangeType, EPropertyChangeType::ArrayAdd);
			TestEqual(TEXT("ActiveProperty"), Evt.ActivePropertyName, FString(TEXT("IntSet")));
		});

		It(TEXT("emits ArrayRemove when removing from a TSet."), [this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntSet.Append({1, 2, 3});

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intSet"), {1, 3})));

			TestFalse(TEXT("2 removed"), Obj->IntSet.Contains(2));
			TestEqual(TEXT("Set size"), Obj->IntSet.Num(), 2);
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;

			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType"), Evt.ChangeType, EPropertyChangeType::ArrayRemove);
			TestEqual(TEXT("ActiveProperty"), Evt.ActivePropertyName, FString(TEXT("IntSet")));
		});

		It(TEXT("emits ArrayClear when a TSet is emptied."), [this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntSet.Append({1, 2, 3});

			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(Obj, ArrayJson(TEXT("intSet"), {})));

			TestTrue(TEXT("Set empty"), Obj->IntSet.IsEmpty());
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;
			TestEqual(TEXT("ChangeType"),
				Obj->RecordedNotifications[0].ChangeType, EPropertyChangeType::ArrayClear);
		});

		// ---------------------------------------------------------------------
		// BypassContainerCheck flag
		// ---------------------------------------------------------------------

		It(TEXT("emits a single ValueSet for an array resize with the BypassContainerCheck flag."),
			[this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};

			TArray<FName> SetNames;
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, ArrayJson(TEXT("intArray"), {1, 2, 3, 4}), SetNames, ESetObjectPropertiesFlags::BypassContainerCheck));

			TestEqual(TEXT("Array value"), Obj->IntArray, TArray<int32>{1, 2, 3, 4});
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;
			TestEqual(TEXT("ChangeType"),
				Obj->RecordedNotifications[0].ChangeType, EPropertyChangeType::ValueSet);
		});

		It(TEXT("emits a single ValueSet for an array shrink with the BypassContainerCheck flag."),
			[this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};

			TArray<FName> SetNames;
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, ArrayJson(TEXT("intArray"), {1}), SetNames, ESetObjectPropertiesFlags::BypassContainerCheck));

			TestEqual(TEXT("Array value"), Obj->IntArray, TArray<int32>{1});
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;
			TestEqual(TEXT("ChangeType"),
				Obj->RecordedNotifications[0].ChangeType, EPropertyChangeType::ValueSet);
		});

		It(TEXT("accepts the compatibility EBypassContainerCheck, Yes meaning the BypassContainerCheck flag."),
			[this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, ArrayJson(TEXT("intArray"), {1, 2, 3, 4}), EBypassContainerCheck::Yes));

			TestEqual(TEXT("Array value"), Obj->IntArray, TArray<int32>{1, 2, 3, 4});
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;
			TestEqual(TEXT("ChangeType"),
				Obj->RecordedNotifications[0].ChangeType, EPropertyChangeType::ValueSet);
		});

		It(TEXT("preserves container diff behavior without the BypassContainerCheck flag."),
			[this, ArrayJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};

			TArray<FName> SetNames;
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, ArrayJson(TEXT("intArray"), {1, 2, 3, 4}), SetNames, ESetObjectPropertiesFlags::None));

			TestEqual(TEXT("Array value"), Obj->IntArray, TArray<int32>{1, 2, 3, 4});
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;
			TestEqual(TEXT("ChangeType"),
				Obj->RecordedNotifications[0].ChangeType, EPropertyChangeType::ArrayAdd);
		});

		// ---------------------------------------------------------------------
		// Struct properties whose ToolsetJson serialization is owned by a
		// registered FToolsetJsonConverter. Field-by-field recursion is wrong
		// for these — the JSON keys don't map to the struct's FProperty layout,
		// so the import must be delegated to the converter via JsonDataToProperty.
		// ---------------------------------------------------------------------

		// Builds {"translation": {x, y, z}, "rotation": {pitch: 0, yaw: 90, roll: 0}} — the JSON form
		// FToolsetTransformConverter understands for FTransform properties. The rotation is a rotator,
		// not the quaternion of FTransform's own Rotation member, so it only imports through the converter.
		auto TransformJson = [](double X, double Y, double Z) -> TSharedPtr<FJsonObject>
		{
			TSharedPtr<FJsonObject> Loc = MakeShared<FJsonObject>();
			Loc->SetNumberField(TEXT("x"), X);
			Loc->SetNumberField(TEXT("y"), Y);
			Loc->SetNumberField(TEXT("z"), Z);
			TSharedPtr<FJsonObject> Xform = MakeShared<FJsonObject>();
			Xform->SetObjectField(TEXT("translation"), Loc);
			TSharedPtr<FJsonObject> Rot = MakeShared<FJsonObject>();
			Rot->SetNumberField(TEXT("pitch"), 0.0);
			Rot->SetNumberField(TEXT("yaw"), 90.0);
			Rot->SetNumberField(TEXT("roll"), 0.0);
			Xform->SetObjectField(TEXT("rotation"), Rot);
			return Xform;
		};

		It(TEXT("delegates to the registered converter for a top-level FTransform property."),
			[this, TransformJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();

			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("transformProp"), TransformJson(10.0, 20.0, 30.0));

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			TestEqual(TEXT("Translation"), Obj->TransformProp.GetTranslation(), FVector(10.0, 20.0, 30.0));
			TestTrue(TEXT("Rotation"), Obj->TransformProp.Rotator().Equals(FRotator(0.0, 90.0, 0.0), UE_KINDA_SMALL_NUMBER));
			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;
			TestEqual(TEXT("ChangeType"),
				Obj->RecordedNotifications[0].ChangeType, EPropertyChangeType::ValueSet);
			TestEqual(TEXT("ActiveProperty"),
				Obj->RecordedNotifications[0].ActivePropertyName, FString(TEXT("TransformProp")));
		});

		// Regression test for the silent failure on struct arrays whose element
		// type has a registered ToolsetJson converter. Pre-fix, HandleContainerElement
		// unconditionally recursed into the element via ImportStructFieldsWithNotify,
		// which walked FTransform's native members: the translation imports that way, but the
		// rotator-shaped rotation does not fit the quaternion member, so the write silently
		// no-op'd for it while SetObjectProperties still returned true.
		It(TEXT("delegates to the registered converter for FTransform array elements."),
			[this, TransformJson]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->TransformArray.AddDefaulted();

			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetArrayField(TEXT("transformArray"),
				TArray<TSharedPtr<FJsonValue>>{
					MakeShared<FJsonValueObject>(TransformJson(1.0, 2.0, 3.0)) });

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));

			if (!TestEqual(TEXT("Array size"), Obj->TransformArray.Num(), 1)) return;
			TestEqual(TEXT("Element translation"),
				Obj->TransformArray[0].GetTranslation(), FVector(1.0, 2.0, 3.0));
			TestTrue(TEXT("Element rotation"),
				Obj->TransformArray[0].Rotator().Equals(FRotator(0.0, 90.0, 0.0), UE_KINDA_SMALL_NUMBER));

			if (!TestEqual(TEXT("One notification"), Obj->RecordedNotifications.Num(), 1)) return;
			const FRecordedChangeEvent& Evt = Obj->RecordedNotifications[0];
			TestEqual(TEXT("ChangeType"), Evt.ChangeType, EPropertyChangeType::ValueSet);
			TestEqual(TEXT("MemberProperty"), Evt.MemberPropertyName, FString(TEXT("TransformArray")));
			TestEqual(TEXT("TransformArray index"),
				Evt.ElementIndices.FindRef(TEXT("TransformArray")), 0);
		});

		It(TEXT("reports unmatched keys when struct array element JSON has no matching field."),
			[this]()
		{
			// An array element struct whose JSON has zero matching fields falls through to the
			// element ValueSet path, where the converter reports the unmatched key with the
			// element-indexed dotted path.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->OuterArray.AddDefaulted();
			Obj->OuterArray[0].InnerItems = {1, 2, 3};

			// JSON key "unknownField" matches no FProperty on FToolsetLibraryInnerStruct.
			TSharedPtr<FJsonObject> ElemJson = MakeShared<FJsonObject>();
			ElemJson->SetNumberField(TEXT("unknownField"), 42);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetArrayField(TEXT("outerArray"),
				TArray<TSharedPtr<FJsonValue>>{ MakeShared<FJsonValueObject>(ElemJson) });

			AddExpectedErrorPlain(TEXT("OuterArray[0].unknownField"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Obj, UE::ToolsetRegistry::Internal::JsonToString(Root.ToSharedRef())));
			});
			TestTrue(TEXT("Dotted path includes element index and unknown key"),
				ExceptionHandler.GetException().Contains(TEXT("OuterArray[0].unknownField")));
		});
	});

	Describe(TEXT("SetObjectProperties declared bounds"), [this]()
	{
		// Runs one SetObjectProperties call under an exception handler and returns the error it raised, empty when none.
		auto SetAndCaptureError = [](UObject* Object, const TCHAR* PropertiesJson, bool& bOutSet) -> FString
		{
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object, PropertiesJson, &bOutSet]()
			{
				bOutSet = UToolsetLibrary::SetObjectProperties(Object, PropertiesJson);
			});
			return ExceptionHandler.GetException();
		};

		It(TEXT("refuses an integer past its ClampMax and leaves the value unchanged"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			bool bSet = true;
			const FString Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedInt": 42})json"), bSet);
			TestFalse(TEXT("Set reports failure"), bSet);
			TestEqual(TEXT("Value unchanged"), Object->BoundedInt, 5);
			TestTrue(TEXT("Error names both bounds and the value"), Error.Contains(TEXT("takes an integer from 0 to 10, got 42")));
		});

		It(TEXT("refuses an integer below its ClampMin"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			bool bSet = true;
			const FString Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedInt": -1})json"), bSet);
			TestFalse(TEXT("Set reports failure"), bSet);
			TestEqual(TEXT("Value unchanged"), Object->BoundedInt, 5);
			TestTrue(TEXT("Error names both bounds and the value"), Error.Contains(TEXT("takes an integer from 0 to 10, got -1")));
		});

		It(TEXT("refuses a TArray element past the array's ClampMax"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			Object->BoundedIntArray = { 1, 2 };
			bool bSet = true;
			const FString Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedIntArray": [3, 42]})json"), bSet);
			TestFalse(TEXT("Set reports failure"), bSet);
			TestFalse(TEXT("Out-of-range element not written"), Object->BoundedIntArray.Contains(42));
			TestTrue(TEXT("Error names the bounds and the value"), Error.Contains(TEXT("takes an integer from 0 to 10, got 42")));
		});

		It(TEXT("refuses a TSet element longer than the set's MaxLength"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			bool bSet = true;
			const FString Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedStringSet": ["short", "much too long"]})json"), bSet);
			TestFalse(TEXT("Set reports failure"), bSet);
			TestFalse(TEXT("Over-long element not written"), Object->BoundedStringSet.Contains(TEXT("much too long")));
			TestTrue(TEXT("Error names the length limit"), Error.Contains(TEXT("takes at most 8 characters")));
		});

		It(TEXT("writes TArray and TSet elements inside their bounds"), [this]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			TestTrue(TEXT("Array set"), UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"BoundedIntArray": [0, 10]})json")));
			TestTrue(TEXT("Array written"), Object->BoundedIntArray == TArray<int32>{ 0, 10 });
			TestTrue(TEXT("Set set"), UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"BoundedStringSet": ["short"]})json")));
			TestTrue(TEXT("Set written"), Object->BoundedStringSet.Contains(TEXT("short")));
		});

		It(TEXT("takes the bounds themselves"), [this]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			TestTrue(TEXT("Set at max"), UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"BoundedInt": 10})json")));
			TestEqual(TEXT("Max written"), Object->BoundedInt, 10);
			TestTrue(TEXT("Set at min"), UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"BoundedInt": 0})json")));
			TestEqual(TEXT("Min written"), Object->BoundedInt, 0);
		});

		It(TEXT("checks a numeric string against the bounds as well"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			bool bSet = true;
			const FString Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedInt": "42"})json"), bSet);
			TestFalse(TEXT("Set reports failure"), bSet);
			TestEqual(TEXT("Value unchanged"), Object->BoundedInt, 5);
			TestTrue(TEXT("Error names the value"), Error.Contains(TEXT("got 42")));
		});

		It(TEXT("refuses a number below a lone ClampMin and above a lone ClampMax"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			bool bSet = true;
			FString Error = SetAndCaptureError(Object, TEXT(R"json({"MinOnlyFloat": 0.25})json"), bSet);
			TestFalse(TEXT("Below min reports failure"), bSet);
			TestEqual(TEXT("Float unchanged"), Object->MinOnlyFloat, 1.0f);
			TestTrue(TEXT("Error names the minimum"), Error.Contains(TEXT("takes a number of at least 0.5, got 0.25")));

			Error = SetAndCaptureError(Object, TEXT(R"json({"MaxOnlyDouble": 101})json"), bSet);
			TestFalse(TEXT("Above max reports failure"), bSet);
			TestEqual(TEXT("Double unchanged"), Object->MaxOnlyDouble, 1.0);
			TestTrue(TEXT("Error names the maximum"), Error.Contains(TEXT("takes a number of at most 100, got 101")));

			TestTrue(TEXT("Within a lone bound"), UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"MinOnlyFloat": 0.5, "MaxOnlyDouble": -5})json")));
			TestEqual(TEXT("Float written"), Object->MinOnlyFloat, 0.5f);
			TestEqual(TEXT("Double written"), Object->MaxOnlyDouble, -5.0);
		});

		It(TEXT("takes a float read back at its decimal maximum, which the property stores as a slightly larger float"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			TestTrue(TEXT("Set at max"), UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"DecimalMaxFloat": 0.1})json")));
			TestEqual(TEXT("Max written"), Object->DecimalMaxFloat, 0.1f);

			const FString ReadBack = UToolsetLibrary::GetObjectProperties(Object, { TEXT("DecimalMaxFloat") });
			TestTrue(TEXT("Set the value read back"), UToolsetLibrary::SetObjectProperties(Object, ReadBack));
			TestEqual(TEXT("Still at max"), Object->DecimalMaxFloat, 0.1f);

			bool bSet = true;
			const FString Error = SetAndCaptureError(Object, TEXT(R"json({"DecimalMaxFloat": 0.11})json"), bSet);
			TestFalse(TEXT("Past the maximum still reports failure"), bSet);
			TestTrue(TEXT("Error names the maximum"), Error.Contains(TEXT("takes a number of at most 0.1, got 0.11")));
		});

		It(TEXT("refuses a string, or a number stored as text, longer than its MaxLength and takes one at the limit"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			bool bSet = true;
			FString Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedString": "twelve chars"})json"), bSet);
			TestFalse(TEXT("Set reports failure"), bSet);
			TestTrue(TEXT("Value unchanged"), Object->BoundedString.IsEmpty());
			TestTrue(TEXT("Error names the limit and the length"), Error.Contains(TEXT("takes at most 8 characters, got 12")));

			Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedString": 123456789})json"), bSet);
			TestFalse(TEXT("A number stored as text past the limit reports failure"), bSet);
			TestTrue(TEXT("Value still unchanged"), Object->BoundedString.IsEmpty());
			TestTrue(TEXT("Error measures the number's text"), Error.Contains(TEXT("got 9")));

			TestTrue(TEXT("Set at limit"), UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"BoundedString": "eight ch"})json")));
			TestEqual(TEXT("Written"), Object->BoundedString, FString(TEXT("eight ch")));
		});

		It(TEXT("measures a text on what it displays, whether given plain, as a literal or as an object keyed by culture"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			bool bSet = true;
			FString Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedText": "twelve chars"})json"), bSet);
			TestFalse(TEXT("Plain text past the limit reports failure"), bSet);
			TestTrue(TEXT("Text unchanged"), Object->BoundedText.IsEmpty());
			TestTrue(TEXT("Error names the length"), Error.Contains(TEXT("takes at most 8 characters, got 12")));

			Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedText": "NSLOCTEXT(\"Test\", \"Key\", \"twelve chars\")"})json"), bSet);
			TestFalse(TEXT("Literal past the limit reports failure"), bSet);
			TestTrue(TEXT("Error measures the displayed text, not the literal"), Error.Contains(TEXT("got 12")));

			const FString Culture = FInternationalization::Get().GetCurrentCulture()->GetName();
			Error = SetAndCaptureError(Object, *FString::Printf(TEXT(R"json({"BoundedText": {"%s": "twelve chars"}})json"), *Culture), bSet);
			TestFalse(TEXT("Culture-keyed object past the limit reports failure"), bSet);
			TestTrue(TEXT("Text still unchanged"), Object->BoundedText.IsEmpty());
			TestTrue(TEXT("Error measures the culture's text"), Error.Contains(TEXT("got 12")));

			TestTrue(TEXT("Literal at the limit"), UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"BoundedText": "NSLOCTEXT(\"Test\", \"Key\", \"eight ch\")"})json")));
			TestEqual(TEXT("Displayed text written"), Object->BoundedText.ToString(), FString(TEXT("eight ch")));

			TestTrue(TEXT("Culture-keyed object at the limit"), UToolsetLibrary::SetObjectProperties(Object, FString::Printf(TEXT(R"json({"BoundedText": {"%s": "eight cu"}})json"), *Culture)));
			TestEqual(TEXT("Culture's text written"), Object->BoundedText.ToString(), FString(TEXT("eight cu")));
		});

		It(TEXT("applies the other values of a call whose bounded value was refused"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			bool bSet = true;
			SetAndCaptureError(Object, TEXT(R"json({"BoundedInt": 42, "UnboundedInt": 7})json"), bSet);
			TestFalse(TEXT("Set reports the refusal"), bSet);
			TestEqual(TEXT("Bounded value unchanged"), Object->BoundedInt, 5);
			TestEqual(TEXT("Unbounded value written"), Object->UnboundedInt, 7);
		});

		It(TEXT("skips a live value outside its bounds that is written back unchanged, and still refuses a different one"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			Object->BoundedInt = 42;
			TestTrue(TEXT("Writing the live value back succeeds"), UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"BoundedInt": 42})json")));
			TestEqual(TEXT("Live value kept"), Object->BoundedInt, 42);

			bool bSet = true;
			const FString Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedInt": 43})json"), bSet);
			TestFalse(TEXT("A different value past the bounds reports failure"), bSet);
			TestEqual(TEXT("Live value still kept"), Object->BoundedInt, 42);
			TestTrue(TEXT("Error names the refused value"), Error.Contains(TEXT("got 43")));
		});

		It(TEXT("takes an array holding an out-of-range element when it is written back unchanged, and refuses one that has changed"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			Object->BoundedInts = { 1, 42 };
			TestTrue(TEXT("Writing the live array back succeeds"), UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"BoundedInts": [1, 42]})json")));
			TestEqual(TEXT("Live array kept"), Object->BoundedInts, TArray<int32>({ 1, 42 }));

			// The array is taken whole or refused whole: adding a valid element does not excuse the element already out of range.
			bool bSet = true;
			FString Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedInts": [1, 42, 3]})json"), bSet);
			TestFalse(TEXT("Appending a valid element reports failure"), bSet);
			TestEqual(TEXT("Live array still kept"), Object->BoundedInts, TArray<int32>({ 1, 42 }));
			TestTrue(TEXT("Error names the element already out of range"), Error.Contains(TEXT("BoundedInts[1]")) && Error.Contains(TEXT("got 42")));

			Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedInts": [1, 43]})json"), bSet);
			TestFalse(TEXT("Changing the element to another bad value reports failure"), bSet);
			TestEqual(TEXT("Live array kept again"), Object->BoundedInts, TArray<int32>({ 1, 42 }));
			TestTrue(TEXT("Error names the refused value"), Error.Contains(TEXT("got 43")));

			TestTrue(TEXT("Correcting the element, without changing the size, succeeds"), UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"BoundedInts": [1, 2]})json")));
			TestEqual(TEXT("Array written"), Object->BoundedInts, TArray<int32>({ 1, 2 }));
		});

		It(TEXT("checks the shape of a value before its bounds"), [this, SetAndCaptureError]()
		{
			UToolsetBoundsTestObject* Object = NewObject<UToolsetBoundsTestObject>();
			bool bSet = true;
			FString Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedInt": "abc"})json"), bSet);
			TestFalse(TEXT("Text reports failure"), bSet);
			TestTrue(TEXT("Error is the shape one"), Error.Contains(TEXT("expects an integer")));

			Error = SetAndCaptureError(Object, TEXT(R"json({"BoundedInt": true})json"), bSet);
			TestFalse(TEXT("Boolean reports failure"), bSet);
			TestTrue(TEXT("Error is the shape one"), Error.Contains(TEXT("expects an integer")));
			TestEqual(TEXT("Value unchanged"), Object->BoundedInt, 5);
		});
	});

	Describe(TEXT("SetObjectProperties block list"), [this]()
	{
		// RAII helper: swaps the configured block lists for the duration of a test
		// and restores them on scope exit so individual tests can't leak into each other.
		struct FScopedBlockLists
		{
			TArray<FString> SavedClasses;
			TArray<FString> SavedProperties;

			FScopedBlockLists(TArray<FString> Classes, TArray<FString> Properties)
			{
				UToolsetRegistrySettings* Mutable = GetMutableDefault<UToolsetRegistrySettings>();
				SavedClasses = MoveTemp(Mutable->SetObjectPropertiesBlockedClasses);
				SavedProperties = MoveTemp(Mutable->SetObjectPropertiesBlockedProperties);
				Mutable->SetObjectPropertiesBlockedClasses = MoveTemp(Classes);
				Mutable->SetObjectPropertiesBlockedProperties = MoveTemp(Properties);
			}

			~FScopedBlockLists()
			{
				UToolsetRegistrySettings* Mutable = GetMutableDefault<UToolsetRegistrySettings>();
				Mutable->SetObjectPropertiesBlockedClasses = MoveTemp(SavedClasses);
				Mutable->SetObjectPropertiesBlockedProperties = MoveTemp(SavedProperties);
			}
		};

		It(TEXT("matches a case-sensitive regex entry whatever casing the caller writes."), [this]()
		{
			// A plain block entry compiles to "(?i)\Q...\E", so casing never mattered for one. A
			// "/regex/" entry is compiled as written and matches case-sensitively, so composing the
			// subject from the caller's key let them resolve the property - resolution ignores case -
			// while missing the pattern. The subject is the property's wire name for that reason.
			FScopedBlockLists Guard({}, {TEXT("/ToolsetContainerTestObject\\.intMap/")});

			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[&]()
				{
					TestFalse(TEXT("SetProp returns false"),
						UToolsetLibrary::SetObjectProperties(
							Obj, TEXT(R"json({"INTMAP": {"a": 1}})json")));
				});
			TestTrue(TEXT("reported as blocked"),
				ExceptionHandler.GetException().Contains(
					TEXT("SetObjectPropertiesBlockedProperties")));
			TestEqual(TEXT("map unchanged"), Obj->IntMap.Num(), 0);
		});

		It(TEXT("rejects the call when the leaf class is on the block list."), [this]()
		{
			FScopedBlockLists Guard({TEXT("ToolsetJsonTestObject")}, {});

			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetBoolField(TEXT("visibleProperty"), true);

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[&]()
				{
					TestFalse(TEXT("SetProp returns false"),
						UToolsetLibrary::SetObjectProperties(
							TestObject, JsonToString(JsonObject.ToSharedRef())));
				});
			TestFalse(TEXT("Property not modified"), TestObject->VisibleProperty);
			TestNotEqual(TEXT("Raised error"), *ExceptionHandler.GetException(), TEXT(""));
		});

		It(TEXT("rejects the call when a parent class is on the block list."), [this]()
		{
			// Anchored regex matches UObject's GetName() ("Object") but not the leaf
			// class name "ToolsetJsonTestObject" — proves the inheritance walk runs.
			FScopedBlockLists Guard({TEXT("/^Object$/")}, {});

			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetBoolField(TEXT("visibleProperty"), true);

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[&]()
				{
					TestFalse(TEXT("SetProp returns false"),
						UToolsetLibrary::SetObjectProperties(
							TestObject, JsonToString(JsonObject.ToSharedRef())));
				});
			TestFalse(TEXT("Property not modified"), TestObject->VisibleProperty);
		});

		It(TEXT("skips a single property when ClassName.PropertyName is blocked."), [this]()
		{
			FScopedBlockLists Guard({}, {TEXT("ToolsetContainerTestObject.IntArray")});

			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};
			Obj->IntMap = {};

			TArray<TSharedPtr<FJsonValue>> ArrayItems;
			ArrayItems.Add(MakeShared<FJsonValueNumber>(9));
			TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
			MapJson->SetNumberField(TEXT("a"), 1);

			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetArrayField(TEXT("intArray"), ArrayItems);
			Root->SetObjectField(TEXT("intMap"), MapJson);

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[&]()
				{
					TestFalse(TEXT("SetProp returns false (partial failure)"),
						UToolsetLibrary::SetObjectProperties(
							Obj, JsonToString(Root.ToSharedRef())));
				});
			TestEqual(TEXT("Blocked property unchanged"), Obj->IntArray, TArray<int32>{1, 2, 3});
			TestEqual(TEXT("Unblocked property written"), Obj->IntMap.FindRef(TEXT("a")), 1);
		});

		It(TEXT("matches property patterns as case-insensitive substrings."), [this]()
		{
			// Bare pattern is matched as a case-insensitive substring against
			// "ClassName.PropertyName" — confirms the composed-string match path.
			FScopedBlockLists Guard({}, {TEXT(".visibleproperty")});

			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetBoolField(TEXT("visibleProperty"), true);

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[&]()
				{
					TestFalse(TEXT("SetProp returns false"),
						UToolsetLibrary::SetObjectProperties(
							TestObject, JsonToString(JsonObject.ToSharedRef())));
				});
			TestFalse(TEXT("Property not modified"), TestObject->VisibleProperty);
		});

		It(TEXT("blocks a subscripted key without disclosing the container's contents."), [this]()
		{
			// The subscripted-key loop resolves the path itself, so a block-list check placed after
			// that resolve never runs for a key whose subscript misses: the caller gets the map's
			// real keys back for a property the block list forbids them to write at all. The bare
			// sibling key {"intMap": ...} discloses nothing, and neither may this.
			FScopedBlockLists Guard({}, {TEXT("ToolsetContainerTestObject.IntMap")});

			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("Alpha"), 1);

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[&]()
				{
					TestFalse(TEXT("SetProp returns false"),
						UToolsetLibrary::SetObjectProperties(
							Obj, TEXT(R"json({"IntMap[\"zzz\"]": 5})json")));
				});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("reported as blocked"),
				Exception.Contains(TEXT("SetObjectPropertiesBlockedProperties")));
			TestFalse(TEXT("does not disclose that the key list was consulted"),
				Exception.Contains(TEXT("keys are:")));
			TestFalse(TEXT("does not disclose a real key"), Exception.Contains(TEXT("Alpha")));
			TestEqual(TEXT("map unchanged"), Obj->IntMap.Num(), 1);
		});

		It(TEXT("allows writes when block lists are empty."), [this]()
		{
			FScopedBlockLists Guard({}, {});

			UToolsetJsonTestObject* TestObject = NewObject<UToolsetJsonTestObject>();
			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetBoolField(TEXT("visibleProperty"), true);

			TestTrue(TEXT("SetProp"), UToolsetLibrary::SetObjectProperties(
				TestObject, JsonToString(JsonObject.ToSharedRef())));
			TestTrue(TEXT("Property written"), TestObject->VisibleProperty);
		});
	});

	Describe(TEXT("SetObjectProperties child actor policy"), [this]()
	{
		// RAII helper: drives cac.ExperimentalAllowPerInstanceChildActorProperties for the
		// duration of a test and restores it on scope exit so tests can't leak into each other.
		struct FScopedPerInstanceChildActorCVar
		{
			IConsoleVariable* Variable = nullptr;
			int32 SavedValue = 0;

			explicit FScopedPerInstanceChildActorCVar(int32 NewValue)
			{
				Variable = IConsoleManager::Get().FindConsoleVariable(
					TEXT("cac.ExperimentalAllowPerInstanceChildActorProperties"));
				if (Variable)
				{
					SavedValue = Variable->GetInt();
					Variable->Set(NewValue, ECVF_SetByCode);
				}
			}

			~FScopedPerInstanceChildActorCVar()
			{
				if (Variable)
				{
					Variable->Set(SavedValue, ECVF_SetByCode);
				}
			}
		};

		// Sets ParentComponent through OverrideParentComponent rather than driving the real child
		// actor spawn, which has early-outs a fixture should not depend on. The component is
		// added as an instance component because ParentComponent is weak.
		struct FChildActorFixture
		{
			UWorld* World = nullptr;
			AActor* Holder = nullptr;
			UChildActorComponent* ParentComponent = nullptr;
			AActor* ChildActor = nullptr;

			FChildActorFixture()
			{
				World = UWorld::CreateWorld(EWorldType::Editor, false);
				Holder = World->SpawnActor<AActor>();
				ParentComponent = NewObject<UChildActorComponent>(Holder);
				Holder->AddInstanceComponent(ParentComponent);

				FActorSpawnParameters SpawnParameters;
				SpawnParameters.OverrideParentComponent = ParentComponent;
				ChildActor = World->SpawnActor<AActor>(
					AActor::StaticClass(), FTransform::Identity, SpawnParameters);
			}

			~FChildActorFixture()
			{
				World->DestroyWorld(false);
				World->RemoveFromRoot();
			}
		};

		It(TEXT("blocks a child actor instance when per-instance editing is disabled."), [this]()
		{
			const FScopedPerInstanceChildActorCVar CVar(0);
			FChildActorFixture Fixture;

			TestTrue(TEXT("Child actor recognised"), Fixture.ChildActor->IsChildActor());
			TestTrue(TEXT("Blocked"),
				IsPerInstanceChildActorEditingBlocked(Fixture.ChildActor));
		});

		It(TEXT("allows a child actor instance when per-instance editing is enabled."), [this]()
		{
			const FScopedPerInstanceChildActorCVar CVar(1);
			FChildActorFixture Fixture;

			TestFalse(TEXT("Not blocked"),
				IsPerInstanceChildActorEditingBlocked(Fixture.ChildActor));
		});

		It(TEXT("blocks a component owned by a child actor when per-instance editing is disabled."), [this]()
		{
			const FScopedPerInstanceChildActorCVar CVar(0);
			FChildActorFixture Fixture;

			// USceneComponent rather than UActorComponent, which is abstract.
			USceneComponent* OwnedComponent = NewObject<USceneComponent>(Fixture.ChildActor);
			Fixture.ChildActor->AddInstanceComponent(OwnedComponent);

			TestTrue(TEXT("Blocked through the owning actor"),
				IsPerInstanceChildActorEditingBlocked(OwnedComponent));
		});

		It(TEXT("allows an actor that is not a child actor."), [this]()
		{
			const FScopedPerInstanceChildActorCVar CVar(0);
			FChildActorFixture Fixture;

			TestFalse(TEXT("Holder is not a child actor"), Fixture.Holder->IsChildActor());
			TestFalse(TEXT("Not blocked"),
				IsPerInstanceChildActorEditingBlocked(Fixture.Holder));
		});

		It(TEXT("allows an object that is not an actor or component."), [this]()
		{
			const FScopedPerInstanceChildActorCVar CVar(0);

			TestFalse(TEXT("Not blocked"),
				IsPerInstanceChildActorEditingBlocked(NewObject<UToolsetJsonTestObject>()));
		});

		// No end-to-end counterpart with the CVar enabled: that write crashes the editor, which
		// is the bug being fixed. The enabled case is covered against the predicate above.
		It(TEXT("rejects SetObjectProperties on a child actor instance and writes nothing."), [this]()
		{
			const FScopedPerInstanceChildActorCVar CVar(0);
			FChildActorFixture Fixture;
			const FString ChildActorPath = Fixture.ChildActor->GetPathName();

			TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
			JsonObject->SetBoolField(TEXT("bCanBeDamaged"), false);
			const FString PropertiesJson = JsonToString(JsonObject.ToSharedRef());

			// Same payload on the non-child Holder first: without it, the unchanged-value check
			// below would also pass for a payload that never writes anything.
			TestTrue(TEXT("Payload writes on a non-child actor"),
				UToolsetLibrary::SetObjectProperties(Fixture.Holder, PropertiesJson));
			TestFalse(TEXT("Holder was written"), Fixture.Holder->CanBeDamaged());

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[this, &Fixture, &PropertiesJson]()
				{
					TestFalse(TEXT("SetProp returns false"),
						UToolsetLibrary::SetObjectProperties(Fixture.ChildActor, PropertiesJson));
				});

			TestTrue(TEXT("Child actor was not written"), Fixture.ChildActor->CanBeDamaged());

			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("Names the CVar that gates the write"),
				Exception.Contains(TEXT("cac.ExperimentalAllowPerInstanceChildActorProperties")));
			TestTrue(TEXT("Points at the ChildActorTemplate"),
				Exception.Contains(TEXT("ChildActorTemplate")));
			TestTrue(TEXT("Names the object"), Exception.Contains(ChildActorPath));
		});
	});

	Describe(TEXT("GetDerivedClasses"), [this]()
	{
		It(TEXT("gets subclasses of a class."), [this]()
		{
			TArray<FSoftClassPath> Subclasses = UToolsetLibrary::GetDerivedClasses(
				UToolsetDefinition::StaticClass());
			TestTrue("Subclass", Subclasses.Contains(FSoftClassPath(UFakeToolset::StaticClass())));

			// GetDerivedClasses walks the class hierarchy, so an interface-only toolset is
			// invisible to it by construction. Assert the gap rather than leave it implied.
			TestFalse("InterfaceOnlyAbsentFromDerived",
				Subclasses.Contains(FSoftClassPath(UInterfaceOnlyToolset::StaticClass())));
			TestTrue("InterfaceOnlyImplementsInterface",
				UInterfaceOnlyToolset::StaticClass()->ImplementsInterface(
					UToolsetProvider::StaticClass()));
		});

		It(TEXT("raises error with null object."), [this]()
		{
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[this]()
				{
					TArray<FSoftClassPath> DerivedClasses = UToolsetLibrary::GetDerivedClasses(nullptr);
					TestTrue(TEXT("No classes"), DerivedClasses.IsEmpty());
				});
			TestNotEqual(TEXT("Raised error"), *ExceptionHandler.GetException(), TEXT(""));
		});

		It(TEXT("raises error with destroyed class."), [this]()
		{
			UBlueprint* Blueprint = CreateTransientTestBlueprint(TEXT("ToolsetLibraryDestroyedClass"));
			UClass* GeneratedClass = Blueprint ? Blueprint->GeneratedClass.Get() : nullptr;
			if (!TestNotNull(TEXT("GeneratedClass"), GeneratedClass) || !GeneratedClass)
			{
				return;
			}
			const FString ClassPath = GeneratedClass->GetPathName();

			// The Blueprint still references the class, so leaving it garbage would let the next
			// collection reclaim a class a live object points at. Clearing RF_Standalone lets both go.
			ON_SCOPE_EXIT
			{
				GeneratedClass->ClearGarbage();
				Blueprint->ClearFlags(RF_Standalone);
			};

			GeneratedClass->MarkAsGarbage();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[this, GeneratedClass]()
				{
					TArray<FSoftClassPath> DerivedClasses =
						UToolsetLibrary::GetDerivedClasses(GeneratedClass);
					TestTrue(TEXT("No classes"), DerivedClasses.IsEmpty());
				});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("Reports the class as destroyed"), Exception.Contains(TEXT("has been destroyed")));
			TestTrue(TEXT("Names the class"), Exception.Contains(ClassPath));
		});
	});

	Describe(TEXT("GetDerivedStructs"), [this]()
	{
		It(TEXT("gets substructs of a struct."), [this]()
		{
			TArray<UScriptStruct*> Substructs = UToolsetLibrary::GetDerivedStructs(
				FAnimNode_Base::StaticStruct());
			TestTrue("Subclass", Substructs.Contains(FAnimNode_Root::StaticStruct()));
		});

		It(TEXT("raises error with null object."), [this]()
		{
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[this]()
				{
					TArray<UScriptStruct*> DerivedStructs =
						UToolsetLibrary::GetDerivedStructs(nullptr);
					TestTrue(TEXT("No structs"), DerivedStructs.IsEmpty());
				});
			TestNotEqual(TEXT("Raised error"), *ExceptionHandler.GetException(), TEXT(""));
		});

		It(TEXT("raises error with destroyed struct."), [this]()
		{
			UUserDefinedStruct* Struct = NewObject<UUserDefinedStruct>(GetTransientPackage());
			const FString StructPath = Struct->GetPathName();
			Struct->MarkAsGarbage();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[this, Struct]()
				{
					TArray<UScriptStruct*> DerivedStructs =
						UToolsetLibrary::GetDerivedStructs(Struct);
					TestTrue(TEXT("No structs"), DerivedStructs.IsEmpty());
				});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("Reports the struct as destroyed"), Exception.Contains(TEXT("has been destroyed")));
			TestTrue(TEXT("Names the struct"), Exception.Contains(StructPath));
		});
	});

	Describe(TEXT("IsClassAllowed"), [this]()
	{
		It(TEXT("rejects a destroyed class."), [this]()
		{
			// Only the destroyed case is asserted: a host that registers a global class viewer
			// filter can legitimately disallow a live class too, so a baseline would be ambient.
			// Same name prefix as the GetDerivedClasses fixture on purpose: two calls in one process is
			// what a fixed name would have collided on.
			UBlueprint* Blueprint = CreateTransientTestBlueprint(TEXT("ToolsetLibraryDestroyedClass"));
			UClass* GeneratedClass = Blueprint ? Blueprint->GeneratedClass.Get() : nullptr;
			if (!TestNotNull(TEXT("GeneratedClass"), GeneratedClass) || !GeneratedClass)
			{
				return;
			}

			ON_SCOPE_EXIT
			{
				GeneratedClass->ClearGarbage();
				Blueprint->ClearFlags(RF_Standalone);
			};

			GeneratedClass->MarkAsGarbage();
			bool bAllowed = true;
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn(
				[&bAllowed, GeneratedClass]()
				{
					bAllowed = UToolsetLibrary::IsClassAllowed(GeneratedClass);
				});
			TestFalse(TEXT("Destroyed class not allowed"), bAllowed);
			// Callers filter lists with this over entries that can be null, so it has to stay quiet
			// rather than raise once per entry.
			TestEqual(TEXT("Raises nothing"), ExceptionHandler.GetException(), FString());
		});
	});

	Describe(TEXT("SetObjectProperties access + messaging"), [this]()
	{
		It(TEXT("rejects a property disabled by EditCondition and names the condition"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("rejected"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"gatedByBool\": 7}")));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("EditCondition named in: %s"), *Msg), Msg.Contains(TEXT("EditCondition")));
			TestEqual(TEXT("value unchanged"), Obj->GatedByBool, 0);
		});

		It(TEXT("allows the same property once its EditCondition is satisfied"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = true;
			TestTrue(TEXT("accepted"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"gatedByBool\": 7}")));
			TestEqual(TEXT("value written"), Obj->GatedByBool, 7);
		});

		It(TEXT("gates on the state before the call, so a gated property and the value that enables it are refused in either order"), [this]()
		{
			for (const TCHAR* Payload : { TEXT("{\"gatedByBool\": 7, \"gatedByCanEditChange\": 5, \"bGateEnabled\": true}"), TEXT("{\"bGateEnabled\": true, \"gatedByBool\": 7, \"gatedByCanEditChange\": 5}") })
			{
				UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
				Obj->bGateEnabled = false;
				FToolCallExceptionHandler ExceptionHandler;
				ExceptionHandler.CaptureErrorsIn([&]()
				{
					TestFalse(FString::Printf(TEXT("rejected: %s"), Payload), UToolsetLibrary::SetObjectProperties(Obj, Payload));
				});
				const FString Msg = ExceptionHandler.GetException();
				TestTrue(FString::Printf(TEXT("earlier call suggested in: %s"), *Msg), Msg.Contains(TEXT("in an earlier call")));
				TestTrue(TEXT("gate written"), Obj->bGateEnabled);
				TestEqual(TEXT("EditCondition-gated value unchanged"), Obj->GatedByBool, 0);
				TestEqual(TEXT("CanEditChange-gated value unchanged"), Obj->GatedByCanEditChange, 0);
			}
		});

		It(TEXT("accepts a gated property in a call after the one that enabled it"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			TestTrue(TEXT("gate accepted"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"bGateEnabled\": true}")));
			TestTrue(TEXT("gated values accepted"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"gatedByBool\": 7, \"gatedByCanEditChange\": 5}")));
			TestEqual(TEXT("EditCondition-gated value written"), Obj->GatedByBool, 7);
			TestEqual(TEXT("CanEditChange-gated value written"), Obj->GatedByCanEditChange, 5);
		});

		It(TEXT("accepts an unchanged value for a property its EditCondition disables, so a read can be written back"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			const FString Current = UToolsetLibrary::GetObjectProperties(Obj, { TEXT("gatedByBool"), TEXT("bGateEnabled") });
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestTrue(TEXT("accepted"), UToolsetLibrary::SetObjectProperties(Obj, Current));
			});
			TestEqual(TEXT("raises nothing"), ExceptionHandler.GetException(), FString());
			TestEqual(TEXT("value unchanged"), Obj->GatedByBool, 0);
		});

		It(TEXT("lists an unchanged EditCondition-disabled key in OutSetPropertyNames"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			TArray<FName> SetNames;
			TestTrue(TEXT("accepted"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"gatedByBool\": 0}"), SetNames));
			TestTrue(TEXT("key reported as set"), SetNames.Contains(GET_MEMBER_NAME_CHECKED(UToolsetEditCondTestObject, GatedByBool)));
		});

		It(TEXT("refuses an unchanged EditCondition-disabled value when asked to pin it on an object that tracks overrides, naming the gate"), [this]()
		{
			// Accepted unwritten, a pin would claim a record the gate forbids. An object that tracks nothing has no record to claim.
			UToolsetEditCondTestObject* Untracked = NewObject<UToolsetEditCondTestObject>();
			Untracked->bGateEnabled = false;
			TestTrue(TEXT("accepted where nothing tracks overrides"), UToolsetLibrary::SetObjectProperties(
				Untracked, TEXT("{\"gatedByBool\": 0}"), ESetObjectPropertiesFlags::OverrideUnchangedValues));

			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			FOverridableManager::Get().Enable(Obj);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("refused"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT("{\"gatedByBool\": 0}"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			});
			TestTrue(TEXT("names the gate"), ExceptionHandler.GetException().Contains(TEXT("EditCondition")));
			TestTrue(TEXT("no record"), GetOverrideOperation(Obj, {TEXT("GatedByBool")}) == EOverriddenPropertyOperation::None);
		});

		It(TEXT("accepts an unchanged value for a property CanEditChange refuses"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			TArray<FName> SetNames;
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestTrue(TEXT("accepted"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"gatedByCanEditChange\": 0}"), SetNames));
			});
			TestEqual(TEXT("raises nothing"), ExceptionHandler.GetException(), FString());
			TestTrue(TEXT("key reported as set"), SetNames.Contains(GET_MEMBER_NAME_CHECKED(UToolsetEditCondTestObject, GatedByCanEditChange)));
		});

		It(TEXT("still rejects an unchanged value for a read-only property"), [this]()
		{
			UToolsetJsonTestObject* Obj = NewObject<UToolsetJsonTestObject>();
			Obj->ReadOnlyProperty = false;
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("rejected"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"readOnlyProperty\": false}")));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("read-only named in: %s"), *Msg), Msg.Contains(TEXT("read-only")));
		});

		It(TEXT("accepts an unchanged element of a property its EditCondition disables, and refuses a changed one"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			Obj->GatedArray = { 1, 2, 3 };
			TestTrue(TEXT("unchanged element accepted"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"gatedArray[1]\": 2}")));

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("changed element refused"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"gatedArray[1]\": 5}")));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("EditCondition named in: %s"), *Msg), Msg.Contains(TEXT("EditCondition")));
			TestEqual(TEXT("element kept"), Obj->GatedArray[1], 2);
		});

		It(TEXT("refuses an unchanged element of an EditCondition-disabled property when asked to pin it on an object that tracks overrides"), [this]()
		{
			UToolsetEditCondTestObject* Untracked = NewObject<UToolsetEditCondTestObject>();
			Untracked->bGateEnabled = false;
			Untracked->GatedArray = { 1, 2, 3 };
			TestTrue(TEXT("accepted where nothing tracks overrides"), UToolsetLibrary::SetObjectProperties(
				Untracked, TEXT("{\"gatedArray[1]\": 2}"), ESetObjectPropertiesFlags::OverrideUnchangedValues));

			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			Obj->GatedArray = { 1, 2, 3 };
			FOverridableManager::Get().Enable(Obj);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("refused"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT("{\"gatedArray[1]\": 2}"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			});
			TestTrue(TEXT("names the gate"), ExceptionHandler.GetException().Contains(TEXT("EditCondition")));
			TestTrue(TEXT("no record"), GetOverrideOperation(Obj, {TEXT("GatedArray")}) == EOverriddenPropertyOperation::None);
			TestEqual(TEXT("element kept"), Obj->GatedArray[1], 2);
		});

		It(TEXT("refuses a gated value the write would truncate to the current one, or that differs from it only in case"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			Obj->GatedString = TEXT("Name");
			for (const TCHAR* Payload : { TEXT("{\"gatedByBool\": 0.5}"), TEXT("{\"gatedString\": \"name\"}") })
			{
				FToolCallExceptionHandler ExceptionHandler;
				ExceptionHandler.CaptureErrorsIn([this, Obj, Payload]()
				{
					TestFalse(FString::Printf(TEXT("rejected: %s"), Payload), UToolsetLibrary::SetObjectProperties(Obj, Payload));
				});
			}
			TestEqual(TEXT("int kept"), Obj->GatedByBool, 0);
			TestEqual(TEXT("string kept"), Obj->GatedString, FString(TEXT("Name")));
			TestTrue(TEXT("exact current string accepted"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"gatedString\": \"Name\"}")));
		});

		It(TEXT("refuses a gated value that differs from Get output only past an embedded NUL, or in a nested key's case"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->GatedString = FString::ConstructFromPtrSize(TEXT("A\0B"), 3);
			const FString StringRead = UToolsetLibrary::GetObjectProperties(Obj, { TEXT("gatedString") });
			TestTrue(TEXT("Get keeps the embedded NUL"), StringRead.Contains(TEXT("A\\u0000B")));
			TestTrue(TEXT("exact Get output accepted"), UToolsetLibrary::SetObjectProperties(Obj, StringRead));

			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			Owner->GatedStruct.Name = TEXT("Alpha");
			const FString StructRead = UToolsetLibrary::GetObjectProperties(Owner, { TEXT("gatedStruct") });
			TestTrue(TEXT("exact struct Get output accepted"), UToolsetLibrary::SetObjectProperties(Owner, StructRead));

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj, Owner]()
			{
				TestFalse(TEXT("suffix past the NUL refused"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"gatedString": "A\u0000C"})json")));
				TestFalse(TEXT("nested key case refused"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"gatedStruct": {"NAME": "Alpha", "items": []}})json")));
			});
			TestTrue(TEXT("string kept"), Obj->GatedString == FString::ConstructFromPtrSize(TEXT("A\0B"), 3));
			TestEqual(TEXT("owner not notified"), Owner->RecordedNotifications.Num(), 0);
		});

		It(TEXT("accepts Get output for a gated NaN"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->GatedDouble = std::numeric_limits<double>::quiet_NaN();
			const FString Read = UToolsetLibrary::GetObjectProperties(Obj, { TEXT("gatedDouble") });
			TestTrue(FString::Printf(TEXT("unchanged NaN accepted: %s"), *Read), UToolsetLibrary::SetObjectProperties(Obj, Read));
		});

		It(TEXT("refuses a gated reference to a different object of the same class, name and contents"), [this]()
		{
			UPackage* PackageA = NewObject<UPackage>(nullptr, MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("/Temp/ToolsetTwinA")), RF_Transient);
			UPackage* PackageB = NewObject<UPackage>(nullptr, MakeUniqueObjectName(nullptr, UPackage::StaticClass(), TEXT("/Temp/ToolsetTwinB")), RF_Transient);
			UToolsetJsonTestObject* TwinA = NewObject<UToolsetJsonTestObject>(PackageA, TEXT("Twin"));
			UToolsetJsonTestObject* TwinB = NewObject<UToolsetJsonTestObject>(PackageB, TEXT("Twin"));
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			Obj->GatedObject = TwinA;

			const FString Current = UToolsetLibrary::GetObjectProperties(Obj, { TEXT("gatedObject") });
			TestTrue(FString::Printf(TEXT("Get output names the referenced object: %s"), *Current), Current.Contains(TwinA->GetPathName()));
			TestTrue(TEXT("unchanged reference accepted"), UToolsetLibrary::SetObjectProperties(Obj, Current));

			const FString Twin = Current.Replace(*TwinA->GetPathName(), *TwinB->GetPathName());
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj, &Twin]()
			{
				TestFalse(TEXT("twin reference refused"), UToolsetLibrary::SetObjectProperties(Obj, Twin));
			});
			TestTrue(TEXT("reference kept"), Obj->GatedObject == TwinA);
		});

		It(TEXT("refuses an unchanged value for a gated property the permission list hides, naming the list"), [this]()
		{
			// Mutates the process-global permission list, so it is restored however the test exits
			FPropertyEditorPermissionList& List = FPropertyEditorPermissionList::Get();
			const FDelegateEnablePathFilter SavedEnable = List.DelegateEnablePathFilter();
			const FName TestOwner = TEXT("ToolsetLibraryGatedListTest");
			ON_SCOPE_EXIT
			{
				List.UnregisterOwner(TestOwner);
				List.SetEnabled(SavedEnable, false);
				List.ClearCache();
			};
			List.AddToAllowList(UToolsetEditCondTestObject::StaticClass(), GET_MEMBER_NAME_CHECKED(UToolsetEditCondTestObject, AlwaysEditable), TestOwner);
			List.SetEnabled(true, false);
			List.ClearCache();

			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("rejected"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"gatedByBool\": 0}")));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("allow-list named in: %s"), *Msg), Msg.Contains(TEXT("allow-list")));
			TestFalse(FString::Printf(TEXT("EditCondition not disclosed in: %s"), *Msg), Msg.Contains(TEXT("EditCondition")));
		});

		It(TEXT("reports a refused key and a failed write in the caller's key order"), [this]()
		{
			UToolsetJsonTestObject* Obj = NewObject<UToolsetJsonTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("rejected"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"readOnlyProperty\": true, \"visibleProperty\": {\"not\": \"a bool\"}}")));
			});
			// The converter raises its own line ahead of the summary, so the order is read from the summary
			const FString Msg = ExceptionHandler.GetException();
			const int32 SummaryAt = Msg.Find(TEXT("could not be set"));
			const int32 RefusedAt = Msg.Find(TEXT("readOnlyProperty"), ESearchCase::IgnoreCase, ESearchDir::FromStart, SummaryAt);
			const int32 FailedAt = Msg.Find(TEXT("visibleProperty"), ESearchCase::IgnoreCase, ESearchDir::FromStart, SummaryAt);
			TestTrue(FString::Printf(TEXT("both keys reported, refused one first: %s"), *Msg), RefusedAt != INDEX_NONE && FailedAt != INDEX_NONE && RefusedAt < FailedAt);
		});

		It(TEXT("gates on the state before the call, so a gated property and the value that disables it are accepted in either order"), [this]()
		{
			for (const TCHAR* Payload : { TEXT("{\"gatedByBool\": 7, \"gatedByCanEditChange\": 5, \"bGateEnabled\": false}"), TEXT("{\"bGateEnabled\": false, \"gatedByBool\": 7, \"gatedByCanEditChange\": 5}") })
			{
				UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
				Obj->bGateEnabled = true;
				TestTrue(FString::Printf(TEXT("accepted: %s"), Payload), UToolsetLibrary::SetObjectProperties(Obj, Payload));
				TestFalse(TEXT("gate written"), Obj->bGateEnabled);
				TestEqual(TEXT("EditCondition-gated value written"), Obj->GatedByBool, 7);
				TestEqual(TEXT("CanEditChange-gated value written"), Obj->GatedByCanEditChange, 5);
			}
		});

		It(TEXT("still rejects a gated property when nothing enables it"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("rejected"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"gatedByBool\": 7, \"alwaysEditable\": 3}")));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("EditCondition named in: %s"), *Msg), Msg.Contains(TEXT("EditCondition")));
			TestEqual(TEXT("gated value unchanged"), Obj->GatedByBool, 0);
			TestEqual(TEXT("ungated value still applied"), Obj->AlwaysEditable, 3);
		});

		It(TEXT("rejects a CanEditChange-disabled property with a reason"), [this]()
		{
			UToolsetEditCondTestObject* Obj = NewObject<UToolsetEditCondTestObject>();
			Obj->bGateEnabled = false;
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("rejected"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"gatedByCanEditChange\": 5}")));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("CanEditChange named in: %s"), *Msg), Msg.Contains(TEXT("CanEditChange")));
		});

		It(TEXT("lists valid properties for an unknown top-level key"), [this]()
		{
			UToolsetJsonTestObject* Obj = NewObject<UToolsetJsonTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("rejected"), UToolsetLibrary::SetObjectProperties(Obj, TEXT("{\"visibleProprty\": true}")));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("names the unknown key and class, got: %s"), *Msg),
				Msg.Contains(TEXT("no such property on ToolsetJsonTestObject: 'visibleProprty'. Valid properties:")));
			TestTrue(TEXT("lists the real property"), Msg.Contains(TEXT("visibleProperty")));
		});

		It(TEXT("includes fields/example for a nested unmatched field"), [this]()
		{
			// "name" matches FToolsetLibraryTestStruct::Name so the importer descends into the
			// struct (a struct whose JSON has zero matching fields falls through to ValueSet and
			// surfaces no unmatched key); "nam" is the misspelled field we expect to be reported.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("rejected"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT("{\"structProp\": {\"name\": \"ok\", \"nam\": \"x\"}}")));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(TEXT("dotted path"), Msg.Contains(TEXT("structProp")));
			TestTrue(TEXT("names the real field"), Msg.Contains(TEXT("name")));
			TestTrue(TEXT("includes an example"), Msg.Contains(TEXT("Example")));
		});

		It(TEXT("reports only the valid key in OutSetPropertyNames on a mixed set"), [this]()
		{
			UToolsetJsonTestObject* Obj = NewObject<UToolsetJsonTestObject>();
			TArray<FName> SetNames;
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("overall rejected"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT("{\"visibleProperty\": true, \"bogusKey\": 1}"), SetNames));
			});
			TestTrue(TEXT("valid key recorded"), SetNames.Contains(FName(TEXT("visibleProperty"))));
			TestFalse(TEXT("bogus key not recorded"), SetNames.Contains(FName(TEXT("bogusKey"))));
			TestTrue(TEXT("good value written"), Obj->VisibleProperty);
		});

		It(TEXT("reports the precise path and exemplar when a nested value fails to deserialize"), [this]()
		{
			// "inner" is a struct field given a non-object value, so the leaf JsonDataToProperty
			// call fails two levels deep. The error must name that exact path and show the
			// expected shape of the field that could not be set - not just the top-level property.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("rejected"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT("{\"nestedStruct\": {\"inner\": \"not-a-struct\"}}")));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(TEXT("precise nested path"), Msg.Contains(TEXT("NestedStruct.Inner")));
			TestTrue(TEXT("reports a failed set"), Msg.Contains(TEXT("could not set")));
			TestTrue(TEXT("includes the expected shape"), Msg.Contains(TEXT("expected shape")));
		});

		It(TEXT("reports a repeated struct once when many array elements share a missing field"), [this]()
		{
			// Same-size array update so the importer recurses into each element (a size change would
			// whole-write the array and surface no per-element unmatched keys). Each element carries a
			// matching field (innerItems) so recursion happens, plus the misspelled 'bogus'. Both
			// misses share a struct, so they aggregate into one line - asserting the whole line proves
			// the struct and exemplar appear exactly once.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->OuterArray.SetNum(2);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("rejected"), UToolsetLibrary::SetObjectProperties(Obj,
					TEXT("{\"outerArray\": [{\"innerItems\": [], \"bogus\": 1}, {\"innerItems\": [], \"bogus\": 2}]}")));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("one aggregated line, got: %s"), *Msg),
				Msg.Contains(TEXT("no such fields on ToolsetLibraryInnerStruct: 'OuterArray[0].bogus', 'OuterArray[1].bogus'. Example: {\"innerItems\":[]}")));
		});

		It(TEXT("reports the expected shape once when many array elements fail the same way"), [this]()
		{
			// Every element's innerItems is given a non-array value, so the same leaf property fails
			// to deserialize for each element. They share a property, so they aggregate into one line
			// with the expected shape shown once.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->OuterArray.SetNum(2);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("rejected"), UToolsetLibrary::SetObjectProperties(Obj,
					TEXT("{\"outerArray\": [{\"innerItems\": \"not-an-array\"}, {\"innerItems\": \"not-an-array\"}]}")));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("one aggregated line, got: %s"), *Msg),
				Msg.Contains(TEXT("could not set 'OuterArray[0].InnerItems', 'OuterArray[1].InnerItems'; expected shape: [0]")));
		});

		// ---------------------------------------------------------------------
		// Converter-diagnostic surfacing: the JSON converter collects unmatched
		// keys (including inside instanced structs) and scalar wrong-type failures,
		// and the importer routes them through the same could-not-set / no-such-field
		// channels exercised above.
		// ---------------------------------------------------------------------

		It(TEXT("reports a type mismatch for a top-level scalar via could-not-set."), [this]()
		{
			// boolFlag is given a one-element array whose element is an OBJECT. The lone
			// element fails to coerce to a bool, so the scalar branch emits a TypeMismatch.
			// (An array whose element is a bool would instead coerce to that element.)
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetArrayField(TEXT("boolFlag"),
				TArray<TSharedPtr<FJsonValue>>{ MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()) });

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("names the property, got: %s"), *Msg),
				Msg.Contains(TEXT("boolFlag")));
			TestTrue(TEXT("uses could-not-set form"), Msg.Contains(TEXT("could not set")));
			TestTrue(TEXT("includes expected shape"), Msg.Contains(TEXT("expected shape")));
		});

		It(TEXT("reports an unknown key inside an FInstancedStruct."), [this]()
		{
			// FInstancedStruct falls through to ValueSet (ShouldRecurseIntoStruct == false), where
			// the engine converter applies the JSON to the contained struct type and reports
			// unmatched inner keys with the full dotted path. (Instanced FObjectProperty is NOT
			// covered here - the ReferenceConverter intercepts all object properties.)
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->InstancedStructProp.InitializeAs(FToolsetLibraryTestStruct::StaticStruct());

			TSharedPtr<FJsonObject> Inner = MakeShared<FJsonObject>();
			Inner->SetStringField(TEXT("name"), TEXT("ok"));
			Inner->SetStringField(TEXT("ghostField"), TEXT("nope"));
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("instancedStructProp"), Inner);

			AddExpectedErrorPlain(TEXT("ghostField"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("path names the instanced struct field, got: %s"), *Msg),
				Msg.Contains(TEXT("InstancedStructProp.ghostField")));
		});

		It(TEXT("reports a hand-recursed struct's unknown key exactly once."), [this]()
		{
			// structProp is hand-recursed by the stopgap AND reachable by the converter's own
			// unmatched-key collection; guard that the two paths don't both record "dupGhost".
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			TSharedPtr<FJsonObject> Inner = MakeShared<FJsonObject>();
			Inner->SetStringField(TEXT("name"), TEXT("ok"));
			Inner->SetStringField(TEXT("dupGhost"), TEXT("x"));
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("structProp"), Inner);

			AddExpectedErrorPlain(TEXT("dupGhost"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef()));
			});
			const FString Msg = ExceptionHandler.GetException();
			int32 Count = 0;
			int32 Pos = INDEX_NONE;
			while ((Pos = Msg.Find(TEXT("structProp.dupGhost"), ESearchCase::IgnoreCase,
				ESearchDir::FromStart, Pos + 1)) != INDEX_NONE)
				{
					++Count;
				}
			TestEqual(FString::Printf(TEXT("reported once, got: %s"), *Msg), Count, 1);
		});

		It(TEXT("reports a type mismatch when an object is given to an int scalar."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("intField"), MakeShared<FJsonObject>());

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("names intField, got: %s"), *Msg), Msg.Contains(TEXT("intField")));
			TestTrue(TEXT("uses could-not-set form"), Msg.Contains(TEXT("could not set")));
		});

		It(TEXT("reports a type mismatch for an unresolvable enum string."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetStringField(TEXT("enumField"), TEXT("notAMode"));

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestFalse(TEXT("Set reports failure"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("names enumField, got: %s"), *Msg), Msg.Contains(TEXT("enumField")));
			TestTrue(TEXT("uses could-not-set form"), Msg.Contains(TEXT("could not set")));
		});

		It(TEXT("accepts a numeric string for an int scalar (no false positive)."), [this]()
		{
			// string -> int is an intentionally tolerated coercion; it must succeed and write 42.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetStringField(TEXT("intField"), TEXT("42"));

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestTrue(TEXT("Set succeeded"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			TestFalse(TEXT("no could-not-set for intField"),
				ExceptionHandler.GetException().Contains(TEXT("could not set")));
			TestEqual(TEXT("string parsed to int"), Obj->IntField, 42);
		});

		It(TEXT("refuses a number a byte property cannot hold, and keeps the value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->ByteField = 7;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"byteField": 300})json")));
			});

			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set byteField, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("byteField")));
			TestEqual(TEXT("value left untouched"), static_cast<int32>(Obj->ByteField), 7);
		});

		It(TEXT("accepts the largest number a byte property can hold."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"byteField": 255})json")));
			TestEqual(TEXT("value written"), static_cast<int32>(Obj->ByteField), 255);
		});

		It(TEXT("refuses a negative number for a byte property, and keeps the value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->ByteField = 7;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"byteField": -1})json")));
			});

			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set byteField, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("byteField")));
			TestEqual(TEXT("value left untouched"), static_cast<int32>(Obj->ByteField), 7);
		});

		It(TEXT("refuses a number beyond the 64-bit range for an int scalar, and keeps the value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntField = 5;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"intField": 1e19})json")));
			});

			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set intField, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("intField")));
			TestEqual(TEXT("value left untouched"), Obj->IntField, 5);
		});

		It(TEXT("refuses a number below the int32 range for an int scalar, and keeps the value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntField = 5;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"intField": -2147483649})json")));
			});

			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set intField, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("intField")));
			TestEqual(TEXT("value left untouched"), Obj->IntField, 5);
		});

		It(TEXT("refuses an integer string a byte property cannot hold, and keeps the value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->ByteField = 7;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"byteField": "300"})json")));
			});

			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set byteField, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("byteField")));
			TestEqual(TEXT("value left untouched"), static_cast<int32>(Obj->ByteField), 7);
		});

		It(TEXT("accepts a number above the 32-bit range for a uint64 property."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"uInt64Field": 4294967296})json")));
			TestEqual(TEXT("value written"), static_cast<int64>(Obj->UInt64Field), static_cast<int64>(4294967296));
		});

		It(TEXT("refuses a negative number for a uint64 property, and keeps the value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->UInt64Field = 7;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"uInt64Field": -1})json")));
			});

			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set uInt64Field, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("uInt64Field")));
			TestEqual(TEXT("value left untouched"), static_cast<int64>(Obj->UInt64Field), static_cast<int64>(7));
		});

		It(TEXT("accepts the largest integer string a uint64 property can hold, exactly."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"uInt64Field": "18446744073709551615"})json")));
			TestTrue(TEXT("value written exactly"), Obj->UInt64Field == TNumericLimits<uint64>::Max());
		});

		It(TEXT("accepts the largest integer string an int64 property can hold, exactly."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"int64Field": "9223372036854775807"})json")));
			TestEqual(TEXT("value written exactly"), Obj->Int64Field, TNumericLimits<int64>::Max());
		});

		It(TEXT("refuses the first number past the int64 range, and keeps the value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->Int64Field = 5;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"int64Field": 9223372036854775808})json")));
			});

			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set int64Field, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("int64Field")));
			TestEqual(TEXT("value left untouched"), Obj->Int64Field, static_cast<int64>(5));
		});

		It(TEXT("refuses a number below the int64 range, and keeps the value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->Int64Field = 5;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"int64Field": -1e19})json")));
			});

			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set int64Field, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("int64Field")));
			TestEqual(TEXT("value left untouched"), Obj->Int64Field, static_cast<int64>(5));
		});

		It(TEXT("refuses a number with a fractional part for an int scalar, and keeps the value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntField = 5;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"intField": 3.000001})json")));
			});

			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set intField, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("intField")));
			TestEqual(TEXT("value left untouched"), Obj->IntField, 5);
		});

		It(TEXT("refuses a number just below a whole number for an int scalar, and keeps the value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntField = 5;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"intField": 2.99999999})json")));
			});

			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set intField, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("intField")));
			TestEqual(TEXT("value left untouched"), Obj->IntField, 5);
		});

		It(TEXT("accepts a whole number written with a fractional part for an int scalar."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"intField": 3.0})json")));
			TestEqual(TEXT("value written"), Obj->IntField, 3);
		});

		It(TEXT("refuses a number for a bool property, and keeps the value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"boolFlag": 1})json")));
			});

			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set boolFlag, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("boolFlag")));
			TestFalse(TEXT("value left untouched"), Obj->BoolFlag);
		});

		It(TEXT("refuses a boolean for a string field inside a struct, and keeps the value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->StructProp.Name = TEXT("kept");

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"structProp": {"name": true}})json")));
			});

			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set structProp.name, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("structProp.name")));
			TestEqual(TEXT("value left untouched"), Obj->StructProp.Name, FString(TEXT("kept")));
		});

		// The parsing rules live in FJsonObjectConverter and are covered by the JsonUtilities spec. These two only
		// check that its refusal reaches the caller as a could-not-set error naming the property, with the value kept.
		It(TEXT("reports a string the converter refuses for an int scalar via could-not-set."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntField = 5;
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetStringField(TEXT("intField"), TEXT("lots"));

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj, &Root]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set intField, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("intField")));
			TestEqual(TEXT("value left untouched"), Obj->IntField, 5);
		});

		It(TEXT("reports a string the converter refuses for a bool scalar via could-not-set."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->BoolFlag = true;
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetStringField(TEXT("boolFlag"), TEXT("maybe"));

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj, &Root]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("could not set boolFlag, got: %s"), *Msg), Msg.Contains(TEXT("could not set")) && Msg.Contains(TEXT("boolFlag")));
			TestTrue(TEXT("value left untouched"), Obj->BoolFlag);
		});

		It(TEXT("accepts a number for a string field (no false positive)."), [this]()
		{
			// number -> string stringifies; drive structProp.name with a number and assert it
			// resolves to "7" with no conversion-failure surfaced.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			TSharedPtr<FJsonObject> Inner = MakeShared<FJsonObject>();
			Inner->SetNumberField(TEXT("name"), 7);
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetObjectField(TEXT("structProp"), Inner);

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestTrue(TEXT("Set succeeded"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			TestFalse(TEXT("no could-not-set for name"),
				ExceptionHandler.GetException().Contains(TEXT("could not set")));
			TestEqual(TEXT("number stringified"), Obj->StructProp.Name, FString(TEXT("7")));
		});

		It(TEXT("accepts a number for a float scalar (no false positive)."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetNumberField(TEXT("floatField"), 3);

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				TestTrue(TEXT("Set succeeded"),
					UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Root.ToSharedRef())));
			});
			TestFalse(TEXT("no could-not-set for floatField"),
				ExceptionHandler.GetException().Contains(TEXT("could not set")));
			TestEqual(TEXT("number applied to float"), Obj->FloatField, 3.f);
		});

		It(TEXT("keeps a scalar's previous value when given the wrong JSON type."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->FloatField = 2.5f;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": "x"})json")));
			});
			TestEqual(TEXT("previous value kept"), Obj->FloatField, 2.5f);
		});

		It(TEXT("keeps a bool's and a string's previous value when given the wrong JSON type."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->BoolFlag = true;
			Obj->StructProp.Name = TEXT("kept");

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT(R"json({"boolFlag": {}, "structProp": {"name": {}}})json")));
			});
			TestTrue(TEXT("bool kept"), Obj->BoolFlag);
			TestEqual(TEXT("string kept"), Obj->StructProp.Name, FString(TEXT("kept")));
		});

		It(TEXT("sends no notification for a value it refuses, while the valid ones apply."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->FloatField = 2.5f;
			Obj->StructProp.Items = {4};

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT(R"json({"floatField": "x", "structProp": {"name": "new", "items": "x"}})json")));
			});
			TestEqual(TEXT("refused scalar kept"), Obj->FloatField, 2.5f);
			TestEqual(TEXT("valid struct field written"), Obj->StructProp.Name, FString(TEXT("new")));
			TestEqual(TEXT("refused struct field kept"), Obj->StructProp.Items, TArray<int32>{4});
			if (TestEqual(TEXT("one notification, for the written field"), Obj->RecordedNotifications.Num(), 1))
			{
				TestEqual(TEXT("for Name"), Obj->RecordedNotifications[0].ActivePropertyName, FString(TEXT("Name")));
			}
		});

		It(TEXT("sends no notification when the value is unchanged."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->FloatField = 2.5f;

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": 2.5})json")));
			TestEqual(TEXT("no notifications"), Obj->RecordedNotifications.Num(), 0);
		});

		It(TEXT("records an override only for a key that changes the value, on an overridable object."), [this]()
		{
			// Scene Graph prefab instances use overridable serialization, which marks a property overridden
			// on any edit notification, so a refused or unchanged key must send none.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->FloatField = 2.5f;
			FOverridableManager::Get().Enable(Obj);

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": "x"})json")));
			});
			TestTrue(TEXT("refused key records no override"),
				GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::None);

			TestTrue(TEXT("unchanged value accepted"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": 2.5})json")));
			TestTrue(TEXT("unchanged value records no override"),
				GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::None);

			TestTrue(TEXT("changed value accepted"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": 3})json")));
			TestTrue(TEXT("changed value records an override"),
				GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("records an override for an unchanged value when asked to, without notifying the object."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->FloatField = 2.5f;
			FOverridableManager::Get().Enable(Obj);

			TestTrue(TEXT("unchanged value accepted"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"floatField": 2.5})json"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestEqual(TEXT("value unchanged"), Obj->FloatField, 2.5f);
			TestEqual(TEXT("no notification"), Obj->RecordedNotifications.Num(), 0);
			TestTrue(TEXT("override recorded"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::Replace);

			UToolsetContainerTestObject* Untracked = NewObject<UToolsetContainerTestObject>();
			Untracked->FloatField = 2.5f;
			TestTrue(TEXT("accepted on an untracked object"), UToolsetLibrary::SetObjectProperties(
				Untracked, TEXT(R"json({"floatField": 2.5})json"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestEqual(TEXT("no notification on an untracked object"), Untracked->RecordedNotifications.Num(), 0);
		});

		It(TEXT("records an unchanged struct key's override per member when asked to, on an overridable object."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->StructProp.Name = TEXT("same");
			FOverridableManager::Get().Enable(Obj);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"structProp": {"name": "same"}})json"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestTrue(TEXT("member overridden"),
				GetOverrideOperation(Obj, {TEXT("StructProp"), TEXT("Name")}) == EOverriddenPropertyOperation::Replace);
			TestTrue(TEXT("struct not overridden whole"),
				GetOverrideOperation(Obj, {TEXT("StructProp")}) != EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("records an unchanged empty container's override when asked to, on an overridable object."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().Enable(Obj);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"intArray": [], "intMap": {}})json"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestEqual(TEXT("no notification"), Obj->RecordedNotifications.Num(), 0);
			TestTrue(TEXT("array overridden"), GetOverrideOperation(Obj, {TEXT("IntArray")}) == EOverriddenPropertyOperation::Replace);
			TestTrue(TEXT("map overridden"), GetOverrideOperation(Obj, {TEXT("IntMap")}) == EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("records an unchanged populated container's override whole when asked to, on an overridable object."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2};
			Obj->IntMap.Add(TEXT("A"), 1);
			FOverridableManager::Get().Enable(Obj);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"intArray": [1, 2], "intMap": {"A": 1}})json"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestEqual(TEXT("no notification"), Obj->RecordedNotifications.Num(), 0);
			TestEqual(TEXT("array unchanged"), Obj->IntArray, TArray<int32>{1, 2});
			TestTrue(TEXT("array overridden"), GetOverrideOperation(Obj, {TEXT("IntArray")}) == EOverriddenPropertyOperation::Replace);
			TestTrue(TEXT("map overridden"), GetOverrideOperation(Obj, {TEXT("IntMap")}) == EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("records an unchanged instanced sub-object reference's override when asked to, on an overridable object."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Owner->InstancedObject = Instance;
			FOverridableManager::Get().Enable(Owner);

			const FString Json = FString::Printf(TEXT(R"json({"instancedObject": {"refPath": "%s"}})json"), *Instance->GetPathName());
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, Json, ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestTrue(TEXT("same instance kept"), Owner->InstancedObject == Instance);
			TestEqual(TEXT("no notification"), Owner->RecordedNotifications.Num(), 0);
			TestTrue(TEXT("reference overridden"),
				GetOverrideOperation(Owner, {TEXT("InstancedObject")}) == EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("records the unchanged sub-object of a partly changed instanced array when asked to, on overridable objects."), [this]()
		{
			// A prefab instance tracks its sub-objects one by one, so a changed sibling pins nothing on the kept one.
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Kept = NewObject<UToolsetInstancedTestObject>(Owner);
			UToolsetInstancedTestObject* Changed = NewObject<UToolsetInstancedTestObject>(Owner);
			Kept->Value = 1;
			Changed->Value = 2;
			Owner->InstancedArray = {Kept, Changed};
			FOverridableManager::Get().Enable(Owner);
			FOverridableManager::Get().Enable(Kept);
			FOverridableManager::Get().Enable(Changed);

			const FString Json = FString::Printf(TEXT(R"json({"instancedArray": [{"refPath": "%s", "value": 1}, {"refPath": "%s", "value": 5}]})json"),
				*Kept->GetPathName(), *Changed->GetPathName());
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, Json, ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestEqual(TEXT("changed element written"), Changed->Value, 5);
			TestEqual(TEXT("kept element unchanged"), Kept->Value, 1);
			TestEqual(TEXT("kept element not notified"), Kept->RecordedNotifications.Num(), 0);
			TestTrue(TEXT("kept element's field overridden"), GetOverrideOperation(Kept, {TEXT("Value")}) == EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("records an unchanged instanced array whole, its sub-objects' fields included, when asked to."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* First = NewObject<UToolsetInstancedTestObject>(Owner);
			First->Value = 1;
			Owner->InstancedArray = {First};
			FOverridableManager::Get().Enable(Owner);
			FOverridableManager::Get().Enable(First);

			// The kept element must round-trip exactly as read for the write to count as unchanged.
			const FString Current = UToolsetLibrary::GetObjectProperties(Owner, {TEXT("instancedArray")});
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, Current, ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestEqual(TEXT("no notification"), Owner->RecordedNotifications.Num(), 0);
			TestEqual(TEXT("sub-object not notified"), First->RecordedNotifications.Num(), 0);
			TestTrue(TEXT("array recorded"), GetOverrideOperation(Owner, {TEXT("InstancedArray")}) == EOverriddenPropertyOperation::Replace);
			TestTrue(TEXT("sub-object's field recorded"), GetOverrideOperation(First, {TEXT("Value")}) == EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("notifies and records once for a changed value, and nothing for a refused one, when asked to pin."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().Enable(Obj);

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT(R"json({"floatField": 3, "intField": "x"})json"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			});
			TestEqual(TEXT("changed value written"), Obj->FloatField, 3.f);
			TestEqual(TEXT("one notification"), Obj->RecordedNotifications.Num(), 1);
			TestTrue(TEXT("changed value recorded"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::Replace);
			TestTrue(TEXT("refused value not recorded"), GetOverrideOperation(Obj, {TEXT("IntField")}) == EOverriddenPropertyOperation::None);
		});

		It(TEXT("records a plain container whole through an unchanged subscripted key, when asked to."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2};
			Obj->IntMap.Add(TEXT("A"), 1);
			Obj->FixedArray[2] = 7;
			FOverridableManager::Get().Enable(Obj);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"intArray[1]": 2, "intMap[\"A\"]": 1, "FixedArray[2]": 7})json"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestEqual(TEXT("no notification"), Obj->RecordedNotifications.Num(), 0);
			TestTrue(TEXT("array recorded"), GetOverrideOperation(Obj, {TEXT("IntArray")}) == EOverriddenPropertyOperation::Replace);
			TestTrue(TEXT("map recorded"), GetOverrideOperation(Obj, {TEXT("IntMap")}) == EOverriddenPropertyOperation::Replace);
			TestTrue(TEXT("fixed-size array recorded"), GetOverrideOperation(Obj, {TEXT("FixedArray")}) != EOverriddenPropertyOperation::None);
		});

		It(TEXT("records the unchanged members of a struct whose other member changes, when asked to."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->StructProp.Name = TEXT("same");
			FOverridableManager::Get().Enable(Obj);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"structProp": {"name": "same", "items": [1]}})json"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestEqual(TEXT("changed member written"), Obj->StructProp.Items, TArray<int32>{1});
			TestEqual(TEXT("one notification, for the changed member"), Obj->RecordedNotifications.Num(), 1);
			TestTrue(TEXT("unchanged member recorded"),
				GetOverrideOperation(Obj, {TEXT("StructProp"), TEXT("Name")}) == EOverriddenPropertyOperation::Replace);
			TestTrue(TEXT("changed member recorded"),
				GetOverrideOperation(Obj, {TEXT("StructProp"), TEXT("Items")}) == EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("records an unchanged container written with BypassContainerCheck, when asked to."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2};
			FOverridableManager::Get().Enable(Obj);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"intArray": [1, 2]})json"),
				ESetObjectPropertiesFlags::BypassContainerCheck | ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestEqual(TEXT("array unchanged"), Obj->IntArray, TArray<int32>{1, 2});
			TestTrue(TEXT("array recorded"), GetOverrideOperation(Obj, {TEXT("IntArray")}) == EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("leaves the package clean for a refused or unchanged key, and dirties it for a change."), [this]()
		{
			// The object needs a real package: MarkPackageDirty does nothing for the transient package.
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/ToolsetLibraryDirtyCheck_%s"), *FGuid::NewGuid().ToString()));
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>(Package);
			Obj->FloatField = 2.5f;
			Package->SetDirtyFlag(false);
			ON_SCOPE_EXIT
			{
				Package->SetDirtyFlag(false);
			};

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": "x"})json")));
			});
			TestFalse(TEXT("refused key leaves the package clean"), Package->IsDirty());

			Package->SetDirtyFlag(false);
			TestTrue(TEXT("unchanged value accepted"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": 2.5})json")));
			TestFalse(TEXT("unchanged value leaves the package clean"), Package->IsDirty());

			TestTrue(TEXT("unchanged value accepted with the pin flag"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"floatField": 2.5})json"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestFalse(TEXT("pin flag leaves an object that tracks no overrides clean"), Package->IsDirty());

			Package->SetDirtyFlag(false);
			TestTrue(TEXT("changed value accepted"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": 3})json")));
			TestTrue(TEXT("changed value dirties the package"), Package->IsDirty());
		});

		It(TEXT("leaves the package clean when asked to pin a value already recorded as overridden."), [this]()
		{
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/ToolsetLibraryRepinCheck_%s"), *FGuid::NewGuid().ToString()));
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>(Package);
			Obj->FloatField = 2.5f;
			FOverridableManager::Get().Enable(Obj);
			Package->SetDirtyFlag(false);
			ON_SCOPE_EXIT
			{
				Package->SetDirtyFlag(false);
			};

			TestTrue(TEXT("first pin accepted"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"floatField": 2.5})json"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestTrue(TEXT("first pin recorded"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::Replace);
			TestTrue(TEXT("first pin dirties the package"), Package->IsDirty());

			Package->SetDirtyFlag(false);
			TestTrue(TEXT("second pin accepted"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"floatField": 2.5})json"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestFalse(TEXT("second pin leaves the package clean"), Package->IsDirty());
			TestTrue(TEXT("record kept"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("leaves an array unchanged and unnotified when an element it would add fails."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2};

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"intArray": [1, 2, {}]})json")));
			});
			TestEqual(TEXT("array unchanged"), Obj->IntArray, TArray<int32>{1, 2});
			TestEqual(TEXT("no notifications"), Obj->RecordedNotifications.Num(), 0);
		});

		It(TEXT("leaves a map unchanged and unnotified when an entry it would add fails."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"intMap": {"A": 1, "B": {}}})json")));
			});
			TestEqual(TEXT("map size unchanged"), Obj->IntMap.Num(), 1);
			TestFalse(TEXT("entry not added"), Obj->IntMap.Contains(TEXT("B")));
			TestEqual(TEXT("no notifications"), Obj->RecordedNotifications.Num(), 0);
		});

		It(TEXT("sends no notification for a struct key that changes no field."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->StructProp.Name = TEXT("same");
			Obj->StructProp.Items = {1};

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"structProp": {"name": "same", "items": [1]}})json")));
			TestEqual(TEXT("no notifications"), Obj->RecordedNotifications.Num(), 0);
		});

		It(TEXT("sends no notification for a fixed-size array element set to its current value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->FixedArray[2] = 7;

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"FixedArray[2]": 7})json")));
			TestEqual(TEXT("element unchanged"), Obj->FixedArray[2], 7);
			TestEqual(TEXT("no notifications"), Obj->RecordedNotifications.Num(), 0);
		});

		It(TEXT("leaves a property unchanged when a write that bypasses container checks fails."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2};

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT(R"json({"intArray": [1, 2, {}]})json"), ESetObjectPropertiesFlags::BypassContainerCheck));
			});
			TestEqual(TEXT("array unchanged"), Obj->IntArray, TArray<int32>{1, 2});
			TestEqual(TEXT("no notifications"), Obj->RecordedNotifications.Num(), 0);
		});

		It(TEXT("refuses a struct written as one value whole when it names an unknown field."), [this]()
		{
			// Under bypass the struct is one value, so the converter's unmatched-key diagnostic refuses all of it.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->StructProp.Name = TEXT("kept");

			AddExpectedErrorPlain(TEXT("bogus"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT(R"json({"structProp": {"name": "new", "bogus": 1}})json"), ESetObjectPropertiesFlags::BypassContainerCheck));
			});
			TestEqual(TEXT("known field not applied either"), Obj->StructProp.Name, FString(TEXT("kept")));
			TestEqual(TEXT("no notifications"), Obj->RecordedNotifications.Num(), 0);
		});

		It(TEXT("applies the known fields of a bracketed struct element and reports the unknown one."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->OuterArray.SetNum(1);
			Obj->OuterArray[0].InnerItems = {1, 2};

			AddExpectedErrorPlain(TEXT("bogus"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT(R"json({"OuterArray[0]": {"innerItems": [1, 2, 3], "bogus": 1}})json")));
			});
			TestTrue(TEXT("names the unknown field"), ExceptionHandler.GetException().Contains(TEXT("bogus")));
			TestEqual(TEXT("known field applied"), Obj->OuterArray[0].InnerItems, TArray<int32>{1, 2, 3});
		});

		It(TEXT("edits an existing instanced sub-object as its own object, notifying it and its owner."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Owner->InstancedObject = Instance;

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"instancedObject": {"value": 5}})json")));
			TestTrue(TEXT("same instance kept"), Owner->InstancedObject == Instance);
			TestEqual(TEXT("edited in place"), Instance->Value, 5);
			if (TestEqual(TEXT("sub-object notified once"), Instance->RecordedNotifications.Num(), 1))
			{
				TestEqual(TEXT("for its own field"), Instance->RecordedNotifications[0].ActivePropertyName, FString(TEXT("Value")));
			}
			if (TestEqual(TEXT("owner notified once"), Owner->RecordedNotifications.Num(), 1))
			{
				TestEqual(TEXT("for the property holding it"), Owner->RecordedNotifications[0].ActivePropertyName, FString(TEXT("InstancedObject")));
			}
			TestEqual(TEXT("sub-object pre-changed once"), Instance->RecordedPreChanges.Num(), 1);
			TestEqual(TEXT("owner pre-changed once"), Owner->RecordedPreChanges.Num(), 1);
		});

		It(TEXT("edits an instanced sub-object in place when refPath names it, as get_properties returns it."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Owner->InstancedObject = Instance;

			const FString Json = FString::Printf(TEXT(R"json({"instancedObject": {"refPath": "%s", "value": 5}})json"), *Instance->GetPathName());
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, Json));
			TestTrue(TEXT("same instance kept"), Owner->InstancedObject == Instance);
			TestEqual(TEXT("edited in place"), Instance->Value, 5);
		});

		It(TEXT("leaves an instanced sub-object unchanged and unnotified when one of its fields is refused."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Instance->Value = 3;
			Owner->InstancedObject = Instance;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"instancedObject": {"value": {}}})json")));
			});
			TestEqual(TEXT("field kept its previous value"), Instance->Value, 3);
			TestEqual(TEXT("sub-object not notified"), Instance->RecordedNotifications.Num(), 0);
			TestEqual(TEXT("owner not notified"), Owner->RecordedNotifications.Num(), 0);
			TestEqual(TEXT("sub-object not pre-changed"), Instance->RecordedPreChanges.Num(), 0);
			TestEqual(TEXT("owner not pre-changed"), Owner->RecordedPreChanges.Num(), 0);
		});

		It(TEXT("leaves an instanced sub-object inside an FInstancedStruct its EditCondition refuses untouched."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Instance->Value = 3;
			Owner->GatedInstancedHolder.InitializeAs<FToolsetInstancedHolderTestStruct>();
			Owner->GatedInstancedHolder.GetMutable<FToolsetInstancedHolderTestStruct>().InstancedObject = Instance;

			AddExpectedErrorPlain(TEXT("gatedInstancedHolder"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"gatedInstancedHolder": {"instancedObject": {"value": 5}}})json")));
			});
			TestEqual(TEXT("field kept its previous value"), Instance->Value, 3);
			TestEqual(TEXT("sub-object not notified"), Instance->RecordedNotifications.Num(), 0);
			TestEqual(TEXT("sub-object not pre-changed"), Instance->RecordedPreChanges.Num(), 0);
		});

		It(TEXT("accepts Get output for an instanced reference its EditCondition disables, null or set, and refuses a changed field."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			const FString NullRead = UToolsetLibrary::GetObjectProperties(Owner, { TEXT("gatedInstancedObject") });
			TestTrue(TEXT("unchanged null accepted"), UToolsetLibrary::SetObjectProperties(Owner, NullRead));

			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Instance->Value = 3;
			Owner->GatedInstancedObject = Instance;
			const FString InstanceRead = UToolsetLibrary::GetObjectProperties(Owner, { TEXT("gatedInstancedObject") });
			TestTrue(TEXT("unchanged sub-object accepted"), UToolsetLibrary::SetObjectProperties(Owner, InstanceRead));

			const FString Changed = FString::Printf(TEXT(R"json({"gatedInstancedObject": {"refPath": "%s", "value": 5}})json"), *Instance->GetPathName());
			AddExpectedErrorPlain(TEXT("gatedInstancedObject"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner, &Changed]()
			{
				TestFalse(TEXT("changed field refused"), UToolsetLibrary::SetObjectProperties(Owner, Changed));
			});
			TestTrue(TEXT("sub-object kept"), Owner->GatedInstancedObject == Instance);
			TestEqual(TEXT("field kept"), Instance->Value, 3);
			TestEqual(TEXT("sub-object not notified"), Instance->RecordedNotifications.Num(), 0);
		});

		It(TEXT("accepts Get output for dotted fields of a struct its EditCondition disables, and refuses a changed field."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			Owner->GatedStruct.Name = TEXT("Alpha");
			Owner->GatedStruct.Items = { 1, 2 };

			const FString NameRead = UToolsetLibrary::GetObjectProperties(Owner, { TEXT("gatedStruct.name") });
			TestTrue(TEXT("unchanged field accepted"), UToolsetLibrary::SetObjectProperties(Owner, NameRead));
			const FString BothRead = UToolsetLibrary::GetObjectProperties(Owner, { TEXT("gatedStruct.name"), TEXT("gatedStruct.items") });
			TestTrue(TEXT("unchanged fields accepted"), UToolsetLibrary::SetObjectProperties(Owner, BothRead));
			TestEqual(TEXT("owner not notified"), Owner->RecordedNotifications.Num(), 0);
			TestEqual(TEXT("owner not pre-changed"), Owner->RecordedPreChanges.Num(), 0);

			AddExpectedErrorPlain(TEXT("gatedStruct"), EAutomationExpectedErrorFlags::Contains, 2);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner]()
			{
				TestFalse(TEXT("changed name refused"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"gatedStruct.name": "Beta"})json")));
				TestFalse(TEXT("changed field beside an unchanged one refused"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"gatedStruct.name": "Alpha", "gatedStruct.items": [1, 3]})json")));
			});
			TestEqual(TEXT("name kept"), Owner->GatedStruct.Name, FString(TEXT("Alpha")));
			TestEqual(TEXT("items kept"), Owner->GatedStruct.Items, TArray<int32>({ 1, 2 }));
			TestEqual(TEXT("owner still not notified"), Owner->RecordedNotifications.Num(), 0);
		});

		It(TEXT("refuses a class refPath for a null instanced reference its EditCondition disables, without constructing that class."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			int32 InstancesBefore = 0;
			ForEachObjectOfClass(UToolsetInstancedTestObject::StaticClass(), [&InstancesBefore](UObject*) { ++InstancesBefore; });

			const FString Json = FString::Printf(TEXT(R"json({"gatedInstancedObject": {"refPath": "%s", "value": 7}})json"), *UToolsetInstancedTestObject::StaticClass()->GetPathName());
			AddExpectedErrorPlain(TEXT("gatedInstancedObject"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner, &Json]()
			{
				TestFalse(TEXT("refused"), UToolsetLibrary::SetObjectProperties(Owner, Json));
			});

			int32 InstancesAfter = 0;
			ForEachObjectOfClass(UToolsetInstancedTestObject::StaticClass(), [&InstancesAfter](UObject*) { ++InstancesAfter; });
			TestNull(TEXT("reference still null"), Owner->GatedInstancedObject.Get());
			TestEqual(TEXT("nothing constructed"), InstancesAfter, InstancesBefore);
		});

		It(TEXT("sends no notification when an instanced sub-object's fields are unchanged."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Instance->Value = 3;
			Owner->InstancedObject = Instance;

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"instancedObject": {"value": 3}})json")));
			TestEqual(TEXT("sub-object not notified"), Instance->RecordedNotifications.Num(), 0);
			TestEqual(TEXT("owner not notified"), Owner->RecordedNotifications.Num(), 0);
			TestEqual(TEXT("sub-object not pre-changed"), Instance->RecordedPreChanges.Num(), 0);
			TestEqual(TEXT("owner not pre-changed"), Owner->RecordedPreChanges.Num(), 0);
		});

		It(TEXT("writes each field of a struct holding an instanced sub-object, editing the sub-object as its own object."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Owner->Holder.InstancedObject = Instance;

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Owner, TEXT(R"json({"holder": {"count": 5, "instancedObject": {"value": 7}}})json")));
			TestEqual(TEXT("scalar field written"), Owner->Holder.Count, 5);
			TestTrue(TEXT("same instance kept"), Owner->Holder.InstancedObject == Instance);
			TestEqual(TEXT("sub-object field written"), Instance->Value, 7);
			TestEqual(TEXT("sub-object notified once"), Instance->RecordedNotifications.Num(), 1);
			TestEqual(TEXT("owner notified for the scalar and for the sub-object"), Owner->RecordedNotifications.Num(), 2);
		});

		It(TEXT("applies the valid fields of a struct holding an instanced sub-object and leaves the refused one untouched."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Instance->Value = 3;
			Owner->Holder.InstancedObject = Instance;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Owner, TEXT(R"json({"holder": {"count": 5, "instancedObject": {"value": {}}}})json")));
			});
			TestEqual(TEXT("valid scalar field written"), Owner->Holder.Count, 5);
			TestEqual(TEXT("refused sub-object field kept its previous value"), Instance->Value, 3);
			TestEqual(TEXT("sub-object not notified"), Instance->RecordedNotifications.Num(), 0);
			TestEqual(TEXT("owner notified for the scalar only"), Owner->RecordedNotifications.Num(), 1);
		});

		It(TEXT("edits each existing sub-object of an instanced array as its own object."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* First = NewObject<UToolsetInstancedTestObject>(Owner);
			UToolsetInstancedTestObject* Second = NewObject<UToolsetInstancedTestObject>(Owner);
			First->Value = 1;
			Second->Value = 2;
			Owner->InstancedArray = {First, Second};

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Owner, TEXT(R"json({"instancedArray": [{"value": 5}, {"value": {}}]})json")));
			});
			TestTrue(TEXT("same instances kept"), Owner->InstancedArray.Num() == 2 &&
				Owner->InstancedArray[0] == First && Owner->InstancedArray[1] == Second);
			TestEqual(TEXT("first element's field written"), First->Value, 5);
			TestEqual(TEXT("second element's refused field kept"), Second->Value, 2);
			TestEqual(TEXT("second element not notified"), Second->RecordedNotifications.Num(), 0);
		});

		It(TEXT("edits a kept sub-object of an instanced map as its own object while adding a key."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Kept = NewObject<UToolsetInstancedTestObject>(Owner);
			Kept->Value = 1;
			Owner->InstancedMap.Add(TEXT("A"), Kept);

			const FString Json = FString::Printf(TEXT(R"json({"instancedMap": {"A": {"value": 5}, "B": {"refPath": "%s", "value": 7}}})json"),
				*UToolsetInstancedTestObject::StaticClass()->GetPathName());
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, Json));
			const TObjectPtr<UToolsetInstancedTestObject>* KeptEntry = Owner->InstancedMap.Find(TEXT("A"));
			const TObjectPtr<UToolsetInstancedTestObject>* AddedEntry = Owner->InstancedMap.Find(TEXT("B"));
			TestTrue(TEXT("kept entry is the same instance"), KeptEntry && *KeptEntry == Kept);
			TestEqual(TEXT("kept entry's field written"), Kept->Value, 5);
			const UToolsetInstancedTestObject* Added = AddedEntry ? AddedEntry->Get() : nullptr;
			TestNotNull(TEXT("key added"), Added);
			if (Added)
			{
				TestEqual(TEXT("added entry's field written"), Added->Value, 7);
			}
		});

		It(TEXT("adds two keys to an instanced map without creating the first one's sub-object twice."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Kept = NewObject<UToolsetInstancedTestObject>(Owner);
			Owner->InstancedMap.Add(TEXT("A"), Kept);

			const FString ClassPath = UToolsetInstancedTestObject::StaticClass()->GetPathName();
			const FString Json = FString::Printf(
				TEXT(R"json({"instancedMap": {"A": {}, "B": {"refPath": "%s", "value": 7}, "C": {"refPath": "%s", "value": 8}}})json"),
				*ClassPath, *ClassPath);
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, Json));

			const TObjectPtr<UToolsetInstancedTestObject>* AddedB = Owner->InstancedMap.Find(TEXT("B"));
			const TObjectPtr<UToolsetInstancedTestObject>* AddedC = Owner->InstancedMap.Find(TEXT("C"));
			TestTrue(TEXT("both keys added"), AddedB && *AddedB && AddedC && *AddedC);
			TestEqual(TEXT("first added value"), AddedB && *AddedB ? (*AddedB)->Value : 0, 7);
			TestEqual(TEXT("second added value"), AddedC && *AddedC ? (*AddedC)->Value : 0, 8);

			// A second add that re-imported the first added key from the caller's JSON
			// would create its sub-object again, leaving an orphan under the owner.
			int32 SubObjectCount = 0;
			ForEachObjectWithOuter(Owner, [&SubObjectCount](UObject* Object)
			{
				SubObjectCount += IsValid(Object) && Object->IsA<UToolsetInstancedTestObject>() ? 1 : 0;
			});
			TestEqual(TEXT("one sub-object per entry, no orphan"), SubObjectCount, 3);
			TestEqual(TEXT("two notifications, one per added key"), Owner->RecordedNotifications.Num(), 2);
		});

		It(TEXT("leaves an instanced map unchanged, unnotified and without a stray sub-object when the entry it would create has a refused field."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Kept = NewObject<UToolsetInstancedTestObject>(Owner);
			Owner->InstancedMap.Add(TEXT("A"), Kept);

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner]()
			{
				const FString Json = FString::Printf(TEXT(R"json({"instancedMap": {"A": {}, "B": {"refPath": "%s", "value": {}}}})json"),
					*UToolsetInstancedTestObject::StaticClass()->GetPathName());
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Owner, Json));
			});
			TestEqual(TEXT("map size unchanged"), Owner->InstancedMap.Num(), 1);
			TestEqual(TEXT("no notifications"), Owner->RecordedNotifications.Num(), 0);

			// The converter marks the sub-object it created as garbage when its fields fail, so only the kept one is still live.
			int32 LiveSubObjectCount = 0;
			ForEachObjectWithOuter(Owner, [&LiveSubObjectCount](UObject* Object)
			{
				LiveSubObjectCount += IsValid(Object) && Object->IsA<UToolsetInstancedTestObject>() ? 1 : 0;
			});
			TestEqual(TEXT("no live sub-object left behind"), LiveSubObjectCount, 1);
		});

		It(TEXT("refuses to edit the sub-objects of a fixed-size array as one value, and edits one through its element key."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Instance->Value = 3;
			Owner->FixedInstanced[0] = Instance;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"fixedInstanced": [{"value": 5}, null]})json")));
			});
			TestTrue(TEXT("says the sub-objects cannot be edited in place"), ExceptionHandler.GetException().Contains(TEXT("cannot edit in place")));
			TestEqual(TEXT("sub-object untouched"), Instance->Value, 3);
			TestEqual(TEXT("sub-object not notified"), Instance->RecordedNotifications.Num(), 0);
			TestEqual(TEXT("owner not notified"), Owner->RecordedNotifications.Num(), 0);

			TestTrue(TEXT("element key accepted"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"FixedInstanced[0]": {"value": 5}})json")));
			TestTrue(TEXT("same instance kept"), Owner->FixedInstanced[0] == Instance);
			TestEqual(TEXT("edited through its element"), Instance->Value, 5);
			TestEqual(TEXT("sub-object notified once"), Instance->RecordedNotifications.Num(), 1);
		});

		It(TEXT("refuses to add a container element that would edit an existing sub-object, and adds it by reference alone."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* First = NewObject<UToolsetInstancedTestObject>(Owner);
			UToolsetInstancedTestObject* Other = NewObject<UToolsetInstancedTestObject>(Owner);
			Other->Value = 2;
			Owner->InstancedArray = {First};

			const TSharedPtr<FJsonObject> Current = JsonStringToJsonObject(UToolsetLibrary::GetObjectProperties(Owner, {TEXT("instancedArray")}));
			const TArray<TSharedPtr<FJsonValue>>* CurrentElements = nullptr;
			if (Current.IsValid())
			{
				Current->TryGetArrayField(TEXT("instancedArray"), CurrentElements);
			}
			TestNotNull(TEXT("current array read"), CurrentElements);
			if (!CurrentElements)
			{
				return;
			}
			auto MakeRequest = [CurrentElements, Other](bool bWithField)
			{
				TArray<TSharedPtr<FJsonValue>> Elements = *CurrentElements;
				const TSharedRef<FJsonObject> Added = MakeShared<FJsonObject>();
				Added->SetStringField(TEXT("refPath"), Other->GetPathName());
				if (bWithField)
				{
					Added->SetNumberField(TEXT("value"), 9);
				}
				Elements.Add(MakeShared<FJsonValueObject>(Added));
				const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
				Root->SetArrayField(TEXT("instancedArray"), Elements);
				return JsonToString(Root);
			};

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner, &MakeRequest]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Owner, MakeRequest(true)));
			});
			TestTrue(TEXT("says the sub-object cannot be edited in place"), ExceptionHandler.GetException().Contains(TEXT("cannot edit in place")));
			TestEqual(TEXT("array unchanged"), Owner->InstancedArray.Num(), 1);
			TestEqual(TEXT("named sub-object untouched"), Other->Value, 2);
			TestEqual(TEXT("owner not notified"), Owner->RecordedNotifications.Num(), 0);

			TestTrue(TEXT("reference alone accepted"), UToolsetLibrary::SetObjectProperties(Owner, MakeRequest(false)));
			TestTrue(TEXT("element added by reference"), Owner->InstancedArray.Num() == 2 && Owner->InstancedArray[1] == Other);
			TestEqual(TEXT("named sub-object still untouched"), Other->Value, 2);
		});

		It(TEXT("repoints an instanced property to another of its owner's sub-objects and edits that one as its own object."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Current = NewObject<UToolsetInstancedTestObject>(Owner);
			UToolsetInstancedTestObject* Other = NewObject<UToolsetInstancedTestObject>(Owner);
			Current->Value = 1;
			Other->Value = 2;
			Owner->InstancedObject = Current;

			const FString Json = FString::Printf(TEXT(R"json({"instancedObject": {"refPath": "%s", "value": 9}})json"), *Other->GetPathName());
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, Json));
			TestTrue(TEXT("property repointed"), Owner->InstancedObject == Other);
			TestEqual(TEXT("named sub-object's field written"), Other->Value, 9);
			TestEqual(TEXT("previous sub-object untouched"), Current->Value, 1);
		});

		It(TEXT("still edits an instanced sub-object as its own object when container checks are bypassed."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Instance->Value = 3;
			Owner->InstancedObject = Instance;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Owner, TEXT(R"json({"instancedObject": {"value": {}}})json"), ESetObjectPropertiesFlags::BypassContainerCheck));
			});
			TestEqual(TEXT("refused field kept its previous value"), Instance->Value, 3);
		});

		It(TEXT("keeps a static-array element's previous value when given the wrong JSON type."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->FixedArray[2] = 7;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"FixedArray[2]": {}})json")));
			});
			TestEqual(TEXT("element kept its previous value"), Obj->FixedArray[2], 7);
		});

		It(TEXT("keeps and reports only the keys that applied when a sibling key fails."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->FloatField = 2.5f;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			TArray<FName> SetNames;
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj, &SetNames]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT(R"json({"intField": 5, "floatField": "x"})json"), SetNames));
			});
			TestEqual(TEXT("sibling key applied"), Obj->IntField, 5);
			TestEqual(TEXT("failed key kept its previous value"), Obj->FloatField, 2.5f);
			TestEqual(TEXT("one key reported"), SetNames.Num(), 1);
			TestTrue(TEXT("the applied key reported"), SetNames.Contains(GET_MEMBER_NAME_CHECKED(UToolsetContainerTestObject, IntField)));
		});

		It(TEXT("adds the valid entries of a map and reports the refused one."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntMap.Add(TEXT("A"), 1);

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT(R"json({"intMap": {"A": 1, "B": {}, "C": 3}})json")));
			});
			TestEqual(TEXT("valid entry added"), Obj->IntMap.FindRef(TEXT("C")), 3);
			TestFalse(TEXT("refused entry not added"), Obj->IntMap.Contains(TEXT("B")));
			if (TestEqual(TEXT("one notification, for the added entry"), Obj->RecordedNotifications.Num(), 1))
			{
				TestEqual(TEXT("ArrayAdd"), Obj->RecordedNotifications[0].ChangeType, EPropertyChangeType::ArrayAdd);
			}
		});

		It(TEXT("inserts the valid elements of an array at their shifted positions and reports the refused one."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2};

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"intArray": [1, {}, 3, 2]})json")));
			});
			TestEqual(TEXT("valid element inserted where the refused one would have pushed it"), Obj->IntArray, TArray<int32>{1, 3, 2});
			if (TestEqual(TEXT("one notification, for the inserted element"), Obj->RecordedNotifications.Num(), 1))
			{
				TestEqual(TEXT("ArrayAdd"), Obj->RecordedNotifications[0].ChangeType, EPropertyChangeType::ArrayAdd);
				TestEqual(TEXT("at its live index"), Obj->RecordedNotifications[0].ElementIndices.FindRef(TEXT("IntArray")), 1);
			}
		});

		It(TEXT("applies the scalar field of a struct holding a sub-object and keeps the refused sub-object field when container checks are bypassed."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Instance->Value = 3;
			Owner->Holder.InstancedObject = Instance;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Owner, TEXT(R"json({"holder": {"count": 5, "instancedObject": {"value": {}}}})json"),
					ESetObjectPropertiesFlags::BypassContainerCheck));
			});
			TestEqual(TEXT("scalar field written"), Owner->Holder.Count, 5);
			TestEqual(TEXT("refused sub-object field kept its previous value"), Instance->Value, 3);
			TestEqual(TEXT("sub-object not notified"), Instance->RecordedNotifications.Num(), 0);
		});

		It(TEXT("repoints an instanced property to another sub-object and reports that sub-object's refused field."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Current = NewObject<UToolsetInstancedTestObject>(Owner);
			UToolsetInstancedTestObject* Other = NewObject<UToolsetInstancedTestObject>(Owner);
			Other->Value = 2;
			Owner->InstancedObject = Current;

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner, Other]()
			{
				const FString Json = FString::Printf(TEXT(R"json({"instancedObject": {"refPath": "%s", "value": {}}})json"), *Other->GetPathName());
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Owner, Json));
			});
			TestTrue(TEXT("property repointed"), Owner->InstancedObject == Other);
			TestEqual(TEXT("refused field kept its previous value"), Other->Value, 2);
			TestEqual(TEXT("named sub-object not notified"), Other->RecordedNotifications.Num(), 0);
			TestEqual(TEXT("owner notified once, for the repoint"), Owner->RecordedNotifications.Num(), 1);
		});

		It(TEXT("appends two elements to an instanced array, keeping the existing sub-object and creating each new one once."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* First = NewObject<UToolsetInstancedTestObject>(Owner);
			First->Value = 1;
			Owner->InstancedArray = {First};

			// The kept element must round-trip exactly as read, which is what a caller appending to the array sends back.
			const TSharedPtr<FJsonObject> Current = JsonStringToJsonObject(UToolsetLibrary::GetObjectProperties(Owner, {TEXT("instancedArray")}));
			const TArray<TSharedPtr<FJsonValue>>* CurrentElements = nullptr;
			if (Current.IsValid())
			{
				Current->TryGetArrayField(TEXT("instancedArray"), CurrentElements);
			}
			TestNotNull(TEXT("current array read"), CurrentElements);
			if (!CurrentElements)
			{
				return;
			}
			TArray<TSharedPtr<FJsonValue>> NewElements = *CurrentElements;
			for (const int32 Value : {7, 8})
			{
				const TSharedRef<FJsonObject> Added = MakeShared<FJsonObject>();
				Added->SetStringField(TEXT("refPath"), UToolsetInstancedTestObject::StaticClass()->GetPathName());
				Added->SetNumberField(TEXT("value"), Value);
				NewElements.Add(MakeShared<FJsonValueObject>(Added));
			}
			const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetArrayField(TEXT("instancedArray"), NewElements);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, JsonToString(Root)));
			if (TestEqual(TEXT("two elements added"), Owner->InstancedArray.Num(), 3))
			{
				TestTrue(TEXT("existing sub-object kept"), Owner->InstancedArray[0] == First);
				TestTrue(TEXT("new sub-objects created under the owner"), Owner->InstancedArray[1] && Owner->InstancedArray[1]->IsIn(Owner) &&
					Owner->InstancedArray[2] && Owner->InstancedArray[2]->IsIn(Owner) && Owner->InstancedArray[1] != Owner->InstancedArray[2]);
				TestEqual(TEXT("first new sub-object's field written"), Owner->InstancedArray[1] ? Owner->InstancedArray[1]->Value : 0, 7);
				TestEqual(TEXT("second new sub-object's field written"), Owner->InstancedArray[2] ? Owner->InstancedArray[2]->Value : 0, 8);
			}
			TestEqual(TEXT("existing sub-object's field unchanged"), First->Value, 1);
			TestEqual(TEXT("existing sub-object not notified"), First->RecordedNotifications.Num(), 0);
			if (TestEqual(TEXT("owner notified once per added element"), Owner->RecordedNotifications.Num(), 2))
			{
				TestEqual(TEXT("ArrayAdd"), Owner->RecordedNotifications[0].ChangeType, EPropertyChangeType::ArrayAdd);
				TestEqual(TEXT("ArrayAdd"), Owner->RecordedNotifications[1].ChangeType, EPropertyChangeType::ArrayAdd);
			}

			// The second step re-imports the first added element as a reference, so no sub-object is created twice.
			int32 LiveSubObjectCount = 0;
			ForEachObjectWithOuter(Owner, [&LiveSubObjectCount](UObject* Object)
			{
				LiveSubObjectCount += IsValid(Object) && Object->IsA<UToolsetInstancedTestObject>() ? 1 : 0;
			});
			TestEqual(TEXT("one live sub-object per element"), LiveSubObjectCount, 3);
		});

		It(TEXT("leaves an array of structs holding sub-objects unchanged, and destroys the sub-object it created, when an added element's sibling field is refused."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner]()
			{
				const FString Json = FString::Printf(TEXT(R"json({"holderArray": [{"count": {}, "instancedObject": {"refPath": "%s", "value": 1}}]})json"),
					*UToolsetInstancedTestObject::StaticClass()->GetPathName());
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Owner, Json));
			});
			TestEqual(TEXT("array unchanged"), Owner->HolderArray.Num(), 0);
			TestEqual(TEXT("no notifications"), Owner->RecordedNotifications.Num(), 0);

			int32 LiveSubObjectCount = 0;
			ForEachObjectWithOuter(Owner, [&LiveSubObjectCount](UObject* Object)
			{
				LiveSubObjectCount += IsValid(Object) && Object->IsA<UToolsetInstancedTestObject>() ? 1 : 0;
			});
			TestEqual(TEXT("no live sub-object left behind"), LiveSubObjectCount, 0);
		});

		It(TEXT("inserts a new sub-object in front of an existing one without reusing it."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Existing = NewObject<UToolsetInstancedTestObject>(Owner);
			Existing->Value = 1;
			Owner->InstancedArray = {Existing};

			// The converter keeps the live pointer in a slot it resizes over, so a same-class element inserted in front of
			// Existing would otherwise be written into Existing instead of a new object.
			const TSharedPtr<FJsonObject> Current = JsonStringToJsonObject(UToolsetLibrary::GetObjectProperties(Owner, {TEXT("instancedArray")}));
			const TArray<TSharedPtr<FJsonValue>>* CurrentElements = nullptr;
			if (Current.IsValid())
			{
				Current->TryGetArrayField(TEXT("instancedArray"), CurrentElements);
			}
			TestNotNull(TEXT("current array read"), CurrentElements);
			if (!CurrentElements)
			{
				return;
			}
			const TSharedRef<FJsonObject> Added = MakeShared<FJsonObject>();
			Added->SetStringField(TEXT("refPath"), UToolsetInstancedTestObject::StaticClass()->GetPathName());
			Added->SetNumberField(TEXT("value"), 7);
			TArray<TSharedPtr<FJsonValue>> NewElements = {MakeShared<FJsonValueObject>(Added)};
			NewElements.Append(*CurrentElements);
			const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetArrayField(TEXT("instancedArray"), NewElements);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, JsonToString(Root)));
			if (TestEqual(TEXT("one element inserted"), Owner->InstancedArray.Num(), 2))
			{
				TestTrue(TEXT("new sub-object in front"), Owner->InstancedArray[0] && Owner->InstancedArray[0] != Existing);
				TestEqual(TEXT("new sub-object's field written"), Owner->InstancedArray[0] ? Owner->InstancedArray[0]->Value : 0, 7);
				TestTrue(TEXT("existing sub-object moved back"), Owner->InstancedArray[1] == Existing);
			}
			TestEqual(TEXT("existing sub-object untouched"), Existing->Value, 1);
			TestEqual(TEXT("existing sub-object not notified"), Existing->RecordedNotifications.Num(), 0);
		});

		It(TEXT("edits the sub-object held by a set option as its own object, and keeps it when a field is refused."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			Instance->Value = 3;
			Owner->OptionalInstancedObject.Emplace(Instance);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"optionalInstancedObject": {"value": 5}})json")));
			TestTrue(TEXT("same instance kept"), Owner->OptionalInstancedObject.IsSet() && Owner->OptionalInstancedObject.GetValue() == Instance);
			TestEqual(TEXT("edited in place"), Instance->Value, 5);
			TestEqual(TEXT("sub-object notified once"), Instance->RecordedNotifications.Num(), 1);
			if (TestEqual(TEXT("owner notified once"), Owner->RecordedNotifications.Num(), 1))
			{
				TestEqual(TEXT("for the option"), Owner->RecordedNotifications[0].ActivePropertyName, FString(TEXT("OptionalInstancedObject")));
			}

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"optionalInstancedObject": {"value": {}}})json")));
			});
			TestEqual(TEXT("refused field kept its previous value"), Instance->Value, 5);
			TestEqual(TEXT("no further sub-object notification"), Instance->RecordedNotifications.Num(), 1);
			TestEqual(TEXT("no further owner notification"), Owner->RecordedNotifications.Num(), 1);
		});

		It(TEXT("notifies a sub-object's own sub-object and both owners for a nested edit, and none of them for a refused one."), [this]()
		{
			UToolsetInstancedOwnerTestObject* Owner = NewObject<UToolsetInstancedOwnerTestObject>();
			UToolsetInstancedTestObject* Instance = NewObject<UToolsetInstancedTestObject>(Owner);
			UToolsetInstancedTestObject* Nested = NewObject<UToolsetInstancedTestObject>(Instance);
			Owner->InstancedObject = Instance;
			Instance->Nested = Nested;

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"instancedObject": {"nested": {"value": 9}}})json")));
			TestEqual(TEXT("nested field written"), Nested->Value, 9);
			if (TestEqual(TEXT("nested sub-object notified once"), Nested->RecordedNotifications.Num(), 1))
			{
				TestEqual(TEXT("for its own field"), Nested->RecordedNotifications[0].ActivePropertyName, FString(TEXT("Value")));
			}
			if (TestEqual(TEXT("middle sub-object notified once"), Instance->RecordedNotifications.Num(), 1))
			{
				TestEqual(TEXT("for the property holding the nested one"), Instance->RecordedNotifications[0].ActivePropertyName, FString(TEXT("Nested")));
			}
			if (TestEqual(TEXT("owner notified once"), Owner->RecordedNotifications.Num(), 1))
			{
				TestEqual(TEXT("for the property holding the middle one"), Owner->RecordedNotifications[0].ActivePropertyName, FString(TEXT("InstancedObject")));
			}
			TestEqual(TEXT("nested sub-object pre-changed once"), Nested->RecordedPreChanges.Num(), 1);
			TestEqual(TEXT("middle sub-object pre-changed once"), Instance->RecordedPreChanges.Num(), 1);
			TestEqual(TEXT("owner pre-changed once"), Owner->RecordedPreChanges.Num(), 1);

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Owner]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(Owner, TEXT(R"json({"instancedObject": {"nested": {"value": {}}}})json")));
			});
			TestEqual(TEXT("refused nested field kept its previous value"), Nested->Value, 9);
			TestEqual(TEXT("no further nested notification"), Nested->RecordedNotifications.Num(), 1);
			TestEqual(TEXT("no further middle notification"), Instance->RecordedNotifications.Num(), 1);
			TestEqual(TEXT("no further owner notification"), Owner->RecordedNotifications.Num(), 1);
			TestEqual(TEXT("no further nested pre-change"), Nested->RecordedPreChanges.Num(), 1);
			TestEqual(TEXT("no further middle pre-change"), Instance->RecordedPreChanges.Num(), 1);
			TestEqual(TEXT("no further owner pre-change"), Owner->RecordedPreChanges.Num(), 1);
		});
	});

	Describe(TEXT("SetObjectProperties by dotted key"), [this]()
	{
		It(TEXT("writes a nested struct field"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			TestTrue(TEXT("set"), UToolsetLibrary::SetObjectProperties(
				Object, TEXT(R"json({"NestedStruct.Inner.Name": "deep"})json")));
			TestEqual(TEXT("value"), Object->NestedStruct.Inner.Name, FString(TEXT("deep")));
		});

		It(TEXT("is indistinguishable from the equivalent nested JSON"), [this]()
		{
			UToolsetContainerTestObject* Dotted = NewObject<UToolsetContainerTestObject>();
			UToolsetContainerTestObject* Nested = NewObject<UToolsetContainerTestObject>();
			Dotted->ResetNotifications();
			Nested->ResetNotifications();

			UToolsetLibrary::SetObjectProperties(Dotted, TEXT(R"json({"StructProp.Name": "x"})json"));
			UToolsetLibrary::SetObjectProperties(
				Nested, TEXT(R"json({"StructProp": {"Name": "x"}})json"));

			TestEqual(TEXT("same value"), Dotted->StructProp.Name, Nested->StructProp.Name);
			TestEqual(TEXT("same notification count"),
				Dotted->RecordedNotifications.Num(), Nested->RecordedNotifications.Num());
		});

		It(TEXT("reports a collision between a dotted key and an explicit nested object"), [this]()
		{
			// Anchored on the closing quote: an unanchored "StructProp" is a substring of
			// "StructProp.Name" and would pass without the second key ever being named.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::SetObjectProperties(Object,
					TEXT(R"json({"StructProp.Name": "a", "StructProp": {"Name": "b"}})json"));
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("names the dotted key"), Exception.Contains(TEXT("'StructProp.Name'")));
			TestTrue(TEXT("names the nested key"), Exception.Contains(TEXT("'StructProp'")));
		});

		It(TEXT("reports a collision between a subscripted key and one addressing inside it"), [this]()
		{
			// The one collision class the bracketless-prefix check cannot see: Find("[") stops at the
			// first bracket, so both keys reduce to "OuterArray", which neither key spells and which
			// is therefore absent from the key list. Left undetected, both writes land on the same
			// element and the survivor is whichever the subscripted-write loop reaches last.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.SetNum(1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::SetObjectProperties(Object, TEXT(
					R"json({"OuterArray[0]": {"InnerItems": [1]}, "OuterArray[0].InnerItems": [9]})json"));
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("names the enclosing element key"),
				Exception.Contains(TEXT("'OuterArray[0]'")));
			TestTrue(TEXT("names the key reaching inside it"),
				Exception.Contains(TEXT("'OuterArray[0].InnerItems'")));
		});

		It(TEXT("requires a separator before treating one subscripted key as enclosing another"), [this]()
		{
			// Exercised directly rather than through SetObjectProperties, because the vulnerable shape
			// needs two sibling fields where one name prefixes the other, and no fixture struct has
			// such a pair. A trailing "]" supplies its own boundary, so an index pair like "A[1]" and
			// "A[10]" would pass even without the separator test - the case that actually needs it is
			// a field name continuing past the shorter key.
			using namespace UE::ToolsetRegistry::Internal;
			auto Desugar = [](const TCHAR* Json)
			{
				TSharedPtr<FJsonObject> Parsed = JsonStringToJsonObject(Json);
				TArray<FString> Subscripted;
				TMap<FString, FString> Desugared;
				return PropertyPath::DesugarDottedKeys(Parsed.ToSharedRef(), Subscripted, Desugared)
					.HasError();
			};

			TestFalse(TEXT("sibling whose name merely extends the other is allowed"),
				Desugar(TEXT(R"json({"A[0].B": 1, "A[0].BC": 2})json")));
			TestTrue(TEXT("but a genuinely enclosed field is refused"),
				Desugar(TEXT(R"json({"A[0].B": 1, "A[0].B.C": 2})json")));

			// "[" encloses just as "." does: the shorter key writes the leaf container whole and the
			// longer one writes into an element of it. Only "." was checked at first, so this pair
			// slipped through while its dot-separated analogue directly above was refused.
			TestTrue(TEXT("a subscript on the leaf the shorter key writes whole is refused"),
				Desugar(TEXT(R"json({"A[0].B": [1, 2], "A[0].B[1]": 9})json")));
			TestFalse(TEXT("a longer index is still not a prefix"),
				Desugar(TEXT(R"json({"A[1]": 1, "A[10]": 2})json")));

			// An enclosing key need not be the whole path before the bracket: checking only that
			// spelling missed a dotted ancestor, which the plain-key loop writes whole while the
			// subscripted loop writes inside it.
			TestTrue(TEXT("a dotted ancestor of a subscripted key is refused"),
				Desugar(TEXT(R"json({"A": {"B": [1]}, "A.B[0]": 2})json")));

			// Distinct spellings of one element: Atoi reads both indices as 0, and a bare map key is
			// the quoted key. Comparing raw text let both writes through.
			TestTrue(TEXT("a padded index is the same element"),
				Desugar(TEXT(R"json({"A[0]": 1, "A[00]": 2})json")));
			TestTrue(TEXT("a bare key is the same element as its quoted form"),
				Desugar(TEXT(R"json({"M[Alpha]": 1, "M[\"Alpha\"]": 2})json")));

			// Different elements of one container still both apply - the rule refuses overlap, not
			// sibling writes.
			TestFalse(TEXT("distinct indices are not overlapping"),
				Desugar(TEXT(R"json({"A[0]": 1, "A[1]": 2})json")));
			TestFalse(TEXT("distinct keys are not overlapping"),
				Desugar(TEXT(R"json({"M[\"a\"]": 1, "M[\"b\"]": 2})json")));
		});

		It(TEXT("names a real caller-supplied key on a 3-segment collision, not a synthesised intermediate"), [this]()
		{
			// "NestedStruct.Inner" only exists as an object node because this call's own desugar pass
			// creates it while walking "NestedStruct.Inner.Name" - an implementation that names the
			// top-level segment ("NestedStruct") would report a key the caller never wrote in either of
			// their two literal keys ("NestedStruct.Inner.Name" and "NestedStruct.Inner" itself).
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::SetObjectProperties(Object, TEXT(
					R"json({"NestedStruct.Inner.Name": "x", "NestedStruct.Inner": {"Name": "y"}})json"));
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("names the 3-segment key"), Exception.Contains(TEXT("'NestedStruct.Inner.Name'")));
			TestTrue(TEXT("names the caller's other literal key"), Exception.Contains(TEXT("'NestedStruct.Inner'")));
			TestFalse(TEXT("does not name the fictitious intermediate 'NestedStruct' alone"),
				Exception.Contains(TEXT("'NestedStruct'")));
		});

		It(TEXT("names the caller's own key when a dotted key's first segment is unknown"), [this]()
		{
			// Desugaring turns "Bogus.Name" into a synthesised top-level "Bogus" before the
			// unknown-key reporting runs, so an implementation that reports only what it finds in
			// the JSON object names a key the caller never wrote and cannot search their request for.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"Bogus.Name": "x"})json"));
			});
			TestTrue(TEXT("names the key the caller wrote"),
				ExceptionHandler.GetException().Contains(TEXT("'Bogus.Name'")));
		});

		It(TEXT("still reports an unknown nested field against the right struct"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::SetObjectProperties(
					Object, TEXT(R"json({"StructProp.Nme": "x"})json"));
			});
			TestTrue(TEXT("names the struct"),
				ExceptionHandler.GetException().Contains(TEXT("ToolsetLibraryTestStruct")));
		});

		It(TEXT("writes a subscripted key rather than refusing it"), [this]()
		{
			// Once skipped with an explicit "not supported yet" refusal (Task 6's interim guard); now
			// resolves the element and writes it through the same mid-chain notification path a plain
			// nested-JSON write uses.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.SetNum(2);
			TArray<FName> SetNames;
			const bool bResult = UToolsetLibrary::SetObjectProperties(
				Object, TEXT(R"json({"OuterArray[1].InnerItems": [1, 2]})json"), SetNames);
			TestTrue(TEXT("reports success"), bResult);
			TestEqual(TEXT("element written"), Object->OuterArray[1].InnerItems.Num(), 2);
			TestTrue(TEXT("key reported as set"), SetNames.Contains(FName(TEXT("OuterArray[1].InnerItems"))));
		});
	});

	Describe(TEXT("SetObjectProperties by subscripted key"), [this]()
	{
		It(TEXT("writes one array element without touching its siblings"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.SetNum(3);
			Object->OuterArray[0].InnerItems = {1};
			Object->OuterArray[2].InnerItems = {3};

			TestTrue(TEXT("set"), UToolsetLibrary::SetObjectProperties(
				Object, TEXT(R"json({"OuterArray[1].InnerItems": [9, 9]})json")));

			TestEqual(TEXT("target written"), Object->OuterArray[1].InnerItems.Num(), 2);
			TestEqual(TEXT("sibling 0 untouched"), Object->OuterArray[0].InnerItems[0], 1);
			TestEqual(TEXT("sibling 2 untouched"), Object->OuterArray[2].InnerItems[0], 3);
		});

		It(TEXT("emits a notification carrying the element index"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.SetNum(2);
			Object->ResetNotifications();

			UToolsetLibrary::SetObjectProperties(
				Object, TEXT(R"json({"OuterArray[1].InnerItems": [4]})json"));

			if (TestTrue(TEXT("notified"), Object->RecordedNotifications.Num() > 0))
			{
				const FRecordedChangeEvent& Event = Object->RecordedNotifications.Last();
				TestEqual(TEXT("member property"), Event.MemberPropertyName, FString(TEXT("OuterArray")));
				const int32* Index = Event.ElementIndices.Find(TEXT("OuterArray"));
				if (TestNotNull(TEXT("element index recorded"), Index))
				{
					TestEqual(TEXT("element index"), *Index, 1);
				}
			}
		});

		It(TEXT("writes a map value by key"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->StructMap.Add(TEXT("Alpha"), FToolsetLibraryInnerStruct());
			TestTrue(TEXT("set"), UToolsetLibrary::SetObjectProperties(
				Object, TEXT(R"json({"StructMap[\"Alpha\"].InnerItems": [1, 2]})json")));
			TestEqual(TEXT("written"), Object->StructMap[TEXT("Alpha")].InnerItems.Num(), 2);
		});

		It(TEXT("reports an unmatched nested field found through a subscripted key"), [this]()
		{
			// The subscript resolves clean, so the failure only surfaces once the import recurses into
			// the element struct's own fields.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.AddDefaulted();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::SetObjectProperties(
					Object, TEXT(R"json({"OuterArray[0]": {"innerItems": [5], "bogus": 9}})json"));
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("names the struct and field, got: %s"), *Exception),
				Exception.Contains(TEXT("no such field on ToolsetLibraryInnerStruct: 'OuterArray[0].bogus'")));
		});

		It(TEXT("refuses to grow a container through a subscript"), [this]()
		{
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.SetNum(2);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::SetObjectProperties(
					Object, TEXT(R"json({"OuterArray[7].InnerItems": [1]})json"));
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("names the subscripted key"),
				Exception.Contains(TEXT("OuterArray[7].InnerItems")));
			TestTrue(TEXT("states the legal range"), Exception.Contains(TEXT("0..1")));
			TestTrue(TEXT("names the whole-container alternative"),
				Exception.Contains(TEXT("whole")));
			TestEqual(TEXT("array not grown"), Object->OuterArray.Num(), 2);
		});

		It(TEXT("commits sibling keys when one subscripted key fails"), [this]()
		{
			// Both keys are subscripted, so this exercises the subscripted-key loop rather than the
			// plain-key loop that runs before it.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.SetNum(2);
			TArray<FName> SetNames;
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object, &SetNames]()
			{
				UToolsetLibrary::SetObjectProperties(Object,
					TEXT(R"json({"OuterArray[9].InnerItems": [1], "OuterArray[1].InnerItems": [4, 5]})json"),
					SetNames);
			});
			TestEqual(TEXT("target written"), Object->OuterArray[1].InnerItems.Num(), 2);
			TestTrue(TEXT("committed key reported"),
				SetNames.Contains(FName(TEXT("OuterArray[1].InnerItems"))));
			TestFalse(TEXT("failed key not reported"),
				SetNames.Contains(FName(TEXT("OuterArray[9].InnerItems"))));
		});

		It(TEXT("rejects a JSON array value written to one element of a fixed-size array"), [this]()
		{
			// FixedArray is int32[4], so index 3 is the in-bounds neighbor an unguarded write would
			// reach: LeafAddress is already offset to element 2, and the converter would treat it as
			// a fresh base and stride from there.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->FixedArray[2] = 20;
			Object->FixedArray[3] = 30;
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::SetObjectProperties(
					Object, TEXT(R"json({"FixedArray[2]": [7, 8]})json"));
			});
			TestTrue(TEXT("names the key"),
				ExceptionHandler.GetException().Contains(TEXT("FixedArray[2]")));
			TestEqual(TEXT("target element unchanged"), Object->FixedArray[2], 20);
			TestEqual(TEXT("neighbour element untouched"), Object->FixedArray[3], 30);
		});

		It(TEXT("refuses a subscripted key that collides with its whole-container sibling"), [this]()
		{
			// Accepting both would make the outcome depend on which of the two write loops runs last,
			// which is what the dotted-key collision rule already refuses.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->OuterArray.SetNum(1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::SetObjectProperties(Object,
					TEXT(R"json({"OuterArray": [], "OuterArray[0].InnerItems": [9]})json"));
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("names the subscripted key"),
				Exception.Contains(TEXT("OuterArray[0].InnerItems")));
			// Quote-anchored: "OuterArray" is a substring of "OuterArray[0].InnerItems", so a bare
			// Contains would pass even if the message never named the second key at all.
			TestTrue(TEXT("names the bare key"), Exception.Contains(TEXT("'OuterArray'")));
		});

		It(TEXT("writes one element of a fixed-size array"), [this]()
		{
			// The scalar case the guard above declares safe, so it has to land, and land only on the
			// one index, since LeafAddress is already offset to it.
			UToolsetContainerTestObject* Object = NewObject<UToolsetContainerTestObject>();
			Object->FixedArray[2] = 20;
			Object->FixedArray[3] = 30;
			TestTrue(TEXT("set"), UToolsetLibrary::SetObjectProperties(
				Object, TEXT(R"json({"FixedArray[2]": 7})json")));
			TestEqual(TEXT("target element written"), Object->FixedArray[2], 7);
			TestEqual(TEXT("neighbour element untouched"), Object->FixedArray[3], 30);
		});

		It(TEXT("gates the top-level segment before resolving the path"), [this]()
		{
			// The subscripted-key loop is the only write route that can be more permissive than the
			// equivalent nested JSON, because it resolves the path itself instead of handing the
			// desugared object to the importer. An implementation that resolved first and gated the
			// result would answer a caller who may not write HiddenProperty at all with the
			// resolver's diagnosis - naming its C++ type and that it takes no subscript - where
			// {"hiddenProperty": ...} discloses only the opaque refusal.
			UToolsetJsonTestObject* Object = NewObject<UToolsetJsonTestObject>();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::SetObjectProperties(Object, TEXT(R"json({"hiddenProperty[0]": 1})json"));
			});
			const FString Exception = ExceptionHandler.GetException();
			TestTrue(TEXT("refused by the access gate"),
				Exception.Contains(TEXT("is not marked for Blueprint or editor access")));
			TestFalse(TEXT("does not leak the property's type"), Exception.Contains(TEXT("bool")));
			TestFalse(TEXT("does not leak the subscript-support wording"),
				Exception.Contains(TEXT("does not support")));
			TestFalse(TEXT("does not leak occupancy"), Exception.Contains(TEXT("out of range")));
		});
	});

	Describe(TEXT("ResetObjectProperties"), [this]()
	{
		It(TEXT("restores the archetype's value and clears the override recorded on it."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().Enable(Obj);
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": 3})json")));
			TestTrue(TEXT("set records an override"),
				GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::Replace);

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("floatField"))}));
			TestEqual(TEXT("archetype value restored"), Obj->FloatField, 0.f);
			TestTrue(TEXT("override cleared"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::None);
		});

		It(TEXT("clears the override of a value that already matches the archetype."), [this]()
		{
			// The write skips an unchanged value and sends no notification, so the clear cannot ride on it.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().Enable(Obj);
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": 3})json")));
			Obj->FloatField = 0.f;

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("floatField"))}));
			TestTrue(TEXT("override cleared"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::None);
		});

		It(TEXT("leaves the package clean for a property that matches the archetype with no record to clear."), [this]()
		{
			// The object needs a real package: MarkPackageDirty does nothing for the transient package.
			UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/ToolsetLibraryResetDirtyCheck_%s"), *FGuid::NewGuid().ToString()));
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>(Package);
			FOverridableManager::Get().Enable(Obj);
			Package->SetDirtyFlag(false);
			ON_SCOPE_EXIT
			{
				Package->SetDirtyFlag(false);
			};

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("floatField"))}));
			TestFalse(TEXT("package clean"), Package->IsDirty());
			TestTrue(TEXT("still no record"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::None);

			TestTrue(TEXT("empty list accepted"), UToolsetLibrary::ResetObjectProperties(Obj, {}));
			TestFalse(TEXT("package still clean"), Package->IsDirty());
		});

		It(TEXT("resets a struct member and clears its own override, leaving the other members alone."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().Enable(Obj);
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"structProp": {"name": "x", "items": [1]}})json")));

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("structProp.name"))}));
			TestEqual(TEXT("member restored"), Obj->StructProp.Name, FString());
			TestEqual(TEXT("other member kept"), Obj->StructProp.Items, TArray<int32>{1});
			TestTrue(TEXT("member override cleared"),
				GetOverrideOperation(Obj, {TEXT("StructProp"), TEXT("Name")}) == EOverriddenPropertyOperation::None);
		});

		It(TEXT("clears a member's record when the struct is reset whole with a value that already matches the archetype."), [this]()
		{
			// The member's record leaves the struct's own node Modified, so the struct is not taken for one with nothing to clear.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().Enable(Obj);
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"structProp": {"name": "x"}})json")));
			Obj->StructProp.Name = FString();

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("structProp"))}));
			TestTrue(TEXT("member record cleared"),
				GetOverrideOperation(Obj, {TEXT("StructProp"), TEXT("Name")}) == EOverriddenPropertyOperation::None);
			TestTrue(TEXT("struct record cleared"), GetOverrideOperation(Obj, {TEXT("StructProp")}) == EOverriddenPropertyOperation::None);
		});

		It(TEXT("resets one member of a struct the Override action recorded member by member, keeping its sibling overridden."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().Enable(Obj);
			UE::SendOverridePropertyEvent(Obj, MakeOverridePath(Obj->GetClass(), {TEXT("StructProp")}));
			Obj->StructProp.Name = TEXT("x");
			TestTrue(TEXT("sibling recorded"),
				GetOverrideOperation(Obj, {TEXT("StructProp"), TEXT("Items")}) == EOverriddenPropertyOperation::Replace);

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("structProp.name"))}));
			TestEqual(TEXT("member restored"), Obj->StructProp.Name, FString());
			TestTrue(TEXT("member override cleared"),
				GetOverrideOperation(Obj, {TEXT("StructProp"), TEXT("Name")}) == EOverriddenPropertyOperation::None);
			TestTrue(TEXT("sibling still overridden"),
				GetOverrideOperation(Obj, {TEXT("StructProp"), TEXT("Items")}) == EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("refuses a member of an always overridden struct, naming the struct, and keeps its value."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().Enable(Obj);
			Obj->AlwaysOverriddenStruct.Name = TEXT("kept");

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Reset reports failure"),
					UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("alwaysOverriddenStruct.name"))}));
			});
			const FString Msg = ExceptionHandler.GetException();
			TestTrue(FString::Printf(TEXT("names the overriding property, got: %s"), *Msg),
				Msg.Contains(TEXT("recorded on 'AlwaysOverriddenStruct'")));
			TestEqual(TEXT("value kept"), Obj->AlwaysOverriddenStruct.Name, FString(TEXT("kept")));
		});

		It(TEXT("resets the value of an object overridden as a whole, which has no record per property to clear."), [this]()
		{
			// An object added to an instance carries a Replace on itself rather than on each property.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().RestoreOverrideOperation(Obj, EOverriddenPropertyOperation::Replace, false);
			Obj->FloatField = 3.f;

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("floatField"))}));
			TestEqual(TEXT("archetype value restored"), Obj->FloatField, 0.f);
			TestTrue(TEXT("still covered by the object's record"),
				GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("refuses a subscript on an object that tracks overrides, and keeps the element."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->FixedArray[2] = 7;
			FOverridableManager::Get().Enable(Obj);

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Reset reports failure"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("FixedArray[2]"))}));
			});
			TestTrue(TEXT("names the subscript"), ExceptionHandler.GetException().Contains(TEXT("without the subscript")));
			TestEqual(TEXT("element kept"), Obj->FixedArray[2], 7);
		});

		It(TEXT("resets one element on an object that does not track overrides."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->FixedArray[2] = 7;
			Obj->FixedArray[3] = 9;

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("FixedArray[2]"))}));
			TestEqual(TEXT("element restored"), Obj->FixedArray[2], 0);
			TestEqual(TEXT("neighbour kept"), Obj->FixedArray[3], 9);
		});

		It(TEXT("resets every element of a fixed-size array named whole."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->FixedArray[0] = 7;
			Obj->FixedArray[3] = 9;

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("FixedArray"))}));
			TestEqual(TEXT("first element restored"), Obj->FixedArray[0], 0);
			TestEqual(TEXT("last element restored"), Obj->FixedArray[3], 0);
		});

		It(TEXT("resets an instanced sub-object from a nested archetype, and keeps it once it matches."), [this]()
		{
			// An object outered to a package has its class default object for archetype, so the chain is cached the way a
			// prefab instance's is. The template's sub-object is then instanced from a non-CDO archetype, the case an export
			// relative to the template names by bare name alone, which an import resolves to the instance's own sub-object.
			UToolsetInstancedOwnerTestObject* Grand =
				NewObject<UToolsetInstancedOwnerTestObject>(GetTransientPackage(), NAME_None, RF_ArchetypeObject);
			Grand->InstancedObject = NewObject<UToolsetInstancedTestObject>(Grand, TEXT("Sub"), RF_ArchetypeObject);
			Grand->InstancedObject->Value = 5;
			UToolsetInstancedOwnerTestObject* Template =
				NewObject<UToolsetInstancedOwnerTestObject>(GetTransientPackage(), NAME_None, RF_ArchetypeObject, Grand);
			UToolsetInstancedOwnerTestObject* Obj =
				NewObject<UToolsetInstancedOwnerTestObject>(GetTransientPackage(), NAME_None, RF_NoFlags, Template);
			FEditorCacheArchetypeManager& ArchetypeCache = FEditorCacheArchetypeManager::Get();
			ArchetypeCache.CacheArchetype(Template, Grand);
			ArchetypeCache.CacheArchetype(Obj, Template);
			ON_SCOPE_EXIT
			{
				ArchetypeCache.ResetCacheArchetype(Obj);
				ArchetypeCache.ResetCacheArchetype(Template);
			};
			if (!TestNotNull(TEXT("sub-object instanced"), Obj->InstancedObject.Get()))
			{
				return;
			}
			TestTrue(TEXT("archetype is the template"), Obj->GetArchetype() == Template);
			TestTrue(TEXT("template's sub-object has a non-CDO archetype"), Template->InstancedObject->IsDefaultSubobject());
			Obj->InstancedObject->Value = 9;

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("instancedObject"))}));
			if (!TestNotNull(TEXT("sub-object still set"), Obj->InstancedObject.Get()))
			{
				return;
			}
			TestEqual(TEXT("sub-object value restored"), Obj->InstancedObject->Value, 5);
			TestTrue(TEXT("reset sub-object is the instance's own"), Obj->InstancedObject->GetOuter() == Obj);

			UObject* const ResetSubObject = Obj->InstancedObject;
			TestTrue(TEXT("Second reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("instancedObject"))}));
			TestTrue(TEXT("matching sub-object kept"), Obj->InstancedObject == ResetSubObject);
		});

		It(TEXT("restores a number exactly, where its text would keep six decimals."), [this]()
		{
			UToolsetContainerTestObject* Template =
				NewObject<UToolsetContainerTestObject>(GetTransientPackage(), NAME_None, RF_ArchetypeObject);
			Template->FloatField = 0.3826834f;
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>(GetTransientPackage(), NAME_None, RF_NoFlags, Template);
			FEditorCacheArchetypeManager& ArchetypeCache = FEditorCacheArchetypeManager::Get();
			ArchetypeCache.CacheArchetype(Obj, Template);
			ON_SCOPE_EXIT
			{
				ArchetypeCache.ResetCacheArchetype(Obj);
			};
			Obj->FloatField = 9.f;

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("floatField"))}));
			TestTrue(TEXT("exact archetype value restored"), Obj->FloatField == Template->FloatField);
		});

		It(TEXT("refuses an object whose class is on the class block list, and keeps its values."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->FloatField = 3.f;

			UToolsetRegistrySettings* Settings = GetMutableDefault<UToolsetRegistrySettings>();
			TArray<FString> SavedBlockedClasses = MoveTemp(Settings->SetObjectPropertiesBlockedClasses);
			Settings->SetObjectPropertiesBlockedClasses = {TEXT("ToolsetContainerTestObject")};
			ON_SCOPE_EXIT
			{
				GetMutableDefault<UToolsetRegistrySettings>()->SetObjectPropertiesBlockedClasses = MoveTemp(SavedBlockedClasses);
			};

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Reset reports failure"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("floatField"))}));
			});
			TestTrue(TEXT("reported as blocked"), ExceptionHandler.GetException().Contains(TEXT("SetObjectPropertiesBlockedClasses")));
			TestEqual(TEXT("value kept"), Obj->FloatField, 3.f);
		});

		It(TEXT("reports failure when the archetype cannot provide the value, on an object that does not track overrides."), [this]()
		{
			// The archetype's array is empty, so the element has no value to reset to.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->IntArray = {1, 2, 3};

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Reset reports failure"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("IntArray[1]"))}));
			});
			TestEqual(TEXT("element kept"), Obj->IntArray[1], 2);
		});

		It(TEXT("keeps the override of a property whose write was refused, while the others reset."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().Enable(Obj);
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": 3, "intField": 4})json")));

			UToolsetRegistrySettings* Settings = GetMutableDefault<UToolsetRegistrySettings>();
			TArray<FString> SavedBlockedProperties = MoveTemp(Settings->SetObjectPropertiesBlockedProperties);
			Settings->SetObjectPropertiesBlockedProperties = {TEXT("ToolsetContainerTestObject.floatField")};
			ON_SCOPE_EXIT
			{
				GetMutableDefault<UToolsetRegistrySettings>()->SetObjectPropertiesBlockedProperties = MoveTemp(SavedBlockedProperties);
			};

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Reset reports failure"),
					UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("floatField")), FName(TEXT("intField"))}));
			});
			TestTrue(TEXT("reported as blocked"), ExceptionHandler.GetException().Contains(TEXT("SetObjectPropertiesBlockedProperties")));
			TestEqual(TEXT("blocked value kept"), Obj->FloatField, 3.f);
			TestTrue(TEXT("blocked override kept"),
				GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::Replace);
			TestEqual(TEXT("other value restored"), Obj->IntField, 0);
			TestTrue(TEXT("other override cleared"), GetOverrideOperation(Obj, {TEXT("IntField")}) == EOverriddenPropertyOperation::None);
		});

		It(TEXT("refuses an unknown property on an object that tracks overrides, naming it, and still resets the others."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().Enable(Obj);
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": 3})json")));

			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Reset reports failure"),
					UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("doesNotExist")), FName(TEXT("floatField"))}));
			});
			TestTrue(TEXT("names the unknown property"), ExceptionHandler.GetException().Contains(TEXT("doesNotExist")));
			TestEqual(TEXT("known value restored"), Obj->FloatField, 0.f);
			TestTrue(TEXT("known override cleared"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::None);
		});

		It(TEXT("leaves no record behind when the value had drifted from the archetype without one."), [this]()
		{
			// The write that restores the value records a replacement of its own, which the reset must clear as well.
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().Enable(Obj);
			Obj->FloatField = 3.f;
			TestTrue(TEXT("no record before"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::None);

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("floatField"))}));
			TestEqual(TEXT("archetype value restored"), Obj->FloatField, 0.f);
			TestTrue(TEXT("no record after"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::None);
		});

		It(TEXT("resets a container whole on an object that tracks overrides, and clears its record."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			FOverridableManager::Get().Enable(Obj);
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"intArray": [1, 2], "intMap": {"A": 1}})json")));
			TestTrue(TEXT("array recorded"), GetOverrideOperation(Obj, {TEXT("IntArray")}) == EOverriddenPropertyOperation::Replace);

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("intArray")), FName(TEXT("intMap"))}));
			TestTrue(TEXT("array emptied"), Obj->IntArray.IsEmpty());
			TestTrue(TEXT("map emptied"), Obj->IntMap.IsEmpty());
			TestTrue(TEXT("array record cleared"), GetOverrideOperation(Obj, {TEXT("IntArray")}) == EOverriddenPropertyOperation::None);
			TestTrue(TEXT("map record cleared"), GetOverrideOperation(Obj, {TEXT("IntMap")}) == EOverriddenPropertyOperation::None);
		});

		It(TEXT("raises error with null object."), [this]()
		{
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this]()
			{
				TestFalse(TEXT("Reset reports failure"), UToolsetLibrary::ResetObjectProperties(nullptr, {FName(TEXT("floatField"))}));
			});
			TestFalse(TEXT("raised"), ExceptionHandler.GetException().IsEmpty());
		});

		It(TEXT("raises error with destroyed object."), [this]()
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>();
			Obj->MarkAsGarbage();
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this, Obj]()
			{
				TestFalse(TEXT("Reset reports failure"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("floatField"))}));
			});
			TestFalse(TEXT("raised"), ExceptionHandler.GetException().IsEmpty());
		});
	});

	Describe(TEXT("GetAssetContentRoots"), [this]()
	{
		It(TEXT("includes the project's designated root."), [this]()
		{
			const FString ExpectedRoot =
				FString::Printf(TEXT("/%s/"), *UEditorAssetLibrary::GetProjectRootAssetDirectory());
			TArray<FString> Roots = UToolsetLibrary::GetAssetContentRoots();
			TestTrue(FString::Printf(TEXT("contains %s"), *ExpectedRoot), Roots.Contains(ExpectedRoot));
		});
	});

	Describe(TEXT("GetPluginContentPaths"), [this]()
	{
		It(TEXT("includes engine plugins only when requested."), [this]()
		{
			TArray<FString> ProjectOnly = UToolsetLibrary::GetPluginContentPaths(/*bIncludeEngine=*/false);
			TArray<FString> WithEngine = UToolsetLibrary::GetPluginContentPaths(/*bIncludeEngine=*/true);
			for (const FString& Path : ProjectOnly)
			{
				TestTrue(FString::Printf(TEXT("%s present with engine included"), *Path),
					WithEngine.Contains(Path));
			}
			TestTrue(TEXT("engine plugins add at least one path"), WithEngine.Num() > ProjectOnly.Num());
		});
	});

	Describe(TEXT("ValidateAssetPath"), [this]()
	{
		It(TEXT("accepts a path under the project's designated root."), [this]()
		{
			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			TestTrue(TEXT("accepted"),
				UToolsetLibrary::ValidateAssetPath(FString::Printf(TEXT("/%s/SomeFolder"), *Root)));
		});

		It(TEXT("rejects a path outside every valid root and raises a script error."), [this]()
		{
			FToolCallExceptionHandler ExceptionHandler;
			bool bAccepted = true;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				bAccepted = UToolsetLibrary::ValidateAssetPath(TEXT("/ThisMountDoesNotExist/Foo"));
			});
			TestFalse(TEXT("rejected"), bAccepted);
			TestNotEqual(TEXT("Raised error"), *ExceptionHandler.GetException(), TEXT(""));
		});

		It(TEXT("rejects a path under a real, registered mount that is not one of the project's valid roots."),
			[this]()
		{
			// Unlike "/ThisMountDoesNotExist/Foo" above, "/Engine/" is a real mount the engine
			// resolves to a filesystem path - GetAssetContentRoots deliberately excludes core
			// Engine content (unlike Engine plugin content, which it does allow) since creating
			// gameplay assets directly under /Engine/ isn't a normal toolset workflow, so this
			// proves rejection isn't just "unknown mount" detection.
			FToolCallExceptionHandler ExceptionHandler;
			bool bAccepted = true;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				bAccepted = UToolsetLibrary::ValidateAssetPath(TEXT("/Engine/Foo"));
			});
			TestFalse(TEXT("rejected"), bAccepted);
			TestNotEqual(TEXT("Raised error"), *ExceptionHandler.GetException(), TEXT(""));
		});

		It(TEXT("rejects a path that uses \"..\" to escape a valid root."), [this]()
		{
			// "/Game/../Engine/Foo" textually starts with the "/Game" root, but resolves to
			// "/Engine/Foo" once ".." is collapsed - proves the root check judges the resolved
			// path, not the unnormalized text.
			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			FToolCallExceptionHandler ExceptionHandler;
			bool bAccepted = true;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				bAccepted = UToolsetLibrary::ValidateAssetPath(
					FString::Printf(TEXT("/%s/../Engine/Foo"), *Root));
			});
			TestFalse(TEXT("rejected"), bAccepted);
			TestNotEqual(TEXT("Raised error"), *ExceptionHandler.GetException(), TEXT(""));
		});

		It(TEXT("accepts a path under a content-bearing engine plugin's mount."), [this]()
		{
			TArray<FString> ProjectOnly = UToolsetLibrary::GetPluginContentPaths(/*bIncludeEngine=*/false);
			TArray<FString> WithEngine = UToolsetLibrary::GetPluginContentPaths(/*bIncludeEngine=*/true);
			FString EnginePluginRoot;
			for (const FString& Path : WithEngine)
			{
				if (!ProjectOnly.Contains(Path))
				{
					EnginePluginRoot = Path;
					break;
				}
			}
			if (!TestFalse(TEXT("found an engine-only plugin content path"), EnginePluginRoot.IsEmpty()))
			{
				return;
			}
			TestTrue(TEXT("accepted"),
				UToolsetLibrary::ValidateAssetPath(FString::Printf(TEXT("%sFoo"), *EnginePluginRoot)));
		});

		It(TEXT("accepts a path under an ad hoc mount backed by the automation transient directory."),
			[this]()
		{
			// Regression guard: gating this on GIsAutomationTesting instead would accept every
			// path while any test runs, making the rejection test above impossible to write.
			const FString MountPoint = TEXT("/ToolsetLibraryValidateAssetPathTest/");
			const FString MountDir =
				FPaths::AutomationTransientDir() / TEXT("ToolsetLibraryValidateAssetPathTest");
			IFileManager::Get().MakeDirectory(*MountDir, /*Tree=*/true);
			FPackageName::RegisterMountPoint(MountPoint, MountDir);
			ON_SCOPE_EXIT
			{
				FPackageName::UnRegisterMountPoint(MountPoint, MountDir);
				IFileManager::Get().DeleteDirectory(*MountDir, /*RequireExists=*/false, /*Tree=*/true);
			};
			TestTrue(TEXT("accepted"),
				UToolsetLibrary::ValidateAssetPath(MountPoint.LeftChop(1) / TEXT("Foo")));
		});

		It(TEXT("rejects a path under a valid root when the writable-folder permission list denies it."),
			[this]()
		{
			// A UEFN project narrows writability via IAssetTools's writable-folder list to less
			// than "any plugin under the project's Plugins/ dir"; this proves ValidateAssetPath actually
			// consults that list rather than only the root/mount check.
			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			const FString FolderPath = FString::Printf(TEXT("/%s/WritableFolderFilterTest"), *Root);
			TestTrue(TEXT("accepted before the deny-list entry exists"),
				UToolsetLibrary::ValidateAssetPath(FolderPath));

			TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			const FName TestOwner = TEXT("ToolsetLibraryValidateAssetPathWritableFolderTest");
			WritableFolders->AddDenyListItem(TestOwner, FolderPath);
			ON_SCOPE_EXIT
			{
				WritableFolders->UnregisterOwner(TestOwner);
			};

			FToolCallExceptionHandler ExceptionHandler;
			bool bAccepted = true;
			ExceptionHandler.CaptureErrorsIn([&]()
			{
				bAccepted = UToolsetLibrary::ValidateAssetPath(FolderPath);
			});
			TestFalse(TEXT("rejected"), bAccepted);
			TestNotEqual(TEXT("Raised error"), *ExceptionHandler.GetException(), TEXT(""));
		});
	});

	Describe(TEXT("IsPathVisible"), [this]()
	{
		It(TEXT("returns true for a path with no visibility restrictions."), [this]()
		{
			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			TestTrue(TEXT("visible"),
				UToolsetLibrary::IsPathVisible(FString::Printf(TEXT("/%s/SomeFolder"), *Root)));
		});

		It(TEXT("falls back to the folder-visibility permission list when no asset exists at the path."),
			[this]()
		{
			// No asset lives at this path, so IsPathVisible can't consult the class-level check
			// IAssetTools::IsAssetVisible applies to a real FAssetData - proving it falls back to
			// the same folder-level check ValidateAssetPath's writable counterpart uses.
			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			const FString FolderPath = FString::Printf(TEXT("/%s/VisibilityFilterTest"), *Root);
			TestTrue(TEXT("visible before the deny-list entry exists"),
				UToolsetLibrary::IsPathVisible(FolderPath));

			TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
			const FName TestOwner = TEXT("ToolsetLibraryIsPathVisibleFolderTest");
			FolderPermissions->AddDenyListItem(TestOwner, FolderPath);
			ON_SCOPE_EXIT
			{
				FolderPermissions->UnregisterOwner(TestOwner);
			};

			TestFalse(TEXT("hidden"), UToolsetLibrary::IsPathVisible(FolderPath));
		});

		It(TEXT("rejects a path that uses \"..\" to reach a hidden folder."), [this]()
		{
			// ".../VisibleSibling/../HiddenPathTraversalTest" textually starts under a visible
			// folder, but resolves to ".../HiddenPathTraversalTest" once ".." is collapsed - proves
			// the check judges the resolved path, not the unnormalized text.
			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			const FString HiddenFolderPath = FString::Printf(TEXT("/%s/HiddenPathTraversalTest"), *Root);
			const FString SneakyPath =
				FString::Printf(TEXT("/%s/VisibleSibling/../HiddenPathTraversalTest"), *Root);

			TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
			const FName TestOwner = TEXT("ToolsetLibraryIsPathVisiblePathTraversalTest");
			FolderPermissions->AddDenyListItem(TestOwner, HiddenFolderPath);
			ON_SCOPE_EXIT
			{
				FolderPermissions->UnregisterOwner(TestOwner);
			};

			TestFalse(TEXT("hidden even when reached via a \"..\" segment"),
				UToolsetLibrary::IsPathVisible(SneakyPath));
		});

		It(TEXT("rejects a path that uses \"..\" next to a duplicate slash to reach a hidden folder."),
			[this]()
		{
			// A stray "//" left behind by collapsing ".." can dodge the permission list's exact-prefix match.
			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			const FString HiddenFolderPath = FString::Printf(TEXT("/%s/HiddenDuplicateSlashTest"), *Root);
			const FString SneakyPath =
				FString::Printf(TEXT("/%s/VisibleSibling/..//HiddenDuplicateSlashTest"), *Root);

			TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
			const FName TestOwner = TEXT("ToolsetLibraryIsPathVisibleDuplicateSlashTest");
			FolderPermissions->AddDenyListItem(TestOwner, HiddenFolderPath);
			ON_SCOPE_EXIT
			{
				FolderPermissions->UnregisterOwner(TestOwner);
			};

			TestFalse(TEXT("hidden even when reached via a \"..\" segment next to a duplicate slash"),
				UToolsetLibrary::IsPathVisible(SneakyPath));
		});

		It(TEXT("resolves a full object path to its package for the asset-level visibility check."),
			[this]()
		{
			// GetAssetsByPackageName only matches an exact package name, so a full object path
			// ("Package.Object") must be reduced to its package before the lookup. Denying the
			// asset's own PackagePath (read back from the registry, not hand-built) proves
			// IsPathVisible actually found it via the object path.
			UBlueprint* TestBlueprint = CreateTransientTestBlueprint(TEXT("ToolsetLibraryIsPathVisibleObjectPathTest"));
			const FString ObjectPath = TestBlueprint->GetPathName();

			FAssetRegistryModule& AssetRegistryModule =
				FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry");
			FAssetData AssetData = AssetRegistryModule.Get().GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
			if (!TestTrue(TEXT("asset registered"), AssetData.IsValid()))
			{
				return;
			}

			TestTrue(TEXT("visible before the deny-list entry exists"), UToolsetLibrary::IsPathVisible(ObjectPath));

			TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
			const FName TestOwner = TEXT("ToolsetLibraryIsPathVisibleObjectPathTest");
			FolderPermissions->AddDenyListItem(TestOwner, AssetData.PackagePath.ToString());
			ON_SCOPE_EXIT
			{
				FolderPermissions->UnregisterOwner(TestOwner);
			};

			TestFalse(TEXT("hidden once its resolved package's folder is denied, even passed as an object path"),
				UToolsetLibrary::IsPathVisible(ObjectPath));
		});
	});

	Describe(TEXT("IsPathWritable"), [this]()
	{
		It(TEXT("returns true for a path with no writable-folder restrictions."), [this]()
		{
			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			TestTrue(TEXT("writable"),
				UToolsetLibrary::IsPathWritable(FString::Printf(TEXT("/%s/SomeFolder"), *Root)));
		});

		It(TEXT("returns false, without raising, when the writable-folder permission list denies the path."),
			[this]()
		{
			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			const FString FolderPath = FString::Printf(TEXT("/%s/IsPathWritableFilterTest"), *Root);
			TestTrue(TEXT("writable before the deny-list entry exists"),
				UToolsetLibrary::IsPathWritable(FolderPath));

			TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			const FName TestOwner = TEXT("ToolsetLibraryIsPathWritableTest");
			WritableFolders->AddDenyListItem(TestOwner, FolderPath);
			ON_SCOPE_EXIT
			{
				WritableFolders->UnregisterOwner(TestOwner);
			};

			TestFalse(TEXT("not writable"), UToolsetLibrary::IsPathWritable(FolderPath));
		});

		It(TEXT("rejects a path that uses \"..\" to reach a denied folder."), [this]()
		{
			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			const FString DeniedFolderPath = FString::Printf(TEXT("/%s/DeniedPathTraversalTest"), *Root);
			const FString SneakyPath =
				FString::Printf(TEXT("/%s/VisibleSibling/../DeniedPathTraversalTest"), *Root);

			TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
			const FName TestOwner = TEXT("ToolsetLibraryIsPathWritablePathTraversalTest");
			WritableFolders->AddDenyListItem(TestOwner, DeniedFolderPath);
			ON_SCOPE_EXIT
			{
				WritableFolders->UnregisterOwner(TestOwner);
			};

			TestFalse(TEXT("not writable even when reached via a \"..\" segment"),
				UToolsetLibrary::IsPathWritable(SneakyPath));
		});
	});

	Describe(TEXT("Virtual path resolution"), [this]()
	{
		It(TEXT("ResolveAssetPath returns an already-internal path unchanged."), [this]()
		{
			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			const FString InternalPath = FString::Printf(TEXT("/%s/Foo"), *Root);
			TestEqual(TEXT("unchanged"), UToolsetLibrary::ResolveAssetPath(InternalPath), InternalPath);
		});

		It(TEXT("ConvertToVirtualPath returns Path unchanged when no virtual view is enabled."), [this]()
		{
			UContentBrowserSettings* Settings = GetMutableDefault<UContentBrowserSettings>();
			const bool bSavedShowAllFolder = Settings->bShowAllFolder;
			const bool bSavedOrganizeFolders = Settings->bOrganizeFolders;
			Settings->bShowAllFolder = false;
			Settings->bOrganizeFolders = false;
			ON_SCOPE_EXIT
			{
				Settings->bShowAllFolder = bSavedShowAllFolder;
				Settings->bOrganizeFolders = bSavedOrganizeFolders;
			};

			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			const FString InternalPath = FString::Printf(TEXT("/%s/Foo"), *Root);
			TestEqual(TEXT("unchanged"), UToolsetLibrary::ConvertToVirtualPath(InternalPath), InternalPath);
		});

		It(TEXT("ResolveAssetPath resolves a Content Browser \"/All\" virtual path back to its internal path."),
			[this]()
		{
			UContentBrowserSettings* Settings = GetMutableDefault<UContentBrowserSettings>();
			const bool bSavedShowAllFolder = Settings->bShowAllFolder;
			Settings->bShowAllFolder = true;
			ON_SCOPE_EXIT
			{
				Settings->bShowAllFolder = bSavedShowAllFolder;
			};

			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			const FString InternalPath = FString::Printf(TEXT("/%s/Foo"), *Root);
			const FString VirtualPath = UToolsetLibrary::ConvertToVirtualPath(InternalPath);
			if (!TestTrue(TEXT("virtual path differs from the internal one when \"/All\" is enabled"),
				VirtualPath != InternalPath))
			{
				return;
			}

			TestEqual(TEXT("resolved back to the internal path"),
				UToolsetLibrary::ResolveAssetPath(VirtualPath), InternalPath);

			// Only recognizable as virtual once ".." is collapsed away.
			const FString SneakyVirtualPath = VirtualPath.LeftChop(4) + TEXT("/Bogus/../Foo");
			TestEqual(TEXT("resolved back to the internal path via a \"..\" that only collapses into a recognizable virtual path"),
				UToolsetLibrary::ResolveAssetPath(SneakyVirtualPath), InternalPath);
		});

		It(TEXT("ValidateAssetPath accepts a Content Browser \"/All\" virtual path under a valid root."),
			[this]()
		{
			UContentBrowserSettings* Settings = GetMutableDefault<UContentBrowserSettings>();
			const bool bSavedShowAllFolder = Settings->bShowAllFolder;
			Settings->bShowAllFolder = true;
			ON_SCOPE_EXIT
			{
				Settings->bShowAllFolder = bSavedShowAllFolder;
			};

			const FString Root = UEditorAssetLibrary::GetProjectRootAssetDirectory();
			const FString InternalPath = FString::Printf(TEXT("/%s/Foo"), *Root);
			const FString VirtualPath = UToolsetLibrary::ConvertToVirtualPath(InternalPath);
			if (!TestTrue(TEXT("virtual path differs from the internal one when \"/All\" is enabled"),
				VirtualPath != InternalPath))
			{
				return;
			}

			TestTrue(TEXT("accepted"), UToolsetLibrary::ValidateAssetPath(VirtualPath));
		});
	});

	Describe(TEXT("GetAssetContentRoots visibility filter"), [this]()
	{
		It(TEXT("excludes a root hidden by the folder-visibility permission list only when requested."),
			[this]()
		{
			const FString Root = FString::Printf(TEXT("/%s/"), *UEditorAssetLibrary::GetProjectRootAssetDirectory());
			TestTrue(TEXT("included by default"), UToolsetLibrary::GetAssetContentRoots().Contains(Root));

			TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
			const FName TestOwner = TEXT("ToolsetLibraryGetAssetContentRootsVisibilityTest");
			FolderPermissions->AddDenyListItem(TestOwner, Root);
			ON_SCOPE_EXIT
			{
				FolderPermissions->UnregisterOwner(TestOwner);
			};

			TestTrue(TEXT("still included without the visibility requirement"),
				UToolsetLibrary::GetAssetContentRoots().Contains(Root));
			TestFalse(TEXT("excluded when visibility is required"),
				UToolsetLibrary::GetAssetContentRoots(/*bRequireVisible=*/true).Contains(Root));
		});
	});
	Describe(TEXT("path access parity with nested JSON"), [this]()
	{
		// A path is no more and no less permissive than the nested JSON addressing the same field.
		// Per-hop gating is a deliberate follow-up, so the second test below asserts the ABSENCE of
		// gating: read the design doc before "fixing" it. The write side's gate ordering is pinned
		// separately, under "SetObjectProperties by subscripted key".

		It(TEXT("gates a bare name and its dotted-path spelling identically, without leaking type info "
			"through the path form"), [this]()
		{
			UToolsetJsonTestObject* Object = NewObject<UToolsetJsonTestObject>();

			FToolCallExceptionHandler BareHandler;
			BareHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("HiddenProperty")});
			});
			const FString BareException = BareHandler.GetException();

			FToolCallExceptionHandler PathHandler;
			PathHandler.CaptureErrorsIn([Object]()
			{
				UToolsetLibrary::GetObjectProperties(Object, {TEXT("HiddenProperty.Anything")});
			});
			const FString PathException = PathHandler.GetException();

			TestTrue(TEXT("bare name refused"), BareException.Contains(TEXT("could not be read")));
			TestTrue(TEXT("path form refused the same way"), PathException.Contains(TEXT("could not be read")));

			// Task 5 fixed a leak where the path form, resolving before gating, returned
			// "'HiddenProperty' is a bool, which has no fields to address further" - disclosing both
			// the property's existence and its type. Neither spelling may disclose either.
			TestFalse(TEXT("bare form does not leak the type"), BareException.Contains(TEXT("bool")));
			TestFalse(TEXT("path form does not leak the type"), PathException.Contains(TEXT("bool")));
			TestFalse(TEXT("path form does not leak the resolve-failure wording"),
				PathException.Contains(TEXT("has no fields to address further")));
		});

		It(TEXT("leaves a nested field ungated, matching nested JSON today"), [this]()
		{
			// Deliberate: workflows depend on nested fields not being gated. If this starts failing,
			// per-hop gating has been enabled early - check the spec's Access gates section before
			// "fixing" the test.
			UToolsetContainerTestObject* DottedObject = NewObject<UToolsetContainerTestObject>();
			TestTrue(TEXT("dotted write allowed"), UToolsetLibrary::SetObjectProperties(
				DottedObject, TEXT(R"json({"StructProp.Name": "x"})json")));
			TestEqual(TEXT("dotted write applied"), DottedObject->StructProp.Name, FString(TEXT("x")));

			UToolsetContainerTestObject* NestedObject = NewObject<UToolsetContainerTestObject>();
			TestTrue(TEXT("nested write allowed"), UToolsetLibrary::SetObjectProperties(
				NestedObject, TEXT(R"json({"StructProp": {"Name": "y"}})json")));
			TestEqual(TEXT("nested write applied"), NestedObject->StructProp.Name, FString(TEXT("y")));
		});
	});
}


BEGIN_DEFINE_SPEC(
	FToolsetLibraryUndoTransactionSpec,
	"AIAssistant.ToolsetRegistry.ToolsetLibrary.UndoTransaction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	UToolsetJsonTestObject* TestObject = nullptr;

	// Reset the global transaction buffer so each test starts without prior
	// undo entries leaking in from other tests.
	void ResetTransactions()
	{
		if (GEditor && GEditor->Trans)
		{
			GEditor->Trans->Reset(
				NSLOCTEXT(
					"FToolsetLibraryUndoTransactionSpec",
					"ResetReason",
					"Test setup"));
		}
	}

	// Begin/end a single transaction that toggles TestObject->VisibleProperty,
	// committing it to the global undo stack.
	void RecordToggleTransaction()
	{
		GEditor->BeginTransaction(
			TEXT("FToolsetLibraryUndoTransactionSpec"),
			NSLOCTEXT(
				"FToolsetLibraryUndoTransactionSpec",
				"ToggleTransactionTitle",
				"Toggle VisibleProperty"),
			TestObject);
		TestObject->Modify();
		TestObject->VisibleProperty = !TestObject->VisibleProperty;
		GEditor->EndTransaction();
	}

END_DEFINE_SPEC(FToolsetLibraryUndoTransactionSpec)

void FToolsetLibraryUndoTransactionSpec::Define()
{
	if (!GEditor)
	{
		AddInfo(TEXT("Test skipped: No GEditor available."));
		return;
	}

	BeforeEach([this]
	{
		ResetTransactions();
		TestObject = NewObject<UToolsetJsonTestObject>(
			GetTransientPackage(),
			NAME_None,
			RF_Transient | RF_Transactional);
		TestObject->AddToRoot();
	});

	AfterEach([this]
	{
		if (TestObject)
		{
			TestObject->RemoveFromRoot();
			TestObject = nullptr;
		}
		ResetTransactions();
	});

	Describe("with no committed transaction on the stack", [this]
	{
		It("returns false and leaves the object unchanged", [this]
		{
			TestObject->VisibleProperty = true;
			const bool bUndone = UToolsetLibrary::UndoTransaction();
			TestFalse(TEXT("UndoTransaction return value"), bUndone);
			TestTrue(TEXT("VisibleProperty unchanged"), TestObject->VisibleProperty);
		});
	});

	Describe("with a committed transaction modifying an object", [this]
	{
		It("reverts the modification and returns true", [this]
		{
			RecordToggleTransaction();
			TestTrue(TEXT("VisibleProperty after transaction"), TestObject->VisibleProperty);

			const bool bUndone = UToolsetLibrary::UndoTransaction();

			TestTrue(TEXT("UndoTransaction return value"), bUndone);
			TestFalse(TEXT("VisibleProperty reverted"), TestObject->VisibleProperty);
		});

		It("with bCanRedo=false removes the transaction from the buffer", [this]
		{
			RecordToggleTransaction();
			const int32 QueueLengthBefore = GEditor->Trans->GetQueueLength();
			TestEqual(TEXT("Transaction is on the queue"), QueueLengthBefore, 1);

			UToolsetLibrary::UndoTransaction(/*bCanRedo=*/false);

			// With bCanRedo=false the transaction is popped off the queue
			// entirely so the user has no zombie redo entry to deal with.
			TestEqual(
				TEXT("Queue length after rollback"),
				GEditor->Trans->GetQueueLength(), 0);
		});

		It("with bCanRedo=true keeps the transaction available for redo", [this]
		{
			RecordToggleTransaction();

			UToolsetLibrary::UndoTransaction(/*bCanRedo=*/true);

			TestFalse(TEXT("VisibleProperty reverted"), TestObject->VisibleProperty);
			TestEqual(
				TEXT("Queue length unchanged"),
				GEditor->Trans->GetQueueLength(), 1);
			TestEqual(
				TEXT("Undo count incremented"),
				GEditor->Trans->GetUndoCount(), 1);
		});
	});

	Describe("GetActiveUndoCount", [this]
	{
		It("returns zero on an empty stack", [this]
		{
			TestEqual(
				TEXT("Active undo count when stack is empty"),
				UToolsetLibrary::GetActiveUndoCount(), 0);
		});

		It("returns the count of committed entries above the redo split", [this]
		{
			RecordToggleTransaction();
			TestEqual(
				TEXT("After one commit"),
				UToolsetLibrary::GetActiveUndoCount(), 1);

			RecordToggleTransaction();
			TestEqual(
				TEXT("After two commits"),
				UToolsetLibrary::GetActiveUndoCount(), 2);
		});

		It("excludes entries that have been moved into the redo half", [this]
		{
			RecordToggleTransaction();
			UToolsetLibrary::UndoTransaction(/*bCanRedo=*/true);

			// The entry is still on the queue (length 1) but sits in the
			// redo half (undo count 1); active count is the difference.
			TestEqual(
				TEXT("Active undo count after one undo with redo retained"),
				UToolsetLibrary::GetActiveUndoCount(), 0);
		});

		It("does not change when a begin/end pair makes no modifications", [this]
		{
			RecordToggleTransaction();
			const int32 Before = UToolsetLibrary::GetActiveUndoCount();

			// Open and close a transaction without modifying any UObjects.
			// UTransBuffer::End drops the transient record from the buffer,
			// so the active count must stay put.
			GEditor->BeginTransaction(
				TEXT("FToolsetLibraryUndoTransactionSpec"),
				NSLOCTEXT(
					"FToolsetLibraryUndoTransactionSpec",
					"EmptyTransactionTitle",
					"Empty transaction"),
				nullptr);
			GEditor->EndTransaction();

			TestEqual(
				TEXT("Active undo count unchanged after empty begin/end"),
				UToolsetLibrary::GetActiveUndoCount(), Before);
		});
	});

	Describe("SetObjectProperties", [this]
	{
		It("records one undo step for a call that changes a value, which undo reverts", [this]
		{
			TestTrue(TEXT("Set succeeded"),
				UToolsetLibrary::SetObjectProperties(TestObject, TEXT(R"json({"visibleProperty": true})json")));
			TestEqual(TEXT("One undo step"), UToolsetLibrary::GetActiveUndoCount(), 1);

			UToolsetLibrary::UndoTransaction();
			TestFalse(TEXT("Undo restored the value"), TestObject->VisibleProperty);
		});

		It("records no undo step for a refused key or an unchanged value", [this]
		{
			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this]()
			{
				TestFalse(TEXT("Refused key reports failure"),
					UToolsetLibrary::SetObjectProperties(TestObject, TEXT(R"json({"visibleProperty": {}})json")));
			});
			TestTrue(TEXT("Unchanged value accepted"),
				UToolsetLibrary::SetObjectProperties(TestObject, TEXT(R"json({"visibleProperty": false})json")));
			TestEqual(TEXT("No undo step"), UToolsetLibrary::GetActiveUndoCount(), 0);
		});

		It("records one undo step for the keys that apply when another key is refused, which undo reverts", [this]
		{
			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					TestObject, TEXT(R"json({"structProperty": {"x": 1}, "visibleProperty": {}})json")));
			});
			TestEqual(TEXT("Applied key written"), TestObject->StructProperty.X, 1.0);
			TestEqual(TEXT("One undo step"), UToolsetLibrary::GetActiveUndoCount(), 1);

			UToolsetLibrary::UndoTransaction();
			TestEqual(TEXT("Undo restored the applied key"), TestObject->StructProperty.X, 0.0);
		});
	});

	Describe("ResetObjectProperties and OverrideUnchangedValues", [this]
	{
		It("records one undo step for a reset, which undo reverts with the override records", [this]
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
			FOverridableManager::Get().Enable(Obj);
			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(Obj, TEXT(R"json({"floatField": 3, "intField": 4})json")));
			ResetTransactions();

			TestTrue(TEXT("Reset succeeded"), UToolsetLibrary::ResetObjectProperties(Obj, {FName(TEXT("floatField")), FName(TEXT("intField"))}));
			TestEqual(TEXT("One undo step"), UToolsetLibrary::GetActiveUndoCount(), 1);
			TestTrue(TEXT("record cleared"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::None);

			UToolsetLibrary::UndoTransaction();
			TestEqual(TEXT("Undo restored the first value"), Obj->FloatField, 3.f);
			TestEqual(TEXT("Undo restored the second value"), Obj->IntField, 4);
			TestTrue(TEXT("Undo restored the record"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::Replace);
		});

		It("records one undo step for a pinned unchanged value, which undo removes", [this]
		{
			UToolsetContainerTestObject* Obj = NewObject<UToolsetContainerTestObject>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
			Obj->FloatField = 2.5f;
			FOverridableManager::Get().Enable(Obj);

			TestTrue(TEXT("Set succeeded"), UToolsetLibrary::SetObjectProperties(
				Obj, TEXT(R"json({"floatField": 2.5})json"), ESetObjectPropertiesFlags::OverrideUnchangedValues));
			TestEqual(TEXT("One undo step"), UToolsetLibrary::GetActiveUndoCount(), 1);
			TestTrue(TEXT("record added"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::Replace);

			UToolsetLibrary::UndoTransaction();
			TestEqual(TEXT("value untouched"), Obj->FloatField, 2.5f);
			TestTrue(TEXT("Undo removed the record"), GetOverrideOperation(Obj, {TEXT("FloatField")}) == EOverriddenPropertyOperation::None);
		});
	});

}

BEGIN_DEFINE_SPEC(FToolsetLibraryNestedValueSpec, "AIAssistant.ToolsetRegistry.ToolsetLibrarySpec.NestedValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	TObjectPtr<UToolsetContainerTestObject> Obj;
END_DEFINE_SPEC(FToolsetLibraryNestedValueSpec)

void FToolsetLibraryNestedValueSpec::Define()
{
	using namespace UE::ToolsetRegistry;
	using namespace UE::ToolsetRegistry::Internal;

	static const FName OpacityName(TEXT("Opacity"));
	static const FName TintName(TEXT("Tint"));

	BeforeEach([this]
	{
		Obj = NewObject<UToolsetContainerTestObject>();
		Obj->AddToRoot();
	});

	AfterEach([this]
	{
		Obj->RemoveFromRoot();
		Obj = nullptr;
	});

	Describe(TEXT("FInstancedStruct"), [this]()
	{
		It(TEXT("switches to the type a _structType names, applying the JSON's fields to it."), [this]()
		{
			Obj->InstancedStructProp.InitializeAs<FToolsetLibraryTestStruct>();
			Obj->InstancedStructProp.GetMutable<FToolsetLibraryTestStruct>().Name = TEXT("before");

			const FString Json = FString::Printf(TEXT(R"json({"instancedStructProp": {"_structType": "%s", "name": "after"}})json"),
				*FToolsetLibraryNestedStruct::StaticStruct()->GetPathName());
			TestTrue(TEXT("Set reports success"), UToolsetLibrary::SetObjectProperties(Obj, Json));
			if (!TestTrue(TEXT("Holds the named type"), Obj->InstancedStructProp.GetScriptStruct() == FToolsetLibraryNestedStruct::StaticStruct()))
			{
				return;
			}
			TestEqual(TEXT("Field written on the new type"), Obj->InstancedStructProp.Get<FToolsetLibraryNestedStruct>().Name, FString(TEXT("after")));
			TestTrue(TEXT("GetObjectProperties reports the new type"), UToolsetLibrary::GetObjectProperties(Obj, { TEXT("InstancedStructProp") })
				.Contains(FToolsetLibraryNestedStruct::StaticStruct()->GetPathName()));
		});

		It(TEXT("fails, leaving the held struct, for a _structType that does not resolve."), [this]()
		{
			Obj->InstancedStructProp.InitializeAs<FToolsetLibraryTestStruct>();

			AddExpectedErrorPlain(TEXT("could not set"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT(R"json({"instancedStructProp": {"_structType": "/Script/NoSuchModule.NoSuchStruct"}})json")));
			});
			TestTrue(TEXT("Error names the property"), ExceptionHandler.GetException().Contains(TEXT("instancedStructProp")));
			TestTrue(TEXT("Held struct unchanged"), Obj->InstancedStructProp.GetScriptStruct() == FToolsetLibraryTestStruct::StaticStruct());
		});
	});

	Describe(TEXT("FInstancedPropertyBag"), [this]()
	{
		It(TEXT("sets the values inside a bag, round-tripping the JSON GetObjectProperties reports."), [this]()
		{
			FInstancedPropertyBag& Bag = Obj->PropertyBagProp;
			Bag.AddProperty(OpacityName, EPropertyBagPropertyType::Float);
			Bag.AddProperty(TintName, EPropertyBagPropertyType::Struct, TBaseStructure<FLinearColor>::Get());
			Bag.SetValueFloat(OpacityName, 1.f);
			Bag.SetValueStruct(TintName, FLinearColor::Red);

			const TSharedPtr<FJsonObject> Read = JsonStringToJsonObject(
				UToolsetLibrary::GetObjectProperties(Obj, { TEXT("PropertyBagProp") }));
			const TSharedPtr<FJsonObject>* BagJson = nullptr;
			if (!TestTrue(TEXT("The bag reads as an object"), Read.IsValid() && Read->TryGetObjectField(TEXT("propertyBagProp"), BagJson)) || !BagJson)
			{
				return;
			}
			(*BagJson)->SetNumberField(TEXT("opacity"), 0.25);
			const TSharedPtr<FJsonObject>* TintJson = nullptr;
			if (!TestTrue(TEXT("The struct value reads as an object"), (*BagJson)->TryGetObjectField(TEXT("tint"), TintJson)) || !TintJson)
			{
				return;
			}
			(*TintJson)->SetNumberField(TEXT("r"), 0.0);
			(*TintJson)->SetNumberField(TEXT("b"), 1.0);

			TestTrue(TEXT("Set reports success"), UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Read.ToSharedRef())));
			TestEqual(TEXT("Float value"), Bag.GetValueFloat(OpacityName).GetValue(), 0.25f);
			TestTrue(TEXT("Struct value"), Bag.GetValueStruct<FLinearColor>(TintName).GetValue()->Equals(FLinearColor::Blue));
		});

		It(TEXT("sets a bag's values through a map element's struct field."), [this]()
		{
			FInstancedPropertyBag& Bag = Obj->BagHolderMap.Add(TEXT("rule")).Properties;
			Bag.AddProperty(TintName, EPropertyBagPropertyType::Struct, TBaseStructure<FLinearColor>::Get());
			Bag.SetValueStruct(TintName, FLinearColor::Red);

			TestTrue(TEXT("Set reports success"), UToolsetLibrary::SetObjectProperties(Obj,
				TEXT(R"json({"bagHolderMap": {"rule": {"properties": {"tint": {"r": 0, "g": 0, "b": 1, "a": 1}}}}})json")));
			TestTrue(TEXT("Struct value"), Obj->BagHolderMap.FindChecked(TEXT("rule")).Properties
				.GetValueStruct<FLinearColor>(TintName).GetValue()->Equals(FLinearColor::Blue));
		});

		It(TEXT("reports a key that names no property in the bag."), [this]()
		{
			Obj->PropertyBagProp.AddProperty(OpacityName, EPropertyBagPropertyType::Float);

			AddExpectedErrorPlain(TEXT("noSuchValue"), EAutomationExpectedErrorFlags::Contains, 1);
			FToolCallExceptionHandler ExceptionHandler;
			ExceptionHandler.CaptureErrorsIn([this]()
			{
				TestFalse(TEXT("Set reports failure"), UToolsetLibrary::SetObjectProperties(
					Obj, TEXT(R"json({"propertyBagProp": {"noSuchValue": 2}})json")));
			});
			TestTrue(TEXT("Error names the key"), ExceptionHandler.GetException().Contains(TEXT("noSuchValue")));
		});
	});

	Describe(TEXT("TMap"), [this]()
	{
		It(TEXT("sets a value in a map keyed by FGuid, round-tripping the JSON GetObjectProperties reports."), [this]()
		{
			const FGuid Key = FGuid::NewGuid();
			Obj->GuidKeyedMap.Add(Key).Name = TEXT("before");

			const TSharedPtr<FJsonObject> Read = JsonStringToJsonObject(UToolsetLibrary::GetObjectProperties(Obj, { TEXT("GuidKeyedMap") }));
			const TSharedPtr<FJsonObject>* MapJson = nullptr;
			const TSharedPtr<FJsonObject>* EntryJson = nullptr;
			if (!TestTrue(TEXT("The entry reads under its hyphenated key"), Read.IsValid() && Read->TryGetObjectField(TEXT("guidKeyedMap"), MapJson)
				&& MapJson && (*MapJson)->TryGetObjectField(Key.ToString(EGuidFormats::DigitsWithHyphens), EntryJson)) || !EntryJson)
			{
				return;
			}
			(*EntryJson)->SetStringField(TEXT("name"), TEXT("after"));

			TestTrue(TEXT("Set reports success"), UToolsetLibrary::SetObjectProperties(Obj, JsonToString(Read.ToSharedRef())));
			TestEqual(TEXT("Value written"), Obj->GuidKeyedMap.FindChecked(Key).Name, FString(TEXT("after")));
		});
	});
}

#endif
