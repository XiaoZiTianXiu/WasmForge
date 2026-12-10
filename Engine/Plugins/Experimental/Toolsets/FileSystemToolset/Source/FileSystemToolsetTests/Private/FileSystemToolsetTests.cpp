// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "FileSystemToolset.h"
#include "FileSystemToolsetUtils.h"
#include "FileSystemToolsetTestPermissionProvider.h"
#include "Async/TaskGraphInterfaces.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetRegistry/ToolsetPermissionProvider.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#if WITH_EDITOR
#include "IAssetTools.h"
#include "PropertyPermissionList.h"
#include "Settings/ContentBrowserSettings.h"
#include "ToolsetRegistry/ToolsetLibrary.h"
#endif

#if PLATFORM_UNIX || PLATFORM_MAC
#include <unistd.h>
#endif

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::FileSystemToolset::Tests
{
	const auto TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority;

	static bool WaitForAsyncCompletion(FAutomationTestBase& Test, UAsyncFunctionResult* Result)
	{
		if (!Test.TestNotNull(TEXT("Async result"), Result))
		{
			return false;
		}
		const double Deadline = FPlatformTime::Seconds() + 10.0;
		while (!Result->bIsComplete && FPlatformTime::Seconds() < Deadline)
		{
			FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
			FPlatformProcess::SleepNoStats(0.001f);
		}
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		return Test.TestTrue(TEXT("Async result completed"), Result->bIsComplete);
	}

	static FFileSystemTextReadResult ReadTextFile(FAutomationTestBase& Test, const FString& Path, int32 FirstLine = 1, int32 MaximumLines = UE::FileSystemToolset::Private::DefaultReadLineCount)
	{
		TStrongObjectPtr<UToolCallAsyncResultFileSystemTextRead> Result(UFileSystemToolset::ReadTextFile(Path, FirstLine, MaximumLines));
		return WaitForAsyncCompletion(Test, Result.Get()) ? Result->Value : FFileSystemTextReadResult();
	}

	static FString ReadTextFileContents(FAutomationTestBase& Test, const FString& Path)
	{
		return ReadTextFile(Test, Path).Contents;
	}

	static FFileSystemDirectoryListResult ListDirectory(FAutomationTestBase& Test, const FString& Path, int32 FirstEntry = 1, int32 MaximumEntries = UE::FileSystemToolset::Private::DefaultListedEntryCount)
	{
		TStrongObjectPtr<UToolCallAsyncResultFileSystemDirectoryList> Result(UFileSystemToolset::ListDirectory(Path, FirstEntry, MaximumEntries));
		return WaitForAsyncCompletion(Test, Result.Get()) ? Result->Value : FFileSystemDirectoryListResult();
	}

	static TArray<FFileSystemEntry> ListDirectoryEntries(FAutomationTestBase& Test, const FString& Path)
	{
		return ListDirectory(Test, Path).Entries;
	}

	static bool CreateDirectoryLink(const FString& Target, const FString& Link)
	{
#if PLATFORM_WINDOWS
		int32 ReturnCode = 0;
		FString StandardOutput;
		FString StandardError;
		const FString Arguments = FString::Printf(TEXT("/c mklink /J \"%s\" \"%s\""), *Link, *Target);
		return FPlatformProcess::ExecProcess(TEXT("cmd.exe"), *Arguments, &ReturnCode, &StandardOutput, &StandardError) && ReturnCode == 0;
#elif PLATFORM_UNIX || PLATFORM_MAC
		return symlink(TCHAR_TO_UTF8(*Target), TCHAR_TO_UTF8(*Link)) == 0;
#else
		return false;
#endif
	}

#if PLATFORM_UNIX || PLATFORM_MAC
	static bool CreateFileLink(const FString& Target, const FString& Link)
	{
		return symlink(TCHAR_TO_UTF8(*Target), TCHAR_TO_UTF8(*Link)) == 0;
	}
#endif
}

BEGIN_DEFINE_SPEC(FFileSystemToolsetSpec, "AIAssistant.Toolsets.FileSystemToolset", UE::FileSystemToolset::Tests::TestFlags)
	FString TemporaryDirectory;
END_DEFINE_SPEC(FFileSystemToolsetSpec)

void FFileSystemToolsetSpec::Define()
{
	BeforeEach([this]()
	{
		TemporaryDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), FGuid::NewGuid().ToString()));
		TestTrue(TEXT("Temporary directory created"), IFileManager::Get().MakeDirectory(*TemporaryDirectory, true));
	});
	AfterEach([this]()
	{
		IFileManager::Get().DeleteDirectory(*TemporaryDirectory, false, true);
		TemporaryDirectory.Reset();
	});

	It("Returns native path errors without raising script exceptions.", [this]()
	{
		for (const FString& Path : TArray<FString>{TEXT(""), TEXT("file://relative.txt"), TEXT("/Saved/../outside.txt")})
		{
			FString FullPath;
			FString Error;
			UE::ToolsetRegistry::FToolCallExceptionHandler Exceptions;
			Exceptions.CaptureErrorsIn([this, &Path, &FullPath, &Error]()
			{
				TestFalse(TEXT("Invalid path rejected"), UE::FileSystemToolset::TryResolvePath(Path, false, FullPath, Error));
			});
			TestTrue(TEXT("No script exception raised"), Exceptions.GetException().IsEmpty());
			TestTrue(TEXT("Filesystem error returned"), Error.StartsWith(TEXT("FileSystemToolset: ")));
		}
	});

	It("Resolves native paths through the public API and clears stale errors.", [this]()
	{
		UE::FileSystemToolset::FScopedWorkingDirectory Scope(TemporaryDirectory);
		FString FullPath;
		FString Error = TEXT("Previous failure");
		TestTrue(TEXT("Relative path resolved"), UE::FileSystemToolset::TryResolvePath(TEXT("missing.txt"), false, FullPath, Error));
		TestTrue(TEXT("Caller directory used"), FPaths::IsSamePath(FullPath, TemporaryDirectory / TEXT("missing.txt")));
		TestTrue(TEXT("Error cleared"), Error.IsEmpty());
		TestFalse(TEXT("Resolution does not create files"), IFileManager::Get().FileExists(*FullPath));
	});

	It("Returns file errors through registry dispatch.", [this]()
	{
		UE::ToolsetRegistry::FToolsetRegistry* GlobalRegistry = UE::ToolsetRegistry::FToolsetRegistry::Get();
		TSharedPtr<UE::ToolsetRegistry::FToolset> FileSystemToolset = GlobalRegistry ? GlobalRegistry->Find(TEXT("FileSystemToolset.FileSystemToolset")) : nullptr;
		if (!TestTrue(TEXT("File system toolset registered"), FileSystemToolset.IsValid()))
		{
			return;
		}
		TSharedRef<UE::ToolsetRegistry::FToolsetRegistry> Registry = UE::ToolsetRegistry::FToolsetRegistry::Create();
		Registry->RegisterToolset(FileSystemToolset);
		const TValueOrError<FString, FString> Result = Registry->ExecuteTool(TEXT("FileSystemToolset.FileSystemToolset.ReadTextFile"), TEXT(R"json({"Path":""})json")).Get();
		TestTrue(TEXT("Tool call failed"), Result.HasError());
		const TValueOrError<FString, FString> ResolveResult = Registry->ExecuteTool(TEXT("FileSystemToolset.FileSystemToolset.ResolvePath"), TEXT(R"json({"Path":""})json")).Get();
		TestTrue(TEXT("ResolvePath call failed"), ResolveResult.HasError());
	});

	It("Lists directory entries.", [this]()
	{
		const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Example.txt"));
		UFileSystemToolset::WriteTextFile(FilePath, TEXT("text"), false);
		const TArray<FFileSystemEntry> Entries = UE::FileSystemToolset::Tests::ListDirectoryEntries(*this, *TemporaryDirectory);
		TestEqual(TEXT("Entry count"), Entries.Num(), 1);
		if (Entries.Num() == 1)
		{
			TestEqual(TEXT("Entry name"), Entries[0].Name, FString(TEXT("Example.txt")));
			TestFalse(TEXT("Entry is a file"), Entries[0].bIsDirectory);
			TestEqual(TEXT("Entry size"), Entries[0].Size, int64(4));
			TestTrue(TEXT("Native path form"), FPaths::IsSamePath(Entries[0].Path, FilePath));
		}
	});

	It("Exposes consistent tool parameter names and defaults.", [this]()
	{
		const UFunction* ReadTextFunction = UFileSystemToolset::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, ReadTextFile));
		const UFunction* ListDirectoryFunction = UFileSystemToolset::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, ListDirectory));
		const UFunction* DownloadFunction = UFileSystemToolset::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, DownloadUrl));
		const UFunction* EditTextByAnchorFunction = UFileSystemToolset::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, EditTextByAnchor));
		const UFunction* EditTextByLineRangeFunction = UFileSystemToolset::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, EditTextByLineRange));
		if (!TestNotNull(TEXT("ReadTextFile function"), ReadTextFunction) || !TestNotNull(TEXT("ListDirectory function"), ListDirectoryFunction) || !TestNotNull(TEXT("DownloadUrl function"), DownloadFunction) || !TestNotNull(TEXT("EditTextByAnchor function"), EditTextByAnchorFunction) || !TestNotNull(TEXT("EditTextByLineRange function"), EditTextByLineRangeFunction))
		{
			return;
		}
		TestEqual(TEXT("ReadTextFile default"), ReadTextFunction->GetMetaData(TEXT("CPP_Default_MaximumLines")), FString::FromInt(UE::FileSystemToolset::Private::DefaultReadLineCount));
		TestEqual(TEXT("ListDirectory default"), ListDirectoryFunction->GetMetaData(TEXT("CPP_Default_MaximumEntries")), FString::FromInt(UE::FileSystemToolset::Private::DefaultListedEntryCount));
		const FProperty* MaximumLinesProperty = ReadTextFunction->FindPropertyByName(TEXT("MaximumLines"));
		const FProperty* MaximumEntriesProperty = ListDirectoryFunction->FindPropertyByName(TEXT("MaximumEntries"));
		if (TestNotNull(TEXT("MaximumLines parameter"), MaximumLinesProperty))
		{
			TestEqual(TEXT("MaximumLines ClampMax"), MaximumLinesProperty->GetMetaData(TEXT("ClampMax")), FString::FromInt(UE::FileSystemToolset::Private::MaximumReadLineCount));
		}
		if (TestNotNull(TEXT("MaximumEntries parameter"), MaximumEntriesProperty))
		{
			TestEqual(TEXT("MaximumEntries ClampMax"), MaximumEntriesProperty->GetMetaData(TEXT("ClampMax")), FString::FromInt(UE::FileSystemToolset::Private::MaximumListedEntryCount));
		}
		TestNotNull(TEXT("DestinationPath parameter"), DownloadFunction->FindPropertyByName(TEXT("DestinationPath")));
		TestNotNull(TEXT("DownloadUrl bOverwrite parameter"), DownloadFunction->FindPropertyByName(TEXT("bOverwrite")));
		TestNotNull(TEXT("EditTextByAnchor NewText parameter"), EditTextByAnchorFunction->FindPropertyByName(TEXT("NewText")));
		TestNotNull(TEXT("EditTextByAnchor EditMode parameter"), EditTextByAnchorFunction->FindPropertyByName(TEXT("EditMode")));
		TestNotNull(TEXT("EditTextByLineRange NewText parameter"), EditTextByLineRangeFunction->FindPropertyByName(TEXT("NewText")));
		TestNotNull(TEXT("EditTextByLineRange EditMode parameter"), EditTextByLineRangeFunction->FindPropertyByName(TEXT("EditMode")));
	});

	It("Exposes the expected access mode for every tool.", [this]()
	{
		auto TestAccessMode = [this](FName FunctionName, EToolAccessMode ExpectedAccessMode)
		{
			const UFunction* Function = UFileSystemToolset::StaticClass()->FindFunctionByName(FunctionName);
			if (TestNotNull(*FString::Printf(TEXT("%s function"), *FunctionName.ToString()), Function))
			{
				TestEqual(*FString::Printf(TEXT("%s access mode"), *FunctionName.ToString()), UToolsetDefinition::GetFunctionAccessMode(Function), ExpectedAccessMode);
			}
		};
		TestAccessMode(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, ReadTextFile), EToolAccessMode::Read);
		TestAccessMode(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, ListDirectory), EToolAccessMode::Read);
		TestAccessMode(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, ResolvePath), EToolAccessMode::Read);
		TestAccessMode(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, WriteTextFile), EToolAccessMode::Write);
		TestAccessMode(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, DownloadUrl), EToolAccessMode::Write);
		TestAccessMode(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, EditTextByAnchor), EToolAccessMode::Write);
		TestAccessMode(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, EditTextByLineRange), EToolAccessMode::Write);
		TestAccessMode(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, DeleteFile), EToolAccessMode::Write);
		TestAccessMode(GET_FUNCTION_NAME_CHECKED(UFileSystemToolset, CreateDirectory), EToolAccessMode::Write);
	});

	Describe("Restricted mode", [this]()
	{
		It("Hides the whole toolset only for restricted providers.", [this]()
		{
			const UFileSystemToolset* Definition = GetDefault<UFileSystemToolset>();
			const TStrongObjectPtr<UFileSystemToolsetTestPermissionProvider> Provider(
				NewObject<UFileSystemToolsetTestPermissionProvider>());
			TestFalse(TEXT("Unrestricted provider keeps the toolset"), IToolsetProvider::Execute_IsToolsetHidden(Definition, Provider.Get()));
			Provider->bRestricted = true;
			TestTrue(TEXT("Restricted provider hides the toolset"), IToolsetProvider::Execute_IsToolsetHidden(Definition, Provider.Get()));
			Provider->bRestricted = false;
			TestFalse(TEXT("Leaving restricted mode restores the toolset"), IToolsetProvider::Execute_IsToolsetHidden(Definition, Provider.Get()));
		});

		It("Removes tools from schemas and rejects registry calls until restrictions are removed.", [this]()
		{
			UE::ToolsetRegistry::FToolsetRegistry* GlobalRegistry = UE::ToolsetRegistry::FToolsetRegistry::Get();
			TSharedPtr<UE::ToolsetRegistry::FToolset> Toolset = GlobalRegistry ? GlobalRegistry->Find(TEXT("FileSystemToolset.FileSystemToolset")) : nullptr;
			if (!TestTrue(TEXT("File system toolset registered"), Toolset.IsValid()))
			{
				return;
			}
			const TArray<FString> OriginalToolNames = Toolset->GetJsonSchema().ListToolNames();
			if (!TestFalse(TEXT("Unrestricted schema contains tools"), OriginalToolNames.IsEmpty()))
			{
				return;
			}
			TSharedRef<UE::ToolsetRegistry::FToolsetRegistry> Registry = UE::ToolsetRegistry::FToolsetRegistry::Create();
			Registry->RegisterToolset(Toolset);
			const TStrongObjectPtr<UFileSystemToolsetTestPermissionProvider> Provider(
				NewObject<UFileSystemToolsetTestPermissionProvider>());
			{
				GlobalRegistry->RegisterToolsetPermissionProvider(Provider.Get());
				ON_SCOPE_EXIT
				{
					GlobalRegistry->UnregisterToolsetPermissionProvider(Provider.Get());
				};
				TestTrue(TEXT("Unrestricted provider preserves the schema"), Toolset->GetJsonSchema().ListToolNames() == OriginalToolNames);
				Provider->bRestricted = true;
				TestTrue(TEXT("Restricted schema has no tools"), Toolset->GetJsonSchema().ListToolNames().IsEmpty());
				for (const FString& FullToolName : OriginalToolNames)
				{
					const TValueOrError<FString, FString> Result = Registry->ExecuteTool(FullToolName, TEXT("{}")).Get();
					if (TestTrue(*FString::Printf(TEXT("%s is rejected"), *FullToolName), Result.HasError()))
					{
						const FString ToolName = FullToolName.RightChop(FullToolName.Find(TEXT("."), ESearchCase::CaseSensitive, ESearchDir::FromEnd) + 1);
						TestEqual(TEXT("Hidden tool behaves like an unknown tool"), Result.GetError(), FString::Printf(TEXT("Unknown tool %s"), *ToolName));
					}
				}
				Provider->bRestricted = false;
				TestTrue(TEXT("Leaving restricted mode restores the schema"), Toolset->GetJsonSchema().ListToolNames() == OriginalToolNames);
				const FString Arguments = FString::Printf(TEXT("{\"Path\":\"%s/Allowed\"}"), *TemporaryDirectory);
				TestTrue(TEXT("Unrestricted native call succeeds"), Registry->ExecuteTool(TEXT("FileSystemToolset.FileSystemToolset.CreateDirectory"), Arguments).Get().HasValue());
				TestTrue(TEXT("Unrestricted call creates the directory"), IFileManager::Get().DirectoryExists(*FPaths::Combine(TemporaryDirectory, TEXT("Allowed"))));
				Provider->bRestricted = true;
			}
			TestTrue(TEXT("Removing the restricted provider restores the schema"), Toolset->GetJsonSchema().ListToolNames() == OriginalToolNames);
		});
	});

	It("Lists exact Saved and preserves virtual paths.", [this]()
	{
		const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Virtual.txt"));
		TestTrue(TEXT("File written"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("text"), false));
		FString RelativeDirectory = TemporaryDirectory;
		TestTrue(TEXT("Saved-relative path created"), FPaths::MakePathRelativeTo(RelativeDirectory, *FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir())));
		const FString VirtualDirectory = FPaths::Combine(TEXT("/Saved"), RelativeDirectory);
		const TArray<FFileSystemEntry> Entries = UE::FileSystemToolset::Tests::ListDirectoryEntries(*this, VirtualDirectory);
		TestEqual(TEXT("Entry count"), Entries.Num(), 1);
		if (Entries.Num() == 1)
		{
			TestEqual(TEXT("Virtual entry path"), Entries[0].Path, FPaths::Combine(VirtualDirectory, TEXT("Virtual.txt")));
		}
		FString SavedPath;
		TestTrue(TEXT("Exact Saved path resolves"), UE::FileSystemToolset::Private::TryResolvePath(TEXT("/Saved"), false, SavedPath));
		TestTrue(TEXT("Exact Saved path"), FPaths::IsSamePath(SavedPath, FPaths::ProjectSavedDir()));
	});

	It("Preserves file URI paths in directory results.", [this]()
	{
		const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Uri.txt"));
		TestTrue(TEXT("File written"), UFileSystemToolset::WriteTextFile(FilePath, TEXT("text"), false));
		FString FileUriDirectory = TemporaryDirectory.Replace(TEXT("\\"), TEXT("/"));
#if PLATFORM_WINDOWS
		FileUriDirectory = TEXT("file:///") + FileUriDirectory;
#else
		FileUriDirectory = TEXT("file://") + FileUriDirectory;
#endif
		const TArray<FFileSystemEntry> Entries = UE::FileSystemToolset::Tests::ListDirectoryEntries(*this, FileUriDirectory);
		TestEqual(TEXT("Entry count"), Entries.Num(), 1);
		if (Entries.Num() == 1)
		{
			TestEqual(TEXT("File URI entry path"), Entries[0].Path, FileUriDirectory + TEXT("/Uri.txt"));
		}
	});

	It("Preserves root paths when constructing directory entries.", [this]()
	{
		TestEqual(TEXT("File URI root preserved"), UE::FileSystemToolset::Private::MakeDirectoryEntryPath(TEXT("file:///"), TEXT("Example.txt")), FString(TEXT("file:///Example.txt")));
		TestEqual(TEXT("Native root preserved"), UE::FileSystemToolset::Private::MakeDirectoryEntryPath(TEXT("/"), TEXT("Example.txt")), FString(TEXT("/Example.txt")));
#if PLATFORM_UNIX || PLATFORM_MAC
		FString FullPath;
		TestTrue(TEXT("File URI root resolves"), UE::FileSystemToolset::Private::TryResolvePath(TEXT("file:///"), false, FullPath));
		TestEqual(TEXT("File URI root resolves to native root"), FullPath, FString(TEXT("/")));
#endif
	});

#if PLATFORM_WINDOWS
	It("Lists files with reserved Windows device names.", [this]()
	{
		const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("nul"));
		const FString ExtendedFilePath = TEXT("\\\\?\\") + FilePath.Replace(TEXT("/"), TEXT("\\"));
		HANDLE FileHandle = CreateFileW(*ExtendedFilePath, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (FileHandle == INVALID_HANDLE_VALUE)
		{
			AddError(TEXT("Could not create reserved-name file."));
			return;
		}
		ON_SCOPE_EXIT
		{
			TestTrue(TEXT("Reserved-name file removed"), !!DeleteFileW(*ExtendedFilePath));
		};
		const ANSICHAR Contents[] = "text";
		DWORD BytesWritten = 0;
		TestTrue(TEXT("Reserved-name file written"), !!WriteFile(FileHandle, Contents, UE_ARRAY_COUNT(Contents) - 1, &BytesWritten, nullptr));
		const bool bFileClosed = !!CloseHandle(FileHandle);
		TestTrue(TEXT("Reserved-name file closed"), bFileClosed);
		TestEqual(TEXT("Bytes written"), BytesWritten, DWORD(4));
		TestTrue(TEXT("Ordinary file written"), FFileHelper::SaveStringToFile(TEXT("ordinary"), *FPaths::Combine(TemporaryDirectory, TEXT("Example.txt"))));

		TStrongObjectPtr<UToolCallAsyncResultFileSystemDirectoryList> Result(UFileSystemToolset::ListDirectory(TemporaryDirectory));
		if (UE::FileSystemToolset::Tests::WaitForAsyncCompletion(*this, Result.Get()))
		{
			TestTrue(TEXT("Directory listing succeeds"), Result->Error.IsEmpty());
			TestEqual(TEXT("Both files listed"), Result->Value.Entries.Num(), 2);
			const FFileSystemEntry* Entry = Result->Value.Entries.FindByPredicate([](const FFileSystemEntry& Candidate) { return Candidate.Name == TEXT("nul"); });
			if (TestNotNull(TEXT("Reserved-name file listed"), Entry))
			{
				TestEqual(TEXT("Reserved-name file path"), Entry->Path, FilePath);
				TestEqual(TEXT("Reserved-name file size"), Entry->Size, int64(4));
				TestFalse(TEXT("Reserved-name entry is a file"), Entry->bIsDirectory);
			}
		}
	});
#endif

#if PLATFORM_UNIX || PLATFORM_MAC
	It("Fails a directory listing when entry metadata cannot be read.", [this]()
	{
		const FString ReadableFilePath = FPaths::Combine(TemporaryDirectory, TEXT("Readable.txt"));
		const FString MissingFilePath = FPaths::Combine(TemporaryDirectory, TEXT("Missing.txt"));
		const FString UnreadableFilePath = FPaths::Combine(TemporaryDirectory, TEXT("Unreadable.txt"));
		TestTrue(TEXT("Readable file written"), FFileHelper::SaveStringToFile(TEXT("text"), *ReadableFilePath));
		TestTrue(TEXT("Unreadable entry created"), UE::FileSystemToolset::Tests::CreateFileLink(MissingFilePath, UnreadableFilePath));

		TStrongObjectPtr<UToolCallAsyncResultFileSystemDirectoryList> Result(UFileSystemToolset::ListDirectory(TemporaryDirectory));
		if (UE::FileSystemToolset::Tests::WaitForAsyncCompletion(*this, Result.Get()))
		{
			TestEqual(TEXT("Directory listing error"), Result->Error, FString::Printf(TEXT("FileSystemToolset: Could not read metadata for '%s'."), *UnreadableFilePath));
			TestTrue(TEXT("No partial directory listing returned"), Result->Value.Entries.IsEmpty());
		}
	});
#endif

	It("Resolves relative paths from the scoped working directory.", [this]()
	{
		UE::ToolsetRegistry::FToolsetRegistry* GlobalRegistry = UE::ToolsetRegistry::FToolsetRegistry::Get();
		TSharedPtr<UE::ToolsetRegistry::FToolset> FileSystemToolset = GlobalRegistry ? GlobalRegistry->Find(TEXT("FileSystemToolset.FileSystemToolset")) : nullptr;
		if (!TestTrue(TEXT("File system toolset registered"), FileSystemToolset.IsValid()))
		{
			return;
		}
		TSharedRef<UE::ToolsetRegistry::FToolsetRegistry> Registry = UE::ToolsetRegistry::FToolsetRegistry::Create();
		UE::FileSystemToolset::FScopedWorkingDirectory WorkingDirectory(TemporaryDirectory);
		Registry->RegisterToolset(FileSystemToolset);
		const TValueOrError<FString, FString> Result = Registry->ExecuteTool(TEXT("FileSystemToolset.FileSystemToolset.WriteTextFile"), TEXT(R"json({"Path":"Relative.txt","Contents":"workspace text","bOverwrite":false})json")).Get();
		TestTrue(TEXT("Tool call succeeded"), Result.HasValue());
		TestEqual(TEXT("Workspace file contents"), UE::FileSystemToolset::Tests::ReadTextFileContents(*this, FPaths::Combine(TemporaryDirectory, TEXT("Relative.txt"))), FString(TEXT("workspace text")));
	});

	It("Returns absolute native paths for relative paths.", [this]()
	{
		UE::FileSystemToolset::FScopedWorkingDirectory WorkingDirectory(TemporaryDirectory);
		TestTrue(TEXT("Relative path resolves"), FPaths::IsSamePath(UFileSystemToolset::ResolvePath(TEXT("Example.txt")), FPaths::Combine(TemporaryDirectory, TEXT("Example.txt"))));
	});

	It("Resolves unmounted plugin paths from the plugin directory.", [this]()
	{
		const FString PluginName = TEXT("FileSystemToolsetDiscoveryTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const FString PluginDirectory = FPaths::Combine(TemporaryDirectory, TEXT("Plugins"), PluginName);
		const FString PluginDescriptor = FPaths::Combine(PluginDirectory, PluginName + TEXT(".uplugin"));
		TestTrue(TEXT("Plugin directory created"), IFileManager::Get().MakeDirectory(*PluginDirectory, true));
		TestTrue(TEXT("Plugin descriptor written"), FFileHelper::SaveStringToFile(TEXT("{\"FileVersion\":3,\"Version\":1,\"VersionName\":\"1.0\",\"FriendlyName\":\"Test\",\"Description\":\"Test\",\"Category\":\"Test\",\"CanContainContent\":false,\"Modules\":[]}"), *PluginDescriptor));

		IPluginManager& PluginManager = IPluginManager::Get();
		FText FailReason;
		if (!TestTrue(TEXT("Plugin registered"), PluginManager.AddToPluginsList(PluginDescriptor, &FailReason)))
		{
			return;
		}
		ON_SCOPE_EXIT
		{
			PluginManager.RemoveFromPluginsList(PluginDescriptor);
		};

		const TSharedPtr<IPlugin> Plugin = PluginManager.FindPlugin(PluginName);
		if (!TestTrue(TEXT("Plugin discovered"), Plugin.IsValid()))
		{
			return;
		}
		TestFalse(TEXT("Plugin is not mounted"), Plugin->IsMounted());

		const FString VirtualRoot = TEXT("/") + PluginName + TEXT("/");
		TestTrue(TEXT("Plugin root resolves"), FPaths::IsSamePath(UFileSystemToolset::ResolvePath(VirtualRoot), PluginDirectory));
		TestTrue(TEXT("Plugin descriptor resolves"), FPaths::IsSamePath(UFileSystemToolset::ResolvePath(VirtualRoot + PluginName + TEXT(".uplugin")), PluginDescriptor));
		const FFileSystemDirectoryListResult DirectoryList = UE::FileSystemToolset::Tests::ListDirectory(*this, VirtualRoot);
		TestTrue(TEXT("Plugin descriptor is listed"), DirectoryList.Entries.ContainsByPredicate([&PluginName](const FFileSystemEntry& Entry) { return Entry.Name == PluginName + TEXT(".uplugin"); }));
		TestTrue(TEXT("Escaping plugin path is rejected"), UFileSystemToolset::ResolvePath(VirtualRoot + TEXT("../Outside")).IsEmpty());
	});

#if WITH_EDITOR
	It("Resolves Content Browser virtual paths to the same native path as internal paths.", [this]()
	{
		UContentBrowserSettings* Settings = GetMutableDefault<UContentBrowserSettings>();
		const bool bSavedShowAllFolder = Settings->bShowAllFolder;
		Settings->bShowAllFolder = true;
		ON_SCOPE_EXIT
		{
			Settings->bShowAllFolder = bSavedShowAllFolder;
		};

		const TArray<FString> Roots = UToolsetLibrary::GetAssetContentRoots();
		if (!TestFalse(TEXT("Asset roots found"), Roots.IsEmpty()))
		{
			return;
		}
		const FString InternalPath = Roots[0];
		const FString VirtualPath = UToolsetLibrary::ConvertToVirtualPath(InternalPath);
		if (!TestTrue(TEXT("Content Browser path uses /All"), VirtualPath.StartsWith(TEXT("/All/"))))
		{
			return;
		}
		const FString InternalNativePath = UFileSystemToolset::ResolvePath(InternalPath);
		if (!TestFalse(TEXT("Internal path resolves"), InternalNativePath.IsEmpty()))
		{
			return;
		}
		TestTrue(TEXT("Content Browser and internal paths resolve to the same native path"), FPaths::IsSamePath(UFileSystemToolset::ResolvePath(VirtualPath), InternalNativePath));
	});

	It("Filters hidden virtual children before pagination without restricting native paths.", [this]()
	{
		const FString MountDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::AutomationTransientDir(), FGuid::NewGuid().ToString())) + TEXT("/");
		const FString MountPoint = TEXT("/FileSystemToolsetVisibilityTest/");
		TestTrue(TEXT("Hidden directory created"), IFileManager::Get().MakeDirectory(*(MountDirectory / TEXT("AHidden")), true));
		TestTrue(TEXT("Visible directory created"), IFileManager::Get().MakeDirectory(*(MountDirectory / TEXT("BVisible")), true));
		FPackageName::RegisterMountPoint(MountPoint, MountDirectory);
		TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
		const FName TestOwner(TEXT("FileSystemToolsetVisibilityTest"));
		FolderPermissions->AddDenyListItem(TestOwner, MountPoint / TEXT("AHidden"));
		ON_SCOPE_EXIT
		{
			FolderPermissions->UnregisterOwner(TestOwner);
			FPackageName::UnRegisterMountPoint(MountPoint, MountDirectory);
			IFileManager::Get().DeleteDirectory(*MountDirectory, false, true);
		};
		TestTrue(TEXT("ResolvePath returns the mounted native path"), FPaths::IsSamePath(UFileSystemToolset::ResolvePath(MountPoint / TEXT("BVisible")), MountDirectory / TEXT("BVisible")));
		const FFileSystemDirectoryListResult Visible = UE::FileSystemToolset::Tests::ListDirectory(*this, MountPoint, 1, 1);
		if (TestEqual(TEXT("One visible entry"), Visible.Entries.Num(), 1))
		{
			TestEqual(TEXT("Hidden entry excluded before paging"), Visible.Entries[0].Name, FString(TEXT("BVisible")));
		}
		TestFalse(TEXT("No hidden entry in remaining count"), Visible.bTruncated);
		TestEqual(TEXT("Native listing remains unrestricted"), UE::FileSystemToolset::Tests::ListDirectoryEntries(*this, MountDirectory).Num(), 2);
		TestEqual(TEXT("File URI listing remains unrestricted"), UE::FileSystemToolset::Tests::ListDirectoryEntries(*this, FString(TEXT("file://")) + MountDirectory).Num(), 2);
	});

	It("Rejects hidden virtual content paths.", [this]()
	{
		const TArray<FString> Roots = UToolsetLibrary::GetAssetContentRoots();
		if (!TestFalse(TEXT("Asset roots found"), Roots.IsEmpty()))
		{
			return;
		}
		const FString FolderPath = Roots[0] / TEXT("FileSystemToolsetHiddenPathTest");
		TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
		const FName TestOwner(TEXT("FileSystemToolsetHiddenPathTest"));
		FolderPermissions->AddDenyListItem(TestOwner, FolderPath);
		ON_SCOPE_EXIT
		{
			FolderPermissions->UnregisterOwner(TestOwner);
		};
		FString FullPath;
		FString Error;
		{
			UE::ToolsetRegistry::FToolCallExceptionHandler Exceptions;
			Exceptions.CaptureErrorsIn([this, &FolderPath, &FullPath, &Error]()
			{
				TestFalse(TEXT("Native API rejects hidden path"), UE::FileSystemToolset::TryResolvePath(FolderPath / TEXT("File.txt"), false, FullPath, Error));
			});
			TestTrue(TEXT("Visibility failure does not raise"), Exceptions.GetException().IsEmpty());
			TestEqual(TEXT("Visibility error preserved"), Error, FString::Printf(TEXT("FileSystemToolset: Asset or folder does not exist: %s/File.txt"), *FolderPath));
		}
		UE::ToolsetRegistry::FToolsetRegistry* GlobalRegistry = UE::ToolsetRegistry::FToolsetRegistry::Get();
		TSharedPtr<UE::ToolsetRegistry::FToolset> FileSystemToolset = GlobalRegistry ? GlobalRegistry->Find(TEXT("FileSystemToolset.FileSystemToolset")) : nullptr;
		if (!TestTrue(TEXT("File system toolset registered"), FileSystemToolset.IsValid()))
		{
			return;
		}
		TSharedRef<UE::ToolsetRegistry::FToolsetRegistry> Registry = UE::ToolsetRegistry::FToolsetRegistry::Create();
		Registry->RegisterToolset(FileSystemToolset);
		const FString Arguments = FString::Printf(TEXT("{\"Path\":\"%s/File.txt\"}"), *FolderPath);
		TestTrue(TEXT("Hidden path rejected"), Registry->ExecuteTool(TEXT("FileSystemToolset.FileSystemToolset.ReadTextFile"), Arguments).Get().HasError());
	});
#endif

	It("Rejects virtual paths that escape their mount point.", [this]()
	{
		FString FullPath;
		TestFalse(TEXT("Escaping virtual path rejected"), UE::FileSystemToolset::Private::TryResolvePath(TEXT("/Game/../../Secret/leak.txt"), false, FullPath));
	});

#if PLATFORM_WINDOWS || PLATFORM_UNIX || PLATFORM_MAC
	It("Rejects linked virtual path components.", [this]()
	{
		const FString MountDirectory = FPaths::Combine(TemporaryDirectory, TEXT("Mount"));
		const FString OutsideDirectory = FPaths::Combine(TemporaryDirectory, TEXT("Outside"));
		const FString LinkedDirectory = FPaths::Combine(MountDirectory, TEXT("Linked"));
		TestTrue(TEXT("Mount directory created"), IFileManager::Get().MakeDirectory(*MountDirectory, true));
		TestTrue(TEXT("Outside directory created"), IFileManager::Get().MakeDirectory(*OutsideDirectory, true));
		if (!TestTrue(TEXT("Directory link created"), UE::FileSystemToolset::Tests::CreateDirectoryLink(OutsideDirectory, LinkedDirectory)))
		{
			return;
		}
		ON_SCOPE_EXIT
		{
			IFileManager::Get().DeleteDirectory(*LinkedDirectory, false, false);
		};

		const FString MountPoint = TEXT("/FileSystemToolsetLinkTest/");
		FPackageName::RegisterMountPoint(MountPoint, MountDirectory);
		ON_SCOPE_EXIT
		{
			FPackageName::UnRegisterMountPoint(MountPoint, MountDirectory);
		};

		const FString OutsideFile = FPaths::Combine(OutsideDirectory, TEXT("Secret.txt"));
		TestTrue(TEXT("Outside file written"), FFileHelper::SaveStringToFile(TEXT("native"), *OutsideFile));
		FString FullPath;
		TestFalse(TEXT("Linked virtual path rejected"), UE::FileSystemToolset::Private::TryResolvePath(MountPoint / TEXT("Linked/Secret.txt"), false, FullPath));
		TestEqual(TEXT("Linked native path remains unrestricted"), UE::FileSystemToolset::Tests::ReadTextFileContents(*this, FPaths::Combine(LinkedDirectory, TEXT("Secret.txt"))), FString(TEXT("native")));
	});
#endif

	It("Accepts file URIs for native paths that overlap virtual paths.", [this]()
	{
		FString FullPath;
		const FString NativePath = FPaths::ConvertRelativePathToFull(TEXT("/Game/Native.txt"));
		const FString FileUri = TEXT("file:///Game/Native.txt");
		TestTrue(TEXT("Native file URI accepted"), UE::FileSystemToolset::Private::TryResolvePath(FileUri, false, FullPath));
		TestTrue(TEXT("Native file URI resolved"), FPaths::IsSamePath(FullPath, NativePath));
	});

#if WITH_EDITOR
	It("Rejects non-writable virtual content paths.", [this]()
	{
		const TArray<FString> Roots = UToolsetLibrary::GetAssetContentRoots();
		if (!TestFalse(TEXT("Asset roots found"), Roots.IsEmpty()))
		{
			return;
		}
		const FString FolderPath = Roots[0] / TEXT("FileSystemToolsetWritablePathTest");
		TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
		const FName TestOwner(TEXT("FileSystemToolsetWritablePathTest"));
		WritableFolders->AddDenyListItem(TestOwner, FolderPath);
		ON_SCOPE_EXIT
		{
			WritableFolders->UnregisterOwner(TestOwner);
		};
		FString FullPath;
		FString Error;
		{
			UE::ToolsetRegistry::FToolCallExceptionHandler Exceptions;
			Exceptions.CaptureErrorsIn([this, &FolderPath, &FullPath, &Error]()
			{
				TestFalse(TEXT("Native API rejects writes"), UE::FileSystemToolset::TryResolvePath(FolderPath / TEXT("File.txt"), true, FullPath, Error));
			});
			TestTrue(TEXT("Writable-policy failure does not raise"), Exceptions.GetException().IsEmpty());
			TestTrue(TEXT("Writable-policy error returned"), Error.Contains(TEXT("not writable")));
		}
		TestTrue(TEXT("Read resolution does not require writability"), UE::FileSystemToolset::TryResolvePath(FolderPath / TEXT("File.txt"), false, FullPath, Error));
		TestTrue(TEXT("Successful read clears error"), Error.IsEmpty());
		UE::ToolsetRegistry::FToolsetRegistry* GlobalRegistry = UE::ToolsetRegistry::FToolsetRegistry::Get();
		TSharedPtr<UE::ToolsetRegistry::FToolset> FileSystemToolset = GlobalRegistry ? GlobalRegistry->Find(TEXT("FileSystemToolset.FileSystemToolset")) : nullptr;
		if (!TestTrue(TEXT("File system toolset registered"), FileSystemToolset.IsValid()))
		{
			return;
		}
		TSharedRef<UE::ToolsetRegistry::FToolsetRegistry> Registry = UE::ToolsetRegistry::FToolsetRegistry::Create();
		Registry->RegisterToolset(FileSystemToolset);
		const FString Arguments = FString::Printf(TEXT("{\"Path\":\"%s/File.txt\",\"Contents\":\"blocked\",\"bOverwrite\":false}"), *FolderPath);
		TestTrue(TEXT("Non-writable path rejected"), Registry->ExecuteTool(TEXT("FileSystemToolset.FileSystemToolset.WriteTextFile"), Arguments).Get().HasError());
	});

	It("Keeps native paths unrestricted by asset permissions.", [this]()
	{
		const TArray<FString> Roots = UToolsetLibrary::GetAssetContentRoots();
		if (!TestFalse(TEXT("Asset roots found"), Roots.IsEmpty()))
		{
			return;
		}
		TSharedRef<FPathPermissionList>& FolderPermissions = IAssetTools::Get().GetFolderPermissionList();
		TSharedRef<FPathPermissionList>& WritableFolders = IAssetTools::Get().GetWritableFolderPermissionList();
		const FName TestOwner(TEXT("FileSystemToolsetNativePathTest"));
		FolderPermissions->AddDenyListItem(TestOwner, Roots[0]);
		WritableFolders->AddDenyListItem(TestOwner, Roots[0]);
		ON_SCOPE_EXIT
		{
			FolderPermissions->UnregisterOwner(TestOwner);
			WritableFolders->UnregisterOwner(TestOwner);
		};
		const FString FilePath = FPaths::Combine(TemporaryDirectory, TEXT("Native.txt"));
		UFileSystemToolset::WriteTextFile(FilePath, TEXT("native"), false);
		TestEqual(TEXT("Native file contents"), UE::FileSystemToolset::Tests::ReadTextFileContents(*this, FilePath), FString(TEXT("native")));
	});
#endif

	It("Returns a selected range from a large directory.", [this]()
	{
		for (int32 Index = 0; Index <= UE::FileSystemToolset::Private::DefaultListedEntryCount + 1; ++Index)
		{
			const FString FilePath = FPaths::Combine(*TemporaryDirectory, FString::Printf(TEXT("%04d.txt"), Index));
			TestTrue(TEXT("Entry written"), FFileHelper::SaveStringToFile(TEXT("x"), *FilePath));
		}
		const FFileSystemDirectoryListResult Result = UE::FileSystemToolset::Tests::ListDirectory(*this, TemporaryDirectory, UE::FileSystemToolset::Private::DefaultListedEntryCount, 2);
		TestEqual(TEXT("Entry count"), Result.Entries.Num(), 2);
		TestEqual(TEXT("First entry name"), Result.Entries[0].Name, FString(TEXT("0999.txt")));
		TestEqual(TEXT("Last entry name"), Result.Entries[1].Name, FString(TEXT("1000.txt")));
		TestEqual(TEXT("First entry"), Result.FirstEntry, UE::FileSystemToolset::Private::DefaultListedEntryCount);
		TestEqual(TEXT("Last entry"), Result.LastEntry, UE::FileSystemToolset::Private::DefaultListedEntryCount + 1);
		TestTrue(TEXT("More entries remain"), Result.bTruncated);
	});

	It("Returns an empty directory range after the final entry.", [this]()
	{
		TestTrue(TEXT("Entry written"), FFileHelper::SaveStringToFile(TEXT("x"), *FPaths::Combine(*TemporaryDirectory, TEXT("Entry.txt"))));
		const FFileSystemDirectoryListResult Result = UE::FileSystemToolset::Tests::ListDirectory(*this, TemporaryDirectory, 2, 1);
		TestTrue(TEXT("Entries are empty"), Result.Entries.IsEmpty());
		TestEqual(TEXT("First entry"), Result.FirstEntry, 0);
		TestEqual(TEXT("Last entry"), Result.LastEntry, 0);
		TestFalse(TEXT("Result is not truncated"), Result.bTruncated);
	});

	It("Rejects invalid directory ranges.", [this]()
	{
		TestTrue(TEXT("Zero first entry rejected"), UE::FileSystemToolset::Tests::ListDirectory(*this, TemporaryDirectory, 0, 1).Entries.IsEmpty());
		TestTrue(TEXT("Zero maximum rejected"), UE::FileSystemToolset::Tests::ListDirectory(*this, TemporaryDirectory, 1, 0).Entries.IsEmpty());
		TestTrue(TEXT("Maximum above limit rejected"), UE::FileSystemToolset::Tests::ListDirectory(*this, TemporaryDirectory, 1, UE::FileSystemToolset::Private::MaximumListedEntryCount + 1).Entries.IsEmpty());
	});

	It("Deletes a file.", [this]()
	{
		const FString FilePath = FPaths::Combine(*TemporaryDirectory, TEXT("Doomed.txt"));
		UFileSystemToolset::WriteTextFile(FilePath, TEXT("text"), false);
		TestTrue(TEXT("Deleted"), UFileSystemToolset::DeleteFile(FilePath));
		TestFalse(TEXT("Gone from disk"), IFileManager::Get().FileExists(*FilePath));
	});

	It("Refuses to delete a directory.", [this]()
	{
		const FString DirectoryPath = FPaths::Combine(*TemporaryDirectory, TEXT("Keep"));
		TestTrue(TEXT("Directory created"), UFileSystemToolset::CreateDirectory(DirectoryPath));
		// A caller that meant one file must not lose a tree to a typo.
		TestFalse(TEXT("Refused"), UFileSystemToolset::DeleteFile(DirectoryPath));
		TestTrue(TEXT("Directory still there"), IFileManager::Get().DirectoryExists(*DirectoryPath));
	});

	It("Rejects deleting a file that does not exist.", [this]()
	{
		TestFalse(TEXT("Rejected"), UFileSystemToolset::DeleteFile(FPaths::Combine(*TemporaryDirectory, TEXT("Missing.txt"))));
	});

	It("Creates a directory and its missing parents.", [this]()
	{
		const FString DirectoryPath = FPaths::Combine(*TemporaryDirectory, TEXT("Outer"), TEXT("Inner"));
		TestTrue(TEXT("Created"), UFileSystemToolset::CreateDirectory(DirectoryPath));
		TestTrue(TEXT("On disk"), IFileManager::Get().DirectoryExists(*DirectoryPath));
		// Creating it again is not a failure, so a caller does not have to check first.
		TestTrue(TEXT("Already existing is a success"), UFileSystemToolset::CreateDirectory(DirectoryPath));
	});

	It("Rejects an empty path.", [this]()
	{
		TestFalse(TEXT("Delete rejected"), UFileSystemToolset::DeleteFile(TEXT("")));
		TestFalse(TEXT("Create rejected"), UFileSystemToolset::CreateDirectory(TEXT("")));
	});

}

#endif
