// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineRetargeting.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "ObjectTools.h"
#include "Retargeter/IKRetargeter.h"
#include "Rig/IKRigDefinition.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::AnimGenOffline::Tests::RetargeterAssets
{
	// The assets the asset registry lists below a content folder. They exist in memory only, nothing of the test is saved.
	void FindAssetsInFolder(const FString& FolderPath, TArray<FAssetData>& OutAssets)
	{
		OutAssets.Reset();
		const IAssetRegistry& AssetRegistry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		AssetRegistry.GetAssetsByPath(FName(*FolderPath), OutAssets, true);
	}
}

// 1. Create a transient section, two IK rigs and two retargeters, and expect the test content folder to be empty.
// 2. Create assets from a pair without its reverse retargeter and expect the call to fail, the section to keep its automatic retargeters and the folder to stay empty.
// 3. Complete the pair and expect four assets and both new retargeters on the section, then expect a second call to create nothing.
// 4. Clear the retargeters of the section, delete the created assets and expect the folder to be empty.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineRetargeterAssetsAllOrNothingTest, "Animation.AnimGenOffline.Core.Retargeting.CreateAssetsAllOrNothing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineRetargeterAssetsAllOrNothingTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests::RetargeterAssets;

	const TStrongObjectPtr<UMovieScene> MovieScene(NewObject<UMovieScene>(GetTransientPackage()));
	UMovieScene* MovieScenePtr = MovieScene.Get();
	if (!TestNotNull(TEXT("The test movie scene exists"), MovieScenePtr) || MovieScenePtr == nullptr)
	{
		return false;
	}
	const TStrongObjectPtr<UAnimGenOfflineGeneratorSection> SectionHolder(NewObject<UAnimGenOfflineGeneratorSection>(MovieScenePtr));
	const TStrongObjectPtr<UIKRigDefinition> GenerationRig(NewObject<UIKRigDefinition>(GetTransientPackage()));
	const TStrongObjectPtr<UIKRigDefinition> CharacterRig(NewObject<UIKRigDefinition>(GetTransientPackage()));
	const TStrongObjectPtr<UIKRetargeter> ForwardRetargeter(NewObject<UIKRetargeter>(GetTransientPackage()));
	const TStrongObjectPtr<UIKRetargeter> ReverseRetargeter(NewObject<UIKRetargeter>(GetTransientPackage()));
	UAnimGenOfflineGeneratorSection* Section = SectionHolder.Get();
	if (!TestNotNull(TEXT("The test section exists"), Section) || Section == nullptr
		|| !TestTrue(TEXT("The source rigs and retargeters exist"), GenerationRig.IsValid() && CharacterRig.IsValid() && ForwardRetargeter.IsValid() && ReverseRetargeter.IsValid()))
	{
		return false;
	}

	const FString FolderPath = TEXT("/AnimGenOffline/Tests/RetargeterAssetsAllOrNothing");
	TArray<FAssetData> FolderAssets;
	FindAssetsInFolder(FolderPath, FolderAssets);
	if (!TestEqual(TEXT("The folder of the test holds no asset at the start"), FolderAssets.Num(), 0))
	{
		return false;
	}

	// A pair without its reverse retargeter fails on the fourth asset, after both rigs and the forward retargeter were made.
	FAnimGenOfflineRetargetPair Pair;
	Pair.GenerationIKRig = GenerationRig.Get();
	Pair.CharacterIKRig = CharacterRig.Get();
	Pair.ForwardRetargeter = ForwardRetargeter.Get();
	Pair.bIsValid = true;
	// The plugin log macro writes the line to two log categories, so the number of matches is left open.
	AddExpectedMessagePlain(TEXT("A retarget asset could not be created"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, 0);
	TestFalse(TEXT("A pair that misses a retargeter creates nothing"), CreateRetargeterAssetsFromPair(Pair, *Section, FolderPath));
	TestTrue(TEXT("The section keeps its automatic retargeters after the failed call"), Section->GetRetargeter().IsNull() && Section->GetReverseRetargeter().IsNull());
	FindAssetsInFolder(FolderPath, FolderAssets);
	TestEqual(TEXT("The three assets made before the failure are taken back"), FolderAssets.Num(), 0);

	// The complete pair creates four assets and assigns both retargeters.
	Pair.ReverseRetargeter = ReverseRetargeter.Get();
	TestTrue(TEXT("A complete pair creates its assets"), CreateRetargeterAssetsFromPair(Pair, *Section, FolderPath));
	FindAssetsInFolder(FolderPath, FolderAssets);
	TestEqual(TEXT("Two rigs and two retargeters are created"), FolderAssets.Num(), 4);
	TestTrue(TEXT("The section has both created retargeters"), !Section->GetRetargeter().IsNull() && !Section->GetReverseRetargeter().IsNull()
		&& Section->GetRetargeter().Get() != ForwardRetargeter.Get() && Section->GetReverseRetargeter().Get() != ReverseRetargeter.Get());
	TestFalse(TEXT("A section that has both retargeters creates nothing more"), CreateRetargeterAssetsFromPair(Pair, *Section, FolderPath));
	FindAssetsInFolder(FolderPath, FolderAssets);
	TestEqual(TEXT("The refused call adds no asset"), FolderAssets.Num(), 4);

	// The created assets live in memory only. They are taken away again so the test leaves nothing behind.
	Section->GetRetargeter() = nullptr;
	Section->GetReverseRetargeter() = nullptr;
	TArray<UObject*> CreatedObjects;
	CreatedObjects.Reserve(FolderAssets.Num());
	for (const FAssetData& FolderAsset : FolderAssets)
	{
		if (UObject* CreatedObject = FolderAsset.GetAsset())
		{
			CreatedObjects.Add(CreatedObject);
		}
	}
	if (!CreatedObjects.IsEmpty())
	{
		ObjectTools::DeleteObjectsUnchecked(CreatedObjects);
	}
	FindAssetsInFolder(FolderPath, FolderAssets);
	TestEqual(TEXT("The test leaves no asset behind"), FolderAssets.Num(), 0);
	return true;
}

#endif
