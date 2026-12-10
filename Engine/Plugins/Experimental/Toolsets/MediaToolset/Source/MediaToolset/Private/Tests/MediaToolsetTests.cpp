// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "FileSystemToolsetPaths.h"
#include "HAL/FileManager.h"
#include "MediaTestUtils.h"
#include "MediaToolset.h"
#include "MediaToolsetInternal.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/Archive.h"
#include "Tasks/Task.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetRegistry/ToolCallAsyncResultImage.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "ToolsetRegistry/UToolsetRegistry.h"
#include "UObject/Object.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#if WITH_EDITOR
#include "FileSystemToolset.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FMediaRegistrySpec, "AIAssistant.Toolsets.MediaToolset.Registry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FMediaRegistrySpec)

void FMediaRegistrySpec::Define()
{
	BeforeEach([this]()
	{
		TestTrue(TEXT("Registered by module startup"), UToolsetRegistry::IsToolsetClassRegistered(UMediaToolset::StaticClass()));
	});
	AfterEach([this]()
	{
		TestTrue(TEXT("Registration starts no media work"), UE::MediaToolset::Private::GetMediaRequests().AreRequestsIdle());
	});

	It("Registers every callable tool without BlueprintCallable flags.", [this]()
	{
		int32 Count = 0;
		for (TFieldIterator<UFunction> Function(UMediaToolset::StaticClass()); Function; ++Function)
		{
			const TValueOrError<bool, FString> Callable = UToolsetDefinition::IsFunctionAICallable(*Function);
			if (Callable.HasValue() && Callable.GetValue())
			{
				++Count;
				TestFalse(TEXT("No BlueprintCallable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
				TestNotNull(TEXT("Consistent path argument"), Function->FindPropertyByName("Path"));
			}
		}
		TestTrue(TEXT("Callable tools found"), Count > 0);
		UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
		TSharedPtr<UE::ToolsetRegistry::FToolset> Toolset = Registry ? Registry->Find(TEXT("MediaToolset.MediaToolset")) : nullptr;
		if (TestTrue(TEXT("Registered native toolset"), Toolset.IsValid()))
		{
			TestEqual(TEXT("Schema lists every callable tool"), Toolset->GetJsonSchema().ListToolNames().Num(), Count);
		}
	});

	It("Hides the whole toolset only for restricted providers.", [this]()
	{
		const UMediaToolset* Definition = GetDefault<UMediaToolset>();
		const TStrongObjectPtr<UTestMediaPermissionProvider> Provider(NewObject<UTestMediaPermissionProvider>());
		TestFalse(TEXT("Unrestricted provider keeps the toolset"), IToolsetProvider::Execute_IsToolsetHidden(Definition, Provider.Get()));
		Provider->bRestricted = true;
		TestTrue(TEXT("Restricted provider hides the toolset"), IToolsetProvider::Execute_IsToolsetHidden(Definition, Provider.Get()));
		Provider->bRestricted = false;
		TestFalse(TEXT("Leaving restricted mode restores the toolset"), IToolsetProvider::Execute_IsToolsetHidden(Definition, Provider.Get()));
	});

	It("Removes tools from schemas and rejects registry calls until restrictions are removed.", [this]()
	{
		UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get();
		TSharedPtr<UE::ToolsetRegistry::FToolset> Toolset = Registry ? Registry->Find(TEXT("MediaToolset.MediaToolset")) : nullptr;
		if (!TestTrue(TEXT("Registered native toolset"), Toolset.IsValid()))
		{
			return;
		}
		const TArray<FString> Names = Toolset->GetJsonSchema().ListToolNames();
		const TStrongObjectPtr<UTestMediaPermissionProvider> Provider(NewObject<UTestMediaPermissionProvider>());
		Registry->RegisterToolsetPermissionProvider(Provider.Get());
		ON_SCOPE_EXIT
		{
			Registry->UnregisterToolsetPermissionProvider(Provider.Get());
		};
		Provider->bRestricted = true;
		TestTrue(TEXT("Restricted schema is empty"), Toolset->GetJsonSchema().ListToolNames().IsEmpty());
		for (const FString& Name : Names)
		{
			const TValueOrError<FString, FString> Result = Registry->ExecuteTool(Name, TEXT("{}")).Get();
			if (TestTrue(TEXT("Dispatch rejected"), Result.HasError()))
			{
				TestTrue(TEXT("Hidden tools are unknown"), Result.GetError().StartsWith(TEXT("Unknown tool ")));
			}
		}
		Provider->bRestricted = false;
		TestEqual(TEXT("Schema restored"), Toolset->GetJsonSchema().ListToolNames(), Names);
		const TValueOrError<FString, FString> Invalid = Registry->ExecuteTool(TEXT("MediaToolset.MediaToolset.ReadImageFile"), TEXT("{\"Path\":\"\"}")).Get();
		if (TestTrue(TEXT("Invalid path is an async error"), Invalid.HasError()))
		{
			TestTrue(TEXT("Path error propagated"), Invalid.GetError().Contains(TEXT("Path must not be empty")));
		}
	});

	It("Serializes successful image and video results through registry dispatch.", [this]()
	{
		const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), FGuid::NewGuid().ToString()));
		TestTrue(TEXT("Fixture directory"), IFileManager::Get().MakeDirectory(*Directory, true));
		ON_SCOPE_EXIT
		{
			IFileManager::Get().DeleteDirectory(*Directory, false, true);
		};
		const FString ImagePath = FPaths::Combine(Directory, TEXT("image.bmp"));
		TestTrue(TEXT("Image fixture"), FFileHelper::SaveArrayToFile(TArray<uint8>{'B', 'M'}, *ImagePath));
		TStrongObjectPtr<UAsyncFunctionResultString> Result(UToolsetRegistry::ExecuteTool(TEXT("MediaToolset.MediaToolset"), TEXT("ReadImageFile"), FString::Printf(TEXT("{\"Path\":\"%s\"}"), *ImagePath)));
		if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			TestEqual(TEXT("Image dispatch succeeded"), Result->Error, FString());
			TestTrue(TEXT("Image serialized"), Result->Value.Contains(TEXT("image/bmp")));
		}
#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
		const FString VideoPath = FPaths::Combine(Directory, TEXT("video.mp4"));
		TestTrue(TEXT("Video fixture"), FFileHelper::SaveArrayToFile(UE::MediaToolset::Tests::GetFiveColorVideo(), *VideoPath));
		for (const FString& Tool : {FString(TEXT("GetVideoInfo")), FString(TEXT("SkimVideo")), FString(TEXT("SampleFrames"))})
		{
			const FString Arguments = Tool == TEXT("GetVideoInfo")
				? FString::Printf(TEXT("{\"Path\":\"%s\"}"), *VideoPath)
				: FString::Printf(TEXT("{\"Path\":\"%s\",\"MaxFrames\":1%s}"), *VideoPath, Tool == TEXT("SampleFrames") ? TEXT(",\"StartSeconds\":0,\"EndSeconds\":1") : TEXT(""));
			Result.Reset(UToolsetRegistry::ExecuteTool(TEXT("MediaToolset.MediaToolset"), Tool, Arguments));
			if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
			{
				TestEqual(TEXT("Video dispatch succeeded"), Result->Error, FString());
				TestTrue(TEXT("Video serialized"), Result->Value.Contains(Tool == TEXT("GetVideoInfo") ? TEXT("264") : TEXT("image/jpeg")));
				if (Tool == TEXT("GetVideoInfo"))
				{
					AddInfo(Result->Value);
				}
			}
		}
#else
		AddInfo(TEXT("Skipped video registry calls: Windows Media Foundation is required."));
#endif
	});
}

BEGIN_DEFINE_SPEC(FMediaImageReadSpec, "AIAssistant.Toolsets.MediaToolset.Image",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::ProductFilter)
	FString TemporaryDirectory;
END_DEFINE_SPEC(FMediaImageReadSpec)

void FMediaImageReadSpec::Define()
{
	BeforeEach([this]()
	{
		TemporaryDirectory = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Temp"), FGuid::NewGuid().ToString()));
		TestTrue(TEXT("Temporary directory"), IFileManager::Get().MakeDirectory(*TemporaryDirectory, true));
	});
	AfterEach([this]()
	{
		TestTrue(TEXT("No media polling remains"), UE::MediaToolset::Private::GetMediaRequests().AreRequestsIdle());
		IFileManager::Get().DeleteDirectory(*TemporaryDirectory, false, true);
	});

		// The reader identifies format from content, not extension, and re-emits the bytes untouched.
	struct FSignatureCase
	{
		const TCHAR* Name;
		const TCHAR* MimeType;
		TArray<uint8> Bytes;
	};
	for (const FSignatureCase& Case : TArray<FSignatureCase>{
		{TEXT("PNG"), TEXT("image/png"), {0x89, 'P', 'N', 'G', 13, 10, 26, 10}},
		{TEXT("JPEG"), TEXT("image/jpeg"), {0xff, 0xd8, 0xff, 0}},
		{TEXT("GIF87"), TEXT("image/gif"), {'G', 'I', 'F', '8', '7', 'a'}},
		{TEXT("GIF89"), TEXT("image/gif"), {'G', 'I', 'F', '8', '9', 'a'}},
		{TEXT("BMP"), TEXT("image/bmp"), {'B', 'M', 0}},
		{TEXT("WebP"), TEXT("image/webp"), {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P'}}})
	{
		It(FString::Printf(TEXT("Reads %s by content without changing bytes."), Case.Name), [this, Case]()
		{
			const FString Path = FPaths::Combine(TemporaryDirectory, TEXT("image.bin"));
			TestTrue(TEXT("Fixture written"), FFileHelper::SaveArrayToFile(Case.Bytes, *Path));
			TStrongObjectPtr<UToolCallAsyncResultImage> Result(UMediaToolset::ReadImageFile(Path));
			if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
			{
				TestTrue(TEXT("Successful read"), Result->Error.IsEmpty());
				TestEqual(TEXT("Content type"), Result->Value.MimeType, FString(Case.MimeType));
				TestEqual(TEXT("Bytes preserved"), Result->Value.Data, FBase64::Encode(Case.Bytes));
			}
		});
	}

#if WITH_EDITOR
	It("Shares the legacy filesystem working directory and captures it before deferral.", [this]()
	{
		const TArray<uint8> Bytes{'B', 'M', 42};
		const FString Path = FPaths::Combine(TemporaryDirectory, TEXT("image.bin"));
		TestTrue(TEXT("Fixture written"), FFileHelper::SaveArrayToFile(Bytes, *Path));
		TStrongObjectPtr<UToolCallAsyncResultImage> Result;
		{
			UE::FileSystemToolset::FScopedWorkingDirectory Outer(TEXT("unused"));
			{
				UE::FileSystemToolset::FScopedWorkingDirectory Inner(TemporaryDirectory);
				Result.Reset(UMediaToolset::ReadImageFile(TEXT("image.bin")));
			}
			FString FullPath;
			FString Error;
			TestTrue(TEXT("Outer context restored"), UE::FileSystemToolset::TryResolvePath(TEXT("image.bin"), false, FullPath, Error));
			TestTrue(TEXT("Outer path"), FPaths::IsSamePath(FullPath, FPaths::ConvertRelativePathToFull(TEXT("unused/image.bin"))));
		}
		if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			TestTrue(TEXT("Read succeeded outside scope"), Result->Error.IsEmpty());
			TestEqual(TEXT("Scoped bytes"), Result->Value.Data, FBase64::Encode(Bytes));
		}
	});

#endif

	It("Accepts file URIs and Saved paths with the same image bytes.", [this]()
	{
		const TArray<uint8> Bytes{'B', 'M', 42};
		const FString Path = FPaths::Combine(TemporaryDirectory, TEXT("image #1%.bin"));
		TestTrue(TEXT("Fixture written"), FFileHelper::SaveArrayToFile(Bytes, *Path));
		FString RelativePath = Path;
		FPaths::MakePathRelativeTo(RelativePath, *FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()));
		for (const FString& Input : TArray<FString>{TEXT("file://") + Path, TEXT("/Saved/") + RelativePath})
		{
			TStrongObjectPtr<UToolCallAsyncResultImage> Result(UMediaToolset::ReadImageFile(Input));
			if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
			{
				TestTrue(TEXT("Read succeeded"), Result->Error.IsEmpty());
				TestEqual(TEXT("Same bytes"), Result->Value.Data, FBase64::Encode(Bytes));
			}
		}
	});

	It("Returns errors for missing, empty, invalid, and escaping paths.", [this]()
	{
		const FString InvalidPath = FPaths::Combine(TemporaryDirectory, TEXT("invalid.png"));
		const FString EmptyPath = FPaths::Combine(TemporaryDirectory, TEXT("empty.png"));
		TestTrue(TEXT("Invalid fixture"), FFileHelper::SaveStringToFile(TEXT("not an image"), *InvalidPath));
		TestTrue(TEXT("Empty fixture"), FFileHelper::SaveStringToFile(TEXT(""), *EmptyPath));
		for (const FString& Path : TArray<FString>{TEXT(""), TEXT("file://relative.png"), TEXT("/Saved/../escape.png"), InvalidPath, EmptyPath, FPaths::Combine(TemporaryDirectory, TEXT("missing.png"))})
		{
			TStrongObjectPtr<UToolCallAsyncResultImage> Result(UMediaToolset::ReadImageFile(Path));
			if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
			{
				TestFalse(TEXT("Error returned"), Result->Error.IsEmpty());
				TestTrue(TEXT("No image returned"), Result->Value.Data.IsEmpty());
			}
		}
	});

	It("Rejects images larger than 64 MiB before encoding.", [this]()
	{
		const FString Path = FPaths::Combine(TemporaryDirectory, TEXT("oversized.png"));
		{
			TUniquePtr<FArchive> Archive(IFileManager::Get().CreateFileWriter(*Path));
			if (!TestTrue(TEXT("Fixture opened"), Archive.IsValid()))
			{
				return;
			}
			Archive->Seek(64 * 1024 * 1024);
			uint8 Byte = 0;
			Archive->Serialize(&Byte, 1);
		}
		TStrongObjectPtr<UToolCallAsyncResultImage> Result(UMediaToolset::ReadImageFile(Path));
		if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			TestTrue(TEXT("Cap error"), Result->Error.Contains(TEXT("exceeds 64 MiB")));
			TestTrue(TEXT("No encoded data"), Result->Value.Data.IsEmpty());
		}
	});

	It("Observes cancellation installed after dispatch.", [this]()
	{
		const FString Path = FPaths::Combine(TemporaryDirectory, TEXT("image.bmp"));
		TestTrue(TEXT("Fixture written"), FFileHelper::SaveArrayToFile(TArray<uint8>{'B', 'M'}, *Path));
		TStrongObjectPtr<UToolCallAsyncResultImage> Result(UMediaToolset::ReadImageFile(Path));

		UE::AsyncFunctionResult::FAsyncFunctionResultContext Context;
		TSharedRef<UE::Tasks::FCancellationToken> Cancellation = MakeShared<UE::Tasks::FCancellationToken>();
		Context.CancellationToken = Cancellation;
		Result->SetToolCallContext(Context);
		Cancellation->Cancel();
		if (UE::MediaToolset::Tests::WaitForCompletion(*this, Result.Get()))
		{
			TestTrue(TEXT("Canceled"), Result->Error.Contains(TEXT("canceled")));
			TestTrue(TEXT("No image published"), Result->Value.Data.IsEmpty());
		}
	});

	It("Drains outstanding image work during shutdown and rejects new requests.", [this]()
	{
		const FString Path = FPaths::Combine(TemporaryDirectory, TEXT("image.bmp"));
		TestTrue(TEXT("Fixture written"), FFileHelper::SaveArrayToFile(TArray<uint8>{'B', 'M'}, *Path));
		TStrongObjectPtr<UToolCallAsyncResultImage> Result(UMediaToolset::ReadImageFile(Path));
		UE::MediaToolset::Private::GetMediaRequests().Shutdown();
		ON_SCOPE_EXIT
		{
			UE::MediaToolset::Private::GetMediaRequests().Initialize();
		};
		TestTrue(TEXT("Canceled result published"), Result->bIsComplete && Result->Error.Contains(TEXT("canceled")));
		TestTrue(TEXT("No pending jobs or ticker"), UE::MediaToolset::Private::GetMediaRequests().AreRequestsIdle());
		TStrongObjectPtr<UToolCallAsyncResultImage> Rejected(UMediaToolset::ReadImageFile(Path));
		TestTrue(TEXT("Shutdown admission rejected"), Rejected->bIsComplete && Rejected->Error.Contains(TEXT("shutting down")));
	});
}

#endif
