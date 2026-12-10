// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "Editor.h"
#include "GameFramework/Actor.h"
#include "GeometryCacheBakerTestPermissionProvider.h"
#include "GeometryCacheLevelSequenceBakerSubsystem.h"
#include "IAssetTools.h"
#include "LevelSequence.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "SequencerScriptingAccess.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

// The bake itself needs GPU readback, so it is covered by an editor run with a real RHI. This test covers what can be
// checked without one: the requests the bake refuses before starting, and which hosts can see the tool.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeometryCacheLevelSequenceBakerSubsystemTests,
	"AI.Sequencer.GeometryCacheLevelSequenceBakerTools.BakeToGeometryCache",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FGeometryCacheLevelSequenceBakerSubsystemTests::RunTest(const FString& Parameters)
{
	UGeometryCacheLevelSequenceBakerSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UGeometryCacheLevelSequenceBakerSubsystem>() : nullptr;
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	TestNotNull(TEXT("Baker subsystem"), Subsystem);
	TestNotNull(TEXT("Asset editor subsystem"), AssetEditorSubsystem);
	if (!Subsystem || !AssetEditorSubsystem)
	{
		return false;
	}

	TestFalse(TEXT("No bake is in progress"), Subsystem->IsBaking());
	TestFalse(TEXT("Canceling with no bake in progress reports that there was none"), Subsystem->CancelBake());

	UPackage* Package = CreatePackage(TEXT("/Game/Automation/GeometryCacheLevelSequenceBakerTests/TestSequence"));
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(Package, MakeUniqueObjectName(Package, ULevelSequence::StaticClass(), TEXT("TestSequence")), RF_Public | RF_Transactional));
	Sequence->Initialize();
	TStrongObjectPtr<ULevelSequence> OtherSequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	OtherSequence->Initialize();
	const FGuid OtherBinding = OtherSequence->GetMovieScene()->AddPossessable(TEXT("Other"), AActor::StaticClass());
	ON_SCOPE_EXIT
	{
		AssetEditorSubsystem->CloseAllEditorsForAsset(Sequence.Get());
		Sequence->ClearFlags(RF_Public);
		Package->SetDirtyFlag(false);
	};

	// Each rejection completes the result before the call returns.
	auto ExpectError = [this](const TCHAR* What, UGeometryCacheBakeAsyncResult* Result, const TCHAR* ExpectedError)
	{
		const TStrongObjectPtr<UGeometryCacheBakeAsyncResult> Held(Result);
		TestTrue(FString::Printf(TEXT("%s: the result is complete"), What), Held && Held->bIsComplete);
		TestTrue(FString::Printf(TEXT("%s: the error mentions '%s' (got '%s')"), What, ExpectedError, Held ? *Held->Error : TEXT("")),
			Held && Held->Error.Contains(ExpectedError));
		TestNull(FString::Printf(TEXT("%s: there is no value"), What), Held ? Held->Value.Get() : nullptr);
	};

	const FString NewPackageName = TEXT("/Game/Automation/GeometryCacheLevelSequenceBakerTests/GC_New");
	ExpectError(TEXT("No sequence"), Subsystem->BakeToGeometryCacheAsync(nullptr, NewPackageName, {}), TEXT("valid sequence"));
	ExpectError(TEXT("Not open in Sequencer"), Subsystem->BakeToGeometryCacheAsync(Sequence.Get(), NewPackageName, {}), TEXT("focused in Sequencer"));

	if (!TestTrue(TEXT("The sequence opens in Sequencer"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Sequence.Get())))
	{
		return false;
	}

	ExpectError(TEXT("Another sequence"), Subsystem->BakeToGeometryCacheAsync(OtherSequence.Get(), NewPackageName, {}), TEXT("focused in Sequencer"));
	ExpectError(TEXT("Invalid package name"), Subsystem->BakeToGeometryCacheAsync(Sequence.Get(), TEXT("NotAPackage"), {}), TEXT("not a valid package name"));
	ExpectError(TEXT("Existing package"), Subsystem->BakeToGeometryCacheAsync(Sequence.Get(), Package->GetName(), {}), TEXT("already"));
	ExpectError(TEXT("Foreign binding"), Subsystem->BakeToGeometryCacheAsync(Sequence.Get(), NewPackageName, { FMovieSceneBindingProxy(OtherBinding, OtherSequence.Get()) }), TEXT("not a binding of the sequence"));
	ExpectError(TEXT("No samples per frame"), Subsystem->BakeToGeometryCacheAsync(Sequence.Get(), NewPackageName, {}, 0), TEXT("between 1 and 100"));
	ExpectError(TEXT("Too many samples per frame"), Subsystem->BakeToGeometryCacheAsync(Sequence.Get(), NewPackageName, {}, 101), TEXT("between 1 and 100"));
	ExpectError(TEXT("Sequence with no bindings"), Subsystem->BakeToGeometryCacheAsync(Sequence.Get(), NewPackageName, {}), TEXT("no bindings to bake"));
	TestFalse(TEXT("No rejected request leaves a bake running"), Subsystem->IsBaking());
	TestNull(TEXT("No rejected request creates the asset"), FindPackage(nullptr, *NewPackageName));

	// The bake copies the bound meshes into a new asset, so a restricted host must not see it.
	TStrongObjectPtr<UGeometryCacheBakerTestPermissionProvider> PermissionProvider(NewObject<UGeometryCacheBakerTestPermissionProvider>());
	const TScriptInterface<IToolsetPermissionProvider> ProviderInterface(PermissionProvider.Get());
	const FName BakeToolName = GET_FUNCTION_NAME_CHECKED(UGeometryCacheLevelSequenceBakerSubsystem, BakeToGeometryCacheAsync);
	TestFalse(TEXT("An unrestricted host sees the bake"), Subsystem->GetToolsToHide_Implementation(ProviderInterface).Contains(BakeToolName));
	PermissionProvider->bRestricted = true;
	TestTrue(TEXT("A restricted host does not see the bake"), Subsystem->GetToolsToHide_Implementation(ProviderInterface).Contains(BakeToolName));
	TestFalse(TEXT("A restricted host still sees IsBaking"),
		Subsystem->GetToolsToHide_Implementation(ProviderInterface).Contains(GET_FUNCTION_NAME_CHECKED(UGeometryCacheLevelSequenceBakerSubsystem, IsBaking)));

	// A sequence in a folder this editor hides cannot be baked from script either, even while it is open.
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	const FName PermissionOwner(*FGuid::NewGuid().ToString());
	ON_SCOPE_EXIT
	{
		AssetTools.GetFolderPermissionList()->UnregisterOwner(PermissionOwner);
		UE::SequencerScripting::InvalidateAssetAccessCache();
	};
	AssetTools.GetFolderPermissionList()->AddDenyListItem(PermissionOwner, FPackageName::GetLongPackagePath(Package->GetName()));
	UE::SequencerScripting::InvalidateAssetAccessCache();
	ExpectError(TEXT("Sequence in a hidden folder"), Subsystem->BakeToGeometryCacheAsync(Sequence.Get(), NewPackageName, {}), TEXT("The owning asset"));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
