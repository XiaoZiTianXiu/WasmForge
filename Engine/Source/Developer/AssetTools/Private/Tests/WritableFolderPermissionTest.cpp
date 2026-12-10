// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Containers/UnrealString.h"
#include "IAssetTools.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "UObject/NameTypes.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWritableFolderPermissionTest, "System.AssetTools.WritableFolderPermissions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWritableFolderPermissionTest::RunTest(const FString& Parameters)
{
	// No other entry shares this root, so the tree stores the deny entry as one multi-component node
	const FString TestRoot = TEXT("/AssetToolsWritableFolderPermissionTest");
	const FName TestOwnerName = TEXT("AssetToolsWritableFolderPermissionTest");

	IAssetTools& AssetTools = IAssetTools::Get();
	TSharedRef<FPathPermissionList>& WritableFolders = AssetTools.GetWritableFolderPermissionList();

	// The allow entry keeps the test root writable in projects that only allow listed folders
	WritableFolders->AddAllowListItem(TestOwnerName, TestRoot);
	WritableFolders->AddDenyListItem(TestOwnerName, TestRoot / TEXT("Hidden"));
	ON_SCOPE_EXIT
	{
		WritableFolders->UnregisterOwner(TestOwnerName);
	};

	auto IsWritable = [&AssetTools](const FString& Path)
	{
		return AssetTools.AllPassWritableFolderFilter({ Path });
	};

	TestFalse(TEXT("The denied folder is not writable"), IsWritable(TestRoot / TEXT("Hidden")));
	TestFalse(TEXT("A path through .. is not writable"), IsWritable(TestRoot + TEXT("/Public/../Hidden")));
	TestFalse(TEXT("A path through . is not writable"), IsWritable(TestRoot + TEXT("/./Hidden")));
	TestFalse(TEXT("A path with a doubled slash is not writable"), IsWritable(TestRoot + TEXT("//Hidden")));
	TestFalse(TEXT("A path through .. with backslashes is not writable"), IsWritable(TestRoot + TEXT("\\Public\\..\\Hidden")));
	TestFalse(TEXT("A relative path is not writable"), IsWritable(TestRoot.RightChop(1) / TEXT("Hidden")));
	TestFalse(TEXT("An empty path is not writable"), IsWritable(FString()));

	TestTrue(TEXT("A folder path with a trailing slash is writable"), IsWritable(TestRoot + TEXT("/Public/")));
	TestTrue(TEXT("An object path is writable"), IsWritable(TestRoot + TEXT("/Public/Asset.Asset")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
