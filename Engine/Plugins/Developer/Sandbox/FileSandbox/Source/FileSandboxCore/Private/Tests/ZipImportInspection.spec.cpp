// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "Containers/StringConv.h"
#include "FileUtilities/ZipArchiveReader.h"
#include "FileUtilities/ZipArchiveWriter.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/DateTime.h"
#include "Misc/Paths.h"
#include "Utils/ZipTransferUtils.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace UE::FileSandboxCore
{
namespace ZipImportInspectionTests
{
static FString GetTestDirectory()
{
	return FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("FileSandboxZipImportInspection"));
}

/** Writes a zip whose entries are InEntryNames, each containing an empty JSON object, and returns its path. */
static FString WriteTestZip(const FString& InZipName, TConstArrayView<FString> InEntryNames)
{
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
	PlatformFile.CreateDirectoryTree(*GetTestDirectory());

	const FString ZipPath = FPaths::Combine(GetTestDirectory(), InZipName + TEXT(".zip"));
	IFileHandle* ZipFile = PlatformFile.OpenWrite(*ZipPath);
	if (!ZipFile)
	{
		return ZipPath;
	}

	const FTCHARToUTF8 Content(TEXT("{}"));
	const TConstArrayView<uint8> ContentBytes(reinterpret_cast<const uint8*>(Content.Get()), Content.Length());

	// FZipArchiveWriter takes ownership of ZipFile and writes the archive when destroyed.
	FZipArchiveWriter Writer(ZipFile);
	for (const FString& EntryName : InEntryNames)
	{
		Writer.AddFile(EntryName, ContentBytes, FDateTime::Now());
	}
	return ZipPath;
}
}

BEGIN_DEFINE_SPEC(FZipImportInspectionSpec, "Plugins.FileSandboxCore.ZipImportInspection", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
	void TestInspection(const FString& InZipName, TConstArrayView<FString> InEntryNames, bool bInExpectValid);
END_DEFINE_SPEC(FZipImportInspectionSpec);

void FZipImportInspectionSpec::TestInspection(const FString& InZipName, TConstArrayView<FString> InEntryNames, bool bInExpectValid)
{
	const FString ZipPath = ZipImportInspectionTests::WriteTestZip(InZipName, InEntryNames);
	const TOptional<ZipUtils::FImportInspectionResult> Inspection = ZipUtils::InspectFileForImport(ZipPath);
	if (TestTrue(TEXT("Zip can be opened"), Inspection.IsSet()))
	{
		TestEqual(TEXT("IsValid"), Inspection->IsValid(), bInExpectValid);
	}
}

void FZipImportInspectionSpec::Define()
{
	AfterEach([]
	{
		FPlatformFileManager::Get().GetPlatformFile().DeleteDirectoryRecursively(*ZipImportInspectionTests::GetTestDirectory());
	});

	It("accepts a sandbox contained in a single root directory", [this]
	{
		TestInspection(TEXT("Valid"), { TEXT("MySandbox/manifest.json"), TEXT("MySandbox/metadata.json"), TEXT("MySandbox/Game/Foo.uasset") }, true);
	});

	It("rejects a root directory that refers to the parent directory", [this]
	{
		TestInspection(TEXT("ParentRoot"), { TEXT("../manifest.json"), TEXT("../metadata.json"), TEXT("../PipInstall/Lib/site-packages/Foo.pth") }, false);
	});

	It("rejects a root directory that refers to the current directory", [this]
	{
		TestInspection(TEXT("CurrentRoot"), { TEXT("./manifest.json"), TEXT("./metadata.json") }, false);
	});

	It("rejects a root directory that Windows would resolve to the parent directory", [this]
	{
		TestInspection(TEXT("TrailingDotRoot"), { TEXT(".. /manifest.json"), TEXT(".. /metadata.json") }, false);
	});

	It("rejects a root directory that is a drive", [this]
	{
		TestInspection(TEXT("DriveRoot"), { TEXT("C:/manifest.json"), TEXT("C:/metadata.json") }, false);
	});

	It("rejects entries that escape the sandbox directory", [this]
	{
		TestInspection(TEXT("EscapingEntry"), { TEXT("MySandbox/manifest.json"), TEXT("MySandbox/metadata.json"), TEXT("MySandbox/../../Outside.txt") }, false);
	});
}
}
#endif
