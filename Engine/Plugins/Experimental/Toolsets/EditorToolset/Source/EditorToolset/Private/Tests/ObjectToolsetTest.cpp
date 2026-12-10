// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ObjectToolsetTestFixtures.h"

#include "AssetToolsModule.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/DataAsset.h"
#include "Engine/Level.h"
#include "Engine/PrimaryAssetLabel.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Factories/BlueprintFactory.h"
#include "GameFramework/Actor.h"
#include "IAssetTools.h"
#include "Materials/MaterialAggregate.h"
#include "Misc/AutomationTest.h"
#include "ObjectToolset.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "UObject/OverridableManager.h"
#include "UObject/Package.h"
#include "UObject/PropertyVisitor.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FObjectToolsetSpec, "AIAssistant.Toolsets.EditorToolset.ObjectToolset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter
	| EAutomationTestFlags::CriticalPriority)

	// Captures the error raised by a tool call, or empty if none was raised.
	FString CaptureError(TFunction<void()> Body)
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler ExceptionHandler;
		ExceptionHandler.CaptureErrorsIn(MoveTemp(Body));
		return ExceptionHandler.GetException();
	}

	TSharedPtr<FJsonObject> ParseJson(const FString& JsonString)
	{
		TSharedPtr<FJsonObject> Result;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
		FJsonSerializer::Deserialize(Reader, Result);
		return Result;
	}

	// Whether some element of a names listing contains Fragment.
	bool HasElementContaining(const TArray<FString>& Listing, const TCHAR* Fragment)
	{
		return Listing.ContainsByPredicate([Fragment](const FString& Element)
		{
			return Element.Contains(Fragment);
		});
	}

	// The override FOverridableManager records on an object's ANumber.
	EOverriddenPropertyOperation GetANumberOverride(const UObjectToolsetTestObject* Object)
	{
		const FProperty* Property = FindFieldChecked<FProperty>(
			UObjectToolsetTestObject::StaticClass(), GET_MEMBER_NAME_CHECKED(UObjectToolsetTestObject, ANumber));
		return FOverridableManager::Get().GetOverriddenPropertyOperation(Object, FPropertyVisitorPath{FPropertyVisitorInfo(Property)});
	}

	// Where Blueprint fixtures are created
	TUniquePtr<FTestAssetSandbox> Sandbox;

	UBlueprint* CreateBlueprint(UClass* ParentClass)
	{
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		const FString Name = FTestAssetSandbox::UniqueName(TEXT("BP_ObjectToolsetTestFixture"));
		UBlueprintFactory* Factory = NewObject<UBlueprintFactory>();
		Factory->ParentClass = ParentClass;
		return Cast<UBlueprint>(
			AssetTools.CreateAsset(Name, Sandbox->Folder(), UBlueprint::StaticClass(), Factory));
	}

END_DEFINE_SPEC(FObjectToolsetSpec)

void FObjectToolsetSpec::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("ObjectToolsetSpecTemp"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	Describe(TEXT("GetClass"), [this]()
	{
		It(TEXT("returns the class of an object instance"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestObject> Object(NewObject<UObjectToolsetTestObject>());
			TestEqual(TEXT("Class matches"), UObjectToolset::GetClass(Object.Get()),
				UObjectToolsetTestObject::StaticClass());
		});

		It(TEXT("returns a class unchanged"), [this]()
		{
			TestEqual(TEXT("Class unchanged"),
				UObjectToolset::GetClass(UObjectToolsetTestObject::StaticClass()),
				UObjectToolsetTestObject::StaticClass());
		});
	});

	Describe(TEXT("GetPropertySchema"), [this]()
	{
		It(TEXT("lists an object's properties"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestObject> Object(NewObject<UObjectToolsetTestObject>());
			const FString Schema = UObjectToolset::GetPropertySchema(Object.Get());
			TestTrue(TEXT("Has aNumber"), Schema.Contains(TEXT("aNumber")));
			TestTrue(TEXT("Has aString"), Schema.Contains(TEXT("aString")));
		});

		It(TEXT("lists a class's properties"), [this]()
		{
			const FString Schema = UObjectToolset::GetPropertySchema(UObjectToolsetTestObject::StaticClass());
			TestTrue(TEXT("Has aNumber"), Schema.Contains(TEXT("aNumber")));
			TestTrue(TEXT("Has aString"), Schema.Contains(TEXT("aString")));
		});

		It(TEXT("depth defaults to one"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestContainerObject> Container(
				NewObject<UObjectToolsetTestContainerObject>());
			const TSharedPtr<FJsonObject> Schema = ParseJson(UObjectToolset::GetPropertySchema(Container.Get()));
			if (TestTrue(TEXT("Schema parses"), Schema.IsValid()))
			{
				const TSharedPtr<FJsonObject>* StructPropField = nullptr;
				if (TestTrue(TEXT("Has structProp"), Schema->TryGetObjectField(TEXT("structProp"), StructPropField)))
				{
					TestFalse(TEXT("Not expanded"), (*StructPropField)->HasField(TEXT("properties")));
				}
			}
		});

		It(TEXT("root narrows to a subtree"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestContainerObject> Container(
				NewObject<UObjectToolsetTestContainerObject>());
			const FString Schema = UObjectToolset::GetPropertySchema(Container.Get(), TEXT("StructProp"));
			TestTrue(TEXT("Has name"), Schema.Contains(TEXT("name")));
			TestFalse(TEXT("No intArray"), Schema.Contains(TEXT("intArray")));
		});

		It(TEXT("refuses a subscript root"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestContainerObject> Container(
				NewObject<UObjectToolsetTestContainerObject>());
			const FString Error = CaptureError([&]()
			{
				UObjectToolset::GetPropertySchema(Container.Get(), TEXT("OuterArray[0]"), 0);
			});
			TestTrue(TEXT("Subscript raises"), Error.Contains(TEXT("omit the subscript")));

			const FString Schema = UObjectToolset::GetPropertySchema(Container.Get(), TEXT("OuterArray"), 0);
			TestTrue(TEXT("Still works without the bracket"), Schema.Contains(TEXT("innerItems")));
		});
	});

	Describe(TEXT("ListProperties"), [this]()
	{
		It(TEXT("lists one element per property as a path relative to the root"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestContainerObject> Container(NewObject<UObjectToolsetTestContainerObject>());
			Container->IntArray = {1, 2, 3};
			const TArray<FString> Listing = UObjectToolset::ListProperties(Container.Get());
			TestTrue(TEXT("A leaf is one element"), Listing.Contains(TEXT("intArray[0..2]")));
			TestTrue(TEXT("A collapsed struct is one element"), Listing.Contains(TEXT("structProp {...}")));
			const TArray<FString> Deeper = UObjectToolset::ListProperties(Container.Get(), TEXT(""), TEXT(""), 2);
			TestTrue(TEXT("An expanded struct is one element"), Deeper.Contains(TEXT("structProp")));
			TestTrue(TEXT("Its field is another, under its path"), Deeper.Contains(TEXT("structProp.name")));
		});

		It(TEXT("returns no element when nothing matches the filter"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestContainerObject> Container(NewObject<UObjectToolsetTestContainerObject>());
			TestTrue(TEXT("Empty"), UObjectToolset::ListProperties(Container.Get(), TEXT(""), TEXT("zzz")).IsEmpty());
		});

		It(TEXT("default depth does not expand nested structs"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestContainerObject> Container(
				NewObject<UObjectToolsetTestContainerObject>());
			TestTrue(TEXT("Collapsed by default"),
				UObjectToolset::ListProperties(Container.Get()).Contains(TEXT("structProp {...}")));
			TestTrue(TEXT("Expands at depth two"),
				UObjectToolset::ListProperties(Container.Get(), TEXT(""), TEXT(""), 2).Contains(TEXT("structProp.name")));
		});

		It(TEXT("root narrows the listing to a subtree"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestContainerObject> Container(
				NewObject<UObjectToolsetTestContainerObject>());
			const TArray<FString> Listing = UObjectToolset::ListProperties(Container.Get(), TEXT("StructProp"));
			TestTrue(TEXT("Has name"), Listing.Contains(TEXT("name")));
			TestFalse(TEXT("No intArray"), HasElementContaining(Listing, TEXT("intArray")));
		});

		It(TEXT("name filter narrows the names listing"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestContainerObject> Container(NewObject<UObjectToolsetTestContainerObject>());
			const TArray<FString> Listing = UObjectToolset::ListProperties(Container.Get(), TEXT(""), TEXT("intarr"));
			TestTrue(TEXT("Has intArray"), HasElementContaining(Listing, TEXT("intArray")));
			TestFalse(TEXT("No structProp"), HasElementContaining(Listing, TEXT("structProp")));
		});

		It(TEXT("a Blueprint lists its CDO's defaults"), [this]()
		{
			UBlueprint* Blueprint = CreateBlueprint(AActor::StaticClass());
			if (TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				TestFalse(TEXT("No unresolved entries"), HasElementContaining(UObjectToolset::ListProperties(Blueprint), TEXT("[?]")));
			}
		});
	});

	Describe(TEXT("GetProperties"), [this]()
	{
		It(TEXT("reads a property's value"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestObject> Object(NewObject<UObjectToolsetTestObject>());
			Object->ANumber = 10.f;
			const FString Result = UObjectToolset::GetProperties(Object.Get(), {FName(TEXT("ANumber"))});
			TestTrue(TEXT("Contains value"), Result.Contains(TEXT("10")));
		});

		It(TEXT("raises when a property does not exist"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestObject> Object(NewObject<UObjectToolsetTestObject>());
			const FString Error = CaptureError([&]()
			{
				UObjectToolset::GetProperties(Object.Get(), {FName(TEXT("DoesNotExist"))});
			});
			TestTrue(TEXT("Names the unreadable property"),
				Error.Contains(TEXT("the following properties could not be read:\n  - 'DoesNotExist'")));
		});

		It(TEXT("reads a nested path"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestContainerObject> Container(
				NewObject<UObjectToolsetTestContainerObject>());
			UObjectToolset::SetProperties(Container.Get(), TEXT("{\"StructProp.Name\":\"deep\"}"));
			const FString Result =
				UObjectToolset::GetProperties(Container.Get(), {FName(TEXT("StructProp.Name"))});
			TestTrue(TEXT("Contains deep"), Result.Contains(TEXT("deep")));
		});
	});

	Describe(TEXT("SetProperties"), [this]()
	{
		It(TEXT("writes a property's value"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestObject> Object(NewObject<UObjectToolsetTestObject>());
			TestTrue(TEXT("Set succeeds"),
				UObjectToolset::SetProperties(Object.Get(), TEXT("{\"ANumber\":10}")));
			TestEqual(TEXT("Value updated"), Object->ANumber, 10.f);
		});

		It(TEXT("raises when a property does not exist"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestObject> Object(NewObject<UObjectToolsetTestObject>());
			const FString Error = CaptureError([&]()
			{
				UObjectToolset::SetProperties(Object.Get(), TEXT("{\"DoesNotExist\":10}"));
			});
			TestTrue(TEXT("Names the unknown property and class"),
				Error.Contains(TEXT("no such property on ObjectToolsetTestObject: 'DoesNotExist'. Valid properties:")));
			TestTrue(TEXT("Suggests aNumber"), Error.Contains(TEXT("aNumber")));
			TestTrue(TEXT("Suggests aString"), Error.Contains(TEXT("aString")));
		});

		// RequireEditable's level-instance gate has no dedicated coverage here yet - it needs a
		// real level instance in a non-editing state, which this spec does not set up. This case
		// only exercises the common fast path: an actor that isn't inside any level instance.
		It(TEXT("does not raise for an actor outside any level instance"), [this]()
		{
			UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
			if (TestNotNull(TEXT("Editor world available"), World) && World)
			{
				// This spawns into the user's open level, so restore its dirty state afterward
				UPackage* LevelPackage = World->GetCurrentLevel()->GetOutermost();
				const bool bLevelWasDirty = LevelPackage->IsDirty();

				AActor* Actor = World->SpawnActor<AActor>();
				UPackage* ExternalActorPackage = Actor->GetExternalPackage();
				const FString Error = CaptureError([&]()
				{
					UObjectToolset::SetProperties(Actor, TEXT("{}"));
				});
				TestTrue(TEXT("No level-instance error"), Error.IsEmpty());
				Actor->Destroy();

				if (ExternalActorPackage)
				{
					ExternalActorPackage->ClearDirtyFlag();
				}
				if (!bLevelWasDirty)
				{
					LevelPackage->ClearDirtyFlag();
				}
			}
		});

		It(TEXT("rejects a native CDO and leaves it unchanged"), [this]()
		{
			UObjectToolsetTestContainerObject* CDO = GetMutableDefault<UObjectToolsetTestContainerObject>();
			const FString Error = CaptureError([CDO]()
			{
				UObjectToolset::SetProperties(CDO, TEXT("{\"StructProp.Name\":\"changed\"}"));
			});
			TestTrue(TEXT("Refused as non-Blueprint default data"), Error.Contains(TEXT("not a Blueprint class")));
			TestEqual(TEXT("CDO unchanged"), CDO->StructProp.Name, FString());
		});

		It(TEXT("rejects a default subobject of a native CDO"), [this]()
		{
			UStaticMeshComponent* Component = GetMutableDefault<AStaticMeshActor>()->GetStaticMeshComponent();
			if (TestNotNull(TEXT("CDO has a mesh component"), Component))
			{
				const FString Error = CaptureError([Component]()
				{
					UObjectToolset::SetProperties(Component, TEXT("{\"bHiddenInGame\":true}"));
				});
				TestTrue(TEXT("Refused as non-Blueprint default data"), Error.Contains(TEXT("not a Blueprint class")));
				TestFalse(TEXT("Component unchanged"), static_cast<bool>(Component->bHiddenInGame));
			}
		});

		It(TEXT("allows a Blueprint CDO directly and through the Blueprint"), [this]()
		{
			UBlueprint* Blueprint = CreateBlueprint(AActor::StaticClass());
			if (TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				AActor* CDO = CastChecked<AActor>(Blueprint->GeneratedClass->GetDefaultObject());
				TestTrue(TEXT("Set on CDO succeeds"),
					UObjectToolset::SetProperties(CDO, TEXT("{\"InitialLifeSpan\":5.0}")));
				TestEqual(TEXT("CDO updated"), CDO->InitialLifeSpan, 5.f);
				TestTrue(TEXT("Set on Blueprint succeeds"),
					UObjectToolset::SetProperties(Blueprint, TEXT("{\"InitialLifeSpan\":7.0}")));
				TestEqual(TEXT("CDO updated through Blueprint"), CDO->InitialLifeSpan, 7.f);
			}
		});

		It(TEXT("overrides an unchanged value on a tracked object only when asked to"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestObject> Object(NewObject<UObjectToolsetTestObject>());
			Object->ANumber = 42.f;
			FOverridableManager::Get().Enable(Object.Get());

			TestTrue(TEXT("Set succeeds"), UObjectToolset::SetProperties(Object.Get(), TEXT("{\"ANumber\":42}")));
			TestTrue(TEXT("Nothing recorded"), GetANumberOverride(Object.Get()) == EOverriddenPropertyOperation::None);

			TestTrue(TEXT("Set with override succeeds"), UObjectToolset::SetProperties(Object.Get(), TEXT("{\"ANumber\":42}"), true));
			TestEqual(TEXT("Value unchanged"), Object->ANumber, 42.f);
			TestTrue(TEXT("Override recorded"), GetANumberOverride(Object.Get()) == EOverriddenPropertyOperation::Replace);
		});

		It(TEXT("allows a default subobject of a Blueprint CDO"), [this]()
		{
			UBlueprint* Blueprint = CreateBlueprint(AStaticMeshActor::StaticClass());
			if (TestNotNull(TEXT("Blueprint created"), Blueprint))
			{
				UStaticMeshComponent* Component =
					CastChecked<AStaticMeshActor>(Blueprint->GeneratedClass->GetDefaultObject())->GetStaticMeshComponent();
				TestTrue(TEXT("Set succeeds"),
					UObjectToolset::SetProperties(Component, TEXT("{\"bHiddenInGame\":true}")));
				TestTrue(TEXT("Component updated"), static_cast<bool>(Component->bHiddenInGame));
			}
		});
	});

	Describe(TEXT("ResetProperties"), [this]()
	{
		It(TEXT("resets properties to defaults"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestObject> Object(NewObject<UObjectToolsetTestObject>());
			Object->ANumber = 42.f;
			Object->AString = TEXT("modified");
			TestTrue(TEXT("Reset succeeds"),
				UObjectToolset::ResetProperties(Object.Get(), {FName(TEXT("ANumber")), FName(TEXT("AString"))}));
			TestEqual(TEXT("Number reset"), Object->ANumber, 0.f);
			TestEqual(TEXT("String reset"), Object->AString, FString());
		});

		It(TEXT("leaves untouched properties alone"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestObject> Object(NewObject<UObjectToolsetTestObject>());
			Object->ANumber = 42.f;
			Object->AString = TEXT("modified");
			TestTrue(TEXT("Reset succeeds"),
				UObjectToolset::ResetProperties(Object.Get(), {FName(TEXT("ANumber"))}));
			TestEqual(TEXT("Number reset"), Object->ANumber, 0.f);
			TestEqual(TEXT("String untouched"), Object->AString, FString(TEXT("modified")));
		});

		It(TEXT("raises when a property does not exist"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestObject> Object(NewObject<UObjectToolsetTestObject>());
			const FString Error = CaptureError([&]()
			{
				UObjectToolset::ResetProperties(Object.Get(), {FName(TEXT("DoesNotExist"))});
			});
			TestTrue(TEXT("Unknown property raises"), Error.Contains(TEXT("could not be reset:\n  - 'DoesNotExist'")));
		});

		It(TEXT("rejects a native CDO"), [this]()
		{
			UObjectToolsetTestContainerObject* CDO = GetMutableDefault<UObjectToolsetTestContainerObject>();
			const FString Error = CaptureError([CDO]()
			{
				UObjectToolset::ResetProperties(CDO, {FName(TEXT("StructProp.Name"))});
			});
			TestTrue(TEXT("Refused as non-Blueprint default data"), Error.Contains(TEXT("not a Blueprint class")));
		});

		It(TEXT("raises for a Blueprint without a generated class"), [this]()
		{
			TStrongObjectPtr<UBlueprint> Blueprint(NewObject<UBlueprint>(GetTransientPackage()));
			const FString Error = CaptureError([&Blueprint]()
			{
				UObjectToolset::ResetProperties(Blueprint.Get(), {FName(TEXT("ANumber"))});
			});
			TestTrue(TEXT("Missing class raises"), Error.Contains(TEXT("no generated class")));
		});

		It(TEXT("resets a Blueprint CDO to its parent Blueprint's value"), [this]()
		{
			UBlueprint* Parent = CreateBlueprint(AActor::StaticClass());
			if (!TestNotNull(TEXT("Parent created"), Parent))
			{
				return;
			}
			CastChecked<AActor>(Parent->GeneratedClass->GetDefaultObject())->InitialLifeSpan = 3.f;
			UBlueprint* Child = CreateBlueprint(Parent->GeneratedClass);
			if (TestNotNull(TEXT("Child created"), Child))
			{
				AActor* ChildCDO = CastChecked<AActor>(Child->GeneratedClass->GetDefaultObject());
				ChildCDO->InitialLifeSpan = 5.f;
				TestTrue(TEXT("Reset succeeds"),
					UObjectToolset::ResetProperties(ChildCDO, {FName(TEXT("InitialLifeSpan"))}));
				TestEqual(TEXT("Inherited value restored"), ChildCDO->InitialLifeSpan, 3.f);

				ChildCDO->InitialLifeSpan = 5.f;
				TestTrue(TEXT("Reset through the asset succeeds"), UObjectToolset::ResetProperties(Child, {FName(TEXT("InitialLifeSpan"))}));
				TestEqual(TEXT("Inherited value restored through the asset"), ChildCDO->InitialLifeSpan, 3.f);
			}
		});

		It(TEXT("resets a Blueprint default subobject to its parent Blueprint's value"), [this]()
		{
			UBlueprint* Parent = CreateBlueprint(AStaticMeshActor::StaticClass());
			if (!TestNotNull(TEXT("Parent created"), Parent))
			{
				return;
			}
			CastChecked<AStaticMeshActor>(Parent->GeneratedClass->GetDefaultObject())
				->GetStaticMeshComponent()->bHiddenInGame = true;
			UBlueprint* Child = CreateBlueprint(Parent->GeneratedClass);
			if (TestNotNull(TEXT("Child created"), Child))
			{
				UStaticMeshComponent* Component =
					CastChecked<AStaticMeshActor>(Child->GeneratedClass->GetDefaultObject())->GetStaticMeshComponent();
				Component->bHiddenInGame = false;
				TestTrue(TEXT("Reset succeeds"),
					UObjectToolset::ResetProperties(Component, {FName(TEXT("bHiddenInGame"))}));
				TestTrue(TEXT("Inherited value restored"), static_cast<bool>(Component->bHiddenInGame));
			}
		});

		It(TEXT("resets a nested path"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestContainerObject> Container(
				NewObject<UObjectToolsetTestContainerObject>());
			UObjectToolset::SetProperties(Container.Get(), TEXT("{\"StructProp.Name\":\"changed\"}"));
			TestTrue(TEXT("Reset succeeds"),
				UObjectToolset::ResetProperties(Container.Get(), {FName(TEXT("StructProp.Name"))}));
			const TSharedPtr<FJsonObject> Result =
				ParseJson(UObjectToolset::GetProperties(Container.Get(), {FName(TEXT("StructProp.Name"))}));
			if (TestTrue(TEXT("Result parses"), Result.IsValid()))
			{
				FString Value;
				TestTrue(TEXT("Has StructProp.Name"), Result->TryGetStringField(TEXT("StructProp.Name"), Value));
				TestEqual(TEXT("Reset to the exact empty default"), Value, FString());
			}
		});

		It(TEXT("clears the override an object that tracks them recorded on the property"), [this]()
		{
			TStrongObjectPtr<UObjectToolsetTestObject> Object(NewObject<UObjectToolsetTestObject>());
			FOverridableManager::Get().Enable(Object.Get());
			TestTrue(TEXT("Set succeeds"), UObjectToolset::SetProperties(Object.Get(), TEXT("{\"ANumber\":10}")));
			TestTrue(TEXT("Set records an override"), GetANumberOverride(Object.Get()) == EOverriddenPropertyOperation::Replace);

			TestTrue(TEXT("Reset succeeds"), UObjectToolset::ResetProperties(Object.Get(), {FName(TEXT("ANumber"))}));
			TestEqual(TEXT("Number reset"), Object->ANumber, 0.f);
			TestTrue(TEXT("Override cleared"), GetANumberOverride(Object.Get()) == EOverriddenPropertyOperation::None);
		});
	});

	Describe(TEXT("SearchSubclasses"), [this]()
	{
		It(TEXT("finds subclasses of a base class"), [this]()
		{
			const TArray<FSoftClassPath> Subclasses =
				UObjectToolset::SearchSubclasses(UPrimaryDataAsset::StaticClass());
			TestTrue(TEXT("Contains PrimaryAssetLabel"),
				Subclasses.Contains(FSoftClassPath(UPrimaryAssetLabel::StaticClass())));
		});

		It(TEXT("filters by name substring"), [this]()
		{
			const TArray<FSoftClassPath> Subclasses =
				UObjectToolset::SearchSubclasses(UDataAsset::StaticClass(), TEXT("Mat"));
			TestTrue(TEXT("Contains MaterialAggregate"),
				Subclasses.Contains(FSoftClassPath(UMaterialAggregate::StaticClass())));
		});

		It(TEXT("returns empty when nothing matches"), [this]()
		{
			const TArray<FSoftClassPath> Subclasses =
				UObjectToolset::SearchSubclasses(UDataAsset::StaticClass(), TEXT("ZZZNoSuchClass"));
			TestEqual(TEXT("No matches"), Subclasses.Num(), 0);
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
