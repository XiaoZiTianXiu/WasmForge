// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DesktopPlatformBase.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDesktopPlatformEglV2InstallationsTest, "System.DesktopPlatform.EglV2Installations",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FDesktopPlatformEglV2InstallationsTest::RunTest(const FString& Parameters)
{
	const FString TestDir = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("EglV2Installations"), FGuid::NewGuid().ToString());
	ON_SCOPE_EXIT
	{
		IFileManager::Get().DeleteDirectory(*TestDir, false, true);
	};

	auto ReadLog = [this, &TestDir](const TCHAR* Name, const FString& Contents, TMap<FString, FString>& OutInstallations)
	{
		const FString FileName = TestDir / Name;
		// SaveStringToFile ensures all the folders in the path are created
		TestTrue(FString::Printf(TEXT("Wrote %s"), Name), FFileHelper::SaveStringToFile(Contents, *FileName, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
		return FDesktopPlatformBase::ReadEglV2Installations(FileName, OutInstallations);
	};

	// Same shape as the launcher's own log: header, full records, tombstones, and a torn tail
	const FString ValidLog = TEXT(R"jsonl({"version":1,"writtenAt":"2026-11-10T18:00:00Z","entries":0}
{"installationId":"A1","complete":true,"dir":"C:\\Program Files\\Epic Games\\UE_5.9","platform":"Windows","namespace":"ue","itemId":"x","artifactId":"UE_5.9","launchCommand":"","writtenAt":"2026-11-10T18:01:00Z"}
{"installationId":"B2","complete":true,"dir":"D:\\Epic\\UE_5.7","platform":"Windows","namespace":"ue","itemId":"x","artifactId":"UE_5.7","launchCommand":"","writtenAt":"2026-11-10T18:02:00Z"}
{"installationId":"B2","deleted":true,"writtenAt":"2026-11-10T18:03:00Z"}
{"installationId":"C3","complete":false,"dir":"D:\\Epic\\UE_5.6","platform":"Windows","namespace":"ue","itemId":"x","artifactId":"UE_5.6","launchCommand":"","writtenAt":"2026-11-10T18:04:00Z"}
{"installationId":"D4","complete":true,"dir":"C:\\Program Files\\Epic Games\\UE_5.9","platform":"Windows","namespace":"ue","itemId":"x","artifactId":"UE_FabPlugin_5.9","parentInstallationId":"A1","launchCommand":"","writtenAt":"2026-11-10T18:05:00Z"}
{"installationId":"E5","complete":false,"dir":"D:\\Epic\\UE_5.5","platform":"Windows","namespace":"ue","itemId":"x","artifactId":"UE_5.5","launchCommand":"","writtenAt":"2026-11-10T18:06:00Z"}
{"installationId":"E5","complete":true,"dir":"D:\\Epic\\UE_5.5","platform":"Windows","namespace":"ue","itemId":"x","artifactId":"UE_5.5","launchCommand":"","writtenAt":"2026-11-10T18:07:00Z"}
{"installationId":"F6","complete":true,"dir":"D:\\Epic\\Fortnite","platform":"Windows","namespace":"fn","itemId":"x","artifactId":"UE_Fortnite","launchCommand":"","writtenAt":"2026-11-10T18:08:00Z"}
{"installationId":"G7","complete":true,"dir":"D:\\Epic\\UE_5.4","platform":"Windows","namespace":"ue","itemId":"x","artifactId":"UE_5.4","launchCommand":"","writtenAt":"2026-11-10T18:09:00Z"}
{"installationId":"G7","deleted":true,"writtenAt":"2026-11-10T18:10:00Z"}
{"installationId":"G7","complete":true,"dir":"D:\\Epic\\UE_5.4","platform":"Windows","namespace":"ue","itemId":"x","artifactId":"UE_5.4","launchCommand":"","writtenAt":"2026-11-10T18:11:00Z"}
{"installationId":"H8","complete":true,"dir":"D:\\Epic\\UE_5.3","namespace":"ue","artifactId":"UE_5.3","wri)jsonl");

	TMap<FString, FString> Installations;
	TestTrue(TEXT("A valid log is read"), ReadLog(TEXT("valid.jsonl"), ValidLog, Installations));
	TestEqual(TEXT("Only complete, parentless ue engines are listed"), Installations.Num(), 3);
	TestEqual(TEXT("Engine directory is normalized"), Installations.FindRef(TEXT("UE_5.9")), FString(TEXT("C:/Program Files/Epic Games/UE_5.9")));
	TestTrue(TEXT("A later complete record replaces an incomplete one"), Installations.Contains(TEXT("UE_5.5")));
	TestTrue(TEXT("A record re-added after a tombstone is listed"), Installations.Contains(TEXT("UE_5.4")));
	TestFalse(TEXT("A tombstoned record is dropped"), Installations.Contains(TEXT("UE_5.7")));
	TestFalse(TEXT("An incomplete install is ignored"), Installations.Contains(TEXT("UE_5.6")));
	TestFalse(TEXT("An add-on with a parent is ignored"), Installations.Contains(TEXT("UE_FabPlugin_5.9")));
	TestFalse(TEXT("Another namespace is ignored"), Installations.Contains(TEXT("UE_Fortnite")));
	TestFalse(TEXT("A torn trailing line is ignored"), Installations.Contains(TEXT("UE_5.3")));

	TMap<FString, FString> Unsupported;
	TestFalse(TEXT("An unknown format version is rejected"), ReadLog(TEXT("v2.jsonl"), TEXT("{\"version\":2,\"writtenAt\":\"2026-11-10T18:00:00Z\"}\n"), Unsupported));
	TestFalse(TEXT("A log without a header is rejected"), ReadLog(TEXT("noheader.jsonl"), TEXT("{\"installationId\":\"A1\",\"complete\":true}\n"), Unsupported));
	TestFalse(TEXT("An empty log is rejected"), ReadLog(TEXT("empty.jsonl"), FString(), Unsupported));
	TestFalse(TEXT("A missing log is rejected"), FDesktopPlatformBase::ReadEglV2Installations(TestDir / TEXT("missing.jsonl"), Unsupported));
	TestEqual(TEXT("Rejected logs add nothing"), Unsupported.Num(), 0);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
