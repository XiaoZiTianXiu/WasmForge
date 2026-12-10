// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "FabAssetInstaller.h"

#include "Workflows/FabWorkflow.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const auto AssetInstallerTestFlags =
		EAutomationTestFlags::EditorContext |
		EAutomationTestFlags::ProductFilter |
		EAutomationTestFlags::CriticalPriority;
}

BEGIN_DEFINE_SPEC(FFabAssetInstallerSpec, "Fab.AssetInstaller", AssetInstallerTestFlags)
END_DEFINE_SPEC(FFabAssetInstallerSpec)

void FFabAssetInstallerSpec::Define()
{
	Describe("Web page download locations", [this]()
	{
		It("passes http and the internal share, and refuses anything Windows would open over SMB", [this]()
		{
			// Sensitive, because the path of a URL can be case-sensitive.
			TestEqualSensitive(TEXT("https"), FabAssetInstaller::NormalizeDownloadUrl(TEXT("https://cdn.example/a.glb")), TEXT("https://cdn.example/a.glb"));
			TestEqualSensitive(TEXT("http"), FabAssetInstaller::NormalizeDownloadUrl(TEXT("http://localhost:3000/a.glb")), TEXT("http://localhost:3000/a.glb"));
			TestEqualSensitive(TEXT("internal share"),
				FabAssetInstaller::NormalizeDownloadUrl(TEXT("\\\\epicgames.net\\Builds\\Fab\\a.glb")),
				TEXT("file://epicgames.net\\Builds\\Fab\\a.glb"));

			AddExpectedErrorPlain(TEXT("Refusing a download location"), EAutomationExpectedErrorFlags::Contains, 2);
			TestTrue(TEXT("another UNC host"), FabAssetInstaller::NormalizeDownloadUrl(TEXT("\\\\attacker.example\\share\\a.glb")).IsEmpty());
			TestTrue(TEXT("file url"), FabAssetInstaller::NormalizeDownloadUrl(TEXT("file://attacker.example/share/a.glb")).IsEmpty());
		});
	});

	Describe("Internal share", [this]()
	{
		It("matches the share's host only, through the separator after it", [this]()
		{
			TestTrue(TEXT("the share"), FabAssetInstaller::IsInternalShareUrl(TEXT("\\\\epicgames.net\\Builds\\a.zip")));
			TestFalse(TEXT("a host that begins with its name"), FabAssetInstaller::IsInternalShareUrl(TEXT("\\\\epicgames.net.example.com\\a.zip")));
			TestFalse(TEXT("https"), FabAssetInstaller::IsInternalShareUrl(TEXT("https://cdn.example/a.zip")));
		});

		It("finds the share in the download or in any CDN root", [this]()
		{
			FFabAssetMetadata Https;
			Https.DistributionPointBaseUrls = {TEXT("https://cdn.example/")};
			TestFalse(TEXT("https throughout"), FabAssetInstaller::UsesInternalShare(TEXT("https://cdn.example/a.manifest"), Https));
			TestTrue(TEXT("download on the share"), FabAssetInstaller::UsesInternalShare(TEXT("\\\\epicgames.net\\Builds\\a.zip"), Https));

			FFabAssetMetadata ShareRoot;
			ShareRoot.DistributionPointBaseUrls = {TEXT("https://cdn.example/"), TEXT("\\\\epicgames.net\\Builds\\")};
			TestTrue(TEXT("one root on the share"), FabAssetInstaller::UsesInternalShare(TEXT("https://cdn.example/a.manifest"), ShareRoot));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
