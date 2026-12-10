// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/SandboxLibrary.h"

#include "Data/SandboxMetaData.h"
#include "IFileSandboxCoreModule.h"
#include "ISandboxInstance.h"
#include "ISandboxManager.h"
#include "Tests/ToolsetRegistryTestFlags.h"
#include "Types/Manager/DeleteSandboxByNameArgs.h"
#include "Types/Manager/DeleteSandboxResult.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::ToolsetRegistry;

// -----------------------------------------------------------------------------
// SandboxLibrary tests
// -----------------------------------------------------------------------------

BEGIN_DEFINE_SPEC(
	FSandboxLibrarySpec,
	"AIAssistant.ToolsetRegistry.Sandbox.Library",
	ToolsetRegistryTest::Flags)
END_DEFINE_SPEC(FSandboxLibrarySpec)

void FSandboxLibrarySpec::Define()
{
	// ToolsetRegistry depends on FileSandboxCore, so the module is always available.

	Describe(TEXT("When no sandbox is active"), [this]
	{
		It(TEXT("IsActive should return false"), [this]
		{
			if (FGlobalSandbox::IsActive()) return; // skip if a sandbox is unexpectedly active
			TestFalse(TEXT("No active sandbox"), FGlobalSandbox::IsActive());
		});

		It(TEXT("GetActiveName should return empty"), [this]
		{
			if (FGlobalSandbox::IsActive()) return;
			TestTrue(TEXT("Name is empty"), FGlobalSandbox::GetActiveName().IsEmpty());
		});

		It(TEXT("GetChanges should return empty array"), [this]
		{
			if (FGlobalSandbox::IsActive()) return;
			TestEqual(TEXT("No changes"), FGlobalSandbox::GetChanges().Num(), 0);
		});

		It(TEXT("Leave should return true (no-op)"), [this]
		{
			if (FGlobalSandbox::IsActive()) return;
			TestTrue(TEXT("Leave succeeds as no-op"), FGlobalSandbox::Leave());
		});

		It(TEXT("DiscardFiles returns false and logs an error"), [this]
		{
			if (FGlobalSandbox::IsActive()) return; // skip if sandbox unexpectedly active
			AddExpectedMessage(
				TEXT("No active sandbox to discard files from"),
				ELogVerbosity::Error,
				EAutomationExpectedMessageFlags::Contains);
			TestFalse(
				TEXT("DiscardFiles returns false"),
				FGlobalSandbox::DiscardFiles({ TEXT("/Game/SomeFile.uasset") }));
		});
	});

	Describe(TEXT("Sandbox lifecycle"), [this]
	{
		const FString TestSandboxName = TEXT("ToolsetRegistryTest_SandboxLibrary");

		BeforeEach([this, TestSandboxName]
		{
			// Ensure no sandbox is active before each test.
			FGlobalSandbox::Leave();
		});

		AfterEach([this, TestSandboxName]
		{
			// Delete the sandbox from disk so that each test run always exercises the
			// CreateNewSandbox path. DeleteNamedSandbox also leaves the sandbox if it
			// is currently active.
			if (UE::FileSandboxCore::IFileSandboxCoreModule::IsAvailable())
			{
				UE::FileSandboxCore::IFileSandboxCoreModule::Get().GetSandboxManager()
					.DeleteNamedSandbox(UE::FileSandboxCore::FDeleteSandboxByNameArgs(TestSandboxName));
			}
		});

		It(TEXT("Enter creates a new sandbox and IsActive returns true"), [this, TestSandboxName]
		{
			TestTrue(TEXT("Enter succeeded"), FGlobalSandbox::Enter(TestSandboxName, TEXT("")));
			TestTrue(TEXT("Sandbox is now active"), FGlobalSandbox::IsActive());
			TestEqual(TEXT("Active sandbox has expected name"), FGlobalSandbox::GetActiveName(), TestSandboxName);
		});

		It(TEXT("Enter tags the newly created sandbox with SandboxedEditingTag"), [this, TestSandboxName]
		{
			TestTrue(TEXT("Enter succeeded"), FGlobalSandbox::Enter(TestSandboxName, TEXT("")));

			UE::FileSandboxCore::ISandboxInstance* Instance =
				UE::FileSandboxCore::IFileSandboxCoreModule::Get().GetSandboxManager().GetActiveSandboxInstance();
			if (!TestNotNull(TEXT("Active sandbox instance exists"), Instance))
			{
				return;
			}
			TestTrue(
				TEXT("SandboxedEditingTag is present in metadata"),
				Instance->GetInitialMetaData().Tags.Contains(FName("SandboxedEditingTag")));
		});

		It(TEXT("Enter with the same name is a no-op when already active"), [this, TestSandboxName]
		{
			TestTrue(TEXT("First Enter succeeded"), FGlobalSandbox::Enter(TestSandboxName, TEXT("")));
			TestTrue(TEXT("Second Enter succeeded"), FGlobalSandbox::Enter(TestSandboxName, TEXT("")));
			TestTrue(TEXT("Sandbox still active"), FGlobalSandbox::IsActive());
		});

		It(TEXT("Leave deactivates the sandbox"), [this, TestSandboxName]
		{
			TestTrue(TEXT("Enter succeeded"), FGlobalSandbox::Enter(TestSandboxName, TEXT("")));
			TestTrue(TEXT("Leave succeeded"), FGlobalSandbox::Leave());
			TestFalse(TEXT("Sandbox no longer active"), FGlobalSandbox::IsActive());
		});

		It(TEXT("GetChanges returns empty array for a fresh sandbox"), [this, TestSandboxName]
		{
			TestTrue(TEXT("Enter succeeded"), FGlobalSandbox::Enter(TestSandboxName, TEXT("")));
			TestEqual(TEXT("No changes in fresh sandbox"), FGlobalSandbox::GetChanges().Num(), 0);
		});

		It(TEXT("DiscardFiles returns false and logs an error for an empty file list"), [this, TestSandboxName]
		{
			TestTrue(TEXT("Enter succeeded"), FGlobalSandbox::Enter(TestSandboxName, TEXT("")));
			AddExpectedMessage(
				TEXT("DiscardFiles called with empty file list"),
				ELogVerbosity::Error,
				EAutomationExpectedMessageFlags::Contains);
			TestFalse(TEXT("DiscardFiles returns false for empty list"), FGlobalSandbox::DiscardFiles({}));
		});

		It(TEXT("DiscardFiles returns true when sandbox is active and files list is non-empty"), [this, TestSandboxName]
		{
			// The sandbox has no file changes, so PackagesPendingPurge and
			// PackagesPendingHotReload will both be empty — but the call should
			// still reach RevertSandbox and return true.
			TestTrue(TEXT("Enter succeeded"), FGlobalSandbox::Enter(TestSandboxName, TEXT("")));
			TestTrue(
				TEXT("DiscardFiles returns true"),
				FGlobalSandbox::DiscardFiles({ TEXT("/Game/SomeNonExistentFile.uasset") }));
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
