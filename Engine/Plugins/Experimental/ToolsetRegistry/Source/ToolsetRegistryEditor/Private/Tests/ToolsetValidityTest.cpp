// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/Future.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Delegates/IDelegateInstance.h"
#include "Engine/Blueprint.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "Templates/ValueOrError.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include "Tests/FakeToolset.h"
#include "Tests/FunctionLibraryToolsetTest.h"
#include "Tests/InterfaceToolsetTest.h"
#include "Tests/ToolsetRegistryTestFactory.h"
#include "Tests/ToolsetRegistryTestFlags.h"
#include "ToolsetRegistry/FunctionLibraryToolset.h"
#include "ToolsetRegistry/Toolset.h"
#include "ToolsetRegistry/ToolsetDefinition.h"
#include "ToolsetRegistry/ToolsetJsonSchema.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "ToolsetRegistry/ToolsetRegistryManifest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::ToolsetRegistry
{
	namespace
	{
		class FInvalidatableToolset : public FFakeToolset
		{
		public:
			explicit FInvalidatableToolset(const FString& Name)
				: FFakeToolset(Name)
			{
			}

			virtual bool IsValid() const override
			{
				return bValid;
			}

			bool bValid = true;
		};
	}

	BEGIN_DEFINE_SPEC(
		FToolsetValiditySpec,
		"AIAssistant.ToolsetRegistry.Validity",
		ToolsetRegistryTest::Flags)
	END_DEFINE_SPEC(FToolsetValiditySpec)

	void FToolsetValiditySpec::Define()
	{
		It(TEXT("invalidates a toolset whose class is superseded or garbage"), [this]
		{
			// A transient Blueprint supplies a non-rooted class without modifying a native test
			// class.
			const FName BlueprintName = MakeUniqueObjectName(
				GetTransientPackage(), UBlueprint::StaticClass(), "ToolsetValidityTest");
			TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(
				UToolsetDefinition::StaticClass(), GetTransientPackage(),
				BlueprintName, BPTYPE_Normal));
			if (!TestNotNull(TEXT("Blueprint created"), Blueprint.Get()))
			{
				return;
			}
			Blueprint->ClearFlags(RF_Standalone);
			UClass* ToolsetClass = Blueprint->GeneratedClass;
			if (!TestNotNull(TEXT("Blueprint generated class"), ToolsetClass))
			{
				return;
			}

			FToolsetManifestEntry Entry;
			Entry.ToolsetClass = FSoftClassPath(ToolsetClass);
			TSharedRef<FFunctionLibraryToolset> Toolset =
				MakeShared<FFunctionLibraryToolset>(MoveTemp(Entry));
			const FString ToolsetName = Toolset->GetToolsetName();
			const EClassFlags OriginalClassFlags = ToolsetClass->ClassFlags;
			ON_SCOPE_EXIT
			{
				ToolsetClass->ClassFlags = OriginalClassFlags;
				ToolsetClass->ClearGarbage();
			};

			TestTrue(TEXT("Live backing class is valid"), Toolset->IsValid());
			ToolsetClass->ClassFlags |= CLASS_NewerVersionExists;
			TestFalse(TEXT("Superseded backing class is invalid"), Toolset->IsValid());
			ToolsetClass->ClassFlags = OriginalClassFlags;
			TestTrue(TEXT("Restored backing class is valid"), Toolset->IsValid());

			ToolsetClass->MarkAsGarbage();
			TestFalse(TEXT("Garbage backing class is invalid"), Toolset->IsValid());
			TestEqual(TEXT("Invalid toolset retains its registered name"),
				Toolset->GetToolsetName(), ToolsetName);
		});

		It(TEXT("hides an invalid toolset from lookup, execution, iteration, and schemas"), [this]
		{
			TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
			TSharedRef<FInvalidatableToolset> Toolset =
				MakeShared<FInvalidatableToolset>(TEXT("Invalidatable"));
			TSharedRef<FFakeToolset> UnaffectedToolset =
				MakeShared<FFakeToolset>(TEXT("Unaffected"));

			Toolset->bValid = false;
			AddExpectedError(TEXT("Cannot register invalid toolset 'Invalidatable'"));
			TestFalse(TEXT("Invalid handler cannot register"), Registry->RegisterToolset(Toolset));
			Toolset->bValid = true;
			TestTrue(TEXT("Live handler registers"), Registry->RegisterToolset(Toolset));
			TestTrue(TEXT("Unaffected handler registers"),
				Registry->RegisterToolset(UnaffectedToolset));
			TestEqual(TEXT("Both live schemas are advertised"),
				Registry->GetToolsetJsonSchemas().Num(), 2);

			Toolset->bValid = false;
			FString ErrorMessage;
			TestFalse(TEXT("Invalid handler cannot be found"),
				Registry->Find(TEXT("Invalidatable"), false, &ErrorMessage).IsValid());
			TestEqual(TEXT("Lookup reports missing toolset"),
				ErrorMessage,
				TEXT("Toolset 'Invalidatable' not found. ")
				TEXT("Closest registered toolsets: Unaffected"));

			AddExpectedError(TEXT("Toolset 'Invalidatable' not found"));
			TFuture<TValueOrError<FString, FString>> Result = Registry->ExecuteTool(
				TEXT("Invalidatable.SomeTool"), TEXT("{}"));
			if (!TestTrue(TEXT("Invalid handler fails synchronously"), Result.IsReady()))
			{
				return;
			}
			const TValueOrError<FString, FString>& ValueOrError = Result.Get();
			if (TestTrue(TEXT("Invalid handler cannot execute"), ValueOrError.HasError()))
			{
				TestEqual(TEXT("Execution reports missing toolset"),
					ValueOrError.GetError(),
					TEXT("Toolset 'Invalidatable' not found. ")
					TEXT("Closest registered toolsets: Unaffected"));
			}

			TArray<FString> VisitedNames;
			Registry->ForEachToolset([&VisitedNames](const FString& Name, const FToolset&)
			{
				VisitedNames.Add(Name);
			});
			TestEqual(TEXT("Only one live handler is visited"), VisitedNames.Num(), 1);
			TestTrue(TEXT("Unaffected handler is visited"),
				VisitedNames.Contains(TEXT("Unaffected")));
			TestEqual(TEXT("Only the live schema is advertised"),
				Registry->GetToolsetJsonSchemas().Num(), 1);

			TSharedRef<FFakeToolset> Replacement = MakeShared<FFakeToolset>(TEXT("Invalidatable"));
			TestTrue(TEXT("Invalid handler releases its name"),
				Registry->RegisterToolset(Replacement));
			TestTrue(TEXT("Lookup returns the replacement"),
				Registry->Find(TEXT("Invalidatable")).Get() == &Replacement.Get());
			TestEqual(TEXT("Replacement schema is advertised"),
				Registry->GetToolsetJsonSchemas().Num(), 2);
			AddExpectedError(TEXT("Toolset 'Invalidatable' already registered."));
			TestFalse(TEXT("Live replacement still rejects duplicates"),
				Registry->RegisterToolset(Replacement));
		});

		It(TEXT("unregisters the toolsets of classes that unload"), [this]
		{
			TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();
			TStrongObjectPtr<UClass> ToolsetClass(NewObject<UClass>());
			ToolsetClass->SetSuperStruct(UToolsetDefinition::StaticClass());
			const FString ToolsetName =
				FFunctionLibraryToolset::GetToolsetClassName(ToolsetClass.Get());
			TSharedRef<FFakeToolset> Toolset = MakeShared<FFakeToolset>(ToolsetName);
			TSharedRef<FFakeToolset> Sibling = MakeShared<FFakeToolset>(TEXT("UnloadSibling"));

			TStrongObjectPtr<UClass> ProviderClass(NewObject<UClass>());
			ProviderClass->SetSuperStruct(UInterfaceOnlyToolset::StaticClass());
			const FString ProviderName =
				FFunctionLibraryToolset::GetToolsetClassName(ProviderClass.Get());
			TSharedRef<FFakeToolset> ProviderToolset = MakeShared<FFakeToolset>(ProviderName);
			TestTrue(TEXT("Interface-only toolset registered"),
				Registry->RegisterToolset(ProviderToolset));

			const FName OriginalPlugin("ValidityOriginalPlugin");
			const FName ReplacementPlugin("ValidityReplacementPlugin");
			TestTrue(TEXT("Toolset registered for original plugin"),
				Registry->RegisterToolsetForPlugin(OriginalPlugin, Toolset));
			TestTrue(TEXT("Sibling registered for original plugin"),
				Registry->RegisterToolsetForPlugin(OriginalPlugin, Sibling));

			int32 ChangeCount = 0;
			const FDelegateHandle ChangeHandle =
				Registry->OnToolsetRegistered().AddLambda([&ChangeCount]()
				{
					++ChangeCount;
				});
			ON_SCOPE_EXIT
			{
				Registry->OnToolsetRegistered().Remove(ChangeHandle);
			};

			TArray<UObject*> UnrelatedObjects =
				{ nullptr, GetTransientPackage(), UObject::StaticClass() };
			FToolsetRegistryTestFactory::CleanupUnloadingObjectsForTesting(
				*Registry, MakeArrayView(UnrelatedObjects));
			TestEqual(TEXT("Unrelated objects do not notify"), ChangeCount, 0);
			TestTrue(TEXT("Unrelated objects preserve toolset"),
				Registry->Find(ToolsetName).IsValid());

			TArray<UObject*> UnloadingObjects =
				{ ToolsetClass.Get(), ToolsetClass.Get(), ProviderClass.Get() };
			FToolsetRegistryTestFactory::CleanupUnloadingObjectsForTesting(
				*Registry, MakeArrayView(UnloadingObjects));
			TestFalse(TEXT("Unloaded class removes its toolset"),
				Registry->Find(ToolsetName).IsValid());
			TestFalse(TEXT("Unloaded interface-only class removes its toolset"),
				Registry->Find(ProviderName).IsValid());
			TestTrue(TEXT("Unrelated sibling remains registered"),
				Registry->Find(TEXT("UnloadSibling")).IsValid());
			TestEqual(TEXT("Cleanup broadcasts once despite duplicate objects"), ChangeCount, 1);
			FToolsetRegistryTestFactory::CleanupUnloadingObjectsForTesting(
				*Registry, MakeArrayView(UnloadingObjects));
			TestEqual(TEXT("Repeated cleanup does not notify"), ChangeCount, 1);

			TSharedRef<FFakeToolset> Replacement = MakeShared<FFakeToolset>(ToolsetName);
			TestTrue(TEXT("Unloaded name can register for another plugin"),
				Registry->RegisterToolsetForPlugin(ReplacementPlugin, Replacement));
			Registry->UnregisterToolsetsForPlugin(OriginalPlugin);
			TestFalse(TEXT("Original plugin still owns its sibling"),
				Registry->Find(TEXT("UnloadSibling")).IsValid());
			TestTrue(TEXT("Original plugin no longer owns unloaded name"),
				Registry->Find(ToolsetName).Get() == &Replacement.Get());
			Registry->UnregisterToolsetsForPlugin(ReplacementPlugin);
			TestFalse(TEXT("Replacement plugin owns the new handler"),
				Registry->Find(ToolsetName).IsValid());
		});

		It(TEXT("rebuilds the toolsets of reinstanced classes"), [this]
		{
			TSharedPtr<FToolsetRegistry> Registry = FToolsetRegistryTestFactory::CreateForTesting();

			// Each stands in for a toolset built on a class live coding has since replaced:
			// registered under the replacement's name, and dead.
			UClass* ReplacementClass = UFakeToolset::StaticClass();
			const FString ReplacedName =
				FFunctionLibraryToolset::GetToolsetClassName(ReplacementClass);
			TSharedRef<FInvalidatableToolset> Superseded =
				MakeShared<FInvalidatableToolset>(ReplacedName);
			TestTrue(TEXT("Superseded toolset registered"), Registry->RegisterToolset(Superseded));
			Superseded->bValid = false;

			UClass* ToollessClass = UFakeToolsetWithNoTools::StaticClass();
			const FString ToollessName =
				FFunctionLibraryToolset::GetToolsetClassName(ToollessClass);
			TSharedRef<FInvalidatableToolset> SupersededToolless =
				MakeShared<FInvalidatableToolset>(ToollessName);
			TestTrue(TEXT("Toolless toolset registered"),
				Registry->RegisterToolset(SupersededToolless));
			SupersededToolless->bValid = false;

			UClass* LiveClass = UFakeToolsetWithDefaultParams::StaticClass();
			const FString LiveName = FFunctionLibraryToolset::GetToolsetClassName(LiveClass);
			TSharedRef<FInvalidatableToolset> Live = MakeShared<FInvalidatableToolset>(LiveName);
			TestTrue(TEXT("Live toolset registered"), Registry->RegisterToolset(Live));

			UClass* UnregisteredClass = UFakeToolsetWithHiddenTools::StaticClass();
			const FString UnregisteredName =
				FFunctionLibraryToolset::GetToolsetClassName(UnregisteredClass);

			int32 ChangeCount = 0;
			const FDelegateHandle ChangeHandle =
				Registry->OnToolsetRegistered().AddLambda([&ChangeCount]()
				{
					++ChangeCount;
				});
			ON_SCOPE_EXIT
			{
				Registry->OnToolsetRegistered().Remove(ChangeHandle);
			};

			// The registry only reads the new classes, so the old side just needs distinct keys.
			TMap<UClass*, UClass*> ReinstancedClasses;
			ReinstancedClasses.Add(UObject::StaticClass(), ReplacementClass);
			ReinstancedClasses.Add(UClass::StaticClass(), ToollessClass);
			ReinstancedClasses.Add(UPackage::StaticClass(), LiveClass);
			ReinstancedClasses.Add(UBlueprint::StaticClass(), UnregisteredClass);
			ReinstancedClasses.Add(UToolsetDefinition::StaticClass(), nullptr);

			AddExpectedMessage(TEXT("invalid tool list"), ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, 1);
			AddExpectedMessage(TEXT("could not be rebuilt after its class was reinstanced"),
				ELogVerbosity::Warning,
				EAutomationExpectedMessageFlags::Contains, 1);
			FToolsetRegistryTestFactory::ReplaceReinstancedToolsetsForTesting(
				*Registry, ReinstancedClasses);

			const TSharedPtr<FToolset> Rebuilt = Registry->Find(ReplacedName);
			if (!TestTrue(TEXT("Superseded toolset is found again"), Rebuilt.IsValid())
				|| !TestTrue(TEXT("Superseded toolset is rebuilt rather than revived"),
					Rebuilt.Get() != &Superseded.Get()))
			{
				return;
			}
			// Nothing else here constructs a function library toolset, so the rebuild must be one.
			const TArray<FString> RebuiltToolNames =
				StaticCastSharedPtr<FFunctionLibraryToolset>(Rebuilt)->GetToolNames();
			TestTrue(TEXT("Rebuilt toolset binds the replacement's tools"),
				RebuiltToolNames.Contains(TEXT("SimpleTool")));

			TestFalse(TEXT("Toolset with no tools stays unavailable"),
				Registry->Find(ToollessName).IsValid());
			TestTrue(TEXT("Live toolset is left in place"),
				Registry->Find(LiveName).Get() == &Live.Get());
			TestFalse(TEXT("Unregistered class is not registered by reinstancing"),
				Registry->Find(UnregisteredName).IsValid());
			TestEqual(TEXT("Only the rebuilt toolset notifies"), ChangeCount, 1);
		});
	}

}

#endif // WITH_DEV_AUTOMATION_TESTS

