// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerDownloadRegistry.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::CaptureManager;
using ECancelResult = FDownloadRegistry::ECancelResult;

static constexpr EAutomationTestFlags DownloadRegistryTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerDownloadRegistryCancelUnknownTest,
	"CaptureManager.Scripting.Device.DownloadRegistry.CancelUnregisteredTakeIsNotFound", DownloadRegistryTestFlags)
bool FCaptureManagerDownloadRegistryCancelUnknownTest::RunTest(const FString& Parameters)
{
	FDownloadRegistry Registry;
	FTakeId TakeId = 0;
	TestTrue(TEXT("Nothing registered"), Registry.RequestCancel(TEXT("Take"), TakeId) == ECancelResult::NotFound);
	TestFalse(TEXT("No latch on an unregistered take"), Registry.IsCancelRequested(TEXT("Take")));
	TestFalse(TEXT("Publishing an unregistered take reports nothing to cancel"), Registry.PublishExportStarted(TEXT("Take")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerDownloadRegistryCancelBeforeStartTest,
	"CaptureManager.Scripting.Device.DownloadRegistry.CancelBeforeStartIsLatched", DownloadRegistryTestFlags)
bool FCaptureManagerDownloadRegistryCancelBeforeStartTest::RunTest(const FString& Parameters)
{
	FDownloadRegistry Registry;
	const FTakeId Registered = Registry.Register(TEXT("Take"));
	TestTrue(TEXT("Registered"), Registered != 0);

	FTakeId TakeId = 0;
	TestTrue(TEXT("Latched before export"), Registry.RequestCancel(TEXT("Take"), TakeId) == ECancelResult::Latched);
	TestEqual(TEXT("Id reported"), TakeId, Registered);

	// DownloadTake checks this before StartExport and returns Canceled without starting.
	TestTrue(TEXT("Downloader sees the latch"), Registry.IsCancelRequested(TEXT("Take")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerDownloadRegistryCancelDuringStartTest,
	"CaptureManager.Scripting.Device.DownloadRegistry.CancelDuringStartIsAppliedByDownloader", DownloadRegistryTestFlags)
bool FCaptureManagerDownloadRegistryCancelDuringStartTest::RunTest(const FString& Parameters)
{
	FDownloadRegistry Registry;
	Registry.Register(TEXT("Take"));

	// Downloader passed its pre-start check, then a cancel arrives while StartExport runs.
	TestFalse(TEXT("No latch at the pre-start check"), Registry.IsCancelRequested(TEXT("Take")));

	FTakeId TakeId = 0;
	TestTrue(TEXT("Canceller only latches"), Registry.RequestCancel(TEXT("Take"), TakeId) == ECancelResult::Latched);
	TestTrue(TEXT("Downloader must cancel on publish"), Registry.PublishExportStarted(TEXT("Take")));

	TestTrue(TEXT("Later requests do not cancel again"), Registry.RequestCancel(TEXT("Take"), TakeId) == ECancelResult::AlreadyRequested);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerDownloadRegistryCancelAfterPublishTest,
	"CaptureManager.Scripting.Device.DownloadRegistry.CancelAfterPublishIsAppliedByCancellerOnce", DownloadRegistryTestFlags)
bool FCaptureManagerDownloadRegistryCancelAfterPublishTest::RunTest(const FString& Parameters)
{
	FDownloadRegistry Registry;
	const FTakeId Registered = Registry.Register(TEXT("Take"));
	TestFalse(TEXT("Nothing latched at publish"), Registry.PublishExportStarted(TEXT("Take")));

	FTakeId TakeId = 0;
	TestTrue(TEXT("Canceller cancels the export"), Registry.RequestCancel(TEXT("Take"), TakeId) == ECancelResult::CancelExport);
	TestEqual(TEXT("Id reported"), TakeId, Registered);
	TestTrue(TEXT("Second request does not cancel again"), Registry.RequestCancel(TEXT("Take"), TakeId) == ECancelResult::AlreadyRequested);
	TestTrue(TEXT("Third request does not cancel again"), Registry.RequestCancel(TEXT("Take"), TakeId) == ECancelResult::AlreadyRequested);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCaptureManagerDownloadRegistryReregisterTest,
	"CaptureManager.Scripting.Device.DownloadRegistry.ReregisterStartsClean", DownloadRegistryTestFlags)
bool FCaptureManagerDownloadRegistryReregisterTest::RunTest(const FString& Parameters)
{
	FDownloadRegistry Registry;
	const FTakeId First = Registry.Register(TEXT("Take"));
	TestEqual(TEXT("Duplicate name rejected"), Registry.Register(TEXT("Take")), FTakeId(0));

	FTakeId TakeId = 0;
	Registry.PublishExportStarted(TEXT("Take"));
	Registry.RequestCancel(TEXT("Take"), TakeId);
	Registry.Unregister(TEXT("Take"));

	TestTrue(TEXT("Gone after unregister"), Registry.RequestCancel(TEXT("Take"), TakeId) == ECancelResult::NotFound);
	TestFalse(TEXT("Find empty after unregister"), Registry.Find(TEXT("Take")).IsSet());

	const FTakeId Second = Registry.Register(TEXT("Take"));
	TestTrue(TEXT("New id"), Second != 0 && Second != First);
	TestFalse(TEXT("Cancel state not carried over"), Registry.IsCancelRequested(TEXT("Take")));
	TestTrue(TEXT("Fresh entry latches"), Registry.RequestCancel(TEXT("Take"), TakeId) == ECancelResult::Latched);
	TestEqual(TEXT("Reports the new id"), TakeId, Second);
	return true;
}

#endif
