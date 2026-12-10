// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HAL/Platform.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/IAssetRegistry.h"
#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Features/IModularFeatures.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "ISourceControlModule.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/Timespan.h"
#include "SourceControlHelpers.h"
#include "SourceControlModule.h"
#include "SourceControlSubmitOverride.h"
#include "SourceControlTestPermissionProvider.h"
#include "Tests/FakeSourceControlProvider.h"
#include "ToolsetCore/ToolsetPermissionProvider.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetRegistrar.h"
#include "UObject/NameTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace
{
	// Real engine asset the fake provider is keyed on. DefaultMaterial is tiny, always loaded at editor
	// startup, and lives in /Engine so it never collides with project content.
	const TCHAR* const TestAssetPath = TEXT("/Engine/EngineMaterials/DefaultMaterial");
#if WITH_EDITOR
	const TCHAR* const ValidatorErrorText = TEXT("fake validator error");
#endif

	// Holds what a latent ValidateChangelist test needs until its result completes.
	struct FPendingValidation
	{
		UE::SourceControl::Testing::FScopedFakeSourceControl SourceControl;
		UE::SourceControl::Testing::FScopedFakeChangelistValidation Validation{ EDataValidationResult::Valid };
		TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result;
	};
}

BEGIN_DEFINE_SPEC(FSourceControlHelpersSpec, "Editor.SourceControl.Helpers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	// RaiseScriptError only reports from inside a script frame, which a direct C++ call does not have.
	FString CaptureRaisedErrors(TFunction<void()> Call) const
	{
		FScopedScriptExceptionCapture Capture;
		FScopedScriptExceptionCapture::CallWithinScriptContext(MoveTemp(Call));
		return Capture.GetCapturedMessage();
	}

	void ExpectRaised(const FString& ExpectedMessage, TFunction<void()> Call)
	{
		TestTrue(*FString::Printf(TEXT("Raises '%s'"), *ExpectedMessage),
			CaptureRaisedErrors(MoveTemp(Call)).Contains(ExpectedMessage));
	}

	void ExpectNoneRaised(TFunction<void()> Call)
	{
		TestEqual(TEXT("Raised error"), CaptureRaisedErrors(MoveTemp(Call)), FString());
	}

#if WITH_EDITOR
	// SubmitChangelist and SubmitChanges tests: the editor's real submit override, saved while a test's is bound,
	// plus what the test's override was called with and what it replies.
	FSubmitOverrideDelegate SavedSubmitOverride;
	TArray<SSubmitOverrideParameters> SubmitOverrideCalls;
	FSubmitOverrideReply SubmitOverrideReply = FSubmitOverrideReply::Handled;

	// Makes changelist validation report Valid for the SubmitChangelist tests, rather than depending on
	// whichever validators the editor has installed.
	TUniquePtr<UE::SourceControl::Testing::FScopedFakeChangelistValidation> ValidationScope;
#endif

	// Validation waits for the asset registry to finish scanning, so these tests expect it to be idle.
	bool IsAssetRegistryIdle()
	{
		const IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
		if (AssetRegistry && AssetRegistry->IsLoadingAssets())
		{
			AddWarning(TEXT("Skipped: the asset registry is still scanning, which validation waits for"));
			return false;
		}
		return true;
	}
END_DEFINE_SPEC(FSourceControlHelpersSpec)

void FSourceControlHelpersSpec::Define()
{
	using namespace UE::SourceControl::Testing;

	// The fake provider fires async completion delegates synchronously during Execute(), so each test
	// reads its async result right after the call. A TStrongObjectPtr keeps the result from being
	// collected before the assertions run.

	Describe(TEXT("ListAssetRevisions"), [this]()
	{
		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(
				USourceControlHelpers::ListAssetRevisions(TestAssetPath));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"), Result->Error.Contains(TEXT("source control")));
		});

		It(TEXT("Errors on an empty AssetPath"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(
				USourceControlHelpers::ListAssetRevisions(TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the missing asset"), Result->Error.Contains(TEXT("Asset does not exist")));
		});

		It(TEXT("Errors on a nonexistent asset path"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(
				USourceControlHelpers::ListAssetRevisions(TEXT("/Game/DoesNotExist/NoSuchAsset")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the missing asset"), Result->Error.Contains(TEXT("Asset does not exist")));
		});

		It(TEXT("Errors when async dispatch fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bAsyncDispatchFails = true;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(
				USourceControlHelpers::ListAssetRevisions(TestAssetPath));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the history query failure"), Result->Error.Contains(TEXT("failed to query source control history")));
		});

		It(TEXT("Errors when the async operation fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bAsyncOperationFails = true;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(
				USourceControlHelpers::ListAssetRevisions(TestAssetPath));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions query failure"),
				Result->Error.Contains(TEXT("failed to query source control history")));
		});

		It(TEXT("Errors when the file has no history"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(
				USourceControlHelpers::ListAssetRevisions(TestAssetPath));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions no checked-in version"), Result->Error.Contains(TEXT("no checked-in version")));
		});

		It(TEXT("Includes the provider's error messages when the async operation fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bAsyncOperationFails = true;
			Scoped.GetFake().FailureErrorMessages = { INVTEXT("p4 says no") };
			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(
				USourceControlHelpers::ListAssetRevisions(TestAssetPath));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error includes the provider's message"), Result->Error.Contains(TEXT("p4 says no")));
		});

		It(TEXT("Fails once when the provider fails the operation and also fails the dispatch"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bAsyncOperationFailsAndDispatchFails = true;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(
				USourceControlHelpers::ListAssetRevisions(TestAssetPath));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions query failure"),
				Result->Error.Contains(TEXT("failed to query source control history")));
		});

		It(TEXT("Returns the revision history newest-first"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString LocalPath = USourceControlHelpers::PackageFilename(TestAssetPath);
			if (!TestFalse(TEXT("PackageFilename resolves the asset path"), LocalPath.IsEmpty()))
			{
				return;
			}

			const FDateTime Newer(2026, 5, 19, 10, 0, 0);
			const FDateTime Older(2026, 5, 18, 9, 0, 0);

			FFakeSourceControlStateData StateData;
			FFakeAssetRevisionData R2;
			R2.Revision = TEXT("2");
			R2.RevisionNumber = 2;
			R2.Changelist = 12346;
			R2.UserName = TEXT("alice");
			R2.Action = TEXT("edit");
			R2.Date = Newer;
			R2.Description = TEXT("Second checkin");
			StateData.History.Add(MoveTemp(R2));

			FFakeAssetRevisionData R1;
			R1.Revision = TEXT("1");
			R1.RevisionNumber = 1;
			R1.Changelist = INDEX_NONE;
			R1.UserName = TEXT("bob");
			R1.Action = TEXT("add");
			R1.Date = Older;
			R1.Description = TEXT("Initial");
			StateData.History.Add(MoveTemp(R1));

			Scoped.GetFake().SetStateFor(LocalPath, MoveTemp(StateData));

			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(
				USourceControlHelpers::ListAssetRevisions(TestAssetPath));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			if (!TestEqual(TEXT("Two entries"), Result->Value.Num(), 2))
			{
				return;
			}

			const FSourceControlRevisionInfo& First = Result->Value[0];
			TestEqual(TEXT("First.Revision"), First.Revision, FString(TEXT("2")));
			TestEqual(TEXT("First.Changelist"), First.Changelist, 12346);
			TestEqual(TEXT("First.UserName"), First.UserName, FString(TEXT("alice")));
			TestEqual(TEXT("First.Action"), First.Action, FString(TEXT("edit")));
			TestTrue(TEXT("First.Date"), First.Date == Newer);
			TestEqual(TEXT("First.Description"), First.Description, FString(TEXT("Second checkin")));

			const FSourceControlRevisionInfo& Second = Result->Value[1];
			TestEqual(TEXT("Second.Revision"), Second.Revision, FString(TEXT("1")));
			TestEqual(TEXT("Second.Changelist is -1 when the provider has none"), Second.Changelist, -1);
			TestEqual(TEXT("Second.UserName"), Second.UserName, FString(TEXT("bob")));
			TestEqual(TEXT("Second.Action"), Second.Action, FString(TEXT("add")));
			TestTrue(TEXT("Second.Date"), Second.Date == Older);
			TestEqual(TEXT("Second.Description"), Second.Description, FString(TEXT("Initial")));
		});
	});

	Describe(TEXT("GetCheckedOutAssets"), [this]()
	{
		It(TEXT("Lists the content path of a checked-out asset and omits non-content files"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString AssetFile = USourceControlHelpers::PackageFilename(TestAssetPath);
			if (!TestFalse(TEXT("PackageFilename resolves the asset path"), AssetFile.IsEmpty()))
			{
				return;
			}
			const FString SourceFile = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectDir() / TEXT("Source/FakeChangelistFile.cpp"));
			FFakeSourceControlStateData AssetState;
			AssetState.bIsCheckedOut = true;
			Scoped.GetFake().SetStateFor(AssetFile, MoveTemp(AssetState));
			FFakeSourceControlStateData SourceState;
			SourceState.bIsCheckedOut = true;
			Scoped.GetFake().SetStateFor(SourceFile, MoveTemp(SourceState));

			TArray<FString> Result;
			ExpectNoneRaised([&Result]()
			{
				Result = USourceControlHelpers::GetCheckedOutAssets();
			});
			TestEqual(TEXT("Only the asset is listed"), Result, TArray<FString>{ TestAssetPath });
		});

		It(TEXT("Omits an absolute path outside every mounted content root"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			FFakeSourceControlStateData UnmappedState;
			UnmappedState.bIsCheckedOut = true;
			Scoped.GetFake().SetStateFor(TEXT("/tmp/Foo.uasset"), MoveTemp(UnmappedState));

			TArray<FString> Result;
			ExpectNoneRaised([&Result]()
			{
				Result = USourceControlHelpers::GetCheckedOutAssets();
			});
			TestTrue(TEXT("Nothing is listed"), Result.IsEmpty());
		});
	});

	Describe(TEXT("ListChangelists"), [this]()
	{
		It(TEXT("Raises when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("source control is not enabled or available"), []()
			{
				USourceControlHelpers::ListChangelists();
			});
		});

		It(TEXT("Raises when the provider does not use changelists"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bUsesChangelists = false;
			ExpectRaised(TEXT("does not use changelists"), []()
			{
				USourceControlHelpers::ListChangelists();
			});
		});

		It(TEXT("Raises when the changelists cannot be refreshed"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bSyncOperationFails = true;
			ExpectRaised(TEXT("failed to refresh the pending changelists"), []()
			{
				USourceControlHelpers::ListChangelists();
			});
		});

		It(TEXT("Refreshes the changelists with their files and shelved files"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			ExpectNoneRaised([]()
			{
				USourceControlHelpers::ListChangelists();
			});
			TestTrue(TEXT("Requested files"), Scoped.GetFake().bLastChangelistsUpdateRequestedFiles);
			TestTrue(TEXT("Requested shelved files"), Scoped.GetFake().bLastChangelistsUpdateRequestedShelvedFiles);
		});

		It(TEXT("Lists the pending changelists, including the default one"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			FFakeChangelistData DefaultChangelist{ TEXT("default") };
			DefaultChangelist.bIsDefault = true;
			DefaultChangelist.bSupportsPersistentDescription = false;
			DefaultChangelist.NumFiles = 3;
			Scoped.GetFake().AddChangelist(MoveTemp(DefaultChangelist));
			FFakeChangelistData Numbered{ TEXT("111"), TEXT("Fix the thing") };
			Numbered.NumFiles = 1;
			Scoped.GetFake().AddChangelist(MoveTemp(Numbered));

			TArray<FSourceControlChangelistInfo> Result;
			ExpectNoneRaised([&Result]()
			{
				Result = USourceControlHelpers::ListChangelists();
			});
			if (!TestEqual(TEXT("Two changelists"), Result.Num(), 2))
			{
				return;
			}
			TestEqual(TEXT("Default identifier"), Result[0].Identifier, FString(TEXT("default")));
			TestTrue(TEXT("Default is flagged"), Result[0].bIsDefault);
			TestEqual(TEXT("Default file count"), Result[0].NumFiles, 3);
			TestEqual(TEXT("Numbered identifier"), Result[1].Identifier, FString(TEXT("111")));
			TestFalse(TEXT("Numbered is not default"), Result[1].bIsDefault);
			TestEqual(TEXT("Numbered description"), Result[1].Description, FString(TEXT("Fix the thing")));
			TestEqual(TEXT("Numbered file count"), Result[1].NumFiles, 1);
		});
	});

	Describe(TEXT("GetChangelistFiles"), [this]()
	{
		It(TEXT("Raises when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("source control is not enabled or available"), []()
			{
				USourceControlHelpers::GetChangelistFiles(TEXT("111"));
			});
		});

		It(TEXT("Raises when the changelist does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("changelist does not exist"), []()
			{
				USourceControlHelpers::GetChangelistFiles(TEXT("111"));
			});
		});

		It(TEXT("Raises when the changelists cannot be refreshed"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bSyncOperationFails = true;
			ExpectRaised(TEXT("failed to refresh the pending changelists"), []()
			{
				USourceControlHelpers::GetChangelistFiles(TEXT("111"));
			});
		});

		It(TEXT("Lists content and non-content files with their content paths"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString AssetFile = USourceControlHelpers::PackageFilename(TestAssetPath);
			if (!TestFalse(TEXT("PackageFilename resolves the asset path"), AssetFile.IsEmpty()))
			{
				return;
			}
			// Under the project's Source folder rather than Saved, which the engine mounts as a content root.
			const FString SourceFile = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectDir() / TEXT("Source/FakeChangelistFile.cpp"));
			FFakeChangelistData Data{ TEXT("111"), TEXT("desc") };
			Data.Files = { AssetFile, SourceFile };
			Scoped.GetFake().AddChangelist(MoveTemp(Data));

			TArray<FSourceControlChangelistFileInfo> Result;
			ExpectNoneRaised([&Result]()
			{
				Result = USourceControlHelpers::GetChangelistFiles(TEXT("111"));
			});
			if (!TestEqual(TEXT("Two files"), Result.Num(), 2))
			{
				return;
			}
			TestEqual(TEXT("Asset file path"), Result[0].FilePath, AssetFile);
			TestEqual(TEXT("Asset content path"), Result[0].ContentPath, FString(TestAssetPath));
			TestEqual(TEXT("Asset action"), Result[0].Action, FString(TEXT("edit")));
			TestEqual(TEXT("Source file path"), Result[1].FilePath, SourceFile);
			TestEqual(TEXT("Source file has no content path"), Result[1].ContentPath, FString());
		});

		It(TEXT("Gives no content path to an absolute path outside every mounted content root"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			FFakeChangelistData Data{ TEXT("111"), TEXT("desc") };
			Data.Files = { TEXT("/tmp/Foo.uasset") };
			Scoped.GetFake().AddChangelist(MoveTemp(Data));

			TArray<FSourceControlChangelistFileInfo> Result;
			ExpectNoneRaised([&Result]()
			{
				Result = USourceControlHelpers::GetChangelistFiles(TEXT("111"));
			});
			if (!TestEqual(TEXT("One file"), Result.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("File path"), Result[0].FilePath, FString(TEXT("/tmp/Foo.uasset")));
			TestEqual(TEXT("No content path"), Result[0].ContentPath, FString());
		});
	});

	Describe(TEXT("CreateChangelist"), [this]()
	{
		// Seeds the test asset as checked out by the user, so it has something pending to move.
		auto SeedCheckedOut = [](FScopedFakeSourceControl& Scoped)
		{
			const FString LocalPath = USourceControlHelpers::PackageFilename(TestAssetPath);
			FFakeSourceControlStateData Seed;
			Seed.Filename = LocalPath;
			Seed.bIsCheckedOut = true;
			Scoped.GetFake().SetStateFor(LocalPath, MoveTemp(Seed));
		};

		It(TEXT("Errors when description is empty"), [this, SeedCheckedOut]()
		{
			FScopedFakeSourceControl Scoped;
			SeedCheckedOut(Scoped);
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::CreateChangelist({ TestAssetPath }, TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions description"), Result->Error.Contains(TEXT("description must not be empty")));
		});

		It(TEXT("Creates an empty changelist when no files are given"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().NextChangelistIdentifier = TEXT("987654");
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::CreateChangelist({}, TEXT("desc")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Value is the new CL identifier"), Result->Value, FString(TEXT("987654")));
			TestEqual(TEXT("No files moved"), Scoped.GetFake().LastMovedChangelistId, FString());
		});

		It(TEXT("Moves a local file path into the new changelist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString LocalFile = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / TEXT("FakeChangelistFile.cpp"));
			FFakeSourceControlStateData Seed;
			Seed.bIsCheckedOut = true;
			Scoped.GetFake().SetStateFor(LocalFile, MoveTemp(Seed));
			Scoped.GetFake().NextChangelistIdentifier = TEXT("987654");
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::CreateChangelist({ LocalFile }, TEXT("desc")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Moved into the new changelist"),
				Scoped.GetFake().LastMovedChangelistId, FString(TEXT("987654")));
			TestEqual(TEXT("Moved the local file"), Scoped.GetFake().LastMovedFiles, TArray<FString>{ LocalFile });
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::CreateChangelist({ TestAssetPath }, TEXT("desc")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"), Result->Error.Contains(TEXT("source control")));
		});

		It(TEXT("Errors when the provider does not use changelists"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bUsesChangelists = false;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::CreateChangelist({ TestAssetPath }, TEXT("desc")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions changelists"), Result->Error.Contains(TEXT("does not use changelists")));
		});

		It(TEXT("Errors when an asset that does not exist has nothing pending"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::CreateChangelist({ TEXT("/Game/DoesNotExist/NoSuchAsset") }, TEXT("desc")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions nothing pending"), Result->Error.Contains(TEXT("nothing pending")));
		});

		It(TEXT("Errors when an asset has nothing pending"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::CreateChangelist({ TestAssetPath }, TEXT("desc")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions nothing pending"), Result->Error.Contains(TEXT("nothing pending")));
		});

		It(TEXT("Errors when async dispatch fails"), [this, SeedCheckedOut]()
		{
			FScopedFakeSourceControl Scoped;
			SeedCheckedOut(Scoped);
			Scoped.GetFake().bAsyncDispatchFails = true;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::CreateChangelist({ TestAssetPath }, TEXT("desc")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions create failure"), Result->Error.Contains(TEXT("failed to create new changelist")));
		});

		It(TEXT("Errors when the new-changelist op fails"), [this, SeedCheckedOut]()
		{
			FScopedFakeSourceControl Scoped;
			SeedCheckedOut(Scoped);
			Scoped.GetFake().bAsyncOperationFails = true;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::CreateChangelist({ TestAssetPath }, TEXT("desc")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions create failure"), Result->Error.Contains(TEXT("failed to create new changelist")));
		});

		It(TEXT("Includes the provider's error messages when the new-changelist op fails"), [this, SeedCheckedOut]()
		{
			FScopedFakeSourceControl Scoped;
			SeedCheckedOut(Scoped);
			Scoped.GetFake().bAsyncOperationFails = true;
			Scoped.GetFake().FailureErrorMessages = { INVTEXT("p4 says no") };
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::CreateChangelist({ TestAssetPath }, TEXT("desc")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions create failure"), Result->Error.Contains(TEXT("failed to create new changelist")));
			TestTrue(TEXT("Error includes the provider's message"), Result->Error.Contains(TEXT("p4 says no")));
		});

		It(TEXT("Fails once when the provider fails the operation and also fails the dispatch"), [this, SeedCheckedOut]()
		{
			FScopedFakeSourceControl Scoped;
			SeedCheckedOut(Scoped);
			Scoped.GetFake().bAsyncOperationFailsAndDispatchFails = true;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::CreateChangelist({ TestAssetPath }, TEXT("desc")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions create failure"), Result->Error.Contains(TEXT("failed to create new changelist")));
		});

		It(TEXT("Returns the new changelist identifier on success"), [this, SeedCheckedOut]()
		{
			FScopedFakeSourceControl Scoped;
			SeedCheckedOut(Scoped);
			Scoped.GetFake().NextChangelistIdentifier = TEXT("987654");
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::CreateChangelist({ TestAssetPath }, TEXT("Group these edits")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Value is the new CL identifier"), Result->Value, FString(TEXT("987654")));
		});
	});

	Describe(TEXT("MoveFilesToChangelist"), [this]()
	{
		// Seeds the test asset as checked out by the user, so it has something pending to move.
		auto SeedCheckedOut = [](FScopedFakeSourceControl& Scoped)
		{
			const FString LocalPath = USourceControlHelpers::PackageFilename(TestAssetPath);
			FFakeSourceControlStateData Seed;
			Seed.bIsCheckedOut = true;
			Scoped.GetFake().SetStateFor(LocalPath, MoveTemp(Seed));
		};

		It(TEXT("Errors when no files are given"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::MoveFilesToChangelist(TEXT("111"), {}));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions files"), Result->Error.Contains(TEXT("at least one file required")));
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::MoveFilesToChangelist(TEXT("111"), { TestAssetPath }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"), Result->Error.Contains(TEXT("source control")));
		});

		It(TEXT("Errors when the changelist does not exist"), [this, SeedCheckedOut]()
		{
			FScopedFakeSourceControl Scoped;
			SeedCheckedOut(Scoped);
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::MoveFilesToChangelist(TEXT("111"), { TestAssetPath }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions missing changelist"), Result->Error.Contains(TEXT("changelist does not exist")));
		});

		It(TEXT("Errors when a file has nothing pending"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::MoveFilesToChangelist(TEXT("111"), { TestAssetPath }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions nothing pending"), Result->Error.Contains(TEXT("nothing pending")));
		});

		It(TEXT("Errors when async dispatch fails"), [this, SeedCheckedOut]()
		{
			FScopedFakeSourceControl Scoped;
			SeedCheckedOut(Scoped);
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			Scoped.GetFake().bAsyncDispatchFails = true;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::MoveFilesToChangelist(TEXT("111"), { TestAssetPath }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions move failure"), Result->Error.Contains(TEXT("failed to move files")));
		});

		It(TEXT("Includes the provider's error messages when the async operation fails"), [this, SeedCheckedOut]()
		{
			FScopedFakeSourceControl Scoped;
			SeedCheckedOut(Scoped);
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			Scoped.GetFake().bAsyncOperationFails = true;
			Scoped.GetFake().FailureErrorMessages = { INVTEXT("p4 says no") };
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::MoveFilesToChangelist(TEXT("111"), { TestAssetPath }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions move failure"), Result->Error.Contains(TEXT("failed to move files")));
			TestTrue(TEXT("Error includes the provider's message"), Result->Error.Contains(TEXT("p4 says no")));
		});

		It(TEXT("Fails once when the provider fails the operation and also fails the dispatch"), [this, SeedCheckedOut]()
		{
			FScopedFakeSourceControl Scoped;
			SeedCheckedOut(Scoped);
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			Scoped.GetFake().bAsyncOperationFailsAndDispatchFails = true;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::MoveFilesToChangelist(TEXT("111"), { TestAssetPath }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions move failure"), Result->Error.Contains(TEXT("failed to move files")));
		});

		It(TEXT("Moves a content path into the changelist"), [this, SeedCheckedOut]()
		{
			FScopedFakeSourceControl Scoped;
			SeedCheckedOut(Scoped);
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::MoveFilesToChangelist(TEXT("111"), { TestAssetPath }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Moved into the changelist"), Scoped.GetFake().LastMovedChangelistId, FString(TEXT("111")));
			if (TestEqual(TEXT("One file moved"), Scoped.GetFake().LastMovedFiles.Num(), 1))
			{
				TestTrue(TEXT("The asset's file was moved"),
					Scoped.GetFake().LastMovedFiles[0].EndsWith(TEXT("DefaultMaterial.uasset")));
			}
		});

		It(TEXT("Moves a local file path into the changelist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString LocalFile = FPaths::ConvertRelativePathToFull(
				FPaths::ProjectSavedDir() / TEXT("FakeChangelistFile.cpp"));
			FFakeSourceControlStateData Seed;
			Seed.bIsCheckedOut = true;
			Scoped.GetFake().SetStateFor(LocalFile, MoveTemp(Seed));
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::MoveFilesToChangelist(TEXT("111"), { LocalFile }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Moved the local file"), Scoped.GetFake().LastMovedFiles, TArray<FString>{ LocalFile });
		});
	});

	Describe(TEXT("EditChangelistDescription"), [this]()
	{
		It(TEXT("Errors when description is empty"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("old") });
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::EditChangelistDescription(TEXT("111"), TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions description"), Result->Error.Contains(TEXT("description must not be empty")));
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::EditChangelistDescription(TEXT("111"), TEXT("new")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"), Result->Error.Contains(TEXT("source control")));
		});

		It(TEXT("Errors when the changelist does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::EditChangelistDescription(TEXT("111"), TEXT("new")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions missing changelist"), Result->Error.Contains(TEXT("changelist does not exist")));
		});

		It(TEXT("Errors when the changelist cannot hold a description"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			FFakeChangelistData Data{ TEXT("default") };
			Data.bSupportsPersistentDescription = false;
			Scoped.GetFake().AddChangelist(MoveTemp(Data));
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::EditChangelistDescription(TEXT("default"), TEXT("new")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error points at CreateChangelist"), Result->Error.Contains(TEXT("CreateChangelist")));
			TestEqual(TEXT("Nothing was edited"), Scoped.GetFake().LastEditedDescription, FString());
		});

		It(TEXT("Errors when async dispatch fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("old") });
			Scoped.GetFake().bAsyncDispatchFails = true;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::EditChangelistDescription(TEXT("111"), TEXT("new")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions update failure"), Result->Error.Contains(TEXT("failed to update the description")));
		});

		It(TEXT("Includes the provider's error messages when the async operation fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("old") });
			Scoped.GetFake().bAsyncOperationFails = true;
			Scoped.GetFake().FailureErrorMessages = { INVTEXT("p4 says no") };
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::EditChangelistDescription(TEXT("111"), TEXT("new")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions update failure"), Result->Error.Contains(TEXT("failed to update the description")));
			TestTrue(TEXT("Error includes the provider's message"), Result->Error.Contains(TEXT("p4 says no")));
		});

		It(TEXT("Fails once when the provider fails the operation and also fails the dispatch"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("old") });
			Scoped.GetFake().bAsyncOperationFailsAndDispatchFails = true;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::EditChangelistDescription(TEXT("111"), TEXT("new")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions update failure"), Result->Error.Contains(TEXT("failed to update the description")));
		});

		It(TEXT("Sets the new description on the changelist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("old") });
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::EditChangelistDescription(TEXT("111"), TEXT("new description")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Edited changelist"), Scoped.GetFake().LastEditedChangelistId, FString(TEXT("111")));
			TestEqual(TEXT("New description"), Scoped.GetFake().LastEditedDescription, FString(TEXT("new description")));
		});
	});

	Describe(TEXT("ValidateChangelist"), [this]()
	{
		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			FScopedFakeChangelistValidation Validation(EDataValidationResult::Valid);
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(
				USourceControlHelpers::ValidateChangelist(TEXT("12345")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Errors when the provider does not use changelists"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			FScopedFakeChangelistValidation Validation(EDataValidationResult::Valid);
			Scoped.GetFake().bUsesChangelists = false;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(
				USourceControlHelpers::ValidateChangelist(TEXT("12345")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions changelists"), Result->Error.Contains(TEXT("does not use changelists")));
		});

		It(TEXT("Errors when the changelist does not exist"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			FScopedFakeChangelistValidation Validation(EDataValidationResult::Valid);
			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(
				USourceControlHelpers::ValidateChangelist(TEXT("12345")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions missing changelist"), Result->Error.Contains(TEXT("changelist does not exist")));
		});

		It(TEXT("Errors when no validator is registered"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			FScopedFakeChangelistValidation NoValidation;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(
				USourceControlHelpers::ValidateChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the missing validator"), Result->Error.Contains(TEXT("no changelist validator is registered")));
		});

		It(TEXT("Reports Invalid with the validator's error when validation fails"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			FScopedFakeChangelistValidation Validation(EDataValidationResult::Invalid, { INVTEXT("bad asset") });
			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(
				USourceControlHelpers::ValidateChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestTrue(TEXT("Verdict is Invalid"), Result->Value.Verdict == EDataValidationResult::Invalid);
			TestEqual(TEXT("Errors"), Result->Value.Errors, TArray<FString>{ TEXT("bad asset") });
		});

		It(TEXT("Reports Valid with no errors when validation passes, asking for a silent run"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			FScopedFakeChangelistValidation Validation(EDataValidationResult::Valid);
			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(
				USourceControlHelpers::ValidateChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestTrue(TEXT("Verdict is Valid"), Result->Value.Verdict == EDataValidationResult::Valid);
			TestEqual(TEXT("No errors"), Result->Value.Errors.Num(), 0);
			TestEqual(TEXT("Validated the changelist"), Validation.ValidatedChangelistIds, TArray<FString>{ TEXT("111") });
			TestTrue(TEXT("Asked for a silent run"), Validation.bLastValidationWasSilent);
		});

		LatentIt(TEXT("Completes once the asset registry has finished scanning"), FTimespan::FromSeconds(120),
			[this](const FDoneDelegate& Done)
		{
			TSharedRef<FPendingValidation> Pending = MakeShared<FPendingValidation>();
			Pending->SourceControl.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			Pending->Result.Reset(USourceControlHelpers::ValidateChangelist(TEXT("111")));

			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[this, Pending, Done](float)
				{
					if (!Pending->Result->bIsComplete)
					{
						return true;
					}
					TestEqual(TEXT("No error"), Pending->Result->Error, FString());
					TestTrue(TEXT("Verdict is Valid"), Pending->Result->Value.Verdict == EDataValidationResult::Valid);
					const IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
					TestTrue(TEXT("Asset registry finished scanning before validation ran"),
						!AssetRegistry || !AssetRegistry->IsLoadingAssets());
					Done.ExecuteIfBound();
					return false;
				}), 0.1f);
		});
	});

#if WITH_EDITOR
	Describe(TEXT("ListSubmittedChangelists"), [this]()
	{
		It(TEXT("Errors when the length is not positive"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultStringArray> Result(USourceControlHelpers::ListSubmittedChangelists(TEXT(""), 0));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the length"), Result->Error.Contains(TEXT("length must be positive")));
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultStringArray> Result(USourceControlHelpers::ListSubmittedChangelists());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Returns the identifiers of the latest page by default"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().SubmittedChangelistIds = { TEXT("300"), TEXT("200"), TEXT("100") };
			TStrongObjectPtr<UAsyncFunctionResultStringArray> Result(USourceControlHelpers::ListSubmittedChangelists());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Returns the identifiers"), Result->Value, Scoped.GetFake().SubmittedChangelistIds);
			TestEqual(TEXT("Started from the latest"), Scoped.GetFake().LastSubmittedPaginationRevision, FString());
			TestEqual(TEXT("Asked for the default length"), Scoped.GetFake().LastSubmittedPaginationLimit, 100);
			TestEqual(TEXT("Listed without files"), Scoped.GetFake().LastSubmittedChangelistsFiles.Num(), 0);
		});

		It(TEXT("Lists the submitted changelists of the given repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
			TStrongObjectPtr<UAsyncFunctionResultStringArray> Result(USourceControlHelpers::ListSubmittedChangelists(TEXT(""), 100, FPaths::ProjectDir()));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Listed the repository"), Scoped.GetFake().LastSubmittedChangelistsFiles, TArray<FString>{ Repository });
		});

		It(TEXT("Errors when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultStringArray> Result(
				USourceControlHelpers::ListSubmittedChangelists(TEXT(""), 100, FPaths::ProjectSavedDir() / TEXT("NoSuchSubmittedRepository")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the repository"), Result->Error.Contains(TEXT("repository directory does not exist")));
		});

		It(TEXT("Passes the revision and length to the provider"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultStringArray> Result(USourceControlHelpers::ListSubmittedChangelists(TEXT("200"), 10));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Started from the revision"), Scoped.GetFake().LastSubmittedPaginationRevision, FString(TEXT("200")));
			TestEqual(TEXT("Asked for the length"), Scoped.GetFake().LastSubmittedPaginationLimit, 10);
		});

		It(TEXT("Errors with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("GetSubmittedChangelists") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("server unreachable")) };
			TStrongObjectPtr<UAsyncFunctionResultStringArray> Result(USourceControlHelpers::ListSubmittedChangelists());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the operation"), Result->Error.Contains(TEXT("failed to list the submitted changelists")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("server unreachable")));
		});
	});

	Describe(TEXT("QueryChangelistDetails"), [this]()
	{
		It(TEXT("Errors when the revision is empty"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::QueryChangelistDetails(TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the revision"), Result->Error.Contains(TEXT("revision must not be empty")));
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::QueryChangelistDetails(TEXT("200")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Errors when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(
				USourceControlHelpers::QueryChangelistDetails(TEXT("200"), FPaths::ProjectSavedDir() / TEXT("NoSuchDetailsRepository")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the repository"), Result->Error.Contains(TEXT("repository directory does not exist")));
		});

		It(TEXT("Returns the details of the changelist in the repository of the project"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const TMap<FString, FString> Details = { { TEXT("id"), TEXT("200") }, { TEXT("message"), TEXT("Fixed the build") } };
			Scoped.GetFake().ChangelistDetailsResult = { Details };
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::QueryChangelistDetails(TEXT("200")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestTrue(TEXT("Returns the details"), Result->Value.OrderIndependentCompareEqual(Details));
			TestEqual(TEXT("Asked for the changelist"), Scoped.GetFake().LastChangelistDetailsNumber, FString(TEXT("200")));
			TestEqual(TEXT("Asked without files"), Scoped.GetFake().LastChangelistDetailsFiles.Num(), 0);
		});

		It(TEXT("Asks the given repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().ChangelistDetailsResult = { { { TEXT("id"), TEXT("200") } } };
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::QueryChangelistDetails(TEXT("200"), FPaths::ProjectDir()));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Asked the repository"), Scoped.GetFake().LastChangelistDetailsFiles, TArray<FString>{ Repository });
		});

		It(TEXT("Errors when the provider reports no details"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::QueryChangelistDetails(TEXT("200")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the missing details"), Result->Error.Contains(TEXT("no details found for 200")));
		});

		It(TEXT("Errors with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("GetChangelistDetails") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("no such changelist")) };
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::QueryChangelistDetails(TEXT("999")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the operation"), Result->Error.Contains(TEXT("failed to query the details of 999")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("no such changelist")));
		});
	});

	Describe(TEXT("Add"), [this]()
	{
		It(TEXT("Errors when no files are given"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::Add({}));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the files"), Result->Error.Contains(TEXT("at least one file required")));
			TestEqual(TEXT("Nothing added"), Scoped.GetFake().NumMarkForAdds, 0);
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::Add(
				{ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("AddFile.txt")) }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
			TestEqual(TEXT("Nothing added"), Scoped.GetFake().NumMarkForAdds, 0);
		});

		It(TEXT("Adds the given files"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("AddFile.txt"));
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::Add({ File }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Added once"), Scoped.GetFake().NumMarkForAdds, 1);
			TestEqual(TEXT("Added the file"), Scoped.GetFake().LastMarkedForAddFiles, TArray<FString>{ File });
		});

		It(TEXT("Errors with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("MarkForAdd") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("file is already tracked")) };
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::Add(
				{ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("AddFile.txt")) }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the operation"), Result->Error.Contains(TEXT("failed to add the files")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("file is already tracked")));
		});
	});

	Describe(TEXT("CheckOut"), [this]()
	{
		It(TEXT("Errors when no files are given"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::CheckOut({}));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the files"), Result->Error.Contains(TEXT("at least one file required")));
			TestEqual(TEXT("Nothing checked out"), Scoped.GetFake().NumCheckOuts, 0);
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::CheckOut(
				{ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("CheckOutFile.txt")) }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
			TestEqual(TEXT("Nothing checked out"), Scoped.GetFake().NumCheckOuts, 0);
		});

		It(TEXT("Checks out the given files"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("CheckOutFile.txt"));
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::CheckOut({ File }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Checked out once"), Scoped.GetFake().NumCheckOuts, 1);
			TestEqual(TEXT("Checked out the file"), Scoped.GetFake().LastCheckedOutFiles, TArray<FString>{ File });
		});

		It(TEXT("Errors with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("CheckOut") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("file is checked out exclusively by another user")) };
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::CheckOut(
				{ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("CheckOutFile.txt")) }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the operation"), Result->Error.Contains(TEXT("failed to check out the files")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("file is checked out exclusively by another user")));
		});
	});

	Describe(TEXT("Resolve"), [this]()
	{
		It(TEXT("Errors when no files are given"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::Resolve({}));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the files"), Result->Error.Contains(TEXT("at least one file required")));
			TestEqual(TEXT("Nothing resolved"), Scoped.GetFake().NumResolves, 0);
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::Resolve(
				{ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ResolveMerged.verse")) }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
			TestEqual(TEXT("Nothing resolved"), Scoped.GetFake().NumResolves, 0);
		});

		It(TEXT("Marks the given files resolved"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ResolveMerged.verse"));
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::Resolve({ File }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Resolved once"), Scoped.GetFake().NumResolves, 1);
			TestEqual(TEXT("Resolved the file"), Scoped.GetFake().LastResolvedFiles, TArray<FString>{ File });
		});

		It(TEXT("Errors with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("Resolve") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("file still has conflict markers")) };
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::Resolve(
				{ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ResolveMerged.verse")) }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the operation"), Result->Error.Contains(TEXT("failed to mark the files resolved")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("file still has conflict markers")));
		});
	});

	Describe(TEXT("ResolveComplete"), [this]()
	{
		It(TEXT("Errors when no files are given"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::ResolveComplete({}));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the files"), Result->Error.Contains(TEXT("at least one file required")));
			TestEqual(TEXT("Nothing completed"), Scoped.GetFake().NumResolveCompletes, 0);
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::ResolveComplete(
				{ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ResolveComplete.verse")) }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
			TestEqual(TEXT("Nothing completed"), Scoped.GetFake().NumResolveCompletes, 0);
		});

		It(TEXT("Completes the resolution for the given files"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ResolveComplete.verse"));
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::ResolveComplete({ File.Replace(TEXT("/"), FPlatformMisc::GetDefaultPathSeparator()) }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Completed once"), Scoped.GetFake().NumResolveCompletes, 1);
			TestEqual(TEXT("Completed for the file"), Scoped.GetFake().LastResolveCompleteFiles, TArray<FString>{ File });
		});

		It(TEXT("Errors with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("ResolveComplete") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("conflicts remain")) };
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::ResolveComplete(
				{ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ResolveComplete.verse")) }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the operation"), Result->Error.Contains(TEXT("failed to complete the resolution of the conflicts")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("conflicts remain")));
		});
	});

	Describe(TEXT("CreateBranch"), [this]()
	{
		It(TEXT("Errors when the branch name is empty"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::CreateBranch(TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the branch name"), Result->Error.Contains(TEXT("branch name must not be empty")));
			TestEqual(TEXT("Nothing created"), Scoped.GetFake().NumBranchCreates, 0);
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::CreateBranch(TEXT("Feature")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Errors when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::CreateBranch(TEXT("Feature"), FPaths::ProjectSavedDir() / TEXT("NoSuchCreateBranchRepository")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the repository"), Result->Error.Contains(TEXT("repository directory does not exist")));
			TestEqual(TEXT("Nothing created"), Scoped.GetFake().NumBranchCreates, 0);
		});

		It(TEXT("Creates the branch in the repository of the project"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::CreateBranch(TEXT("Feature")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Created once"), Scoped.GetFake().NumBranchCreates, 1);
			TestEqual(TEXT("Created the branch"), Scoped.GetFake().LastCreatedBranchName, FString(TEXT("Feature")));
			TestEqual(TEXT("Created without files"), Scoped.GetFake().LastBranchCreateFiles.Num(), 0);
		});

		It(TEXT("Creates the branch in the given repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::CreateBranch(TEXT("Feature"), FPaths::ProjectDir()));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Created in the repository"), Scoped.GetFake().LastBranchCreateFiles, TArray<FString>{ Repository });
		});

		It(TEXT("Errors with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("BranchCreate") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("pending changes")) };
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::CreateBranch(TEXT("Feature")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the operation"), Result->Error.Contains(TEXT("failed to create the branch")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("pending changes")));
		});
	});

	Describe(TEXT("DeleteBranch"), [this]()
	{
		It(TEXT("Errors when the branch is empty"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::DeleteBranch(TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the branch"), Result->Error.Contains(TEXT("branch must not be empty")));
			TestEqual(TEXT("Nothing deleted"), Scoped.GetFake().NumBranchDeletes, 0);
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::DeleteBranch(TEXT("Feature")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Errors when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::DeleteBranch(TEXT("Feature"), FPaths::ProjectSavedDir() / TEXT("NoSuchDeleteBranchRepository")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the repository"), Result->Error.Contains(TEXT("repository directory does not exist")));
			TestEqual(TEXT("Nothing deleted"), Scoped.GetFake().NumBranchDeletes, 0);
		});

		It(TEXT("Deletes the branch in the repository of the project"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::DeleteBranch(TEXT("Feature")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Deleted once"), Scoped.GetFake().NumBranchDeletes, 1);
			TestEqual(TEXT("Deleted the branch"), Scoped.GetFake().LastDeletedBranch, FString(TEXT("Feature")));
			TestEqual(TEXT("Deleted without files"), Scoped.GetFake().LastBranchDeleteFiles.Num(), 0);
		});

		It(TEXT("Deletes the branch in the given repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::DeleteBranch(TEXT("Feature"), FPaths::ProjectDir()));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Deleted in the repository"), Scoped.GetFake().LastBranchDeleteFiles, TArray<FString>{ Repository });
		});

		It(TEXT("Errors with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("BranchDelete") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("cannot delete the current branch")) };
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::DeleteBranch(TEXT("Feature")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the operation"), Result->Error.Contains(TEXT("failed to delete the branch")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("cannot delete the current branch")));
		});
	});

	Describe(TEXT("RestoreBranch"), [this]()
	{
		It(TEXT("Errors when the branch is empty"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::RestoreBranch(TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the branch"), Result->Error.Contains(TEXT("branch must not be empty")));
			TestEqual(TEXT("Nothing restored"), Scoped.GetFake().NumBranchRestores, 0);
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::RestoreBranch(TEXT("Feature")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Errors when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::RestoreBranch(TEXT("Feature"), FPaths::ProjectSavedDir() / TEXT("NoSuchRestoreBranchRepository")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the repository"), Result->Error.Contains(TEXT("repository directory does not exist")));
			TestEqual(TEXT("Nothing restored"), Scoped.GetFake().NumBranchRestores, 0);
		});

		It(TEXT("Restores the branch in the repository of the project"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::RestoreBranch(TEXT("Feature")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Restored once"), Scoped.GetFake().NumBranchRestores, 1);
			TestEqual(TEXT("Restored the branch"), Scoped.GetFake().LastRestoredBranch, FString(TEXT("Feature")));
			TestEqual(TEXT("Restored without files"), Scoped.GetFake().LastBranchRestoreFiles.Num(), 0);
		});

		It(TEXT("Restores the branch in the given repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::RestoreBranch(TEXT("Feature"), FPaths::ProjectDir()));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Restored in the repository"), Scoped.GetFake().LastBranchRestoreFiles, TArray<FString>{ Repository });
		});

		It(TEXT("Errors with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("BranchRestore") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("branch was not deleted")) };
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::RestoreBranch(TEXT("Feature")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the operation"), Result->Error.Contains(TEXT("failed to restore the branch")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("branch was not deleted")));
		});
	});

	Describe(TEXT("PushBranch"), [this]()
	{
		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::PushBranch(TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Errors when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(
				USourceControlHelpers::PushBranch(TEXT(""), FPaths::ProjectSavedDir() / TEXT("NoSuchPushRepository")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the repository"), Result->Error.Contains(TEXT("repository directory does not exist")));
			TestEqual(TEXT("Nothing pushed"), Scoped.GetFake().NumBranchPushes, 0);
		});

		It(TEXT("Pushes the current branch without a repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::PushBranch(TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Pushed once"), Scoped.GetFake().NumBranchPushes, 1);
			TestEqual(TEXT("Pushed the current branch"), Scoped.GetFake().LastPushedBranch, FString());
			TestEqual(TEXT("Pushed without files"), Scoped.GetFake().LastBranchPushFiles.Num(), 0);
		});

		It(TEXT("Pushes the given branch of the given repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::PushBranch(TEXT("Feature"), FPaths::ProjectDir()));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Pushed the branch"), Scoped.GetFake().LastPushedBranch, FString(TEXT("Feature")));
			TestEqual(TEXT("Pushed the repository"), Scoped.GetFake().LastBranchPushFiles, TArray<FString>{ Repository });
		});

		It(TEXT("Errors with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("BranchPush") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("remote rejected the push")) };
			TStrongObjectPtr<UAsyncFunctionResultVoid> Result(USourceControlHelpers::PushBranch(TEXT("Feature")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the operation"), Result->Error.Contains(TEXT("failed to push the branch")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("remote rejected the push")));
		});
	});

	Describe(TEXT("ListBranches"), [this]()
	{
		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::ListBranches());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Errors when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(
				USourceControlHelpers::ListBranches(FPaths::ProjectSavedDir() / TEXT("NoSuchListRepository")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the repository"), Result->Error.Contains(TEXT("repository directory does not exist")));
		});

		It(TEXT("Returns the branch names by id for the repository of the project"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().BranchListResult = { { TEXT("id-main"), TEXT("Main") }, { TEXT("id-feature"), TEXT("Feature") } };
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::ListBranches());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestTrue(TEXT("Returns the branches"), Result->Value.OrderIndependentCompareEqual(Scoped.GetFake().BranchListResult));
			TestEqual(TEXT("Listed without files"), Scoped.GetFake().LastBranchListFiles.Num(), 0);
		});

		It(TEXT("Lists the branches of the given repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::ListBranches(FPaths::ProjectDir()));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Listed the repository"), Scoped.GetFake().LastBranchListFiles, TArray<FString>{ Repository });
		});

		It(TEXT("Errors with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("BranchList") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("server unreachable")) };
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::ListBranches());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the operation"), Result->Error.Contains(TEXT("failed to list the branches")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("server unreachable")));
		});
	});

	Describe(TEXT("QueryBranch"), [this]()
	{
		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::QueryBranch());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Errors when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(
				USourceControlHelpers::QueryBranch(TEXT("Feature"), FPaths::ProjectSavedDir() / TEXT("NoSuchQueryRepository")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the repository"), Result->Error.Contains(TEXT("repository directory does not exist")));
		});

		It(TEXT("Returns the details of the current branch of the repository of the project"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().BranchInfoResult = { { TEXT("Name"), TEXT("Main") }, { TEXT("Head"), TEXT("42") } };
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::QueryBranch());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestTrue(TEXT("Returns the details"), Result->Value.OrderIndependentCompareEqual(Scoped.GetFake().BranchInfoResult));
			TestEqual(TEXT("Queried the current branch"), Scoped.GetFake().LastQueriedBranch, FString());
			TestEqual(TEXT("Queried without files"), Scoped.GetFake().LastBranchInfoFiles.Num(), 0);
		});

		It(TEXT("Queries the given branch in the given repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::QueryBranch(TEXT("Feature"), FPaths::ProjectDir()));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Queried the branch"), Scoped.GetFake().LastQueriedBranch, FString(TEXT("Feature")));
			TestEqual(TEXT("Queried the repository"), Scoped.GetFake().LastBranchInfoFiles, TArray<FString>{ Repository });
		});

		It(TEXT("Errors with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("BranchInfo") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("no such branch")) };
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::QueryBranch(TEXT("Missing")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the operation"), Result->Error.Contains(TEXT("failed to query the branch")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("no such branch")));
		});
	});

	Describe(TEXT("QueryStates"), [this]()
	{
		It(TEXT("Errors when no files are given"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStates> Result(USourceControlHelpers::QueryStates({}));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the files"), Result->Error.Contains(TEXT("at least one file required")));
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStates> Result(USourceControlHelpers::QueryStates(
				{ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("QueryStatesFile.txt")) }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Errors when the status update fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("UpdateStatus") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("server unreachable")) };
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStates> Result(USourceControlHelpers::QueryStates(
				{ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("QueryStatesFile.txt")) }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the status update"), Result->Error.Contains(TEXT("failed to update the status of the files")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("server unreachable")));
		});

		It(TEXT("Returns one state per file with its absolute path and flags"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString CheckedOutFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("QueryStatesCheckedOut.txt"));
			const FString LockedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("QueryStatesLocked.txt"));
			FFakeSourceControlStateData CheckedOut;
			CheckedOut.bIsCheckedOut = true;
			Scoped.GetFake().SetStateFor(CheckedOutFile, MoveTemp(CheckedOut));
			FFakeSourceControlStateData Locked;
			Locked.bIsCheckedOutOther = true;
			Locked.CheckedOutOther = TEXT("someone.else");
			Scoped.GetFake().SetStateFor(LockedFile, MoveTemp(Locked));

			TStrongObjectPtr<UAsyncFunctionResultSourceControlStates> Result(USourceControlHelpers::QueryStates(
				{ CheckedOutFile.Replace(TEXT("/"), FPlatformMisc::GetDefaultPathSeparator()), LockedFile }));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			if (TestEqual(TEXT("One state per file"), Result->Value.Num(), 2))
			{
				TestEqual(TEXT("First state is the checked out file"), Result->Value[0].Filename, CheckedOutFile);
				TestTrue(TEXT("First state is valid"), Result->Value[0].bIsValid);
				TestTrue(TEXT("First state is checked out"), Result->Value[0].bIsCheckedOut);
				TestEqual(TEXT("Second state is the locked file"), Result->Value[1].Filename, LockedFile);
				TestTrue(TEXT("Second state is checked out by another user"), Result->Value[1].bIsCheckedOutOther);
				TestEqual(TEXT("Second state names the other user"), Result->Value[1].CheckedOutOther, FString(TEXT("someone.else")));
			}
			TestTrue(TEXT("Refreshed the modified state"), Scoped.GetFake().bLastUpdateStatusRequestedModifiedState);
		});
	});

	Describe(TEXT("QueryProvider"), [this]()
	{
		It(TEXT("Returns the status of the project by key name and leaves out the keys the provider does not report"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().StatusResult = {
				{ ISourceControlProvider::EStatus::Branch, TEXT("Main") },
				{ ISourceControlProvider::EStatus::WorkspacePath, TEXT("D:/Workspace") } };

			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::QueryProvider());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			const TMap<FString, FString> Expected = {
				{ TEXT("Enabled"), TEXT("Yes") },
				{ TEXT("Connected"), TEXT("Yes") },
				{ TEXT("Branch"), TEXT("Main") },
				{ TEXT("WorkspacePath"), TEXT("D:/Workspace") } };
			TestTrue(TEXT("Returns the reported keys by name"), Result->Value.OrderIndependentCompareEqual(Expected));
		});

		It(TEXT("Asks the provider for the status of the given repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(USourceControlHelpers::QueryProvider(FPaths::ProjectDir()));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Asked for the repository"), Scoped.GetFake().LastStatusPath, Repository);
		});

		It(TEXT("Errors when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlStringMap> Result(
				USourceControlHelpers::QueryProvider(FPaths::ProjectSavedDir() / TEXT("NoSuchStatusRepository")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the repository"), Result->Error.Contains(TEXT("repository directory does not exist")));
		});
	});

	Describe(TEXT("QueryHistory"), [this]()
	{
		It(TEXT("Errors when the file is empty"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(USourceControlHelpers::QueryHistory(TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the file"), Result->Error.Contains(TEXT("file must not be empty")));
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(USourceControlHelpers::QueryHistory(
				FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("QueryHistory.verse"))));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Returns the revisions of a file that is not an asset, newest first"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("QueryHistory.verse"));
			FFakeSourceControlStateData State;
			FFakeAssetRevisionData Latest;
			Latest.Revision = TEXT("2");
			Latest.Changelist = 200;
			Latest.UserName = TEXT("someone");
			Latest.Description = TEXT("Second change");
			Latest.Action = TEXT("edit");
			FFakeAssetRevisionData Older;
			Older.Revision = TEXT("1");
			Older.Changelist = 100;
			Older.Description = TEXT("First change");
			Older.Action = TEXT("add");
			State.History = { Latest, Older };
			Scoped.GetFake().SetStateFor(File, MoveTemp(State));

			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(USourceControlHelpers::QueryHistory(File));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			if (TestEqual(TEXT("Both revisions"), Result->Value.Num(), 2))
			{
				TestEqual(TEXT("Newest revision first"), Result->Value[0].Revision, FString(TEXT("2")));
				TestEqual(TEXT("Newest changelist"), Result->Value[0].Changelist, 200);
				TestEqual(TEXT("Newest user"), Result->Value[0].UserName, FString(TEXT("someone")));
				TestEqual(TEXT("Newest description"), Result->Value[0].Description, FString(TEXT("Second change")));
				TestEqual(TEXT("Newest action"), Result->Value[0].Action, FString(TEXT("edit")));
				TestEqual(TEXT("Oldest revision last"), Result->Value[1].Revision, FString(TEXT("1")));
			}
		});

		It(TEXT("Returns no revisions for a file without history"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("QueryHistoryUntracked.verse"));
			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(USourceControlHelpers::QueryHistory(File));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("No revisions"), Result->Value.Num(), 0);
		});

		It(TEXT("Errors with the provider's reason when the history cannot be queried"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("UpdateStatus") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("server unreachable")) };
			TStrongObjectPtr<UAsyncFunctionResultSourceControlRevisions> Result(USourceControlHelpers::QueryHistory(
				FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("QueryHistory.verse"))));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the history"), Result->Error.Contains(TEXT("failed to query the history of")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("server unreachable")));
		});
	});

	Describe(TEXT("Download"), [this]()
	{
		// Seeds a file with two revisions, newest first, that download to distinct temporary files.
		auto SeedHistory = [](FScopedFakeSourceControl& Scoped)
		{
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("DownloadFile.txt"));
			FFakeSourceControlStateData State;
			FFakeAssetRevisionData Latest;
			Latest.Revision = TEXT("2");
			Latest.MockGetFilePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("DownloadFile#2.txt"));
			FFakeAssetRevisionData Older;
			Older.Revision = TEXT("1");
			Older.MockGetFilePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("DownloadFile#1.txt"));
			State.History = { Latest, Older };
			Scoped.GetFake().SetStateFor(File, MoveTemp(State));
			return File;
		};

		It(TEXT("Errors when the file is empty"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::Download(TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the file"), Result->Error.Contains(TEXT("file must not be empty")));
		});

		It(TEXT("Errors when source control is unavailable"), [this, SeedHistory]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = SeedHistory(Scoped);
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::Download(File));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Errors without downloading when the destination already exists"), [this, SeedHistory]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = SeedHistory(Scoped);
			const FString Destination = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("DownloadExisting.txt"));
			FFileHelper::SaveStringToFile(TEXT("old"), *Destination);
			ON_SCOPE_EXIT
			{
				IFileManager::Get().Delete(*Destination);
			};

			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::Download(File, TEXT(""), Destination));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the destination"), Result->Error.Contains(TEXT("the destination already exists")));
			FString Contents;
			FFileHelper::LoadFileToString(Contents, *Destination);
			TestEqual(TEXT("Destination is untouched"), Contents, FString(TEXT("old")));
		});

		It(TEXT("Downloads the latest revision to a temporary file"), [this, SeedHistory]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = SeedHistory(Scoped);
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::Download(File));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Returns the downloaded latest revision"), Result->Value,
				FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("DownloadFile#2.txt")));
		});

		It(TEXT("Downloads the given revision to the given destination"), [this, SeedHistory]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = SeedHistory(Scoped);
			const FString Destination = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("DownloadTarget/DownloadFile.txt"));
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::Download(File, TEXT("1"), Destination.Replace(TEXT("/"), FPlatformMisc::GetDefaultPathSeparator())));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Returns the destination with forward slashes"), Result->Value, Destination);
		});

		It(TEXT("Errors when the file has no history"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("DownloadUntracked.txt"));
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::Download(File));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the revision"), Result->Error.Contains(TEXT("revision 'latest' not found in the history of")));
		});

		It(TEXT("Errors when the revision is not in the history"), [this, SeedHistory]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = SeedHistory(Scoped);
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::Download(File, TEXT("99")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the revision"), Result->Error.Contains(TEXT("revision '99' not found in the history of")));
		});

		It(TEXT("Errors with the provider's reason when the history cannot be queried"), [this, SeedHistory]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = SeedHistory(Scoped);
			Scoped.GetFake().OperationsToFail = { FName("UpdateStatus") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("server unreachable")) };
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::Download(File));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the history"), Result->Error.Contains(TEXT("failed to query the history of")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("server unreachable")));
		});
	});

	Describe(TEXT("ValidateChanges"), [this]()
	{
		// Seeds a changed file and an unchanged one under the content directory; only the changed one is a pending change.
		auto SeedChanges = [](FScopedFakeSourceControl& Scoped)
		{
			FFakeSourceControlStateData Submittable;
			Submittable.bIsCheckedOut = true;
			Submittable.bCanCheckIn = true;
			const FString ChangedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("ValidateChangesChanged.txt"));
			Scoped.GetFake().SetStateFor(ChangedFile, MoveTemp(Submittable));
			Scoped.GetFake().SetStateFor(FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("ValidateChangesUnchanged.txt")), FFakeSourceControlStateData());
			return ChangedFile;
		};

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(USourceControlHelpers::ValidateChanges());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
		});

		It(TEXT("Validates the pending changes silently and returns the verdict"), [this, SeedChanges]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			const FString ChangedFile = SeedChanges(Scoped);
			FScopedFakeFilesValidation Validation(EDataValidationResult::Invalid,
				{ FText::FromString(TEXT("missing reference")) }, { FText::FromString(TEXT("large texture")) });

			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(USourceControlHelpers::ValidateChanges());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestTrue(TEXT("Verdict is Invalid"), Result->Value.Verdict == EDataValidationResult::Invalid);
			TestEqual(TEXT("Returns the errors"), Result->Value.Errors, TArray<FString>{ TEXT("missing reference") });
			TestEqual(TEXT("Returns the warnings"), Result->Value.Warnings, TArray<FString>{ TEXT("large texture") });
			TestEqual(TEXT("Validated only the pending change"), Validation.ValidatedFiles, TArray<FString>{ ChangedFile });
			TestTrue(TEXT("Asked for a silent run"), Validation.bLastValidationWasSilent);
		});

		It(TEXT("Errors when there is nothing to validate"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			FScopedFakeFilesValidation Validation(EDataValidationResult::Valid);
			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(USourceControlHelpers::ValidateChanges());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions no changes"), Result->Error.Contains(TEXT("there are no changes to validate")));
		});

		It(TEXT("Errors when no files validator is registered"), [this, SeedChanges]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			SeedChanges(Scoped);
			FScopedFakeFilesValidation NoValidation;
			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(USourceControlHelpers::ValidateChanges());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the validator"), Result->Error.Contains(TEXT("no files validator is registered")));
		});

		It(TEXT("Errors with the provider's reason when the status update fails"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("UpdateStatus") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("server unreachable")) };
			FScopedFakeFilesValidation Validation(EDataValidationResult::Valid);
			TStrongObjectPtr<UAsyncFunctionResultSourceControlChangelistValidation> Result(USourceControlHelpers::ValidateChanges());
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the status update"), Result->Error.Contains(TEXT("failed to update the status of the source control locations")));
			TestTrue(TEXT("Error has the provider's reason"), Result->Error.Contains(TEXT("server unreachable")));
		});
	});

	Describe(TEXT("SubmitChanges"), [this]()
	{
		// The editor may already have a real Submit Tool bound to the submit override. Swap in
		// the test's delegate (or none) for each test and restore the original afterwards.
		BeforeEach([this]()
		{
			SavedSubmitOverride = ISourceControlModule::GetSubmitOverrides().SubmitOverrideDelegate;
			ISourceControlModule::GetSubmitOverrides().SubmitOverrideDelegate.Unbind();
			SubmitOverrideCalls.Reset();
			SubmitOverrideReply = FSubmitOverrideReply::Handled;
		});

		AfterEach([this]()
		{
			ISourceControlModule::GetSubmitOverrides().SubmitOverrideDelegate = SavedSubmitOverride;
		});

		auto BindSubmitOverride = [this]()
		{
			ISourceControlModule::GetSubmitOverrides().SubmitOverrideDelegate.BindLambda(
				[this](const SSubmitOverrideParameters& Parameters)
				{
					SubmitOverrideCalls.Add(Parameters);
					return SubmitOverrideReply;
				});
		};

		auto SeedSubmittableFile = [](FScopedFakeSourceControl& Scoped)
		{
			FFakeSourceControlStateData Submittable;
			Submittable.bIsCheckedOut = true;
			Submittable.bCanCheckIn = true;
			const FString ChangedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("SubmitChangesChanged.txt"));
			Scoped.GetFake().SetStateFor(ChangedFile, MoveTemp(Submittable));
			return ChangedFile;
		};

		It(TEXT("Raises when description is empty"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("description must not be empty"), []()
			{
				USourceControlHelpers::SubmitChanges(TEXT(""));
			});
		});

		It(TEXT("Raises when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("source control is not enabled or available"), []()
			{
				USourceControlHelpers::SubmitChanges(TEXT("desc"));
			});
		});

		It(TEXT("Raises when the status update fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("UpdateStatus") };
			ExpectRaised(TEXT("failed to update the status of the source control locations"), []()
			{
				USourceControlHelpers::SubmitChanges(TEXT("desc"));
			});
			TestEqual(TEXT("Nothing submitted"), Scoped.GetFake().LastSubmittedFiles.Num(), 0);
		});

		It(TEXT("Raises when there is nothing to submit"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString UnchangedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("SubmitChangesUnchanged.txt"));
			Scoped.GetFake().SetStateFor(UnchangedFile, FFakeSourceControlStateData());
			ExpectRaised(TEXT("there are no changes to submit"), []()
			{
				USourceControlHelpers::SubmitChanges(TEXT("desc"));
			});
			TestEqual(TEXT("Nothing submitted"), Scoped.GetFake().LastSubmittedFiles.Num(), 0);
		});

		It(TEXT("Submits the files under the source control locations that can be checked in, without a changelist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			FFakeSourceControlStateData Submittable;
			Submittable.bIsCheckedOut = true;
			Submittable.bCanCheckIn = true;
			const FString ChangedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("SubmitChangesChanged.txt"));
			const FString OutsideFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("SubmitChangesOutside.txt"));
			const FString UnchangedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("SubmitChangesUnchanged.txt"));
			Scoped.GetFake().SetStateFor(ChangedFile, Submittable);
			Scoped.GetFake().SetStateFor(OutsideFile, Submittable);
			Scoped.GetFake().SetStateFor(UnchangedFile, FFakeSourceControlStateData());

			FString Result;
			ExpectNoneRaised([&Result]()
			{
				Result = USourceControlHelpers::SubmitChanges(TEXT("desc"));
			});
			TestEqual(TEXT("Submitted only the changed file under the locations"), Scoped.GetFake().LastSubmittedFiles, TArray<FString>{ ChangedFile });
			TestEqual(TEXT("Submitted without a changelist"), Scoped.GetFake().LastSubmittedChangelistId, FString());
			// Virtualization may append tags to the description.
			TestTrue(TEXT("Submitted with the description"), Scoped.GetFake().LastSubmittedDescription.StartsWith(TEXT("desc")));
			TestTrue(TEXT("Reports the submit"), Result.StartsWith(TEXT("Submitted the changes")));
		});

		It(TEXT("Raises with the provider's reason when the check in fails"), [this, SeedSubmittableFile]()
		{
			FScopedFakeSourceControl Scoped;
			SeedSubmittableFile(Scoped);
			Scoped.GetFake().OperationsToFail = { FName("CheckIn") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("server rejected the submit")) };

			const FString Raised = CaptureRaisedErrors([]()
			{
				USourceControlHelpers::SubmitChanges(TEXT("desc"));
			});
			TestTrue(TEXT("Raises that the submit failed"), Raised.Contains(TEXT("failed to submit the changes")));
			TestTrue(TEXT("Raises the provider's reason"), Raised.Contains(TEXT("server rejected the submit")));
		});

		It(TEXT("Invokes the Submit Tool with the files and description instead of submitting"), [this, BindSubmitOverride, SeedSubmittableFile]()
		{
			FScopedFakeSourceControl Scoped;
			const FString ChangedFile = SeedSubmittableFile(Scoped);
			BindSubmitOverride();

			FString Result;
			ExpectNoneRaised([&Result]()
			{
				Result = USourceControlHelpers::SubmitChanges(TEXT("desc"));
			});
			TestTrue(TEXT("Reports the Submit Tool"), Result.StartsWith(TEXT("Invoked the Submit Tool")));
			if (TestEqual(TEXT("Submit override called once"), SubmitOverrideCalls.Num(), 1))
			{
				TestTrue(TEXT("Override got a file list"), SubmitOverrideCalls[0].ToSubmit.HasSubtype<TArray<FString>>());
				if (SubmitOverrideCalls[0].ToSubmit.HasSubtype<TArray<FString>>())
				{
					TestEqual(TEXT("Override got the files"), SubmitOverrideCalls[0].ToSubmit.GetSubtype<TArray<FString>>(), TArray<FString>{ ChangedFile });
				}
				TestEqual(TEXT("Override got the description"), SubmitOverrideCalls[0].Description, FString(TEXT("desc")));
			}
			TestEqual(TEXT("Nothing checked in"), Scoped.GetFake().LastSubmittedFiles.Num(), 0);
		});

		It(TEXT("Raises when the Submit Tool fails to start"), [this, BindSubmitOverride, SeedSubmittableFile]()
		{
			FScopedFakeSourceControl Scoped;
			SeedSubmittableFile(Scoped);
			BindSubmitOverride();
			SubmitOverrideReply = FSubmitOverrideReply::Error;

			ExpectRaised(TEXT("the Submit Tool failed to start"), []()
			{
				USourceControlHelpers::SubmitChanges(TEXT("desc"));
			});
			TestEqual(TEXT("Nothing checked in"), Scoped.GetFake().LastSubmittedFiles.Num(), 0);
		});

		It(TEXT("Submits directly when the Submit Tool does not support the provider"), [this, BindSubmitOverride, SeedSubmittableFile]()
		{
			FScopedFakeSourceControl Scoped;
			const FString ChangedFile = SeedSubmittableFile(Scoped);
			BindSubmitOverride();
			SubmitOverrideReply = FSubmitOverrideReply::ProviderNotSupported;

			ExpectNoneRaised([]()
			{
				USourceControlHelpers::SubmitChanges(TEXT("desc"));
			});
			TestEqual(TEXT("Submit override called once"), SubmitOverrideCalls.Num(), 1);
			TestEqual(TEXT("Checked in the file"), Scoped.GetFake().LastSubmittedFiles, TArray<FString>{ ChangedFile });
		});
	});
#endif

	Describe(TEXT("QueryFileState"), [this]()
	{
		It(TEXT("Reports an invalid state instead of the cached one when the refresh fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString LocalPath = USourceControlHelpers::PackageFilename(TestAssetPath);
			if (!TestFalse(TEXT("PackageFilename resolves the asset path"), LocalPath.IsEmpty()))
			{
				return;
			}
			FFakeSourceControlStateData StateData;
			StateData.Filename = LocalPath;
			StateData.bIsCheckedOutOther = true;
			StateData.CheckedOutOther = TEXT("alice");
			Scoped.GetFake().SetStateFor(LocalPath, MoveTemp(StateData));
			Scoped.GetFake().bSyncOperationFails = true;

			const FSourceControlState State = USourceControlHelpers::QueryFileState(LocalPath, /*bSilent=*/true);

			TestFalse(TEXT("bIsValid"), State.bIsValid);
			TestFalse(TEXT("Cached checked-out-by-other is not reported"), State.bIsCheckedOutOther);
			TestFalse(TEXT("Filename is set"), State.Filename.IsEmpty());
		});

		It(TEXT("Reports the provider's message when the refresh fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString LocalPath = USourceControlHelpers::PackageFilename(TestAssetPath);
			if (!TestFalse(TEXT("PackageFilename resolves the asset path"), LocalPath.IsEmpty()))
			{
				return;
			}
			Scoped.GetFake().FailureErrorMessages = { INVTEXT("p4 says no") };
			Scoped.GetFake().bSyncOperationFails = true;

			const FSourceControlState State = USourceControlHelpers::QueryFileState(LocalPath, /*bSilent=*/true);

			TestFalse(TEXT("bIsValid"), State.bIsValid);
			TestTrue(TEXT("Last error includes the provider's message"),
				USourceControlHelpers::LastErrorMsg().ToString().Contains(TEXT("p4 says no")));
		});
	});

	Describe(TEXT("GetAssetSourceControlState"), [this]()
	{
		It(TEXT("Reports a clean tracked asset as editable and source-controlled"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			FSourceControlAssetState State;
			ExpectNoneRaised([&State]()
			{
				State = USourceControlHelpers::GetAssetSourceControlState(TestAssetPath);
			});
			TestTrue(TEXT("IsSourceControlled"), State.bIsSourceControlled);
			TestTrue(TEXT("CanEdit"), State.bCanEdit);
			TestEqual(TEXT("CheckedOutBy is empty"), State.CheckedOutBy, FString());
		});

		It(TEXT("Accepts the full object path form and queries the package file"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString LocalPath = USourceControlHelpers::PackageFilename(TestAssetPath);
			if (!TestFalse(TEXT("PackageFilename resolves the asset path"), LocalPath.IsEmpty()))
			{
				return;
			}
			FFakeSourceControlStateData StateData;
			StateData.Filename = LocalPath;
			StateData.bIsCheckedOutOther = true;
			StateData.CheckedOutOther = TEXT("alice");
			Scoped.GetFake().SetStateFor(LocalPath, MoveTemp(StateData));

			const FString FullObjectPath = FString::Printf(TEXT("%s.DefaultMaterial"), TestAssetPath);
			FSourceControlAssetState State;
			ExpectNoneRaised([&State, &FullObjectPath]()
			{
				State = USourceControlHelpers::GetAssetSourceControlState(FullObjectPath);
			});
			TestFalse(TEXT("CanEdit reflects the package file's state"), State.bCanEdit);
			TestEqual(TEXT("CheckedOutBy"), State.CheckedOutBy, FString(TEXT("alice")));
		});

		It(TEXT("Reports CanEdit false and CheckedOutBy when locked by another user"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString LocalPath = USourceControlHelpers::PackageFilename(TestAssetPath);
			if (!TestFalse(TEXT("PackageFilename resolves the asset path"), LocalPath.IsEmpty()))
			{
				return;
			}
			FFakeSourceControlStateData StateData;
			StateData.Filename = LocalPath;
			StateData.bIsCheckedOutOther = true;
			StateData.CheckedOutOther = TEXT("alice");
			Scoped.GetFake().SetStateFor(LocalPath, MoveTemp(StateData));
			FSourceControlAssetState State;
			ExpectNoneRaised([&State]()
			{
				State = USourceControlHelpers::GetAssetSourceControlState(TestAssetPath);
			});
			TestFalse(TEXT("CanEdit"), State.bCanEdit);
			TestEqual(TEXT("CheckedOutBy"), State.CheckedOutBy, FString(TEXT("alice")));
			TestTrue(TEXT("IsSourceControlled"), State.bIsSourceControlled);
		});

		It(TEXT("Reports IsSourceControlled false for an untracked file without raising"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString LocalPath = USourceControlHelpers::PackageFilename(TestAssetPath);
			if (!TestFalse(TEXT("PackageFilename resolves the asset path"), LocalPath.IsEmpty()))
			{
				return;
			}
			FFakeSourceControlStateData StateData;
			StateData.Filename = LocalPath;
			StateData.bIsSourceControlled = false;
			Scoped.GetFake().SetStateFor(LocalPath, MoveTemp(StateData));
			FSourceControlAssetState State;
			ExpectNoneRaised([&State]()
			{
				State = USourceControlHelpers::GetAssetSourceControlState(TestAssetPath);
			});
			TestFalse(TEXT("IsSourceControlled"), State.bIsSourceControlled);
			TestTrue(TEXT("CanEdit"), State.bCanEdit);
		});

		It(TEXT("Raises when source control is disabled"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("cannot read the source-control state"), []()
			{
				USourceControlHelpers::GetAssetSourceControlState(TestAssetPath);
			});
		});

		It(TEXT("Raises and does not report the cached state when the refresh fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString LocalPath = USourceControlHelpers::PackageFilename(TestAssetPath);
			if (!TestFalse(TEXT("PackageFilename resolves the asset path"), LocalPath.IsEmpty()))
			{
				return;
			}
			FFakeSourceControlStateData StateData;
			StateData.Filename = LocalPath;
			StateData.bIsCheckedOutOther = true;
			StateData.CheckedOutOther = TEXT("alice");
			Scoped.GetFake().SetStateFor(LocalPath, MoveTemp(StateData));
			Scoped.GetFake().FailureErrorMessages = { INVTEXT("p4 says no") };
			Scoped.GetFake().bSyncOperationFails = true;

			FSourceControlAssetState State;
			ExpectRaised(TEXT("cannot read the source-control state"), [&State]()
			{
				State = USourceControlHelpers::GetAssetSourceControlState(TestAssetPath);
			});
			TestEqual(TEXT("CheckedOutBy is not the cached value"), State.CheckedOutBy, FString());
			TestFalse(TEXT("IsSourceControlled"), State.bIsSourceControlled);
		});

		It(TEXT("Raises on an empty AssetPath"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("Asset does not exist"), []()
			{
				USourceControlHelpers::GetAssetSourceControlState(TEXT(""));
			});
		});

		It(TEXT("Raises on a nonexistent asset path"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("Asset does not exist"), []()
			{
				USourceControlHelpers::GetAssetSourceControlState(TEXT("/Game/DoesNotExist/NoSuchAsset"));
			});
		});
	});

	Describe(TEXT("Toolset"), [this]()
	{
		It(TEXT("Is hidden when the host restricts tools"), [this]()
		{
			TStrongObjectPtr<USourceControlTestPermissionProvider> Provider(NewObject<USourceControlTestPermissionProvider>());
			Provider->bRestricted = true;
			TestTrue(TEXT("Hidden"), IToolsetProvider::Execute_IsToolsetHidden(
				GetDefault<USourceControlHelpers>(), TScriptInterface<IToolsetPermissionProvider>(Provider.Get())));
		});

		It(TEXT("Is visible when the host does not restrict tools"), [this]()
		{
			TStrongObjectPtr<USourceControlTestPermissionProvider> Provider(NewObject<USourceControlTestPermissionProvider>());
			TestFalse(TEXT("Hidden"), IToolsetProvider::Execute_IsToolsetHidden(
				GetDefault<USourceControlHelpers>(), TScriptInterface<IToolsetPermissionProvider>(Provider.Get())));
		});

		It(TEXT("Is hidden when there is no permission provider"), [this]()
		{
			TestTrue(TEXT("Hidden"), IToolsetProvider::Execute_IsToolsetHidden(
				GetDefault<USourceControlHelpers>(), TScriptInterface<IToolsetPermissionProvider>()));
		});

#if WITH_EDITOR
		It(TEXT("Is registered with the toolset registrar while the module is loaded"), [this]()
		{
			if (!IModularFeatures::Get().IsModularFeatureAvailable(UE::Toolset::IToolsetRegistrar::ModularFeatureName))
			{
				AddWarning(TEXT("Skipped: no toolset registrar is loaded"));
				return;
			}
			TestTrue(TEXT("Registered"), FSourceControlModule::Get().IsHelpersToolsetRegistered());
		});
#endif

#if WITH_EDITOR
		It(TEXT("Exposes exactly the expected AICallable functions"), [this]()
		{
			TSet<FName> Actual;
			for (TFieldIterator<UFunction> FunctionIt(USourceControlHelpers::StaticClass(), EFieldIterationFlags::None); FunctionIt; ++FunctionIt)
			{
				if (FunctionIt->HasMetaData(TEXT("AICallable")))
				{
					Actual.Add(FunctionIt->GetFName());
				}
			}
			const TSet<FName> Expected = {
				TEXT("GetAssetSourceControlState"),
				TEXT("ListAssetRevisions"),
				TEXT("GetCheckedOutAssets"),
				TEXT("ListChangelists"),
				TEXT("GetChangelistFiles"),
				TEXT("CreateChangelist"),
				TEXT("MoveFilesToChangelist"),
				TEXT("EditChangelistDescription"),
				TEXT("ValidateChangelist"),
				TEXT("ListSubmittedChangelists"),
				TEXT("QueryChangelistDetails"),
				TEXT("ValidateChanges"),
				TEXT("SubmitChanges"),
				TEXT("Add"),
				TEXT("CheckOut"),
				TEXT("RevertUnchanged"),
				TEXT("Resolve"),
				TEXT("ResolveComplete"),
				TEXT("CreateBranch"),
				TEXT("DeleteBranch"),
				TEXT("RestoreBranch"),
				TEXT("PushBranch"),
				TEXT("ListBranches"),
				TEXT("QueryBranch"),
				TEXT("QueryStates"),
				TEXT("QueryProvider"),
				TEXT("QueryChangedFiles"),
				TEXT("QueryFileLocations"),
				TEXT("QueryWorkspaceRevision"),
				TEXT("QueryRevisionOrder"),
				TEXT("QueryHistory"),
				TEXT("Download"),
				TEXT("SubmitChangelist"),
				TEXT("Sync"),
				TEXT("Revert"),
				TEXT("ResolveMine"),
				TEXT("ResolveTheirs"),
				TEXT("Delete"),
				TEXT("SwitchBranch"),
				TEXT("MergeBranch"),
				TEXT("RestoreAsLatest"),
				TEXT("LoadAssetRevision"),
			};
			TestTrue(TEXT("AICallable functions are the expected set"), Actual.Num() == Expected.Num() && Actual.Includes(Expected));
		});
#endif
	});

#if WITH_EDITOR
	Describe(TEXT("Sync"), [this]()
	{
		It(TEXT("Raises when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("source control is not enabled or available"), []()
			{
				USourceControlHelpers::Sync();
			});
		});

		It(TEXT("Raises when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("repository directory does not exist"), []()
			{
				USourceControlHelpers::Sync(TEXT(""), FPaths::ProjectSavedDir() / TEXT("NoSuchSyncRepository"));
			});
			TestEqual(TEXT("Nothing synced"), Scoped.GetFake().NumSyncs, 0);
		});

		It(TEXT("Raises without syncing when the preview fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("SyncPreview") };
			ExpectRaised(TEXT("failed to preview the sync"), []()
			{
				USourceControlHelpers::Sync();
			});
			TestEqual(TEXT("Nothing synced"), Scoped.GetFake().NumSyncs, 0);
		});

		It(TEXT("Syncs every repository to the latest revision when given no arguments"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString AffectedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("SyncAffected.txt"));
			Scoped.GetFake().SyncPreviewAffectedFiles = { AffectedFile.Replace(TEXT("/"), FPlatformMisc::GetDefaultPathSeparator()) };

			TArray<FString> Result;
			ExpectNoneRaised([&Result]()
			{
				Result = USourceControlHelpers::Sync();
			});
			TestEqual(TEXT("Returns the affected files with forward slashes"), Result, TArray<FString>{ AffectedFile });
			TestEqual(TEXT("Synced once"), Scoped.GetFake().NumSyncs, 1);
			TestEqual(TEXT("Synced without files"), Scoped.GetFake().LastSyncedFiles.Num(), 0);
			TestEqual(TEXT("Synced to the latest revision"), Scoped.GetFake().LastSyncedRevision, FString());
		});

		It(TEXT("Syncs the given repository to the given revision"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());

			ExpectNoneRaised([]()
			{
				USourceControlHelpers::Sync(TEXT("42"), FPaths::ProjectDir());
			});
			TestEqual(TEXT("Synced the repository"), Scoped.GetFake().LastSyncedFiles, TArray<FString>{ Repository });
			TestEqual(TEXT("Synced to the revision"), Scoped.GetFake().LastSyncedRevision, FString(TEXT("42")));
		});

		It(TEXT("Raises with the provider's reason when the sync fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("Sync") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("server unreachable")) };

			const FString Raised = CaptureRaisedErrors([]()
			{
				USourceControlHelpers::Sync();
			});
			TestTrue(TEXT("Raises that the sync failed"), Raised.Contains(TEXT("failed to sync")));
			TestTrue(TEXT("Raises the provider's reason"), Raised.Contains(TEXT("server unreachable")));
		});

		It(TEXT("Raises without syncing when an affected loaded package has unsaved changes"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			UPackage* DirtyPackage = CreatePackage(TEXT("/Game/SourceControlSyncTest/DirtyPackage"));
			DirtyPackage->SetDirtyFlag(true);
			ON_SCOPE_EXIT
			{
				DirtyPackage->SetDirtyFlag(false);
				DirtyPackage->MarkAsGarbage();
			};
			Scoped.GetFake().SyncPreviewAffectedFiles = {
				FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(DirtyPackage->GetName(), FPackageName::GetAssetPackageExtension()))
			};

			const FString Raised = CaptureRaisedErrors([]()
			{
				USourceControlHelpers::Sync();
			});
			TestTrue(TEXT("Raises about unsaved changes"), Raised.Contains(TEXT("the operation would discard unsaved changes")));
			TestTrue(TEXT("Raises the package name"), Raised.Contains(DirtyPackage->GetName()));
			TestEqual(TEXT("Nothing synced"), Scoped.GetFake().NumSyncs, 0);
		});
	});

	Describe(TEXT("Revert"), [this]()
	{
		It(TEXT("Raises when no files are given"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("at least one file required"), []()
			{
				USourceControlHelpers::Revert({});
			});
			TestEqual(TEXT("Nothing reverted"), Scoped.GetFake().NumReverts, 0);
		});

		It(TEXT("Raises when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("source control is not enabled or available"), []()
			{
				USourceControlHelpers::Revert({ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RevertFile.txt")) });
			});
			TestEqual(TEXT("Nothing reverted"), Scoped.GetFake().NumReverts, 0);
		});

		It(TEXT("Reverts the given files and returns their absolute paths"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RevertFile.txt"));
			TArray<FString> Result;
			ExpectNoneRaised([&File, &Result]()
			{
				Result = USourceControlHelpers::Revert({ File.Replace(TEXT("/"), FPlatformMisc::GetDefaultPathSeparator()) });
			});
			TestEqual(TEXT("Reverted once"), Scoped.GetFake().NumReverts, 1);
			TestEqual(TEXT("Reverted the file"), Scoped.GetFake().LastRevertedFiles, TArray<FString>{ File });
			TestEqual(TEXT("Returns the reverted file with forward slashes"), Result, TArray<FString>{ File });
		});

		It(TEXT("Raises with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("Revert") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("file not opened")) };

			const FString Raised = CaptureRaisedErrors([]()
			{
				USourceControlHelpers::Revert({ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RevertFile.txt")) });
			});
			TestTrue(TEXT("Raises that the revert failed"), Raised.Contains(TEXT("failed to revert the files")));
			TestTrue(TEXT("Raises the provider's reason"), Raised.Contains(TEXT("file not opened")));
		});
	});

	Describe(TEXT("RevertUnchanged"), [this]()
	{
		It(TEXT("Raises when no files are given"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("at least one file required"), []()
			{
				USourceControlHelpers::RevertUnchanged({});
			});
			TestEqual(TEXT("Nothing reverted"), Scoped.GetFake().NumReverts, 0);
		});

		It(TEXT("Raises when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("source control is not enabled or available"), []()
			{
				USourceControlHelpers::RevertUnchanged({ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RevertUnchangedFile.txt")) });
			});
			TestEqual(TEXT("Nothing reverted"), Scoped.GetFake().NumReverts, 0);
		});

		It(TEXT("Soft reverts only the checked out files that are not modified and returns them"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString UnchangedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RevertUnchangedClean.txt"));
			const FString ModifiedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RevertUnchangedModified.txt"));
			const FString NotCheckedOutFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RevertUnchangedNotCheckedOut.txt"));
			FFakeSourceControlStateData Unchanged;
			Unchanged.bIsCheckedOut = true;
			Scoped.GetFake().SetStateFor(UnchangedFile, MoveTemp(Unchanged));
			FFakeSourceControlStateData Modified;
			Modified.bIsCheckedOut = true;
			Modified.bIsModified = true;
			Scoped.GetFake().SetStateFor(ModifiedFile, MoveTemp(Modified));
			Scoped.GetFake().SetStateFor(NotCheckedOutFile, FFakeSourceControlStateData());

			TArray<FString> Result;
			ExpectNoneRaised([&UnchangedFile, &ModifiedFile, &NotCheckedOutFile, &Result]()
			{
				Result = USourceControlHelpers::RevertUnchanged({ UnchangedFile.Replace(TEXT("/"), FPlatformMisc::GetDefaultPathSeparator()), ModifiedFile, NotCheckedOutFile });
			});
			TestEqual(TEXT("Returns the unchanged file with forward slashes"), Result, TArray<FString>{ UnchangedFile });
			TestEqual(TEXT("Reverted the unchanged file"), Scoped.GetFake().LastRevertedFiles, TArray<FString>{ UnchangedFile });
			TestTrue(TEXT("Reverted softly"), Scoped.GetFake().bLastRevertWasSoft);
			TestTrue(TEXT("Asked for the modified state"), Scoped.GetFake().bLastUpdateStatusRequestedModifiedState);
		});

		It(TEXT("Reverts nothing and returns no files when every file is modified or not checked out"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString ModifiedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RevertUnchangedModified.txt"));
			FFakeSourceControlStateData Modified;
			Modified.bIsCheckedOut = true;
			Modified.bIsModified = true;
			Scoped.GetFake().SetStateFor(ModifiedFile, MoveTemp(Modified));

			TArray<FString> Result;
			ExpectNoneRaised([&ModifiedFile, &Result]()
			{
				Result = USourceControlHelpers::RevertUnchanged({ ModifiedFile });
			});
			TestEqual(TEXT("Returns no files"), Result.Num(), 0);
			TestEqual(TEXT("Reverted nothing"), Scoped.GetFake().NumReverts, 0);
		});

		It(TEXT("Raises with the provider's reason when the revert fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString UnchangedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RevertUnchangedClean.txt"));
			FFakeSourceControlStateData Unchanged;
			Unchanged.bIsCheckedOut = true;
			Scoped.GetFake().SetStateFor(UnchangedFile, MoveTemp(Unchanged));
			Scoped.GetFake().OperationsToFail = { FName("Revert") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("lock is held by another user")) };

			const FString Raised = CaptureRaisedErrors([&UnchangedFile]()
			{
				USourceControlHelpers::RevertUnchanged({ UnchangedFile });
			});
			TestTrue(TEXT("Raises that the revert failed"), Raised.Contains(TEXT("failed to revert the unchanged files")));
			TestTrue(TEXT("Raises the provider's reason"), Raised.Contains(TEXT("lock is held by another user")));
		});
	});

	Describe(TEXT("ResolveMine"), [this]()
	{
		It(TEXT("Raises when no files are given"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("at least one file required"), []()
			{
				USourceControlHelpers::ResolveMine({});
			});
			TestEqual(TEXT("Nothing resolved"), Scoped.GetFake().NumResolveMines, 0);
		});

		It(TEXT("Raises when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("source control is not enabled or available"), []()
			{
				USourceControlHelpers::ResolveMine({ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ResolveMineFile.txt")) });
			});
			TestEqual(TEXT("Nothing resolved"), Scoped.GetFake().NumResolveMines, 0);
		});

		It(TEXT("Resolves the given files and returns their absolute paths"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ResolveMineFile.txt"));
			TArray<FString> Result;
			ExpectNoneRaised([&File, &Result]()
			{
				Result = USourceControlHelpers::ResolveMine({ File.Replace(TEXT("/"), FPlatformMisc::GetDefaultPathSeparator()) });
			});
			TestEqual(TEXT("Resolved once"), Scoped.GetFake().NumResolveMines, 1);
			TestEqual(TEXT("Resolved the file"), Scoped.GetFake().LastResolvedMineFiles, TArray<FString>{ File });
			TestEqual(TEXT("Returns the resolved file with forward slashes"), Result, TArray<FString>{ File });
		});

		It(TEXT("Raises with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("ResolveMine") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("file is not conflicted")) };

			const FString Raised = CaptureRaisedErrors([]()
			{
				USourceControlHelpers::ResolveMine({ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ResolveMineFile.txt")) });
			});
			TestTrue(TEXT("Raises that the resolve failed"), Raised.Contains(TEXT("failed to resolve the files with the local version")));
			TestTrue(TEXT("Raises the provider's reason"), Raised.Contains(TEXT("file is not conflicted")));
		});

		It(TEXT("Raises without resolving when a loaded package of the files has unsaved changes"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			UPackage* DirtyPackage = CreatePackage(TEXT("/Game/SourceControlResolveMineTest/DirtyPackage"));
			DirtyPackage->SetDirtyFlag(true);
			ON_SCOPE_EXIT
			{
				DirtyPackage->SetDirtyFlag(false);
				DirtyPackage->MarkAsGarbage();
			};
			const FString File = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(DirtyPackage->GetName(), FPackageName::GetAssetPackageExtension()));

			const FString Raised = CaptureRaisedErrors([&File]()
			{
				USourceControlHelpers::ResolveMine({ File });
			});
			TestTrue(TEXT("Raises about unsaved changes"), Raised.Contains(TEXT("the operation would discard unsaved changes")));
			TestTrue(TEXT("Raises the package name"), Raised.Contains(DirtyPackage->GetName()));
			TestEqual(TEXT("Nothing resolved"), Scoped.GetFake().NumResolveMines, 0);
		});
	});

	Describe(TEXT("ResolveTheirs"), [this]()
	{
		It(TEXT("Raises when no files are given"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("at least one file required"), []()
			{
				USourceControlHelpers::ResolveTheirs({});
			});
			TestEqual(TEXT("Nothing resolved"), Scoped.GetFake().NumResolveTheirs, 0);
		});

		It(TEXT("Raises when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("source control is not enabled or available"), []()
			{
				USourceControlHelpers::ResolveTheirs({ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ResolveTheirsFile.txt")) });
			});
			TestEqual(TEXT("Nothing resolved"), Scoped.GetFake().NumResolveTheirs, 0);
		});

		It(TEXT("Resolves the given files and returns their absolute paths"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ResolveTheirsFile.txt"));
			TArray<FString> Result;
			ExpectNoneRaised([&File, &Result]()
			{
				Result = USourceControlHelpers::ResolveTheirs({ File.Replace(TEXT("/"), FPlatformMisc::GetDefaultPathSeparator()) });
			});
			TestEqual(TEXT("Resolved once"), Scoped.GetFake().NumResolveTheirs, 1);
			TestEqual(TEXT("Resolved the file"), Scoped.GetFake().LastResolvedTheirsFiles, TArray<FString>{ File });
			TestEqual(TEXT("Returns the resolved file with forward slashes"), Result, TArray<FString>{ File });
		});

		It(TEXT("Raises with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("ResolveTheirs") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("file is not conflicted")) };

			const FString Raised = CaptureRaisedErrors([]()
			{
				USourceControlHelpers::ResolveTheirs({ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ResolveTheirsFile.txt")) });
			});
			TestTrue(TEXT("Raises that the resolve failed"), Raised.Contains(TEXT("failed to resolve the files with the incoming version")));
			TestTrue(TEXT("Raises the provider's reason"), Raised.Contains(TEXT("file is not conflicted")));
		});

		It(TEXT("Raises without resolving when a loaded package of the files has unsaved changes"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			UPackage* DirtyPackage = CreatePackage(TEXT("/Game/SourceControlResolveTheirsTest/DirtyPackage"));
			DirtyPackage->SetDirtyFlag(true);
			ON_SCOPE_EXIT
			{
				DirtyPackage->SetDirtyFlag(false);
				DirtyPackage->MarkAsGarbage();
			};
			const FString File = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(DirtyPackage->GetName(), FPackageName::GetAssetPackageExtension()));

			const FString Raised = CaptureRaisedErrors([&File]()
			{
				USourceControlHelpers::ResolveTheirs({ File });
			});
			TestTrue(TEXT("Raises about unsaved changes"), Raised.Contains(TEXT("the operation would discard unsaved changes")));
			TestTrue(TEXT("Raises the package name"), Raised.Contains(DirtyPackage->GetName()));
			TestEqual(TEXT("Nothing resolved"), Scoped.GetFake().NumResolveTheirs, 0);
		});
	});

	Describe(TEXT("Delete"), [this]()
	{
		It(TEXT("Raises when no files are given"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("at least one file required"), []()
			{
				USourceControlHelpers::Delete({});
			});
			TestEqual(TEXT("Nothing deleted"), Scoped.GetFake().NumDeletes, 0);
		});

		It(TEXT("Raises when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("source control is not enabled or available"), []()
			{
				USourceControlHelpers::Delete({ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("DeleteFile.txt")) });
			});
			TestEqual(TEXT("Nothing deleted"), Scoped.GetFake().NumDeletes, 0);
		});

		It(TEXT("Deletes the given files and returns their absolute paths"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("DeleteFile.txt"));
			TArray<FString> Result;
			ExpectNoneRaised([&File, &Result]()
			{
				Result = USourceControlHelpers::Delete({ File.Replace(TEXT("/"), FPlatformMisc::GetDefaultPathSeparator()) });
			});
			TestEqual(TEXT("Deleted once"), Scoped.GetFake().NumDeletes, 1);
			TestEqual(TEXT("Deleted the file"), Scoped.GetFake().LastDeletedFiles, TArray<FString>{ File });
			TestEqual(TEXT("Returns the deleted file with forward slashes"), Result, TArray<FString>{ File });
		});

		It(TEXT("Raises with the provider's reason when the provider refuses"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("Delete") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("file not tracked")) };

			const FString Raised = CaptureRaisedErrors([]()
			{
				USourceControlHelpers::Delete({ FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("DeleteFile.txt")) });
			});
			TestTrue(TEXT("Raises that the delete failed"), Raised.Contains(TEXT("failed to delete the files")));
			TestTrue(TEXT("Raises the provider's reason"), Raised.Contains(TEXT("file not tracked")));
		});
	});

	Describe(TEXT("SwitchBranch"), [this]()
	{
		It(TEXT("Raises when the branch is empty"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("branch must not be empty"), []()
			{
				USourceControlHelpers::SwitchBranch(TEXT(""));
			});
			TestEqual(TEXT("Nothing switched"), Scoped.GetFake().NumBranchSwitches, 0);
		});

		It(TEXT("Raises when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("source control is not enabled or available"), []()
			{
				USourceControlHelpers::SwitchBranch(TEXT("Feature"));
			});
		});

		It(TEXT("Raises when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("repository directory does not exist"), []()
			{
				USourceControlHelpers::SwitchBranch(TEXT("Feature"), FPaths::ProjectSavedDir() / TEXT("NoSuchSwitchRepository"));
			});
			TestEqual(TEXT("Nothing switched"), Scoped.GetFake().NumBranchSwitches, 0);
		});

		It(TEXT("Raises without switching when the preview fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("BranchSwitchPreview") };
			ExpectRaised(TEXT("failed to preview the branch switch"), []()
			{
				USourceControlHelpers::SwitchBranch(TEXT("Feature"));
			});
			TestEqual(TEXT("Nothing switched"), Scoped.GetFake().NumBranchSwitches, 0);
		});

		It(TEXT("Switches the repository of the project and returns the affected files"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString AffectedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("SwitchAffected.txt"));
			Scoped.GetFake().BranchSwitchPreviewAffectedFiles = { AffectedFile.Replace(TEXT("/"), FPlatformMisc::GetDefaultPathSeparator()) };

			TArray<FString> Result;
			ExpectNoneRaised([&Result]()
			{
				Result = USourceControlHelpers::SwitchBranch(TEXT("Feature"));
			});
			TestEqual(TEXT("Returns the affected files with forward slashes"), Result, TArray<FString>{ AffectedFile });
			TestEqual(TEXT("Switched once"), Scoped.GetFake().NumBranchSwitches, 1);
			TestEqual(TEXT("Switched to the branch"), Scoped.GetFake().LastSwitchedBranch, FString(TEXT("Feature")));
			TestEqual(TEXT("Switched without files"), Scoped.GetFake().LastBranchSwitchFiles.Num(), 0);
		});

		It(TEXT("Switches the given repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());

			ExpectNoneRaised([]()
			{
				USourceControlHelpers::SwitchBranch(TEXT("Feature"), FPaths::ProjectDir());
			});
			TestEqual(TEXT("Switched the repository"), Scoped.GetFake().LastBranchSwitchFiles, TArray<FString>{ Repository });
		});

		It(TEXT("Raises with the provider's reason when the switch fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("BranchSwitch") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("pending changes")) };

			const FString Raised = CaptureRaisedErrors([]()
			{
				USourceControlHelpers::SwitchBranch(TEXT("Feature"));
			});
			TestTrue(TEXT("Raises that the switch failed"), Raised.Contains(TEXT("failed to switch the branch")));
			TestTrue(TEXT("Raises the provider's reason"), Raised.Contains(TEXT("pending changes")));
		});

		It(TEXT("Raises without switching when an affected loaded package has unsaved changes"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			UPackage* DirtyPackage = CreatePackage(TEXT("/Game/SourceControlSwitchTest/DirtyPackage"));
			DirtyPackage->SetDirtyFlag(true);
			ON_SCOPE_EXIT
			{
				DirtyPackage->SetDirtyFlag(false);
				DirtyPackage->MarkAsGarbage();
			};
			Scoped.GetFake().BranchSwitchPreviewAffectedFiles = {
				FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(DirtyPackage->GetName(), FPackageName::GetAssetPackageExtension()))
			};

			const FString Raised = CaptureRaisedErrors([]()
			{
				USourceControlHelpers::SwitchBranch(TEXT("Feature"));
			});
			TestTrue(TEXT("Raises about unsaved changes"), Raised.Contains(TEXT("the operation would discard unsaved changes")));
			TestTrue(TEXT("Raises the package name"), Raised.Contains(DirtyPackage->GetName()));
			TestEqual(TEXT("Nothing switched"), Scoped.GetFake().NumBranchSwitches, 0);
		});
	});

	Describe(TEXT("MergeBranch"), [this]()
	{
		It(TEXT("Raises when the branch is empty"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("branch must not be empty"), []()
			{
				USourceControlHelpers::MergeBranch(TEXT(""));
			});
			TestEqual(TEXT("Nothing merged"), Scoped.GetFake().NumBranchMerges, 0);
		});

		It(TEXT("Raises when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("source control is not enabled or available"), []()
			{
				USourceControlHelpers::MergeBranch(TEXT("Feature"));
			});
		});

		It(TEXT("Raises when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("repository directory does not exist"), []()
			{
				USourceControlHelpers::MergeBranch(TEXT("Feature"), FPaths::ProjectSavedDir() / TEXT("NoSuchMergeRepository"));
			});
			TestEqual(TEXT("Nothing merged"), Scoped.GetFake().NumBranchMerges, 0);
		});

		It(TEXT("Raises without merging when the preview fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("BranchMergePreview") };
			ExpectRaised(TEXT("failed to preview the branch merge"), []()
			{
				USourceControlHelpers::MergeBranch(TEXT("Feature"));
			});
			TestEqual(TEXT("Nothing merged"), Scoped.GetFake().NumBranchMerges, 0);
		});

		It(TEXT("Merges into the repository of the project and returns the affected files"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString AffectedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("MergeAffected.txt"));
			Scoped.GetFake().BranchMergePreviewAffectedFiles = { AffectedFile.Replace(TEXT("/"), FPlatformMisc::GetDefaultPathSeparator()) };

			TArray<FString> Result;
			ExpectNoneRaised([&Result]()
			{
				Result = USourceControlHelpers::MergeBranch(TEXT("Feature"));
			});
			TestEqual(TEXT("Returns the affected files with forward slashes"), Result, TArray<FString>{ AffectedFile });
			TestEqual(TEXT("Merged once"), Scoped.GetFake().NumBranchMerges, 1);
			TestEqual(TEXT("Merged the branch"), Scoped.GetFake().LastMergedBranch, FString(TEXT("Feature")));
			TestEqual(TEXT("Merged without files"), Scoped.GetFake().LastBranchMergeFiles.Num(), 0);
		});

		It(TEXT("Merges into the given repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());

			ExpectNoneRaised([]()
			{
				USourceControlHelpers::MergeBranch(TEXT("Feature"), FPaths::ProjectDir());
			});
			TestEqual(TEXT("Merged into the repository"), Scoped.GetFake().LastBranchMergeFiles, TArray<FString>{ Repository });
		});

		It(TEXT("Raises with the provider's reason when the merge fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().OperationsToFail = { FName("BranchMerge") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("unresolved conflicts")) };

			const FString Raised = CaptureRaisedErrors([]()
			{
				USourceControlHelpers::MergeBranch(TEXT("Feature"));
			});
			TestTrue(TEXT("Raises that the merge failed"), Raised.Contains(TEXT("failed to merge the branch")));
			TestTrue(TEXT("Raises the provider's reason"), Raised.Contains(TEXT("unresolved conflicts")));
		});

		It(TEXT("Raises without merging when an affected loaded package has unsaved changes"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			UPackage* DirtyPackage = CreatePackage(TEXT("/Game/SourceControlMergeTest/DirtyPackage"));
			DirtyPackage->SetDirtyFlag(true);
			ON_SCOPE_EXIT
			{
				DirtyPackage->SetDirtyFlag(false);
				DirtyPackage->MarkAsGarbage();
			};
			Scoped.GetFake().BranchMergePreviewAffectedFiles = {
				FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(DirtyPackage->GetName(), FPackageName::GetAssetPackageExtension()))
			};

			const FString Raised = CaptureRaisedErrors([]()
			{
				USourceControlHelpers::MergeBranch(TEXT("Feature"));
			});
			TestTrue(TEXT("Raises about unsaved changes"), Raised.Contains(TEXT("the operation would discard unsaved changes")));
			TestTrue(TEXT("Raises the package name"), Raised.Contains(DirtyPackage->GetName()));
			TestEqual(TEXT("Nothing merged"), Scoped.GetFake().NumBranchMerges, 0);
		});
	});

	Describe(TEXT("RestoreAsLatest"), [this]()
	{
		It(TEXT("Raises when the description is empty"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("description must not be empty"), []()
			{
				USourceControlHelpers::RestoreAsLatest(TEXT(""));
			});
			TestEqual(TEXT("Nothing restored"), Scoped.GetFake().NumRestores, 0);
		});

		It(TEXT("Raises when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			ExpectRaised(TEXT("source control is not enabled or available"), []()
			{
				USourceControlHelpers::RestoreAsLatest(TEXT("desc"));
			});
		});

		It(TEXT("Raises when the repository directory does not exist"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectRaised(TEXT("repository directory does not exist"), []()
			{
				USourceControlHelpers::RestoreAsLatest(TEXT("desc"), FPaths::ProjectSavedDir() / TEXT("NoSuchRestoreRepository"));
			});
			TestEqual(TEXT("Nothing restored"), Scoped.GetFake().NumRestores, 0);
		});

		It(TEXT("Restores on the project directory when given no repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			ExpectNoneRaised([]()
			{
				USourceControlHelpers::RestoreAsLatest(TEXT("desc"));
			});
			TestEqual(TEXT("Restored once"), Scoped.GetFake().NumRestores, 1);
			TestEqual(TEXT("Restored with the description"), Scoped.GetFake().LastRestoreDescription, FString(TEXT("desc")));
			TestEqual(TEXT("Restored on the project directory"), Scoped.GetFake().LastRestoreFiles,
				TArray<FString>{ FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()) });
		});

		It(TEXT("Restores on the given repository"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString Repository = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
			ExpectNoneRaised([]()
			{
				USourceControlHelpers::RestoreAsLatest(TEXT("desc"), FPaths::ProjectSavedDir());
			});
			TestEqual(TEXT("Restored on the repository"), Scoped.GetFake().LastRestoreFiles, TArray<FString>{ Repository });
		});

		It(TEXT("Raises with the provider's reason and the files checked out by other users when the restore fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString LockedFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("RestoreLocked.uasset"));
			Scoped.GetFake().OperationsToFail = { FName("Restore") };
			Scoped.GetFake().FailureErrorMessages = { FText::FromString(TEXT("locked files")) };
			Scoped.GetFake().RestoreCheckedOutFiles = { LockedFile };

			const FString Raised = CaptureRaisedErrors([]()
			{
				USourceControlHelpers::RestoreAsLatest(TEXT("desc"));
			});
			TestTrue(TEXT("Raises that the restore failed"), Raised.Contains(TEXT("failed to restore the revision as latest")));
			TestTrue(TEXT("Raises the provider's reason"), Raised.Contains(TEXT("locked files")));
			TestTrue(TEXT("Raises the files checked out by other users"), Raised.Contains(LockedFile));
		});
	});

	Describe(TEXT("LoadAssetRevision"), [this]()
	{
		It(TEXT("Errors on empty AssetPath"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::LoadAssetRevision(TEXT(""), TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions missing asset"), Result->Error.Contains(TEXT("asset does not exist")));
		});

		It(TEXT("Errors on a nonexistent asset path"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(
				USourceControlHelpers::LoadAssetRevision(TEXT("/Game/DoesNotExist/NoSuchAsset"), TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions missing asset"), Result->Error.Contains(TEXT("asset does not exist")));
		});

		It(TEXT("Errors when source control is unavailable"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::LoadAssetRevision(TestAssetPath, TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"), Result->Error.Contains(TEXT("source control")));
		});

		It(TEXT("Errors when async dispatch fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bAsyncDispatchFails = true;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::LoadAssetRevision(TestAssetPath, TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the history query failure"), Result->Error.Contains(TEXT("failed to query source control history")));
		});

		It(TEXT("Errors when the async operation fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bAsyncOperationFails = true;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::LoadAssetRevision(TestAssetPath, TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions query failure"),
				Result->Error.Contains(TEXT("failed to query source control history")));
		});

		It(TEXT("Fails once when the provider fails the operation and also fails the dispatch"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bAsyncOperationFailsAndDispatchFails = true;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::LoadAssetRevision(TestAssetPath));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions query failure"),
				Result->Error.Contains(TEXT("failed to query source control history")));
		});

		It(TEXT("Errors when the file has no history"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::LoadAssetRevision(TestAssetPath, TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions no checked-in version"), Result->Error.Contains(TEXT("no checked-in version")));
		});

		It(TEXT("Includes the provider's error messages when the async operation fails"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bAsyncOperationFails = true;
			Scoped.GetFake().FailureErrorMessages = { INVTEXT("p4 says no") };
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::LoadAssetRevision(TestAssetPath, TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error includes the provider's message"), Result->Error.Contains(TEXT("p4 says no")));
		});

		It(TEXT("Errors when the requested revision is not in history"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			const FString LocalPath = USourceControlHelpers::PackageFilename(TestAssetPath);
			if (!TestFalse(TEXT("PackageFilename resolves the asset path"), LocalPath.IsEmpty()))
			{
				return;
			}
			FFakeSourceControlStateData StateData;
			StateData.History.Add({ FString(), TEXT("2") });
			StateData.History.Add({ FString(), TEXT("1") });
			Scoped.GetFake().SetStateFor(LocalPath, MoveTemp(StateData));
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::LoadAssetRevision(TestAssetPath, TEXT("99")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions revision '99'"), Result->Error.Contains(TEXT("revision '99' not found")));
		});

		It(TEXT("Returns the loaded asset's path on success"), [this]()
		{
			// The fake cannot produce revision bytes, so its Get() points at the asset's own file on disk,
			// which USourceControlHelpers::LoadPackageForDiff loads as a normal package.
			FScopedFakeSourceControl Scoped;
			const FString LocalPath = USourceControlHelpers::PackageFilename(TestAssetPath);
			if (!TestFalse(TEXT("PackageFilename resolves the asset path"), LocalPath.IsEmpty()))
			{
				return;
			}

			FFakeSourceControlStateData StateData;
			FFakeAssetRevisionData Revision;
			Revision.Revision = TEXT("1");
			Revision.MockGetFilePath = LocalPath;
			StateData.History.Add(MoveTemp(Revision));
			Scoped.GetFake().SetStateFor(LocalPath, MoveTemp(StateData));

			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::LoadAssetRevision(TestAssetPath, TEXT("")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestTrue(TEXT("Value names the loaded asset"), Result->Value.Contains(TestAssetPath));
		});
	});

	Describe(TEXT("SubmitChangelist"), [this]()
	{
		// The editor may already have a real Submit Tool bound to the submit override. Swap in
		// the test's delegate (or none) for each test and restore the original afterwards.
		BeforeEach([this]()
		{
			SavedSubmitOverride = ISourceControlModule::GetSubmitOverrides().SubmitOverrideDelegate;
			ISourceControlModule::GetSubmitOverrides().SubmitOverrideDelegate.Unbind();
			SubmitOverrideCalls.Reset();
			SubmitOverrideReply = FSubmitOverrideReply::Handled;
			ValidationScope = MakeUnique<FScopedFakeChangelistValidation>(EDataValidationResult::Valid);
		});

		AfterEach([this]()
		{
			ValidationScope.Reset();
			ISourceControlModule::GetSubmitOverrides().SubmitOverrideDelegate = SavedSubmitOverride;
		});

		auto BindSubmitOverride = [this]()
		{
			ISourceControlModule::GetSubmitOverrides().SubmitOverrideDelegate.BindLambda(
				[this](const SSubmitOverrideParameters& Parameters)
				{
					SubmitOverrideCalls.Add(Parameters);
					return SubmitOverrideReply;
				});
		};

		It(TEXT("Errors when source control is unavailable"), [this, BindSubmitOverride]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().bIsEnabled = false;
			BindSubmitOverride();
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions source control"),
				Result->Error.Contains(TEXT("source control is not enabled or available")));
			TestEqual(TEXT("Submit override not called"), SubmitOverrideCalls.Num(), 0);
		});

		It(TEXT("Errors when the changelist does not exist"), [this, BindSubmitOverride]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			BindSubmitOverride();
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions missing changelist"), Result->Error.Contains(TEXT("changelist does not exist")));
			TestEqual(TEXT("Submit override not called"), SubmitOverrideCalls.Num(), 0);
		});

		It(TEXT("Errors when the changelists cannot be refreshed"), [this, BindSubmitOverride]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			Scoped.GetFake().bSyncOperationFails = true;
			BindSubmitOverride();
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the refresh"),
				Result->Error.Contains(TEXT("failed to refresh the pending changelists")));
			TestEqual(TEXT("Submit override not called"), SubmitOverrideCalls.Num(), 0);
		});

		It(TEXT("Errors when the changelist has no files"), [this, BindSubmitOverride]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			FFakeChangelistData Data{ TEXT("111"), TEXT("desc") };
			Data.NumFiles = 0;
			Scoped.GetFake().AddChangelist(MoveTemp(Data));
			BindSubmitOverride();
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions no files"), Result->Error.Contains(TEXT("no files to submit")));
			TestEqual(TEXT("Submit override not called"), SubmitOverrideCalls.Num(), 0);
		});

		It(TEXT("Errors when no validator is registered"), [this, BindSubmitOverride]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			BindSubmitOverride();
			ValidationScope.Reset();
			FScopedFakeChangelistValidation NoValidation;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions the missing validator"), Result->Error.Contains(TEXT("no changelist validator is registered")));
			TestEqual(TEXT("Submit override not called"), SubmitOverrideCalls.Num(), 0);
		});

		It(TEXT("Errors when the submit override reports an error"), [this, BindSubmitOverride]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			SubmitOverrideReply = FSubmitOverrideReply::Error;
			BindSubmitOverride();
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions failure to start"), Result->Error.Contains(TEXT("failed to start")));
			TestEqual(TEXT("Nothing submitted"), Scoped.GetFake().LastSubmittedChangelistId, FString());
		});

		It(TEXT("Passes the changelist and its description to the submit override"), [this, BindSubmitOverride]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("Fix the thing") });
			BindSubmitOverride();
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestTrue(TEXT("Reports the changelist is not yet submitted"), Result->Value.Contains(TEXT("not submitted yet")));
			TestEqual(TEXT("Not submitted directly"), Scoped.GetFake().LastSubmittedChangelistId, FString());
			if (!TestEqual(TEXT("Submit override called once"), SubmitOverrideCalls.Num(), 1))
			{
				return;
			}
			const SSubmitOverrideParameters& Parameters = SubmitOverrideCalls[0];
			TestEqual(TEXT("Description"), Parameters.Description, FString(TEXT("Fix the thing")));
			if (TestTrue(TEXT("Submits by changelist identifier"), Parameters.ToSubmit.HasSubtype<FString>()))
			{
				TestEqual(TEXT("Identifier"), Parameters.ToSubmit.GetSubtype<FString>(), FString(TEXT("111")));
			}
		});

		It(TEXT("Submits directly when no submit override is registered"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("Fix the thing") });
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestTrue(TEXT("Reports the changelist as submitted"), Result->Value.Contains(TEXT("Submitted changelist 111")));
			TestEqual(TEXT("Submitted changelist"), Scoped.GetFake().LastSubmittedChangelistId, FString(TEXT("111")));
			TestTrue(TEXT("Submitted description starts with the changelist description"), Scoped.GetFake().LastSubmittedDescription.StartsWith(TEXT("Fix the thing")));
		});

		It(TEXT("Submits directly when the submit override does not support the provider"), [this, BindSubmitOverride]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("Fix the thing") });
			SubmitOverrideReply = FSubmitOverrideReply::ProviderNotSupported;
			BindSubmitOverride();
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestEqual(TEXT("No error"), Result->Error, FString());
			TestEqual(TEXT("Submit override was tried"), SubmitOverrideCalls.Num(), 1);
			TestEqual(TEXT("Submitted changelist"), Scoped.GetFake().LastSubmittedChangelistId, FString(TEXT("111")));
		});

		It(TEXT("Errors on a direct submit when the changelist has no description"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("") });
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions description"), Result->Error.Contains(TEXT("has no description")));
			TestEqual(TEXT("Nothing submitted"), Scoped.GetFake().LastSubmittedChangelistId, FString());
		});

		It(TEXT("Errors with the validation errors and does not call the submit override when validation fails"), [this, BindSubmitOverride]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			BindSubmitOverride();
			ValidationScope.Reset();
			ValidationScope = MakeUnique<FScopedFakeChangelistValidation>(
				EDataValidationResult::Invalid, TArray<FText>{ FText::FromString(ValidatorErrorText) });
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error says validation failed"), Result->Error.Contains(TEXT("did not pass validation")));
			TestTrue(TEXT("Error includes the validator's message"), Result->Error.Contains(ValidatorErrorText));
			TestEqual(TEXT("Submit override not called"), SubmitOverrideCalls.Num(), 0);
			TestEqual(TEXT("Nothing submitted"), Scoped.GetFake().LastSubmittedChangelistId, FString());
		});

		It(TEXT("Errors with the validation errors and does not submit directly when validation fails"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			ValidationScope.Reset();
			ValidationScope = MakeUnique<FScopedFakeChangelistValidation>(
				EDataValidationResult::Invalid, TArray<FText>{ FText::FromString(ValidatorErrorText) });
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error says validation failed"), Result->Error.Contains(TEXT("did not pass validation")));
			TestTrue(TEXT("Error includes the validator's message"), Result->Error.Contains(ValidatorErrorText));
			TestEqual(TEXT("Nothing submitted"), Scoped.GetFake().LastSubmittedChangelistId, FString());
		});

		It(TEXT("Includes the provider's error messages when a direct submit fails"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			Scoped.GetFake().bAsyncOperationFails = true;
			Scoped.GetFake().FailureErrorMessages = { INVTEXT("p4 says no"), INVTEXT("resolve required") };
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions submit failure"), Result->Error.Contains(TEXT("failed to submit")));
			TestTrue(TEXT("Error includes the first provider message"), Result->Error.Contains(TEXT("p4 says no")));
			TestTrue(TEXT("Error includes the second provider message"), Result->Error.Contains(TEXT("resolve required")));
		});

		It(TEXT("Errors on a direct submit when async dispatch fails"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			Scoped.GetFake().bAsyncDispatchFails = true;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions submit failure"), Result->Error.Contains(TEXT("failed to submit")));
		});

		It(TEXT("Fails once when the provider fails the check-in and also fails the dispatch"), [this]()
		{
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			Scoped.GetFake().bAsyncOperationFailsAndDispatchFails = true;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions submit failure"), Result->Error.Contains(TEXT("failed to submit")));
		});

		It(TEXT("Errors on a direct submit when the check-in fails"), [this]()
		{
			if (!IsAssetRegistryIdle())
			{
				return;
			}
			FScopedFakeSourceControl Scoped;
			Scoped.GetFake().AddChangelist({ TEXT("111"), TEXT("desc") });
			Scoped.GetFake().bAsyncOperationFails = true;
			TStrongObjectPtr<UAsyncFunctionResultString> Result(USourceControlHelpers::SubmitChangelist(TEXT("111")));
			TestTrue(TEXT("Completed"), Result->bIsComplete);
			TestTrue(TEXT("Error mentions submit failure"), Result->Error.Contains(TEXT("failed to submit")));
			TestEqual(TEXT("Nothing submitted"), Scoped.GetFake().LastSubmittedChangelistId, FString());
		});
	});
#endif
}

#endif  // WITH_DEV_AUTOMATION_TESTS
