// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetThumbnail.h"
#include "AssetToolsModule.h"
#include "Async/Future.h"
#include "Blueprint/UserWidget.h"
#include "CollectionManagerModule.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "EditorActorFolders.h"
#include "Engine/DataTable.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "EdGraph/EdGraph.h"
#include "K2Node_Knot.h"
#include "EdGraphSchema_K2.h"
#include "Factories/BlueprintFactory.h"
#include "IAssetTools.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/ObjectThumbnail.h"
#include "Misc/ObjectThumbnail.inl"
#include "ObjectTools.h"
#include "ToolsetRegistry/ToolsetImage.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "FolderTreeItem.h"
#include "ILevelEditor.h"
#include "ISceneOutliner.h"
#include "LevelEditor.h"
#include "LevelEditorViewport.h"
#include "Misc/Guid.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "ToolsetRegistry/Tests/TestAssetSandbox.h"
#include "WidgetBlueprint.h"
#include "WidgetBlueprintFactory.h"
#include "GameFramework/Actor.h"
#include "Components/ChildActorComponent.h"
#include "Engine/StaticMeshActor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/PlayerController.h"
#include "Misc/App.h"
#include "Misc/CoreMiscDefines.h"
#include "Templates/UnrealTemplate.h"
#include "Templates/ValueOrError.h"
#include "Subsystems/UnrealEditorSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "EditorAppToolset.h"
#include "EditorAppToolsetTestUtilities.h"
#include "EditorAppToolsetTestFixtures.h"
#include "PIEStartupState.h"
#include "PlayInEditorDataTypes.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "AsyncFunctionResult/AsyncFunctionResultFutureHandler.h"
#include "Tests/AutomationEditorCommon.h"
#include "ToolsetRegistry/ToolCallAsyncResultImage.h"
#include "ToolsetRegistry/ToolCallAsyncResultImageArray.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"


#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FEditorAppToolsetSpec, "AIAssistant.Toolsets.EditorToolset.EditorAppToolsetSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	// Where Blueprint fixtures are created
	TUniquePtr<FTestAssetSandbox> Sandbox;

	// Creates a Blueprint (Actor, or Widget when bWidgetBlueprint) with a unique name in the sandbox
	UBlueprint* CreateFixtureBlueprint(const TCHAR* NamePrefix, bool bWidgetBlueprint);
END_DEFINE_SPEC(FEditorAppToolsetSpec)

UBlueprint* FEditorAppToolsetSpec::CreateFixtureBlueprint(const TCHAR* NamePrefix, bool bWidgetBlueprint)
{
	UFactory* Factory = nullptr;
	UClass* AssetClass = nullptr;
	if (bWidgetBlueprint)
	{
		UWidgetBlueprintFactory* WidgetFactory = NewObject<UWidgetBlueprintFactory>();
		WidgetFactory->ParentClass = UUserWidget::StaticClass();
		Factory = WidgetFactory;
		AssetClass = UWidgetBlueprint::StaticClass();
	}
	else
	{
		UBlueprintFactory* BlueprintFactory = NewObject<UBlueprintFactory>();
		BlueprintFactory->ParentClass = AActor::StaticClass();
		Factory = BlueprintFactory;
		AssetClass = UBlueprint::StaticClass();
	}

	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
	return Cast<UBlueprint>(AssetTools.CreateAsset(
		FTestAssetSandbox::UniqueName(NamePrefix), Sandbox->Folder(), AssetClass, Factory));
}

namespace
{
	// Adds a reroute node to the graph, giving a deterministic, selectable graph node.
	UK2Node_Knot* AddKnotNode(UEdGraph& Graph)
	{
		UK2Node_Knot* Node = NewObject<UK2Node_Knot>(&Graph);
		Node->CreateNewGuid();
		Graph.AddNode(Node, /*bUserAction=*/false, /*bSelectNewNode=*/false);
		Node->AllocateDefaultPins();
		return Node;
	}

	// Creates and registers an in-memory DataTable, a class with no thumbnail renderer and no saved thumbnail, whose
	// CustomThumbnail tag names CustomThumbnailPath, under a unique name in Folder. Release it with DestroyTestAsset.
	UDataTable* CreateAssetWithCustomThumbnail(const FString& Folder, const TCHAR* NamePrefix, const TCHAR* CustomThumbnailPath)
	{
		// The editor's thumbnail pool registers this tag when it's constructed; register it here as well so the
		// tag reaches the asset registry whether or not a pool exists yet.
		UObject::GetMetaDataTagsForAssetRegistry().Add(FAssetThumbnailPool::CustomThumbnailTagName);

		const FString AssetName = FTestAssetSandbox::UniqueName(NamePrefix);
		UPackage* Package = CreatePackage(*(Folder / AssetName));
		UDataTable* Asset = NewObject<UDataTable>(Package, *AssetName, RF_Public | RF_Standalone);
		// A DataTable in a real (non-transient) package logs an error at GC time if it has no RowStruct.
		Asset->RowStruct = FTableRowBase::StaticStruct();
		Package->GetMetaData().SetValue(Asset, FAssetThumbnailPool::CustomThumbnailTagName, CustomThumbnailPath);
		FAssetRegistryModule::AssetCreated(Asset);
		return Asset;
	}

	void DestroyTestAsset(UDataTable* Asset)
	{
		FAssetRegistryModule::AssetDeleted(Asset);
		Asset->ClearFlags(RF_Public | RF_Standalone);
		Asset->MarkAsGarbage();
	}
}

void FEditorAppToolsetSpec::Define()
{
	BeforeAll([this]()
	{
		Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("EditorAppToolsetSpecTemp"));
	});

	AfterAll([this]()
	{
		Sandbox.Reset();
	});

	// CaptureAssetImage tests

	It(TEXT("CaptureAssetImage returns an error for a non-existent asset"), [this]()
	{
		UToolCallAsyncResultImage* Result = UEditorAppToolset::CaptureAssetImage(
			TEXT("/Game/NonExistent/DoesNotExist.DoesNotExist"));
		if (TestNotNull(TEXT("Result"), Result) || !Result) return;
		// Error is set synchronously before CaptureAssetImage returns.
		TestTrue("Complete", Result->bIsComplete);
		TestFalse("Error is set", Result->Error.IsEmpty());
	});

	It(TEXT("CaptureAssetImage renders a thumbnail for a static mesh"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			// Rendering is disabled; skipping thumbnail test.
			return;
		}

		UToolCallAsyncResultImage* Result = UEditorAppToolset::CaptureAssetImage(
			TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!TestNotNull("Result", Result))
		{
			return;
		}

		TStrongObjectPtr<UToolCallAsyncResultImage> StrongResult(Result);

		AddCommand(new FFunctionLatentCommand(
			[this, StrongResult]() mutable -> bool
			{
				if (!StrongResult->bIsComplete)
				{
					return false; // not done yet
				}
				TestTrue("No error", StrongResult->Error.IsEmpty());
				TestFalse("Has image data", StrongResult->Value.Data.IsEmpty());
				TestEqual("MIME type",
					StrongResult->Value.MimeType, FString(TEXT("image/png")));
				return true; // done
			}));
	});

	It(TEXT("CaptureAssetImage errors when given the current level path"), [this]()
	{
		UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!EditorWorld)
		{
			AddInfo(TEXT("Skipped: no editor world available."));
			return;
		}

		const FString CurrentLevelPath = EditorWorld->GetOutermost()->GetName();
		UToolCallAsyncResultImage* Result =
			UEditorAppToolset::CaptureAssetImage(CurrentLevelPath);
		if (!TestNotNull("Result", Result))
		{
			return;
		}
		// Error is set synchronously: levels are not supported by CaptureAssetImage.
		TestTrue("Complete", Result->bIsComplete);
		TestTrue(
			FString::Printf(TEXT("Error mentions CaptureEditorViewport: '%s'"), *Result->Error),
			Result->Error.Contains(TEXT("CaptureEditorViewport")));
	});

	It(TEXT("CaptureAssetImage errors for a loaded level that was never saved"), [this]()
	{
		// Like a level from File > New Level: until it is first saved, its world is named "Untitled" whatever its
		// package is called, so the package path names no object and the asset registry knows nothing about it.
		const FString PackageName = Sandbox->Folder() / FTestAssetSandbox::UniqueName(TEXT("UnsavedLevel"));
		UPackage* Package = CreatePackage(*PackageName);
		UWorld* World = UWorld::CreateWorld(EWorldType::Inactive, /*bInformEngineOfWorld=*/false, TEXT("Untitled"), Package);
		if (!TestNotNull(TEXT("World created"), World))
		{
			return;
		}
		ON_SCOPE_EXIT
		{
			World->DestroyWorld(/*bInformEngineOfWorld=*/false);
			Package->MarkAsGarbage();
		};

		// The case under test: the path the tool resolves the package path to finds nothing in the asset registry.
		const FString ObjectPath = PackageName + TEXT(".") + FPackageName::GetShortName(PackageName);
		if (!TestFalse(TEXT("Not in the asset registry"),
			IAssetRegistry::GetChecked().GetAssetByObjectPath(FSoftObjectPath(ObjectPath)).IsValid()))
		{
			return;
		}

		UToolCallAsyncResultImage* Result = UEditorAppToolset::CaptureAssetImage(PackageName);
		if (!TestNotNull(TEXT("Result"), Result))
		{
			return;
		}
		TestTrue(TEXT("Complete"), Result->bIsComplete);
		TestTrue(
			FString::Printf(TEXT("Error mentions CaptureEditorViewport: '%s'"), *Result->Error),
			Result->Error.Contains(TEXT("CaptureEditorViewport")));
	});

	It(TEXT("CaptureAssetImage renders the custom thumbnail asset of an asset with no thumbnail renderer"), [this]()
	{
		if (!FApp::CanEverRender())
		{
			// Rendering is disabled; skipping thumbnail test.
			return;
		}

		UDataTable* Asset = CreateAssetWithCustomThumbnail(
			Sandbox->Folder(), TEXT("CaptureCustomThumbnail"), TEXT("/Engine/BasicShapes/Cube.Cube"));
		ON_SCOPE_EXIT
		{
			DestroyTestAsset(Asset);
		};

		UToolCallAsyncResultImage* Result = UEditorAppToolset::CaptureAssetImage(Asset->GetPathName());
		if (!TestNotNull(TEXT("Result"), Result))
		{
			return;
		}

		TStrongObjectPtr<UToolCallAsyncResultImage> StrongResult(Result);
		AddCommand(new FFunctionLatentCommand(
			[this, StrongResult]() mutable -> bool
			{
				if (!StrongResult->bIsComplete)
				{
					return false; // not done yet
				}
				TestTrue(FString::Printf(TEXT("No error: '%s'"), *StrongResult->Error), StrongResult->Error.IsEmpty());
				TestFalse(TEXT("Has image data"), StrongResult->Value.Data.IsEmpty());
				return true; // done
			}));
	});

	// GetAssetThumbnails tests

	It(TEXT("GetAssetThumbnails returns one image per request, in order"), [this]()
	{
		// Two engine assets with distinct saved thumbnails so a swapped/misordered result is caught.
		const TArray<FString> Paths = {
			TEXT("/Engine/BasicShapes/Cube.Cube"),
			TEXT("/Engine/BasicShapes/Sphere.Sphere"),
		};

		// Independently reproduce what the tool should return for each path — load the cached
		// thumbnail and PNG-encode it the same way GetAssetThumbnails does — to use as an oracle.
		// Comparing slot-for-slot against this verifies each image corresponds to its path, not just
		// that the counts match.
		IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
		TArray<FString> Expected;
		for (const FString& Path : Paths)
		{
			const FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(Path));
			FObjectThumbnail Thumbnail;
			if (!TestTrue(FString::Printf(TEXT("Loaded a saved thumbnail for %s"), *Path),
					ThumbnailTools::LoadThumbnailFromPackage(AssetData, Thumbnail)))
			{
				return;
			}
			FToolsetImage Image;
			if (!TestTrue(FString::Printf(TEXT("Encoded the thumbnail for %s"), *Path),
					Image.SetFromImageView(Thumbnail.GetImage(), /*bForceOpaque=*/false)))
			{
				return;
			}
			Expected.Add(Image.Data);
		}
		// Distinct inputs are what make this an ordering test; assert the precondition.
		TestNotEqual("Test assets have distinct thumbnails", Expected[0], Expected[1]);

		UToolCallAsyncResultImageArray* Result = UEditorAppToolset::GetAssetThumbnails(Paths);
		if (!TestNotNull("Result", Result))
		{
			return;
		}
		TStrongObjectPtr<UToolCallAsyncResultImageArray> StrongResult(Result);
		AddCommand(new FFunctionLatentCommand(
			[this, StrongResult, Paths, Expected]() mutable -> bool
			{
				if (!StrongResult->bIsComplete)
				{
					return false; // not done yet
				}
				TestTrue("No error", StrongResult->Error.IsEmpty());
				if (!TestEqual("One image per request", StrongResult->Value.Num(), Paths.Num()))
				{
					return true;
				}
				for (int32 Index = 0; Index < Paths.Num(); ++Index)
				{
					TestEqual(
						FString::Printf(TEXT("Image at slot %d matches %s"), Index, *Paths[Index]),
						StrongResult->Value[Index].Data, Expected[Index]);
				}
				return true; // done
			}));
	});

	It(TEXT("GetAssetThumbnails fails the whole call when any asset is missing"), [this]()
	{
		const TArray<FString> Paths = {
			TEXT("/Engine/BasicShapes/Cube.Cube"),                  // exists
			TEXT("/Game/NonExistent/DoesNotExist.DoesNotExist"),    // not found
		};
		UToolCallAsyncResultImageArray* Result = UEditorAppToolset::GetAssetThumbnails(Paths);
		if (!TestNotNull("Result", Result))
		{
			return;
		}
		// A missing asset is detected before any compression starts, so the result errors synchronously.
		TestTrue("Complete", Result->bIsComplete);
		const FString Error = Result->Error;
		TestFalse("Error is set", Error.IsEmpty());
		TestTrue("Error names the not-found cause", Error.Contains(TEXT("not found")));
		TestTrue("Error names the bad path", Error.Contains(TEXT("DoesNotExist")));
	});

	It(TEXT("GetAssetThumbnails returns an empty image for an asset with no saved thumbnail"), [this]()
	{
		// Create and register a fresh in-memory asset. It resolves in the asset registry but its
		// package has never had a thumbnail saved, so this deterministically exercises the
		// no-thumbnail branch — rather than relying on some engine asset happening to lack one
		// (engine assets usually have cached thumbnails).
		const FString PackageName = TEXT("/Game/EditorAppToolsetTest_NoThumbnail");
		const FString ObjectPath = PackageName + TEXT(".EditorAppToolsetTest_NoThumbnail");
		UPackage* Package = CreatePackage(*PackageName);
		if (!TestNotNull(TEXT("Package"), Package))
		{
			return;
		}
		UDataTable* Asset = NewObject<UDataTable>(
			Package, TEXT("EditorAppToolsetTest_NoThumbnail"), RF_Public | RF_Standalone);
		if (!TestNotNull(TEXT("Asset"), Asset))
		{
			return;
		}
		// A DataTable in a real (non-transient) package logs an error at EmptyTable/GC time if it has
		// no RowStruct; set one so this throwaway asset stays quiet when it's later collected.
		Asset->RowStruct = FTableRowBase::StaticStruct();
		FAssetRegistryModule::AssetCreated(Asset);
		ON_SCOPE_EXIT
		{
			// Drop the throwaway asset from the registry and let GC reclaim the in-memory package.
			FAssetRegistryModule::AssetDeleted(Asset);
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->MarkAsGarbage();
		};

		UToolCallAsyncResultImageArray* Result = UEditorAppToolset::GetAssetThumbnails({ ObjectPath });
		if (!TestNotNull(TEXT("Result"), Result))
		{
			return;
		}
		// No saved thumbnail means no compression work, so the result completes synchronously.
		TestTrue(TEXT("Complete"), Result->bIsComplete);
		TestTrue(TEXT("No error"), Result->Error.IsEmpty());
		if (TestEqual(TEXT("One image"), Result->Value.Num(), 1))
		{
			TestTrue(TEXT("Empty image for an asset with no saved thumbnail"), Result->Value[0].Data.IsEmpty());
		}
	});

	It(TEXT("GetAssetThumbnails returns the custom thumbnail asset's thumbnail"), [this]()
	{
		const FString CustomThumbnailPath = TEXT("/Engine/BasicShapes/Cube.Cube");

		// Oracle: the custom thumbnail asset's saved thumbnail, PNG-encoded the same way GetAssetThumbnails does.
		const FAssetData CustomThumbnailData =
			IAssetRegistry::GetChecked().GetAssetByObjectPath(FSoftObjectPath(CustomThumbnailPath));
		FObjectThumbnail Thumbnail;
		if (!TestTrue(TEXT("Loaded the custom thumbnail asset's saved thumbnail"),
				ThumbnailTools::LoadThumbnailFromPackage(CustomThumbnailData, Thumbnail)))
		{
			return;
		}
		FToolsetImage ExpectedImage;
		if (!TestTrue(TEXT("Encoded the custom thumbnail asset's thumbnail"),
				ExpectedImage.SetFromImageView(Thumbnail.GetImage(), /*bForceOpaque=*/false)))
		{
			return;
		}

		UDataTable* Asset = CreateAssetWithCustomThumbnail(Sandbox->Folder(), TEXT("CustomThumbnail"), *CustomThumbnailPath);
		ON_SCOPE_EXIT
		{
			DestroyTestAsset(Asset);
		};

		UToolCallAsyncResultImageArray* Result = UEditorAppToolset::GetAssetThumbnails({ Asset->GetPathName() });
		if (!TestNotNull(TEXT("Result"), Result))
		{
			return;
		}
		TStrongObjectPtr<UToolCallAsyncResultImageArray> StrongResult(Result);
		AddCommand(new FFunctionLatentCommand(
			[this, StrongResult, Expected = MoveTemp(ExpectedImage.Data)]() mutable -> bool
			{
				if (!StrongResult->bIsComplete)
				{
					return false; // not done yet
				}
				TestTrue(TEXT("No error"), StrongResult->Error.IsEmpty());
				if (TestEqual(TEXT("One image"), StrongResult->Value.Num(), 1))
				{
					TestEqual(TEXT("Image is the custom thumbnail asset's thumbnail"), StrongResult->Value[0].Data, Expected);
				}
				return true; // done
			}));
	});

	It(TEXT("GetAssetThumbnails returns an empty array for an empty request"), [this]()
	{
		UToolCallAsyncResultImageArray* Result = UEditorAppToolset::GetAssetThumbnails({});
		if (!TestNotNull("Result", Result))
		{
			return;
		}
		// No assets to compress, so it completes synchronously.
		TestTrue("Complete", Result->bIsComplete);
		TestTrue("No error", Result->Error.IsEmpty());
		TestEqual("Empty result", Result->Value.Num(), 0);
	});

	It(TEXT("CaptureEditorImage screenshots the entire editor window"), [this]()
	{
		if (GIsBuildMachine || !FApp::CanEverRender() || !GCurrentLevelEditingViewportClient)
		{
			AddInfo(TEXT("Skipped: requires an interactive level viewport (GCurrentLevelEditingViewportClient)."));
			return;
		}

		FToolsetImage Result = UEditorAppToolset::CaptureEditorImage();
		TestFalse("Has image data", Result.Data.IsEmpty());
		TestEqual("MIME type", Result.MimeType, FString(TEXT("image/png")));
	});

	// Actor selection tests

	It(TEXT("GetSelectedActors and SelectActors round-trip"), [this]()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			return;
		}

		TArray<AActor*> OriginalSelection = UEditorAppToolset::GetSelectedActors();

		AActor* TempActor = World->SpawnActor<AActor>(AActor::StaticClass());
		if (!TestNotNull("TempActor", TempActor)) return;

		ON_SCOPE_EXIT
		{
			UEditorAppToolset::SelectActors(OriginalSelection);
			TempActor->Destroy();
		};

		UEditorAppToolset::SelectActors({TempActor});
		TestTrue("TempActor is selected",
			UEditorAppToolset::GetSelectedActors().Contains(TempActor));
	});

	It(TEXT("SelectActors selects the parent of a child actor only when asked"), [this]()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			return;
		}

		TArray<AActor*> OriginalSelection = UEditorAppToolset::GetSelectedActors();

		AActor* ParentActor = World->SpawnActor<AActor>(AActor::StaticClass());
		if (!TestNotNull("ParentActor", ParentActor))
		{
			return;
		}
		ON_SCOPE_EXIT
		{
			UEditorAppToolset::SelectActors(OriginalSelection);
			ParentActor->Destroy();
		};

		UChildActorComponent* ChildActorComponent =
			NewObject<UChildActorComponent>(ParentActor, TEXT("ChildActor"));
		ParentActor->SetRootComponent(ChildActorComponent);
		ChildActorComponent->RegisterComponent();
		// A child actor of its parent's class would be refused as a cycle
		ChildActorComponent->SetChildActorClass(AStaticMeshActor::StaticClass());
		AActor* ChildActor = ChildActorComponent->GetChildActor();
		if (!TestNotNull("ChildActor", ChildActor))
		{
			return;
		}
		// With per-instance child actor properties allowed, a child actor is selected on its own rather than through
		// its parent, so there is no parent selection to test.
		if (ChildActor->GetRootSelectionParent() != ParentActor)
		{
			AddInfo(TEXT("Skipped: the child actor isn't selected through its parent, as when ")
				TEXT("UChildActorComponent::ExperimentalAllowPerInstanceChildActorProperties() is on."));
			return;
		}

		UEditorAppToolset::SelectActors({ChildActor});
		TestFalse("ParentActor isn't selected by default",
			UEditorAppToolset::GetSelectedActors().Contains(ParentActor));
		TestFalse("ChildActor isn't selected by default",
			UEditorAppToolset::GetSelectedActors().Contains(ChildActor));

		UEditorAppToolset::SelectActors({ChildActor}, true);
		TestTrue("ParentActor is selected", UEditorAppToolset::GetSelectedActors().Contains(ParentActor));
	});

	It(TEXT("GetPivotLocation and SetPivotLocation round-trip"), [this]()
	{
		if (!GEditor || !GCurrentLevelEditingViewportClient)
		{
			return;
		}

		const FVector OriginalPivot = UEditorAppToolset::GetPivotLocation();
		ON_SCOPE_EXIT
		{
			UEditorAppToolset::SetPivotLocation(OriginalPivot);
		};

		const FVector TestLocation(1234.f, -567.f, 89.f);
		UEditorAppToolset::SetPivotLocation(TestLocation);
		TestEqual("Pivot moved to location", UEditorAppToolset::GetPivotLocation(), TestLocation);
	});

	It(TEXT("GetAssetEditorSelection returns empty for an asset not open in an editor"), [this]()
	{
		// A transient object is never open in an asset editor, so FindEditorForAsset yields null and
		// the tool returns a defaulted (empty) selection rather than reaching the per-type branches.
		UMaterial* Material = NewObject<UMaterial>(GetTransientPackage());
		if (!TestNotNull("Material", Material))
		{
			return;
		}

		FAssetEditorSelection Selection = UEditorAppToolset::GetAssetEditorSelection(Material);
		TestEqual("No selected objects", Selection.SelectedObjects.Num(), 0);
		TestTrue("No focused graph", Selection.FocusedGraph == nullptr);
	});

	It(TEXT("GetAssetEditorSelection raises when the asset is null"), [this]()
	{
		// RaiseScriptError only fires within a blueprint stack frame, which CaptureErrorsIn sets up.
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]() { UEditorAppToolset::GetAssetEditorSelection(nullptr); });
		TestTrue(TEXT("raised 'Asset is null'"), Handler.GetException().Contains(TEXT("Asset is null")));
	});

	It(TEXT("SelectAssetEditorObjects raises when the asset is null"), [this]()
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]() { UEditorAppToolset::SelectAssetEditorObjects(nullptr, {}); });
		TestTrue(TEXT("raised 'Asset is null'"), Handler.GetException().Contains(TEXT("Asset is null")));
	});

	It(TEXT("SelectAssetEditorObjects raises when the asset is not open in an editor"), [this]()
	{
		UMaterial* Material = NewObject<UMaterial>(GetTransientPackage());
		if (!TestNotNull("Material", Material))
		{
			return;
		}
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([Material]() { UEditorAppToolset::SelectAssetEditorObjects(Material, {}); });
		TestTrue(TEXT("raised 'not open in an editor'"), Handler.GetException().Contains(TEXT("not open in an editor")));
	});

	It(TEXT("SelectAssetEditorObjects and GetAssetEditorSelection round-trip a graph node"), [this]()
	{
		// Selecting inside an asset editor drives the live toolkit's graph widget, so this needs an
		// interactive editor; skip when headless.
		if (GIsBuildMachine || !FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipping: asset-editor selection requires an active editor UI."));
			return;
		}

		UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!TestNotNull("AssetEditorSubsystem", Subsystem))
		{
			return;
		}

		// A self-contained blueprint with one reroute node in its event graph gives a deterministic,
		// selectable graph node without depending on any project or engine content.
		UBlueprint* Blueprint = CreateFixtureBlueprint(TEXT("BP_SelectionRoundTrip"), /*bWidgetBlueprint=*/false);
		if (!TestNotNull("Blueprint", Blueprint))
		{
			return;
		}

		ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Blueprint); };

		UEdGraph* EventGraph = Blueprint->UbergraphPages.Num() > 0 ? ToRawPtr(Blueprint->UbergraphPages[0]) : nullptr;
		if (!TestNotNull("EventGraph", EventGraph) || !EventGraph)
		{
			return;
		}

		UK2Node_Knot* Node = AddKnotNode(*EventGraph);

		Subsystem->OpenEditorForAsset(Blueprint);

		UEditorAppToolset::SelectAssetEditorObjects(Blueprint, { Node });

		const FAssetEditorSelection Selection = UEditorAppToolset::GetAssetEditorSelection(Blueprint);
		TestTrue("selected node round-trips", Selection.SelectedObjects.Contains(Node));
		TestTrue("focused graph is the event graph", Selection.FocusedGraph == EventGraph);
	});

	LatentIt(TEXT("ShowObject opens a node's Blueprint editor, focuses its graph and selects the node"), FTimespan::FromSeconds(60.0), [this](const FDoneDelegate& Done)
	{
		if (GIsBuildMachine || !FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipping: ShowObject requires an active editor UI."));
			Done.Execute();
			return;
		}
		UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		UBlueprint* Blueprint = CreateFixtureBlueprint(TEXT("BP_ShowObjectNode"), /*bWidgetBlueprint=*/false);
		if (!TestNotNull("Blueprint", Blueprint) || !TestFalse("Blueprint has an event graph", Blueprint->UbergraphPages.IsEmpty()))
		{
			Done.Execute();
			return;
		}
		UEdGraph* EventGraph = Blueprint->UbergraphPages[0];
		UK2Node_Knot* Node = AddKnotNode(*EventGraph);

		UEditorAppToolset::ShowObject(Node);

		TestNotNull("editor open", Subsystem->FindEditorForAsset(Blueprint, false));
		TestTrue("focused graph is the node's graph", UEditorAppToolset::GetAssetEditorSelection(Blueprint).FocusedGraph == EventGraph);
		// A fresh editor already focuses the event graph, so the node's selection is what shows it was navigated to. A
		// graph that has just opened selects the node once its widgets exist, on a later tick, so this polls for it.
		const double Deadline = FPlatformTime::Seconds() + 5.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Subsystem, Blueprint, Node, Done, Deadline](float)
		{
			const bool bSelected = UEditorAppToolset::GetAssetEditorSelection(Blueprint).SelectedObjects.Contains(Node);
			if (!bSelected && FPlatformTime::Seconds() < Deadline)
			{
				return true;
			}
			TestTrue("node selected", bSelected);
			Subsystem->CloseAllEditorsForAsset(Blueprint);
			Done.Execute();
			return false;
		}));
	});

	It(TEXT("ShowObject raises when the object is null"), [this]()
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]() { UEditorAppToolset::ShowObject(nullptr); });
		TestTrue(TEXT("raised 'Object is null'"), Handler.GetException().Contains(TEXT("Object is null")));
	});

	It(TEXT("ShowObject raises for an object that is not in an asset"), [this]()
	{
		UMaterial* Transient = NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
		ON_SCOPE_EXIT { Transient->MarkAsGarbage(); };
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([Transient]() { UEditorAppToolset::ShowObject(Transient); });
		TestTrue(TEXT("raised 'Asset not found'"), Handler.GetException().Contains(TEXT("Asset not found")));
	});

	It(TEXT("ShowObject frames an actor in the editor's level"), [this]()
	{
		// Same approach as the FocusOnActors spec: pin the camera far away, then wait for the actor to come into view.
		if (GIsBuildMachine || !FApp::CanEverRender() || !GEditor || GEditor->PlayWorld || !GCurrentLevelEditingViewportClient)
		{
			AddInfo(TEXT("Skipped: requires an interactive level viewport (GCurrentLevelEditingViewportClient)."));
			return;
		}
		UWorld* World = GEditor->GetEditorWorldContext().World();
		if (!TestNotNull(TEXT("editor world"), World))
		{
			return;
		}
		// The same viewport is moved, checked and restored: the one ShowObject frames in.
		FLevelEditorViewportClient* ViewportClient = GCurrentLevelEditingViewportClient;
		const FVector OriginalLocation = ViewportClient->GetViewLocation();
		const FRotator OriginalRotation = ViewportClient->GetViewRotation();
		// Destroying the test actor marks the level dirty, so its earlier state is restored.
		UPackage* LevelPackage = World->PersistentLevel->GetOutermost();
		const bool bLevelWasDirty = LevelPackage->IsDirty();
		auto Cleanup = [OriginalLocation, OriginalRotation, LevelPackage, bLevelWasDirty](AActor* InActor)
		{
			// Ends the camera transition the framing started, as the FocusOnActors spec does.
			if (FLevelEditorViewportClient* VC = GCurrentLevelEditingViewportClient)
			{
				VC->GetViewTransform().TransitionToLocation(OriginalLocation, nullptr, /*bInstant=*/true);
				VC->SetViewRotation(OriginalRotation);
			}
			if (InActor)
			{
				InActor->Destroy();
			}
			if (!bLevelWasDirty)
			{
				LevelPackage->SetDirtyFlag(false);
			}
		};
		bool bLatentCommandQueued = false;
		AActor* TempActor = nullptr;
		ON_SCOPE_EXIT
		{
			if (!bLatentCommandQueued)
			{
				Cleanup(TempActor);
			}
		};

		// Aimed away from the actor, so it only comes into view if ShowObject moves the camera.
		ViewportClient->GetViewTransform().TransitionToLocation(FVector(-50000.f, -50000.f, 5000.f), nullptr, /*bInstant=*/true);
		ViewportClient->SetViewRotation(FRotator(-15.f, 225.f, 0.f));
		UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!TestNotNull(TEXT("Cube mesh loaded"), CubeMesh))
		{
			return;
		}
		TempActor = World->SpawnActor<AActor>(AActor::StaticClass());
		if (!TestNotNull(TEXT("TempActor"), TempActor))
		{
			return;
		}
		// SetRootComponent adopts the component's identity transform, so the location is set after it.
		UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(TempActor);
		MeshComp->SetStaticMesh(CubeMesh);
		TempActor->SetRootComponent(MeshComp);
		MeshComp->RegisterComponent();
		TempActor->SetActorLocation(FVector(10000.f, 10000.f, 0.f));

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([TempActor]() { UEditorAppToolset::ShowObject(TempActor); });
		TestTrue(TEXT("no error raised"), Handler.GetException().IsEmpty());

		AddCommand(new FUntilCommand(
			[TempActor, Cleanup]() -> bool
			{
				if (!UEditorAppToolset::GetVisibleActors().Contains(TempActor))
				{
					return false;
				}
				Cleanup(TempActor);
				return true;
			},
			[this, TempActor, Cleanup]() -> bool
			{
				AddError(TEXT("Timed out waiting for the actor to come into view after ShowObject."));
				Cleanup(TempActor);
				return true;
			}));
		bLatentCommandQueued = true;
	});

	It(TEXT("ShowObject raises for an actor that is not in the editor's level"), [this]()
	{
		// Stands in for an actor in an asset editor's preview scene.
		UWorld* PreviewWorld = UWorld::CreateWorld(EWorldType::EditorPreview, /*bInformEngineOfWorld=*/false);
		if (!TestNotNull(TEXT("preview world"), PreviewWorld))
		{
			return;
		}
		ON_SCOPE_EXIT { PreviewWorld->DestroyWorld(/*bInformEngineOfWorld=*/false); };
		AActor* PreviewActor = PreviewWorld->SpawnActor<AActor>(AActor::StaticClass());
		if (!TestNotNull(TEXT("preview actor"), PreviewActor))
		{
			return;
		}

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([PreviewActor]() { UEditorAppToolset::ShowObject(PreviewActor); });
		TestTrue(TEXT("raised 'not in the editor's level'"), Handler.GetException().Contains(TEXT("not in the editor's level")));
	});

	It(TEXT("ShowObject opens the Blueprint editor for a Blueprint's class default object"), [this]()
	{
		if (GIsBuildMachine || !FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipping: ShowObject requires an active editor UI."));
			return;
		}
		UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		UBlueprint* Blueprint = CreateFixtureBlueprint(TEXT("BP_ShowObjectCDO"), /*bWidgetBlueprint=*/false);
		if (!TestNotNull(TEXT("Blueprint"), Blueprint) || !TestNotNull(TEXT("GeneratedClass"), Blueprint->GeneratedClass.Get()))
		{
			return;
		}
		ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Blueprint); };

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([Blueprint]() { UEditorAppToolset::ShowObject(Blueprint->GeneratedClass->GetDefaultObject()); });
		TestTrue(TEXT("no error raised"), Handler.GetException().IsEmpty());
		TestNotNull(TEXT("Blueprint editor open"), Subsystem->FindEditorForAsset(Blueprint, false));
	});

	It(TEXT("ShowObject opens the Blueprint editor for a subobject of a Blueprint's class default object"), [this]()
	{
		if (GIsBuildMachine || !FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipping: ShowObject requires an active editor UI."));
			return;
		}
		UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		UBlueprint* Blueprint = CreateFixtureBlueprint(TEXT("BP_ShowObjectCDOSubobject"), /*bWidgetBlueprint=*/false);
		if (!TestNotNull(TEXT("Blueprint"), Blueprint) || !TestNotNull(TEXT("GeneratedClass"), Blueprint->GeneratedClass.Get()))
		{
			return;
		}
		ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Blueprint); };
		// Stands in for a default subobject, such as a component, whose outer is the class default object.
		USceneComponent* Subobject = NewObject<USceneComponent>(Blueprint->GeneratedClass->GetDefaultObject(), TEXT("ShowObjectTestSubobject"));

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([Subobject]() { UEditorAppToolset::ShowObject(Subobject); });
		TestTrue(TEXT("no error raised"), Handler.GetException().IsEmpty());
		TestNotNull(TEXT("Blueprint editor open"), Subsystem->FindEditorForAsset(Blueprint, false));
	});

	It(TEXT("ShowObject opens the Blueprint editor for a template owned by a Blueprint's class"), [this]()
	{
		if (GIsBuildMachine || !FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipping: ShowObject requires an active editor UI."));
			return;
		}
		UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		UBlueprint* Blueprint = CreateFixtureBlueprint(TEXT("BP_ShowObjectClassTemplate"), /*bWidgetBlueprint=*/false);
		if (!TestNotNull(TEXT("Blueprint"), Blueprint) || !TestNotNull(TEXT("GeneratedClass"), Blueprint->GeneratedClass.Get()))
		{
			return;
		}
		ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Blueprint); };
		// Stands in for a child actor template: an actor with no level, owned by the Blueprint's class.
		AActor* Template = NewObject<AActor>(Blueprint->GeneratedClass, TEXT("ShowObjectTestTemplate"), RF_ArchetypeObject);

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([Template]() { UEditorAppToolset::ShowObject(Template); });
		TestTrue(TEXT("no error raised"), Handler.GetException().IsEmpty());
		TestNotNull(TEXT("Blueprint editor open"), Subsystem->FindEditorForAsset(Blueprint, false));
	});

	It(TEXT("ShowObject raises for an actor when no level viewport is open"), [this]()
	{
		// Clears the current level viewport for the test, as when none is open.
		TGuardValue<FLevelEditorViewportClient*> NoViewport(GCurrentLevelEditingViewportClient, nullptr);
		UWorld* World = GEditor->GetEditorWorldContext().World();
		if (!TestNotNull(TEXT("editor world"), World))
		{
			return;
		}
		UPackage* LevelPackage = World->PersistentLevel->GetOutermost();
		const bool bLevelWasDirty = LevelPackage->IsDirty();
		AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass());
		if (!TestNotNull(TEXT("actor"), Actor))
		{
			return;
		}
		// Destroying the test actor marks the level dirty, so its earlier state is restored.
		ON_SCOPE_EXIT
		{
			Actor->Destroy();
			if (!bLevelWasDirty)
			{
				LevelPackage->SetDirtyFlag(false);
			}
		};

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([Actor]() { UEditorAppToolset::ShowObject(Actor); });
		TestTrue(TEXT("raised 'No level viewport'"), Handler.GetException().Contains(TEXT("No level viewport")));
	});

	It(TEXT("ShowObject raises for a native class's default object"), [this]()
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]() { UEditorAppToolset::ShowObject(AActor::StaticClass()->GetDefaultObject()); });
		TestTrue(TEXT("raised 'native class'"), Handler.GetException().Contains(TEXT("native class")));
	});

	It(TEXT("SelectAssetEditorObjects opens the graph of a node that is not in the focused graph"), [this]()
	{
		// Selecting a node opens its graph even when another graph is focused. Needs an interactive editor.
		if (GIsBuildMachine || !FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipping: asset-editor selection requires an active editor UI."));
			return;
		}

		UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!TestNotNull("AssetEditorSubsystem", Subsystem))
		{
			return;
		}

		UBlueprint* Blueprint = CreateFixtureBlueprint(TEXT("BP_SelectNonFocusedGraph"), /*bWidgetBlueprint=*/false);
		if (!TestNotNull("Blueprint", Blueprint))
		{
			return;
		}

		ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Blueprint); };

		UEdGraph* FunctionGraph = FBlueprintEditorUtils::CreateNewGraph(
			Blueprint, TEXT("SelectionTestFunction"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		if (!TestNotNull("FunctionGraph", FunctionGraph))
		{
			return;
		}
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, FunctionGraph, /*bIsUserCreated=*/true, nullptr);

		UK2Node_Knot* Node = AddKnotNode(*FunctionGraph);

		// The editor opens on the event graph, so the node's function graph is not the focused one.
		Subsystem->OpenEditorForAsset(Blueprint);

		UEditorAppToolset::SelectAssetEditorObjects(Blueprint, { Node });

		const FAssetEditorSelection Selection = UEditorAppToolset::GetAssetEditorSelection(Blueprint);
		TestTrue("selected node round-trips", Selection.SelectedObjects.Contains(Node));
		TestTrue("focused graph is the node's graph", Selection.FocusedGraph == FunctionGraph);
	});

	It(TEXT("SelectAssetEditorObjects selects a node in a widget blueprint opened in Designer mode"), [this]()
	{
		// A widget blueprint opens in Designer mode, which has no focused graph. Needs an interactive editor.
		if (GIsBuildMachine || !FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipping: asset-editor selection requires an active editor UI."));
			return;
		}

		UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!TestNotNull("AssetEditorSubsystem", Subsystem))
		{
			return;
		}

		UBlueprint* Blueprint = CreateFixtureBlueprint(TEXT("WBP_SelectionDesignerMode"), /*bWidgetBlueprint=*/true);
		if (!TestNotNull("Blueprint", Blueprint))
		{
			return;
		}

		ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Blueprint); };

		UEdGraph* EventGraph = Blueprint->UbergraphPages.Num() > 0 ? ToRawPtr(Blueprint->UbergraphPages[0]) : nullptr;
		if (!TestNotNull("EventGraph", EventGraph) || !EventGraph)
		{
			return;
		}

		UK2Node_Knot* Node = AddKnotNode(*EventGraph);

		Subsystem->OpenEditorForAsset(Blueprint);

		UEditorAppToolset::SelectAssetEditorObjects(Blueprint, { Node });

		const FAssetEditorSelection Selection = UEditorAppToolset::GetAssetEditorSelection(Blueprint);
		TestTrue("selected node round-trips", Selection.SelectedObjects.Contains(Node));
		TestTrue("focused graph is the event graph", Selection.FocusedGraph == EventGraph);
	});

	It(TEXT("SelectAssetEditorObjects raises for a node that is not in the open blueprint"), [this]()
	{
		if (GIsBuildMachine || !FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipping: asset-editor selection requires an active editor UI."));
			return;
		}

		UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!TestNotNull("AssetEditorSubsystem", Subsystem))
		{
			return;
		}

		UBlueprint* Blueprint = CreateFixtureBlueprint(TEXT("BP_SelectionOpen"), /*bWidgetBlueprint=*/false);
		UBlueprint* OtherBlueprint = CreateFixtureBlueprint(TEXT("BP_SelectionOther"), /*bWidgetBlueprint=*/false);
		if (!TestNotNull("Blueprint", Blueprint) || !TestNotNull("OtherBlueprint", OtherBlueprint))
		{
			return;
		}

		ON_SCOPE_EXIT
		{
			Subsystem->CloseAllEditorsForAsset(Blueprint);
			Subsystem->CloseAllEditorsForAsset(OtherBlueprint);
		};

		UEdGraph* OtherEventGraph = OtherBlueprint->UbergraphPages.Num() > 0 ? ToRawPtr(OtherBlueprint->UbergraphPages[0]) : nullptr;
		if (!TestNotNull("OtherEventGraph", OtherEventGraph) || !OtherEventGraph)
		{
			return;
		}

		UK2Node_Knot* OtherNode = AddKnotNode(*OtherEventGraph);

		Subsystem->OpenEditorForAsset(Blueprint);

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([Blueprint, OtherNode]() { UEditorAppToolset::SelectAssetEditorObjects(Blueprint, { OtherNode }); });
		TestTrue(TEXT("raised 'not in the blueprint'"), Handler.GetException().Contains(TEXT("not in the blueprint")));
	});

	It(TEXT("GetAssetEditorSelection is empty and SelectAssetEditorObjects raises for an unsupported editor type"), [this]()
	{
		if (GIsBuildMachine || !FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipping: asset-editor selection requires an active editor UI."));
			return;
		}

		UAssetEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!TestNotNull("AssetEditorSubsystem", Subsystem))
		{
			return;
		}

		// A static mesh opens in an asset editor but has no graph nodes or widgets to select, so it
		// exercises the unsupported-editor path: an empty result from the getter, a raise from the setter.
		UObject* Mesh = StaticLoadObject(UObject::StaticClass(), nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!TestNotNull("Cube asset", Mesh))
		{
			return;
		}

		Subsystem->OpenEditorForAsset(Mesh);
		ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Mesh); };

		const FAssetEditorSelection Selection = UEditorAppToolset::GetAssetEditorSelection(Mesh);
		TestEqual("no selected objects", Selection.SelectedObjects.Num(), 0);
		TestTrue("no focused graph", Selection.FocusedGraph == nullptr);

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([Mesh]() { UEditorAppToolset::SelectAssetEditorObjects(Mesh, {}); });
		TestTrue("raised 'not supported for this asset editor'",
			Handler.GetException().Contains(TEXT("not supported for this asset editor")));
	});

	It(TEXT("SelectOutlinerFolders and GetSelectedOutlinerFolders round-trip"), [this]()
	{
		if (FApp::IsUnattended())
		{
			AddInfo(TEXT("Skipping: outliner selection requires an active editor UI."));
			return;
		}
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World)
		{
			AddInfo(TEXT("Skipping: outliner selection requires an active world."));
			return;
		}

		FLevelEditorModule* LevelEditorModule =
			FModuleManager::GetModulePtr<FLevelEditorModule>(TEXT("LevelEditor"));
		TSharedPtr<ILevelEditor> LevelEditor =
			LevelEditorModule ? LevelEditorModule->GetFirstLevelEditor() : nullptr;
		if (!LevelEditor.IsValid())
		{
			AddInfo(TEXT("Skipping: no level editor available."));
			return;
		}

		const FFolder NewFolder = FActorFolders::Get().GetDefaultFolderName(
			*World, FFolder::GetInvalidFolder());
		if (!FActorFolders::Get().CreateFolder(*World, NewFolder)) return;
		const FString ExpectedPath = NewFolder.GetPath().ToString();

		// FullRefresh repopulates each outliner on the next tick; the folder won't
		// be in any tree until the refresh runs, so we poll via FUntilCommand and
		// suppress the not-found error until the trees catch up.
		for (const TWeakPtr<ISceneOutliner>& WeakOutliner : LevelEditor->GetAllSceneOutliners())
		{
			if (TSharedPtr<ISceneOutliner> Outliner = WeakOutliner.Pin())
			{
				Outliner->FullRefresh();
			}
		}

		AddCommand(new FUntilCommand(
			[ExpectedPath, World, NewFolder]() -> bool
			{
				UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
				Handler.CaptureErrorsIn([&ExpectedPath]
				{
					UEditorAppToolset::SelectOutlinerFolders({ExpectedPath});
				});
				if (!UEditorAppToolset::GetSelectedOutlinerFolders().Contains(ExpectedPath))
				{
					return false;
				}
				FActorFolders::Get().DeleteFolder(*World, NewFolder);
				return true;
			},
			[this, World, NewFolder]() -> bool
			{
				AddError(TEXT("Timed out waiting for selected folder to round-trip via outliner."));
				FActorFolders::Get().DeleteFolder(*World, NewFolder);
				return true;
			}));
	});

	It(TEXT("SelectOutlinerFolders raises a script error for a non-existent folder"), [this]()
	{
		if (FApp::IsUnattended())
		{
			AddInfo(TEXT("Skipping: outliner selection requires an active editor UI."));
			return;
		}
		FLevelEditorModule* LevelEditorModule =
			FModuleManager::GetModulePtr<FLevelEditorModule>(TEXT("LevelEditor"));
		TSharedPtr<ILevelEditor> LevelEditor =
			LevelEditorModule ? LevelEditorModule->GetFirstLevelEditor() : nullptr;
		if (!LevelEditor.IsValid())
		{
			AddInfo(TEXT("Skipping: no level editor available."));
			return;
		}

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]
		{
			UEditorAppToolset::SelectOutlinerFolders({TEXT("EditorToolsetTest/NotARealFolder")});
		});
		TestTrue(FString::Printf(TEXT("Script error mentions 'not found' (got '%s')"), *Handler.GetException()),
			Handler.GetException().Contains(TEXT("not found")));
	});

	// Viewport camera tests

	It(TEXT("GetCameraTransform and SetCameraTransform round-trip"), [this]()
	{
		UUnrealEditorSubsystem* Subsystem = GEditor
			? GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>() : nullptr;
		if (!Subsystem)
		{
			return;
		}
		FVector OriginalLocation;
		FRotator OriginalRotation;
		if (!Subsystem->GetLevelViewportCameraInfo(OriginalLocation, OriginalRotation))
		{
			// No viewport available; skip.
			return;
		}

		const FVector TestLocation(100.f, 200.f, 300.f);
		const FRotator TestRotation(10.f, 20.f, 0.f);
		UEditorAppToolset::SetCameraTransform(TestLocation, TestRotation);

		FTransform Result = UEditorAppToolset::GetCameraTransform();
		TestEqual("Camera location X", Result.GetLocation().X, TestLocation.X);
		TestEqual("Camera location Y", Result.GetLocation().Y, TestLocation.Y);
		TestEqual("Camera location Z", Result.GetLocation().Z, TestLocation.Z);
		TestEqual("Camera rotation pitch", Result.Rotator().Pitch, TestRotation.Pitch);
		TestEqual("Camera rotation yaw", Result.Rotator().Yaw, TestRotation.Yaw);

		// A rotation-only update keeps the position.
		UEditorAppToolset::SetCameraTransform({}, FRotator(30.f, 40.f, 0.f));
		Result = UEditorAppToolset::GetCameraTransform();
		TestTrue("Camera location kept", Result.GetLocation().Equals(TestLocation, UE_KINDA_SMALL_NUMBER));
		TestEqual("Camera rotation yaw updated", Result.Rotator().Yaw, 40.0);

		// A location-only update keeps the rotation.
		UEditorAppToolset::SetCameraTransform(FVector(500.f, 600.f, 700.f), {});
		Result = UEditorAppToolset::GetCameraTransform();
		TestTrue("Camera location updated", Result.GetLocation().Equals(FVector(500.f, 600.f, 700.f), UE_KINDA_SMALL_NUMBER));
		TestEqual("Camera rotation yaw kept", Result.Rotator().Yaw, 40.0);

		// Restore original camera position.
		Subsystem->SetLevelViewportCameraInfo(OriginalLocation, OriginalRotation);
	});

	It(TEXT("FocusOnActors makes actor visible to GetVisibleActors"), [this]()
	{
		if (!GEditor || GEditor->PlayWorld) return;
		UWorld* World = GEditor->GetEditorWorldContext().World();
		if (!World) return;
		UUnrealEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UUnrealEditorSubsystem>();
		if (!Subsystem) return;

		FVector OriginalLocation;
		FRotator OriginalRotation;
		if (!Subsystem->GetLevelViewportCameraInfo(OriginalLocation, OriginalRotation))
		{
			return;
		}

		// Single cleanup definition; called from ON_SCOPE_EXIT for early returns
		// and from both FUntilCommand callbacks after the deferred poll resolves.
		auto Cleanup = [OriginalLocation, OriginalRotation](AActor* InActor)
		{
			// FocusOnActors leaves an in-flight camera transition. SetLevelViewportCameraInfo
			// just sets ViewLocation/ViewRotation but doesn't cancel the curve, so the next
			// tick's UpdateTransition continues lerping toward the focused position. Use the
			// instant variant of TransitionToLocation which calls SetLocation + JumpToEnd
			// to settle DesiredLocation and stop the curve.
			if (FLevelEditorViewportClient* VC = GCurrentLevelEditingViewportClient)
			{
				VC->GetViewTransform().TransitionToLocation(OriginalLocation, nullptr, /*bInstant=*/true);
				VC->SetViewRotation(OriginalRotation);
			}
			if (InActor) InActor->Destroy();
		};

		bool bLatentCommandQueued = false;
		AActor* TempActor = nullptr;
		ON_SCOPE_EXIT
		{
			if (!bLatentCommandQueued) Cleanup(TempActor);
		};

		// Pin the camera far from the spawn point so a successful focus is
		// observable rather than coincidental.
		Subsystem->SetLevelViewportCameraInfo(
			FVector(-50000.f, -50000.f, 5000.f),
			FRotator(-15.f, 45.f, 0.f));

		UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!TestNotNull(TEXT("Cube mesh loaded"), CubeMesh)) return;

		TempActor = World->SpawnActor<AActor>(AActor::StaticClass());
		if (!TestNotNull(TEXT("TempActor"), TempActor)) return;

		// SetRootComponent adopts the component's identity transform, so the actor
		// location has to be set after the root is in place.
		UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(TempActor);
		MeshComp->SetStaticMesh(CubeMesh);
		TempActor->SetRootComponent(MeshComp);
		MeshComp->RegisterComponent();
		TempActor->SetActorLocation(FVector(10000.f, 10000.f, 0.f));

		UEditorAppToolset::FocusOnActors({TempActor});

		AddCommand(new FUntilCommand(
			[TempActor, Cleanup]() -> bool
			{
				if (!UEditorAppToolset::GetVisibleActors().Contains(TempActor)) return false;
				Cleanup(TempActor);
				return true;
			},
			[this, TempActor, Cleanup]() -> bool
			{
				AddError(TEXT("Timed out waiting for actor to become visible after FocusOnActors."));
				Cleanup(TempActor);
				return true;
			}));
		bLatentCommandQueued = true;
	});

	// Content browser tests

	It(TEXT("GetContentBrowserPath and SetContentBrowserPath round-trip"), [this]()
	{
		FString OriginalPath = UEditorAppToolset::GetContentBrowserPath();

		ON_SCOPE_EXIT
		{
			if (!OriginalPath.IsEmpty())
			{
				UEditorAppToolset::SetContentBrowserPath(OriginalPath);
			}
		};

		UEditorAppToolset::SetContentBrowserPath(TEXT("/Game"));
		TestEqual("Path is set", UEditorAppToolset::GetContentBrowserPath(), FString(TEXT("/Game")));
	});

	It(TEXT("SetContentBrowserPath raises a script error for an invalid path"), [this]()
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]
		{
			UEditorAppToolset::SetContentBrowserPath(TEXT("/InvalidPath/DoesNotExist"));
		});
		TestTrue("Script error raised", Handler.GetException().Contains(TEXT("Failed to navigate")));
	});

	It(TEXT("GetSelectedAssets and SelectAssets round-trip"), [this]()
	{
		if (FApp::IsUnattended())
		{
			AddInfo(TEXT("Skipping: content browser selection requires an active editor UI."));
			return;
		}

		IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
		AssetRegistry.WaitForCompletion(); // ensure background scan is done before lookup
		TArray<FAssetData> GameAssets;
		AssetRegistry.GetAssetsByPath(
			TEXT("/Game"), GameAssets, /*bRecursive=*/true);
		if (GameAssets.IsEmpty())
		{
			// No game assets available to select; skip.
			return;
		}
		const FString TestAsset = GameAssets[0].GetSoftObjectPath().ToString();
		TArray<FString> OriginalSelection = UEditorAppToolset::GetSelectedAssets();

		UAsyncFunctionResultVoid* Result = UEditorAppToolset::SelectAssets({TestAsset});
		if (!TestNotNull(TEXT("Result"), Result)) return;

		TStrongObjectPtr<UAsyncFunctionResultVoid> StrongResult(Result);
		AddCommand(new FFunctionLatentCommand(
			[this, StrongResult, TestAsset, OriginalSelection]() mutable -> bool
			{
				if (!StrongResult->bIsComplete) return false;
				TestEqual(TEXT("No error"), StrongResult->Error, TEXT(""));
				TArray<FString> SelectedAssets = UEditorAppToolset::GetSelectedAssets();
				TestTrue(
					FString::Printf(
						TEXT("Asset '%s' is selected in [%s]"),
						*TestAsset,
						*FString::Join(SelectedAssets, TEXT(", "))),
					SelectedAssets.Contains(TestAsset));
				UEditorAppToolset::SelectAssets(OriginalSelection);
				StrongResult.Reset();
				return true;
			}));
	});

	It(TEXT("GetOpenAssets returns assets open in asset editors"), [this]()
	{
		if (FApp::IsUnattended())
		{
			AddInfo(TEXT("Skipping: opening asset editors requires an active editor UI."));
			return;
		}

		// Open a known engine asset, verify it appears in GetOpenAssets, then close it.
		// GetOpenAssets returns full object paths, so assert against that form.
		const FString AssetPath = TEXT("/Engine/BasicShapes/Cube.Cube");
		UObject* Asset = StaticLoadObject(UObject::StaticClass(), nullptr, *AssetPath);
		if (!TestNotNull("Cube asset", Asset)) return;

		UAssetEditorSubsystem* Subsystem = GEditor
			? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!TestNotNull("AssetEditorSubsystem", Subsystem))
		{
			return;
		}

		Subsystem->OpenEditorForAsset(Asset);

		ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Asset); };

		TestTrue("Cube is listed",
			UEditorAppToolset::GetOpenAssets().Contains(AssetPath));
	});

	It(TEXT("OpenEditorForAsset raises a script error for a non-existent asset"), [this]()
	{
		if (FApp::IsUnattended())
		{
			AddInfo(TEXT("Skipping: opening asset editors requires an active editor UI."));
			return;
		}
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]
		{
			UEditorAppToolset::OpenEditorForAsset(TEXT("/Game/NonExistent/DoesNotExist"));
		});
		TestTrue("Script error raised", Handler.GetException().Contains(TEXT("is not a valid asset path")));
	});

	It(TEXT("OpenEditorForAsset accepts a bare package path"), [this]()
	{
		if (FApp::IsUnattended())
		{
			AddInfo(TEXT("Skipping: opening asset editors requires an active editor UI."));
			return;
		}

		// A bare /Pkg path (no .Asset suffix) must resolve, like SelectAssets.
		// GetOpenAssets reports the full object path, so verify against that form.
		const FString BarePath = TEXT("/Engine/BasicShapes/Cube");
		const FString ObjectPath = TEXT("/Engine/BasicShapes/Cube.Cube");

		UAssetEditorSubsystem* Subsystem = GEditor
			? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!TestNotNull("AssetEditorSubsystem", Subsystem))
		{
			return;
		}

		UObject* Asset = StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath);
		if (!TestNotNull("Cube asset", Asset)) return;
		ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Asset); };

		UEditorAppToolset::OpenEditorForAsset(BarePath);

		TestTrue("Bare path opened the asset",
			UEditorAppToolset::GetOpenAssets().Contains(ObjectPath));
	});

	It(TEXT("CloseEditorForAsset closes an editor opened by OpenEditorForAsset"), [this]()
	{
		if (GIsBuildMachine || !FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipping: opening asset editors requires an active editor UI."));
			return;
		}

		UBlueprint* Blueprint = CreateFixtureBlueprint(TEXT("BP_CloseEditor"), /*bWidgetBlueprint=*/false);
		if (!TestNotNull("Blueprint", Blueprint)) return;
		const FString ObjectPath = Blueprint->GetPathName();
		const FString BarePath = Blueprint->GetOutermost()->GetName();

		UAssetEditorSubsystem* Subsystem = GEditor
			? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!TestNotNull("AssetEditorSubsystem", Subsystem))
		{
			return;
		}
		ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Blueprint); };

		// Round trip through a bare package path to cover path normalization on both tools.
		UEditorAppToolset::OpenEditorForAsset(BarePath);
		TestTrue("Blueprint is open",
			UEditorAppToolset::GetOpenAssets().Contains(ObjectPath));

		// Fail raises for a dirty package, and a new fixture can start out dirty.
		Blueprint->GetPackage()->ClearDirtyFlag();
		const int32 NumClosed = UEditorAppToolset::CloseEditorForAsset(BarePath, EEditorCloseUnsavedChanges::Fail);
		TestTrue("At least one editor closed", NumClosed > 0);
		TestFalse("Blueprint is no longer open",
			UEditorAppToolset::GetOpenAssets().Contains(ObjectPath));

		TestEqual("Closing again is a no-op",
			UEditorAppToolset::CloseEditorForAsset(ObjectPath, EEditorCloseUnsavedChanges::Fail), 0);
	});

	It(TEXT("CloseEditorForAsset applies the unsaved changes choice"), [this]()
	{
		if (GIsBuildMachine || !FApp::CanEverRender())
		{
			AddInfo(TEXT("Skipping: opening asset editors requires an active editor UI."));
			return;
		}

		UBlueprint* Blueprint = CreateFixtureBlueprint(TEXT("BP_CloseEditorUnsaved"), /*bWidgetBlueprint=*/false);
		if (!TestNotNull("Blueprint", Blueprint)) return;
		const FString ObjectPath = Blueprint->GetPathName();

		UAssetEditorSubsystem* Subsystem = GEditor
			? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!TestNotNull("AssetEditorSubsystem", Subsystem))
		{
			return;
		}
		ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Blueprint); };

		UEditorAppToolset::OpenEditorForAsset(ObjectPath);
		Blueprint->GetPackage()->MarkPackageDirty();

		// Fail leaves the editor open and reports the unsaved changes.
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([&ObjectPath]
		{
			UEditorAppToolset::CloseEditorForAsset(ObjectPath, EEditorCloseUnsavedChanges::Fail);
		});
		TestTrue("Script error raised", Handler.GetException().Contains(TEXT("has unsaved changes")));
		TestTrue("Editor still open after Fail",
			UEditorAppToolset::GetOpenAssets().Contains(ObjectPath));

		// Discard closes the editor without saving.
		TestTrue("Discard closed the editor",
			UEditorAppToolset::CloseEditorForAsset(ObjectPath, EEditorCloseUnsavedChanges::Discard) > 0);
		TestFalse("Editor closed after Discard",
			UEditorAppToolset::GetOpenAssets().Contains(ObjectPath));
		TestTrue("Discard left the asset dirty", Blueprint->GetPackage()->IsDirty());
	});

	It(TEXT("CloseEditorForAsset raises a script error for a non-existent asset"), [this]()
	{
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]
		{
			UEditorAppToolset::CloseEditorForAsset(
				TEXT("/Game/NonExistent/DoesNotExist"), EEditorCloseUnsavedChanges::Fail);
		});
		TestTrue("Script error raised", Handler.GetException().Contains(TEXT("is not a valid asset path")));
	});

	// ExitEditor tests. The success path is not tested: it would shut down the editor running the tests.

	It(TEXT("ExitEditor raises when packages have unsaved changes"), [this]()
	{
		UBlueprint* Blueprint = CreateFixtureBlueprint(TEXT("BP_ExitEditorUnsaved"), /*bWidgetBlueprint=*/false);
		if (!TestNotNull("Blueprint", Blueprint)) return;
		Blueprint->GetPackage()->MarkPackageDirty();

		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]
		{
			UEditorAppToolset::ExitEditor(/*bDiscardUnsavedChanges=*/false);
		});
		TestTrue("Script error raised", Handler.GetException().Contains(TEXT("have unsaved changes")));
		TestTrue("Error names the dirty package",
			Handler.GetException().Contains(Blueprint->GetOutermost()->GetName()));
	});

	// Collection tests

	It(TEXT("Collection lifecycle: Create, List, Destroy"), [this]()
	{
		if (!FCollectionManagerModule::IsModuleAvailable())
		{
			AddInfo(TEXT("Skipping: CollectionManager module not loaded."));
			return;
		}
		FContentBrowserCollectionInfo TestCollection;
		TestCollection.Name = FString::Printf(TEXT("EditorAppToolsetTest_%s"),
			*FGuid::NewGuid().ToString(EGuidFormats::Short));
		TestCollection.ShareType = ECollectionScriptingShareType::Local;

		ON_SCOPE_EXIT
		{
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			Handler.CaptureErrorsIn([&TestCollection]
			{
				UEditorAppToolset::DestroyCollection(TestCollection);
			});
		};

		UEditorAppToolset::CreateCollection(TestCollection.Name, TestCollection.ShareType);
		const auto Matches = [&](const FContentBrowserCollectionInfo& Info)
		{
			return Info.Name == TestCollection.Name && Info.ShareType == TestCollection.ShareType;
		};
		TestTrue(TEXT("New collection appears in ListCollections"),
			UEditorAppToolset::ListCollections().ContainsByPredicate(Matches));

		UEditorAppToolset::DestroyCollection(TestCollection);
		TestFalse(TEXT("Destroyed collection no longer in ListCollections"),
			UEditorAppToolset::ListCollections().ContainsByPredicate(Matches));
	});

	It(TEXT("Collection assets: Add, Get, Remove round-trip"), [this]()
	{
		if (!FCollectionManagerModule::IsModuleAvailable())
		{
			AddInfo(TEXT("Skipping: CollectionManager module not loaded."));
			return;
		}
		FContentBrowserCollectionInfo TestCollection;
		TestCollection.Name = FString::Printf(TEXT("EditorAppToolsetTest_%s"),
			*FGuid::NewGuid().ToString(EGuidFormats::Short));
		TestCollection.ShareType = ECollectionScriptingShareType::Local;
		// Add accepts package paths (normalized internally); Get returns full object paths.
		const FString TestAssetPackage(TEXT("/Engine/BasicShapes/Cube"));
		const FString TestAssetObject(TEXT("/Engine/BasicShapes/Cube.Cube"));

		UEditorAppToolset::CreateCollection(TestCollection.Name, TestCollection.ShareType);
		ON_SCOPE_EXIT
		{
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			Handler.CaptureErrorsIn([&TestCollection]
			{
				UEditorAppToolset::DestroyCollection(TestCollection);
			});
		};

		UEditorAppToolset::AddAssetsToCollection(TestCollection, {TestAssetPackage});
		TArray<FString> Assets = UEditorAppToolset::GetCollectionAssets(TestCollection);
		TestTrue(FString::Printf(TEXT("Asset added (got [%s])"), *FString::Join(Assets, TEXT(", "))),
			Assets.Contains(TestAssetObject));

		UEditorAppToolset::RemoveAssetsFromCollection(TestCollection, {TestAssetPackage});
		TestFalse(TEXT("Asset removed"),
			UEditorAppToolset::GetCollectionAssets(TestCollection).Contains(TestAssetObject));
	});

	It(TEXT("Collection asset Add/Remove are idempotent when state already matches"), [this]()
	{
		if (!FCollectionManagerModule::IsModuleAvailable())
		{
			AddInfo(TEXT("Skipping: CollectionManager module not loaded."));
			return;
		}
		FContentBrowserCollectionInfo TestCollection;
		TestCollection.Name = FString::Printf(TEXT("EditorAppToolsetTest_%s"),
			*FGuid::NewGuid().ToString(EGuidFormats::Short));
		TestCollection.ShareType = ECollectionScriptingShareType::Local;
		const FString TestAsset(TEXT("/Engine/BasicShapes/Cube"));

		UEditorAppToolset::CreateCollection(TestCollection.Name, TestCollection.ShareType);
		ON_SCOPE_EXIT
		{
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			Handler.CaptureErrorsIn([&TestCollection]
			{
				UEditorAppToolset::DestroyCollection(TestCollection);
			});
		};

		// Remove on an empty collection: no items match, should no-op silently.
		{
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			Handler.CaptureErrorsIn([&TestCollection, &TestAsset]
			{
				UEditorAppToolset::RemoveAssetsFromCollection(TestCollection, {TestAsset});
			});
			TestEqual(TEXT("Remove on empty raises no error"), Handler.GetException(), FString());
		}

		UEditorAppToolset::AddAssetsToCollection(TestCollection, {TestAsset});

		// Add of an item already present: no-op.
		{
			UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
			Handler.CaptureErrorsIn([&TestCollection, &TestAsset]
			{
				UEditorAppToolset::AddAssetsToCollection(TestCollection, {TestAsset});
			});
			TestEqual(TEXT("Re-add raises no error"), Handler.GetException(), FString());
		}
	});

	It(TEXT("GetCollectionAssets raises a script error for a non-existent collection"), [this]()
	{
		if (!FCollectionManagerModule::IsModuleAvailable())
		{
			AddInfo(TEXT("Skipping: CollectionManager module not loaded."));
			return;
		}
		FContentBrowserCollectionInfo Missing;
		Missing.Name = TEXT("EditorAppToolsetTestNotARealCollection");
		Missing.ShareType = ECollectionScriptingShareType::Local;
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([&Missing]
		{
			UEditorAppToolset::GetCollectionAssets(Missing);
		});
		TestTrue(FString::Printf(TEXT("Script error mentions 'not found' (got '%s')"), *Handler.GetException()),
			Handler.GetException().Contains(TEXT("not found")));
	});

	// PIE tests

	// Deterministic timing for startup, warmup, and deferred world creation.
	Describe(TEXT("PIEStartup"), [this]()
	{
		using UE::EditorToolset::EPIEStartupPhase;
		using UE::EditorToolset::EPIEStartupStatus;
		using UE::EditorToolset::FPIEStartupState;

		It(TEXT("waits for a world before warming up"), [this]()
		{
			// A long login must not consume the world's warmup.
			FPIEStartupState State(0.0, 2.0, 30.0);
			State.OnPostStarted();
			TestEqual(TEXT("Login remains pending"), State.Tick(5.0, true, false), EPIEStartupStatus::Waiting);
			TestEqual(TEXT("First world begins warmup"), State.Tick(10.0, true, true), EPIEStartupStatus::Waiting);
			TestEqual(TEXT("Full warmup is required"), State.Tick(11.0, true, true), EPIEStartupStatus::Waiting);
			TestEqual(TEXT("Warmup completes"), State.Tick(12.0, true, true), EPIEStartupStatus::Ready);
		});

		It(TEXT("waits for the post-start event"), [this]()
		{
			// A world alone must not bypass the startup event.
			FPIEStartupState State(0.0, 2.0, 30.0);
			TestEqual(TEXT("Queued request remains pending"), State.Tick(1.0, false, false), EPIEStartupStatus::Waiting);
			TestEqual(TEXT("World alone does not start warmup"), State.Tick(5.0, true, true), EPIEStartupStatus::Waiting);
			State.OnPostStarted();
			TestEqual(TEXT("Event enables warmup"), State.Tick(10.0, true, true), EPIEStartupStatus::Waiting);
			TestEqual(TEXT("Warmup completes after event"), State.Tick(12.0, true, true), EPIEStartupStatus::Ready);
		});

		It(TEXT("reports an ended session"), [this]()
		{
			// Shutdown must fail startup before and after world creation.
			FPIEStartupState LoginState(0.0, 2.0, 30.0);
			LoginState.OnPostStarted();
			TestEqual(TEXT("Login remains pending"), LoginState.Tick(1.0, true, false), EPIEStartupStatus::Waiting);
			TestEqual(TEXT("Shutdown during login fails startup"), LoginState.Tick(2.0, false, false), EPIEStartupStatus::Ended);

			FPIEStartupState WarmupState(0.0, 2.0, 30.0);
			WarmupState.OnPostStarted();
			TestEqual(TEXT("Warmup begins"), WarmupState.Tick(1.0, true, true), EPIEStartupStatus::Waiting);
			TestEqual(TEXT("Shutdown during warmup fails startup"), WarmupState.Tick(2.0, false, false), EPIEStartupStatus::Ended);
		});

		It(TEXT("times out from the request"), [this]()
		{
			// Late world creation must not extend the deadline.
			FPIEStartupState QueuedState(100.0, 2.0, 30.0);
			TestEqual(TEXT("Missing event times out"), QueuedState.Tick(131.0, false, false), EPIEStartupStatus::TimedOut);
			TestEqual(TEXT("Queued request has no session"), QueuedState.GetPhase(), EPIEStartupPhase::Requested);

			FPIEStartupState LoginState(100.0, 2.0, 30.0);
			LoginState.OnPostStarted();
			TestEqual(TEXT("Login remains pending before deadline"), LoginState.Tick(129.0, true, false), EPIEStartupStatus::Waiting);
			TestEqual(TEXT("Missing world times out"), LoginState.Tick(131.0, true, false), EPIEStartupStatus::TimedOut);
			TestEqual(TEXT("Pending login is still starting"), LoginState.GetPhase(), EPIEStartupPhase::Starting);

			FPIEStartupState WarmupState(100.0, 5.0, 30.0);
			WarmupState.OnPostStarted();
			TestEqual(TEXT("Late world begins warmup"), WarmupState.Tick(129.0, true, true), EPIEStartupStatus::Waiting);
			TestEqual(TEXT("Warmup does not extend deadline"), WarmupState.Tick(131.0, true, true), EPIEStartupStatus::TimedOut);
			TestEqual(TEXT("Started session is warming up"), WarmupState.GetPhase(), EPIEStartupPhase::WarmingUp);
		});

		It(TEXT("knows the session started when the deadline passes during a blocked load"), [this]()
		{
			// The ticker cannot run during a blocking load, so the first tick can arrive after the deadline with PIE already started.
			FPIEStartupState State(0.0, 2.0, 30.0);
			State.OnPostStarted();
			TestEqual(TEXT("Deadline still applies"), State.Tick(60.0, true, true), EPIEStartupStatus::TimedOut);
			TestEqual(TEXT("Started session is warming up"), State.GetPhase(), EPIEStartupPhase::WarmingUp);
		});

		It(TEXT("with zero warmup waits for a world"), [this]()
		{
			// Zero warmup still requires a world after deferred login.
			FPIEStartupState State(0.0, 0.0, 30.0);
			State.OnPostStarted();
			TestEqual(TEXT("Login remains pending"), State.Tick(1.0, true, false), EPIEStartupStatus::Waiting);
			TestEqual(TEXT("World completes startup immediately"), State.Tick(2.0, true, true), EPIEStartupStatus::Ready);
		});
	});

	It(TEXT("StartPIE takes its options as a TOptional, so the tool can be called with no arguments"), [this]()
	{
		const UFunction* Function = UEditorAppToolset::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UEditorAppToolset, StartPIE));
		if (!TestNotNull(TEXT("StartPIE is reflected"), Function))
		{
			return;
		}
		const FProperty* Options = Function->FindPropertyByName(TEXT("Options"));
		TestTrue(TEXT("Options is an optional parameter"), Options != nullptr && Options->IsA<FOptionalProperty>());
	});

	It(TEXT("StartPIE returns the player spawn failure through its async result"), [this]()
	{
		if (!FApp::CanEverRender() || GIsBuildMachine || GEditor->IsPlaySessionInProgress())
		{
			AddInfo(TEXT("Skipped: PIE is unavailable or already running."));
			return;
		}

		FAutomationEditorCommonUtils::LoadMap(TEXT("/Engine/Maps/Templates/Template_Default"));
		UWorld* World = GEditor->GetEditorWorldContext().World();
		if (!TestNotNull(TEXT("Editor world"), World))
		{
			return;
		}

		AWorldSettings* WorldSettings = World->GetWorldSettings();
		const TSubclassOf<AGameModeBase> OriginalGameMode = WorldSettings->DefaultGameMode;
		WorldSettings->DefaultGameMode = AEditorAppToolsetSpawnFailureGameMode::StaticClass();
		FPIESessionOptions Options;
		Options.WarmupSeconds = 0.0f;
		UAsyncFunctionResultVoid* Result = UEditorAppToolset::StartPIE(Options);
		TSharedRef<TFuture<TValueOrError<TSharedPtr<FJsonValue>, FString>>> Future =
			MakeShared<TFuture<TValueOrError<TSharedPtr<FJsonValue>, FString>>>(
				UAsyncFunctionResultFutureHandler::Create(Result)->GetValueAsJson());

		AddCommand(new FFunctionLatentCommand(
			[this, Future, WeakSettings = TWeakObjectPtr<AWorldSettings>(WorldSettings), OriginalGameMode]() -> bool
			{
				if (!Future->IsReady())
				{
					return false;
				}

				if (AWorldSettings* Settings = WeakSettings.Get())
				{
					Settings->DefaultGameMode = OriginalGameMode;
				}

				const TValueOrError<TSharedPtr<FJsonValue>, FString> Outcome = Future->Consume();
				if (TestTrue(TEXT("Spawn failure reaches the async caller"), Outcome.HasError()))
				{
					TestEqual(TEXT("Original failure reason"), Outcome.GetError(),
						FString(TEXT("Couldn't spawn player: Could not find a starting spot")));
				}

				TestFalse(TEXT("Failed session is cleaned up"), GEditor->IsPlaySessionInProgress());
				return true;
			}));
	});

	It(TEXT("StartPIE and StopPIE round-trip, IsPIERunning reflects state"), [this]()
	{
		FPIESessionOptions Options;
		Options.WarmupSeconds = 0.1f;
		UE::EditorToolset::Testing::RunPlaySessionTest(*this,
			[this, Options]()
			{
				UAsyncFunctionResultVoid* FirstResult = UEditorAppToolset::StartPIE(Options);
				TestFalse(TEXT("First start remains pending"), FirstResult->bIsComplete);
				TestTrue(TEXT("First start is queued"), GEditor->IsPlaySessionRequestQueued());

				// Different modes expose replacement of the queued request.
				FPIESessionOptions DuplicateOptions;
				DuplicateOptions.bSimulate = true;
				UAsyncFunctionResultVoid* DuplicateResult = UEditorAppToolset::StartPIE(DuplicateOptions);
				TestTrue(TEXT("Duplicate start completes synchronously"), DuplicateResult->bIsComplete);
				TestEqual(TEXT("Duplicate start is rejected"), DuplicateResult->Error, FString(TEXT("A play session is already running.")));
				const TOptional<FRequestPlaySessionParams> QueuedRequest = GEditor->GetPlaySessionRequest();
				if (TestTrue(TEXT("Original request remains queued"), QueuedRequest.IsSet()))
				{
					TestEqual(TEXT("Duplicate did not replace PIE with simulation"), QueuedRequest->WorldType, EPlaySessionWorldType::PlayInEditor);
				}

				return FirstResult;
			},
			[]() { /* helper already asserts no error + IsPIERunning */ });
	});

	It(TEXT("StopPIE retries after world availability"), [this]()
	{
		FPIESessionOptions Options;
		Options.WarmupSeconds = 0.0f;
		UE::EditorToolset::Testing::RunPlaySessionTest(*this,
			[Options]()
			{
				return UEditorAppToolset::StartPIE(Options);
			},
			[this]()
			{
				TestNotNull(TEXT("Session has a world before stop"), GEditor->PlayWorld.Get());
			},
			[this]()
			{
				// Model deferred login without yielding while the editor's world pointer is hidden.
				TGuardValue<TObjectPtr<UWorld>> WorldGuard(GEditor->PlayWorld, nullptr);
				TestTrue(TEXT("Session remains active without a world"), UEditorAppToolset::IsPIERunning());
				UAsyncFunctionResultVoid* Result = UEditorAppToolset::StopPIE();
				TestFalse(TEXT("Stop waits for world availability"), Result->bIsComplete);
				return Result;
			});
	});

	It(TEXT("StopPIE errors synchronously when no session is running"), [this]()
	{
		if (UEditorAppToolset::IsPIERunning())
		{
			AddInfo(TEXT("Skipped: PIE is already running from a prior test."));
			return;
		}

		UAsyncFunctionResultVoid* Result = UEditorAppToolset::StopPIE();
		if (!TestNotNull("Result", Result))
		{
			return;
		}
		TestTrue("Complete synchronously", Result->bIsComplete);
		TestTrue(FString::Printf(TEXT("Error mentions 'not currently running': '%s'"), *Result->Error),
		Result->Error.Contains(TEXT("not currently running")));
	});

	It(TEXT("StartPIE in Simulate mode reflects IsSimulatingInEditor"), [this]()
	{
		FPIESessionOptions Options;
		Options.bSimulate = true;
		Options.WarmupSeconds = 0.1f;
		UE::EditorToolset::Testing::RunPlaySessionTest(*this,
			[Options]() { return UEditorAppToolset::StartPIE(Options); },
			[this]()
			{
				TestTrue("GEditor reports Simulate mode", GEditor && GEditor->IsSimulatingInEditor());
			});
	});

	It(TEXT("StartPIE with StartTransform spawns the player pawn at the requested transform"), [this]()
	{
		const FVector ExpectedLocation(1234.5f, 6789.0f, 500.0f);
		const FRotator ExpectedRotation(0.f, 90.f, 0.f);
		const FTransform ExpectedTransform(ExpectedRotation, ExpectedLocation);

		FPIESessionOptions Options;
		Options.StartTransform = ExpectedTransform;
		Options.WarmupSeconds = 0.1f;

		UE::EditorToolset::Testing::RunPlaySessionTest(*this,
			[Options]() { return UEditorAppToolset::StartPIE(Options); },
			[this, ExpectedLocation]()
			{
				// Verify the pawn spawned at (or very near) the requested location.
				// XY drift shouldn't happen; Z may drift within ~0.1s of gravity.
				// Tolerance is deliberately generous to catch "transform ignored entirely"
				// without being fragile to physics settling.
				// Guard chain instead of chained ternaries to avoid PVS V623 (GEditor->PlayWorld
				// is TObjectPtr<UWorld>; ?: would construct/destruct a TObjectPtr temporary).
				APawn* Pawn = nullptr;
				if (GEditor && GEditor->PlayWorld)
				{
					if (APlayerController* PC = GEditor->PlayWorld->GetFirstPlayerController())
					{
						Pawn = PC->GetPawn();
					}
				}
					
				if (Pawn == nullptr)
				{
					AddInfo(TEXT("No player pawn spawned in this level; skipping location check."));
					return;
				}

				const FVector Actual = Pawn->GetActorLocation();
				const float HorizontalDist = FVector::Dist2D(Actual, ExpectedLocation);
				const float VerticalDist = FMath::Abs(Actual.Z - ExpectedLocation.Z);
				TestTrue(FString::Printf(TEXT("Pawn XY within 10cm of requested (actual=%s, expected=%s)"),
						*Actual.ToString(), *ExpectedLocation.ToString()),
					HorizontalDist < 10.f);
				TestTrue(TEXT("Pawn Z within 200cm of requested (gravity tolerance)"),VerticalDist < 200.f);
			});
	});

	// ShowNotification tests

	It(TEXT("ShowNotification does not raise for any state"), [this]()
	{
		// Smoke test only: FSlateNotificationManager exposes no way to query whether a toast was
		// actually displayed, so this verifies the call path runs without raising, not that a
		// notification appeared on screen.
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]
		{
			UEditorAppToolset::ShowNotification(TEXT("Info toast"), EEditorNotificationState::None);
			UEditorAppToolset::ShowNotification(TEXT("Pending toast"), EEditorNotificationState::Pending);
			UEditorAppToolset::ShowNotification(TEXT("Success toast"), EEditorNotificationState::Success);
			UEditorAppToolset::ShowNotification(TEXT("Fail toast"), EEditorNotificationState::Fail);
		});
		TestTrue("No script error raised", Handler.GetException().IsEmpty());
	});

	// View mode / show flag tests

	It(TEXT("SetViewportViewMode changes the active view mode"), [this]()
	{
		if (!GCurrentLevelEditingViewportClient)
		{
			AddInfo(TEXT("Skipped: requires an interactive level viewport (GCurrentLevelEditingViewportClient)."));
			return;
		}
		const EViewModeIndex Original = GCurrentLevelEditingViewportClient->GetViewMode();
		ON_SCOPE_EXIT { GCurrentLevelEditingViewportClient->SetViewMode(Original); };

		UEditorAppToolset::SetViewportViewMode(VMI_Unlit);
		TestEqual("View mode is Unlit",
			static_cast<int32>(GCurrentLevelEditingViewportClient->GetViewMode()), static_cast<int32>(VMI_Unlit));
		UEditorAppToolset::SetViewportViewMode(VMI_Lit);
		TestEqual("View mode is Lit",
			static_cast<int32>(GCurrentLevelEditingViewportClient->GetViewMode()), static_cast<int32>(VMI_Lit));
	});

	It(TEXT("ListShowFlags returns the static show flag catalog"), [this]()
	{
		// Static catalog — no viewport required.
		const TArray<FShowFlagInfo> Flags = UEditorAppToolset::ListShowFlags();
		TestTrue("Returns a non-empty list", Flags.Num() > 0);

		const FShowFlagInfo* Grid = Flags.FindByPredicate(
			[](const FShowFlagInfo& Info) { return Info.Name == TEXT("Grid"); });
		if (!TestNotNull("Contains the Grid flag", Grid))
		{
			return;
		}
		TestFalse("Grid flag has a display name", Grid->DisplayName.IsEmpty());
	});

	It(TEXT("SetShowFlag and GetShowFlag round-trip"), [this]()
	{
		if (!GCurrentLevelEditingViewportClient)
		{
			AddInfo(TEXT("Skipped: requires an interactive level viewport (GCurrentLevelEditingViewportClient)."));
			return;
		}
		const bool bOriginal = UEditorAppToolset::GetShowFlag(TEXT("Grid"));
		ON_SCOPE_EXIT { UEditorAppToolset::SetShowFlag(TEXT("Grid"), bOriginal); };

		UEditorAppToolset::SetShowFlag(TEXT("Grid"), false);
		TestFalse("Grid is disabled", UEditorAppToolset::GetShowFlag(TEXT("Grid")));
		UEditorAppToolset::SetShowFlag(TEXT("Grid"), true);
		TestTrue("Grid is enabled", UEditorAppToolset::GetShowFlag(TEXT("Grid")));
	});

	It(TEXT("GetShowFlag raises a script error for an unknown flag"), [this]()
	{
		if (!GCurrentLevelEditingViewportClient)
		{
			AddInfo(TEXT("Skipped: requires an interactive level viewport (GCurrentLevelEditingViewportClient)."));
			return;
		}
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]
		{
			UEditorAppToolset::GetShowFlag(TEXT("NotARealShowFlag"));
		});
		TestTrue("Script error raised", Handler.GetException().Contains(TEXT("Unknown show flag")));
	});

	It(TEXT("SetShowFlag raises a script error for an unknown flag"), [this]()
	{
		if (!GCurrentLevelEditingViewportClient)
		{
			AddInfo(TEXT("Skipped: requires an interactive level viewport (GCurrentLevelEditingViewportClient)."));
			return;
		}
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]
		{
			UEditorAppToolset::SetShowFlag(TEXT("NotARealShowFlag"), true);
		});
		TestTrue("Script error raised", Handler.GetException().Contains(TEXT("Unknown show flag")));
	});

	// Editor mode tests

	It(TEXT("Active editor modes are a subset of the listed editor modes"), [this]()
	{
		// This spec runs in EditorContext, so GEditor must exist; its absence is a real failure.
		if (!TestNotNull(TEXT("GEditor exists"), GEditor))
		{
			return;
		}
		const TArray<FString> Listed = UEditorAppToolset::ListEditorModes();
		const TArray<FString> Active = UEditorAppToolset::GetActiveEditorModes();
		for (const FString& Id : Active)
		{
			TestTrue(FString::Printf(TEXT("Active mode '%s' appears in ListEditorModes"), *Id),
				Listed.Contains(Id));
		}
	});

	It(TEXT("SetEditorMode to EM_Default does not raise"), [this]()
	{
		// EditorContext guarantees GEditor; a lingering PIE session would invalidate this test,
		// so treat both as failures rather than silently skipping.
		if (!TestNotNull(TEXT("GEditor exists"), GEditor) ||
			!TestNull(TEXT("No active PIE session"), GEditor->PlayWorld))
		{
			return;
		}
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]
		{
			UEditorAppToolset::SetEditorMode(TEXT("EM_Default"));
		});
		TestTrue("No script error raised", Handler.GetException().IsEmpty());
	});

	It(TEXT("SetEditorMode raises a script error for an unknown mode id"), [this]()
	{
		// EditorContext guarantees GEditor; a lingering PIE session would invalidate this test,
		// so treat both as failures rather than silently skipping.
		if (!TestNotNull(TEXT("GEditor exists"), GEditor) ||
			!TestNull(TEXT("No active PIE session"), GEditor->PlayWorld))
		{
			return;
		}
		UE::ToolsetRegistry::FToolCallExceptionHandler Handler;
		Handler.CaptureErrorsIn([]
		{
			UEditorAppToolset::SetEditorMode(TEXT("EM_NotARealMode"));
		});
		TestTrue("Script error raised", Handler.GetException().Contains(TEXT("Unknown editor mode")));
	});
}

#endif
