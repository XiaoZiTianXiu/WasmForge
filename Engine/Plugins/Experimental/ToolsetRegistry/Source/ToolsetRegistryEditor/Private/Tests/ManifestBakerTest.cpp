// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "ManifestBakerTest.h"

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Templates/UniquePtr.h"
#include "GameFramework/Actor.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

#include "Tests/InterfaceToolsetTest.h"
#include "Tests/ToolsetRegistryTestFlags.h"
#include "ToolsetRegistry/ModuleManifestBaker.h"
#include "ToolsetRegistry/ToolAccessMode.h"
#include "ToolsetRegistry/ToolsetRegistryManifest.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "ToolsetRegistryEditor/Module.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// The fixtures live in the ToolsetRegistryEditor module of the ToolsetRegistry plugin, so a
	// result of "ToolsetRegistry" would mean the manifest was keyed by plugin.
	const FName TestModuleName(TEXT("ToolsetRegistryEditor"));
	const FName TestToolsetKey(TEXT("ToolsetRegistryEditor.ManifestBakerTestToolset"));
	const FName InterfaceOnlyToolsetKey(TEXT("ToolsetRegistryEditor.InterfaceOnlyToolset"));

	struct FScopedRegistration
	{
		TSubclassOf<UObject> Class;
		explicit FScopedRegistration(TSubclassOf<UObject> InClass)
			: Class(InClass)
		{
			UToolsetRegistry::RegisterToolsetClass(Class);
		}
		~FScopedRegistration()
		{
			UToolsetRegistry::UnregisterToolsetClass(Class);
		}
	};

	FToolsetManifestEntry* FindToolsetEntryOrError(
		FAutomationTestBase& Test, UToolsetRegistryManifest* Manifest)
	{
		if (!Manifest)
		{
			Test.AddError(TEXT("Manifest missing"));
			return nullptr;
		}
		FToolsetManifestEntry* Entry = Manifest->Toolsets.Find(TestToolsetKey);
		if (!Entry)
		{
			Test.AddError(FString::Printf(
				TEXT("Toolset entry %s missing"), *TestToolsetKey.ToString()));
		}
		return Entry;
	}

	FToolsetToolManifestEntry* FindToolOrError(
		FAutomationTestBase& Test, UToolsetRegistryManifest* Manifest, FName ToolName)
	{
		FToolsetManifestEntry* Entry = FindToolsetEntryOrError(Test, Manifest);
		if (!Entry)
		{
			return nullptr;
		}
		FToolsetToolManifestEntry* Tool = Entry->Tools.Find(ToolName);
		if (!Tool)
		{
			Test.AddError(FString::Printf(
				TEXT("Tool entry %s missing"), *ToolName.ToString()));
		}
		return Tool;
	}

	// Reads annotations.accessMode from a tool's per-tool JSON schema. Adds a test error and
	// returns empty on any structural problem.
	FString GetToolAccessModeString(
		FAutomationTestBase& Test, const FToolsetToolManifestEntry& Tool)
	{
		const TSharedPtr<FJsonObject> Schema = Tool.JsonSchema.Get().GetJsonObject();
		const TSharedPtr<FJsonObject>* Annotations = nullptr;
		if (!Schema.IsValid() ||
			!Schema->TryGetObjectField(TEXT("annotations"), Annotations) || !Annotations)
		{
			Test.AddError(TEXT("annotations object missing from tool schema"));
			return FString();
		}
		FString AccessMode;
		if (!(*Annotations)->TryGetStringField(TEXT("accessMode"), AccessMode))
		{
			Test.AddError(TEXT("accessMode missing from annotations"));
		}
		return AccessMode;
	}
}

BEGIN_DEFINE_SPEC(FManifestBakerSpec, "AIAssistant.ToolsetRegistry.ManifestBaker",
	ToolsetRegistryTest::Flags)
	TUniquePtr<FScopedRegistration> Registration;
	TStrongObjectPtr<UToolsetRegistryManifest> Manifest;
	TArray<FName> ReportedModules;
END_DEFINE_SPEC(FManifestBakerSpec)

void FManifestBakerSpec::Define()
{
	using namespace UE::ToolsetRegistry;

	Describe(TEXT("BakeManifestForModule"), [this]()
	{
		It(TEXT("returns null for a module with no registered toolsets"), [this]()
		{
			TestNull(TEXT("Unknown module manifest"),
				BakeManifestForModule(
					TEXT("DefinitelyNotAModuleName"), GetTransientPackage()));
		});

		Describe(TEXT("with an interface-only toolset registered"), [this]()
		{
			It(TEXT("bakes a class that implements the interface without deriving UToolsetDefinition"), [this]()
			{
				FScopedRegistration InterfaceOnlyRegistration(
					UInterfaceOnlyToolset::StaticClass());
				const TStrongObjectPtr<UToolsetRegistryManifest> InterfaceOnlyManifest(
					BakeManifestForModule(TestModuleName, GetTransientPackage()));
				if (!InterfaceOnlyManifest.IsValid())
				{
					AddError(TEXT("Manifest missing"));
					return;
				}
				const FToolsetManifestEntry* Entry =
					InterfaceOnlyManifest->Toolsets.Find(InterfaceOnlyToolsetKey);
				if (!Entry)
				{
					AddError(FString::Printf(TEXT("Toolset entry %s missing"),
						*InterfaceOnlyToolsetKey.ToString()));
					return;
				}
				TestNotNull(TEXT("GetInterfaceOnlyValue entry"),
					Entry->Tools.Find(FName("GetInterfaceOnlyValue")));
			});
		});

		Describe(TEXT("with the test toolset registered"), [this]()
		{
			BeforeEach([this]()
			{
				Registration = MakeUnique<FScopedRegistration>(
					UManifestBakerTestToolset::StaticClass());
				Manifest = TStrongObjectPtr(BakeManifestForModule(
					TestModuleName, GetTransientPackage()));
			});

			AfterEach([this]()
			{
				Manifest.Reset();
				Registration.Reset();
			});

			It(TEXT("produces a non-null manifest"), [this]()
			{
				TestNotNull(TEXT("Manifest"), Manifest.Get());
			});

			It(TEXT("sets ModuleName"), [this]()
			{
				if (!Manifest.IsValid()) { AddError(TEXT("Manifest missing")); return; }
				TestEqual(TEXT("ModuleName"), Manifest->ModuleName, TestModuleName);
			});

			Describe(TEXT("the test toolset entry"), [this]()
			{
				It(TEXT("is present in the manifest"), [this]()
				{
					FindToolsetEntryOrError(*this, Manifest.Get());
				});

				It(TEXT("has a non-empty JSON schema"), [this]()
				{
					if (FToolsetManifestEntry* Entry =
						FindToolsetEntryOrError(*this, Manifest.Get()))
					{
						TestFalse(TEXT("JsonSchema empty"), Entry->JsonSchema.IsEmpty());
					}
				});

				It(TEXT("has a non-empty description"), [this]()
				{
					if (FToolsetManifestEntry* Entry =
						FindToolsetEntryOrError(*this, Manifest.Get()))
					{
						TestFalse(TEXT("Description empty"), Entry->Description.IsEmpty());
					}
				});

				It(TEXT("excludes functions marked AIIgnore"), [this]()
				{
					if (FToolsetManifestEntry* Entry =
						FindToolsetEntryOrError(*this, Manifest.Get()))
					{
						TestNull(TEXT("AIIgnore function entry"),
							Entry->Tools.Find(FName("NotATool")));
					}
				});
			});

			Describe(TEXT("DocumentedTool"), [this]()
			{
				It(TEXT("has no WorldContext override"), [this]()
				{
					if (FToolsetToolManifestEntry* Tool = FindToolOrError(
						*this, Manifest.Get(), FName("DocumentedTool")))
					{
						TestEqual(TEXT("WorldContextParamName"),
							Tool->WorldContextParamName, NAME_None);
					}
				});
			});

			Describe(TEXT("ToolWithDefault"), [this]()
			{
				It(TEXT("does not mark a non-null-default param as nullable"), [this]()
				{
					if (FToolsetToolManifestEntry* Tool = FindToolOrError(
						*this, Manifest.Get(), FName("ToolWithDefault")))
					{
						TestFalse(TEXT("Value in NullableParams"),
							Tool->NullableParams.Contains(FName("Value")));
					}
				});
			});

			Describe(TEXT("ToolWithNullableRef"), [this]()
			{
				It(TEXT("marks null-default params as nullable"), [this]()
				{
					if (FToolsetToolManifestEntry* Tool = FindToolOrError(
						*this, Manifest.Get(), FName("ToolWithNullableRef")))
					{
						TestTrue(TEXT("MaybeNull in NullableParams"),
							Tool->NullableParams.Contains(FName("MaybeNull")));
					}
				});
			});

			Describe(TEXT("ToolWithWorldContext"), [this]()
			{
				It(TEXT("captures the WorldContext name override"), [this]()
				{
					if (FToolsetToolManifestEntry* Tool = FindToolOrError(
						*this, Manifest.Get(), FName("ToolWithWorldContext")))
					{
						TestEqual(TEXT("WorldContextParamName"),
							Tool->WorldContextParamName, FName("WorldRef"));
					}
				});
			});

			Describe(TEXT("AICallable-only tools"), [this]()
			{
				It(TEXT("is not marked runtime-callable"), [this]()
				{
					if (FToolsetToolManifestEntry* Tool = FindToolOrError(
						*this, Manifest.Get(), FName("DocumentedTool")))
					{
						TestFalse(TEXT("bRuntimeCallable"), Tool->bRuntimeCallable);
					}
				});
			});

			Describe(TEXT("AIRuntimeCallable tools"), [this]()
			{
				It(TEXT("appears in the toolset entry"), [this]()
				{
					FindToolOrError(*this, Manifest.Get(), FName("RuntimeTool"));
				});

				It(TEXT("is marked runtime-callable"), [this]()
				{
					if (FToolsetToolManifestEntry* Tool = FindToolOrError(
						*this, Manifest.Get(), FName("RuntimeTool")))
					{
						TestTrue(TEXT("bRuntimeCallable"), Tool->bRuntimeCallable);
					}
				});
			});

			Describe(TEXT("access mode"), [this]()
			{
				It(TEXT("defaults an unannotated tool to Execute"), [this]()
				{
					if (FToolsetToolManifestEntry* Tool = FindToolOrError(
						*this, Manifest.Get(), FName("DocumentedTool")))
					{
						TestEqual(TEXT("AccessMode"),
							Tool->AccessMode, EToolAccessMode::Execute);
						TestEqual(TEXT("annotations.accessMode"),
							GetToolAccessModeString(*this, *Tool), FString(TEXT("execute")));
					}
				});

				It(TEXT("captures Read from meta"), [this]()
				{
					if (FToolsetToolManifestEntry* Tool = FindToolOrError(
						*this, Manifest.Get(), FName("ReadTool")))
					{
						TestEqual(TEXT("AccessMode"),
							Tool->AccessMode, EToolAccessMode::Read);
						TestEqual(TEXT("annotations.accessMode"),
							GetToolAccessModeString(*this, *Tool), FString(TEXT("read")));
					}
				});

				It(TEXT("captures Write from meta"), [this]()
				{
					if (FToolsetToolManifestEntry* Tool = FindToolOrError(
						*this, Manifest.Get(), FName("WriteTool")))
					{
						TestEqual(TEXT("AccessMode"),
							Tool->AccessMode, EToolAccessMode::Write);
						TestEqual(TEXT("annotations.accessMode"),
							GetToolAccessModeString(*this, *Tool), FString(TEXT("write")));
					}
				});
			});

			Describe(TEXT("an unrecognized access mode"), [this]()
			{
				It(TEXT("falls back to Execute and warns"), [this]()
				{
					FScopedRegistration BogusRegistration(
						UBogusAccessModeToolset::StaticClass());
					AddExpectedMessagePlain(
						TEXT("is not one of Read/Write/Execute"), ELogVerbosity::Warning);
					const TStrongObjectPtr<UToolsetRegistryManifest> BogusManifest(
						BakeManifestForModule(TestModuleName, GetTransientPackage()));
					if (!BogusManifest.IsValid())
					{
						AddError(TEXT("Manifest missing"));
						return;
					}
					const FToolsetManifestEntry* Entry = BogusManifest->Toolsets.Find(
						FName("ToolsetRegistryEditor.BogusAccessModeToolset"));
					if (!Entry)
					{
						AddError(TEXT("Bogus toolset entry missing"));
						return;
					}
					const FToolsetToolManifestEntry* Tool =
						Entry->Tools.Find(FName("BogusModeTool"));
					if (!Tool)
					{
						AddError(TEXT("BogusModeTool entry missing"));
						return;
					}
					TestEqual(TEXT("AccessMode"),
						Tool->AccessMode, EToolAccessMode::Execute);
					TestEqual(TEXT("annotations.accessMode"),
						GetToolAccessModeString(*this, *Tool), FString(TEXT("execute")));
				});
			});

			Describe(TEXT("a toolset with no marked functions"), [this]()
			{
				It(TEXT("is omitted from the manifest without errors"), [this]()
				{
					FScopedRegistration UnmarkedRegistration(
						UUnmarkedFunctionsToolset::StaticClass());
					const TStrongObjectPtr<UToolsetRegistryManifest> UnmarkedManifest(
						BakeManifestForModule(TestModuleName, GetTransientPackage()));
					if (!UnmarkedManifest.IsValid())
					{
						AddError(TEXT("Manifest missing"));
						return;
					}
					// Toolsets that expose no tools have no manifest entry.
					TestNull(TEXT("Unmarked toolset entry"), UnmarkedManifest->Toolsets.Find(
						FName("ToolsetRegistryEditor.UnmarkedFunctionsToolset")));
				});
			});

		});
	});

	Describe(TEXT("FilterEntryToRuntimeCallable"), [this]()
	{
		BeforeEach([this]()
		{
			Registration = MakeUnique<FScopedRegistration>(
				UManifestBakerTestToolset::StaticClass());
			Manifest = TStrongObjectPtr(BakeManifestForModule(
				TestModuleName, GetTransientPackage()));
		});

		AfterEach([this]()
		{
			Manifest.Reset();
			Registration.Reset();
		});

		It(TEXT("drops AICallable-only tools from Entry.Tools"), [this]()
		{
			if (!Manifest.IsValid()) { AddError(TEXT("Manifest missing")); return; }
			FToolsetManifestEntry* Entry =
				FindToolsetEntryOrError(*this, Manifest.Get());
			if (!Entry) { return; }
			UE::ToolsetRegistry::FilterEntryToRuntimeCallable(*Entry, TestToolsetKey.ToString());
			TestTrue(TEXT("RuntimeTool kept"),
				Entry->Tools.Contains(FName("RuntimeTool")));
			TestFalse(TEXT("DocumentedTool dropped"),
				Entry->Tools.Contains(FName("DocumentedTool")));
			TestFalse(TEXT("ToolWithDefault dropped"),
				Entry->Tools.Contains(FName("ToolWithDefault")));
		});

		It(TEXT("rebuilds the catalog tools array to match"), [this]()
		{
			if (!Manifest.IsValid()) { AddError(TEXT("Manifest missing")); return; }
			FToolsetManifestEntry* Entry =
				FindToolsetEntryOrError(*this, Manifest.Get());
			if (!Entry) { return; }
			UE::ToolsetRegistry::FilterEntryToRuntimeCallable(*Entry, TestToolsetKey.ToString());
			const TSharedPtr<FJsonObject> Schema = Entry->JsonSchema.Get().GetJsonObject();
			const TArray<TSharedPtr<FJsonValue>>* CatalogTools = nullptr;
			if (!Schema.IsValid() ||
				!Schema->TryGetArrayField(TEXT("tools"), CatalogTools))
			{
				AddError(TEXT("Catalog tools array missing"));
				return;
			}
			TestEqual(TEXT("Catalog tools count matches Tools.Num()"),
				CatalogTools->Num(), Entry->Tools.Num());
		});

		It(TEXT("empties Tools when only AICallable-only tools were present"), [this]()
		{
			if (!Manifest.IsValid()) { AddError(TEXT("Manifest missing")); return; }
			FToolsetManifestEntry* Source = Manifest->Toolsets.Find(TestToolsetKey);
			if (!Source) { AddError(TEXT("Fixture entry missing")); return; }
			FToolsetManifestEntry AICallableOnly = *Source;
			AICallableOnly.Tools.Reset();
			if (FToolsetToolManifestEntry* DocTool = Source->Tools.Find(FName("DocumentedTool")))
			{
				AICallableOnly.Tools.Add(FName("DocumentedTool"), *DocTool);
			}

			UE::ToolsetRegistry::FilterEntryToRuntimeCallable(AICallableOnly, TEXT("Synthetic.AICallableOnlyToolset"));
			TestTrue(TEXT("Tools ended up empty"), AICallableOnly.Tools.IsEmpty());
		});
	});

	Describe(TEXT("GetManifestModuleForClass"), [this]()
	{
		It(TEXT("returns the module, not the plugin, for a class in a plugin module"), [this]()
		{
			TestEqual(TEXT("Manifest module"),
				GetManifestModuleForClass(UManifestBakerTestToolset::StaticClass()), TestModuleName);
		});

		It(TEXT("returns the module for a class in an engine module that no plugin owns"), [this]()
		{
			TestEqual(TEXT("Manifest module"), GetManifestModuleForClass(AActor::StaticClass()), FName(TEXT("Engine")));
		});
	});

	Describe(TEXT("cooked-runtime support inference"), [this]()
	{
		BeforeEach([this]()
		{
			ReportedModules.Reset();
			// Forwards so registrations from anything else during the test still reach the editor handler.
			UE::ToolsetRegistry::SetRuntimeToolsetModuleCallback([this](FName ModuleName)
			{
				ReportedModules.Add(ModuleName);
				UE::ToolsetRegistry::Private::OnRuntimeToolsetModuleRegistered(ModuleName);
			});
		});

		AfterEach([this]()
		{
			UE::ToolsetRegistry::SetRuntimeToolsetModuleCallback(&UE::ToolsetRegistry::Private::OnRuntimeToolsetModuleRegistered);
		});

		It(TEXT("reports the toolset's module when a toolset with an AIRuntimeCallable tool registers"), [this]()
		{
			FScopedRegistration RuntimeRegistration(UManifestBakerTestToolset::StaticClass());
			TestEqual(TEXT("Reported modules"), ReportedModules, TArray<FName>{TestModuleName});
		});

		It(TEXT("does not report a toolset with only AICallable tools"), [this]()
		{
			if (!TestFalse(TEXT("Fixture not registered before the test"),
				UToolsetRegistry::IsToolsetClassRegistered(UInterfaceOnlyToolset::StaticClass())))
			{
				return;
			}
			FScopedRegistration EditorOnlyRegistration(UInterfaceOnlyToolset::StaticClass());
			TestTrue(TEXT("Fixture registered"),
				UToolsetRegistry::IsToolsetClassRegistered(UInterfaceOnlyToolset::StaticClass()));
			TestTrue(TEXT("No module reported"), ReportedModules.IsEmpty());
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS

#endif // WITH_EDITOR
