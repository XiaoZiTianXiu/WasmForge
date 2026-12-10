// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ImportTestHelpers.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "Engine/Blueprint.h"
#include "Factories/BlueprintFactory.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformFileManager.h"
#include "IAssetTools.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Subsystems/EditorAssetSubsystem.h"
#include "ToolsetRegistry/AssetHelpers.h"
#include "UObject/Package.h"

namespace UE::EditorToolset::Testing
{
	FString WriteTempFile(const FString& Prefix, const FString& Extension, const FString& Content)
	{
		const FString Path = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), *Prefix, *Extension);
		FFileHelper::SaveStringToFile(Content, *Path);
		return Path;
	}

	UObject* CreateBlockingBlueprint(const FString& Folder, const FString& AssetName)
	{
		UBlueprintFactory* Factory = NewObject<UBlueprintFactory>();
		Factory->ParentClass = AActor::StaticClass();
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		return AssetTools.CreateAsset(AssetName, Folder, UBlueprint::StaticClass(), Factory);
	}

	bool CreateBlockingFolder(const FString& Folder, const FString& AssetName)
	{
		return UE::ToolsetRegistry::GetEditorAssetSubsystem()->MakeDirectory(Folder / AssetName);
	}

	bool SetPackageFileReadOnly(const UObject* Asset, bool bReadOnly)
	{
		FString Filename;
		if (!Asset || !FPackageName::DoesPackageExist(Asset->GetPackage()->GetName(), &Filename))
		{
			return false;
		}
		return FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*Filename, bReadOnly);
	}

	void AddExpectedSaveFailureErrors(FAutomationTestBase& Test)
	{
		Test.AddExpectedErrorPlain(TEXT("as it is read only"), EAutomationExpectedErrorFlags::Contains, 0);
		Test.AddExpectedErrorPlain(TEXT("Error saving"), EAutomationExpectedErrorFlags::Contains, 0);
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
