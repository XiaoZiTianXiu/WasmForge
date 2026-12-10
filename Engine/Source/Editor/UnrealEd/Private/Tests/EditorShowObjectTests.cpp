// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "ContentBrowserModule.h"
#include "Containers/Ticker.h"
#include "Curves/CurveFloat.h"
#include "Editor.h"
#include "EditorShowObject.h"
#include "Engine/World.h"
#include "IContentBrowserSingleton.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Tests/TestAssetSandbox.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"

namespace UE::Editor::Tests
{
	BEGIN_DEFINE_SPEC(FEditorShowObjectSpec, "Editor.ShowObject", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
		TUniquePtr<FTestAssetSandbox> Sandbox;

		// An unsaved curve asset in the sandbox. The asset registry finds it in memory.
		UCurveFloat* CreateFixtureAsset()
		{
			const FString Name = FTestAssetSandbox::UniqueName(TEXT("Curve_ShowObject"));
			UPackage* Package = CreatePackage(*(Sandbox->Folder() / Name));
			UCurveFloat* Curve = NewObject<UCurveFloat>(Package, *Name, RF_Public | RF_Standalone);
			FAssetRegistryModule::AssetCreated(Curve);
			return Curve;
		}

		static bool CanShowEditorUI()
		{
			return !GIsBuildMachine && FApp::CanEverRender();
		}

		// The Content Browser applies a sync's selection on a later tick, so this polls for it, then calls Done.
		void TestSelectedInContentBrowser(const FAssetData& Asset, const FDoneDelegate& Done)
		{
			const double Deadline = FPlatformTime::Seconds() + 5.0;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Asset, Done, Deadline](float)
			{
				// Loaded by name, as UEditorEngine::SyncBrowserToObjects does, since UnrealEd doesn't link ContentBrowser.
				TArray<FAssetData> Selected;
				FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get().GetSelectedAssets(Selected);
				const bool bSelected = Selected.Contains(Asset);
				if (!bSelected && FPlatformTime::Seconds() < Deadline)
				{
					return true;
				}
				TestTrue(TEXT("selected in the Content Browser"), bSelected);
				Done.Execute();
				return false;
			}));
		}
	END_DEFINE_SPEC(FEditorShowObjectSpec)

	void FEditorShowObjectSpec::Define()
	{
		BeforeEach([this]()
		{
			Sandbox = MakeUnique<FTestAssetSandbox>(TEXT("EditorShowObjectSpecTemp"));
		});

		AfterEach([this]()
		{
			Sandbox.Reset();
		});

		It(TEXT("fails for a path with no asset"), [this]()
		{
			FString FailureReason;
			TestFalse(TEXT("shown"), ShowObject(FSoftObjectPath(TEXT("/Game/EditorShowObjectTests/Missing.Missing")), &FailureReason));
			TestEqual(TEXT("reason"), FailureReason, FString(TEXT("Asset not found at path: /Game/EditorShowObjectTests/Missing.Missing")));
		});

		It(TEXT("fails for an object that is not in an asset"), [this]()
		{
			UCurveFloat* Transient = NewObject<UCurveFloat>(GetTransientPackage(), NAME_None, RF_Transient);
			ON_SCOPE_EXIT { Transient->MarkAsGarbage(); };
			FString FailureReason;
			TestFalse(TEXT("shown"), ShowObject(FSoftObjectPath(Transient), &FailureReason));
			TestTrue(TEXT("reason"), FailureReason.StartsWith(TEXT("Asset not found at path:")));
		});

		LatentIt(TEXT("reveals an asset in the Content Browser without opening its editor"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
		{
			if (!CanShowEditorUI())
			{
				AddInfo(TEXT("Skipping: ShowObject requires an active editor UI."));
				Done.Execute();
				return;
			}
			UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			UCurveFloat* Curve = CreateFixtureAsset();
			ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Curve); };

			TestTrue(TEXT("shown"), ShowObject(FSoftObjectPath(Curve)));
			TestNull(TEXT("no editor opened"), Subsystem->FindEditorForAsset(Curve, false));
			TestSelectedInContentBrowser(FAssetData(Curve), Done);
		});

		LatentIt(TEXT("reveals a map in the Content Browser for an object inside it, without loading it"), FTimespan::FromSeconds(10.0), [this](const FDoneDelegate& Done)
		{
			if (!CanShowEditorUI())
			{
				AddInfo(TEXT("Skipping: ShowObject requires an active editor UI."));
				Done.Execute();
				return;
			}
			const FSoftObjectPath MapPath(TEXT("/Engine/Maps/Templates/Template_Default.Template_Default"));
			const FAssetData MapData = IAssetRegistry::GetChecked().GetAssetByObjectPath(MapPath);
			if (!TestTrue(TEXT("map in registry"), MapData.IsValid()))
			{
				Done.Execute();
				return;
			}
			const UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
			const bool bMapWasLoaded = FindObject<UObject>(nullptr, *MapPath.ToString()) != nullptr;

			TestTrue(TEXT("shown"), ShowObject(FSoftObjectPath(MapPath.GetAssetPath(), TEXT("PersistentLevel.SomeActor"))));
			if (!bMapWasLoaded)
			{
				TestNull(TEXT("map still not loaded"), FindObject<UObject>(nullptr, *MapPath.ToString()));
			}
			TestTrue(TEXT("editor world unchanged"), GEditor->GetEditorWorldContext().World() == EditorWorld);
			// A map that isn't loaded can't have an editor open; one that is loaded must not have gained one.
			if (UObject* LoadedMap = FindObject<UObject>(nullptr, *MapPath.ToString()))
			{
				TestNull(TEXT("no editor opened"), GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(LoadedMap, false));
			}
			TestSelectedInContentBrowser(MapData, Done);
		});

		It(TEXT("opens the asset's editor and fails when the subobject is not in it"), [this]()
		{
			if (!CanShowEditorUI())
			{
				AddInfo(TEXT("Skipping: ShowObject requires an active editor UI."));
				return;
			}
			UAssetEditorSubsystem* Subsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			UCurveFloat* Curve = CreateFixtureAsset();
			ON_SCOPE_EXIT { Subsystem->CloseAllEditorsForAsset(Curve); };
			const FSoftObjectPath MissingSubobject(FSoftObjectPath(Curve).GetAssetPath(), TEXT("Missing"));

			FString FailureReason;
			TestFalse(TEXT("shown"), ShowObject(MissingSubobject, &FailureReason));
			TestEqual(TEXT("reason"), FailureReason, TEXT("Subobject not found, so only its asset is open: ") + MissingSubobject.ToString());
			TestNotNull(TEXT("editor opened"), Subsystem->FindEditorForAsset(Curve, false));
		});
	}
}

#endif // WITH_AUTOMATION_TESTS
