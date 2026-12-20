// Copyright Epic Games, Inc. All Rights Reserved.

#include "OnlineTitleFileWasm.h"
#include "OnlineSubsystemWasm.h"

#include "GenericPlatform/GenericPlatformHttp.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FOnlineTitleFileWasm::FOnlineTitleFileWasm(FOnlineSubsystemWasm* InSubsystem)
	: WasmSubsystem(InSubsystem)
{
}

FString FOnlineTitleFileWasm::GetTitleCacheDir() const
{
	return FPaths::ProjectSavedDir() / TEXT("OnlineCloud") / TEXT("_TitleFiles");
}

FString FOnlineTitleFileWasm::ResolveTitleFileRestUrl(const FString& SanitizedFileName) const
{
	const FOnlineWasmEndpointConfig& Config = WasmSubsystem->GetEndpointConfig();
	if (!Config.HasRestApiBase())
	{
		return FString();
	}
	FString Base = Config.ResolveHttpUrl(Config.ApiBaseUrl);
	Base.RemoveFromEnd(TEXT("/"));
	if (Base.IsEmpty())
	{
		return FString();
	}

	FString Url = Base + TEXT("/titlefiles");
	if (!SanitizedFileName.IsEmpty())
	{
		TArray<FString> Parts;
		SanitizedFileName.ParseIntoArray(Parts, TEXT("/"), true);
		for (FString& Part : Parts)
		{
			Part = FGenericPlatformHttp::UrlEncode(Part);
		}
		Url += TEXT("/") + FString::Join(Parts, TEXT("/"));
	}
	return Url;
}

bool FOnlineTitleFileWasm::LoadFromOpfsCache(const FString& SanitizedFileName, TArray<uint8>& OutData, FString& OutETag, FString& OutSha256) const
{
	const FString DataPath = GetTitleCacheDir() / SanitizedFileName;
	if (!FFileHelper::LoadFileToArray(OutData, *DataPath))
	{
		return false;
	}

	OutETag.Empty();
	OutSha256.Empty();
	FString MetaJson;
	if (FFileHelper::LoadFileToString(MetaJson, *(DataPath + TEXT(".meta.json"))))
	{
		TSharedPtr<FJsonObject> MetaObj;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(MetaJson), MetaObj) && MetaObj.IsValid())
		{
			MetaObj->TryGetStringField(TEXT("etag"), OutETag);
			MetaObj->TryGetStringField(TEXT("sha256"), OutSha256);
		}
	}

	const FString ComputedSha = WasmOnlineStorageUtils::ComputeSha256Hex(OutData.GetData(), OutData.Num());
	if (!OutSha256.IsEmpty() && !OutSha256.Equals(ComputedSha, ESearchCase::IgnoreCase))
	{
		OutData.Empty();
		return false;
	}
	OutSha256 = ComputedSha;
	return true;
}

bool FOnlineTitleFileWasm::SaveToOpfsCache(const FString& SanitizedFileName, const TArray<uint8>& Data, const FString& ETag, const FString& Sha256) const
{
	const FString DataPath = GetTitleCacheDir() / SanitizedFileName;
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(DataPath), true);
	if (!FFileHelper::SaveArrayToFile(Data, *DataPath))
	{
		return false;
	}

	TSharedRef<FJsonObject> MetaObj = MakeShared<FJsonObject>();
	MetaObj->SetStringField(TEXT("fileName"), SanitizedFileName);
	MetaObj->SetNumberField(TEXT("size"), Data.Num());
	MetaObj->SetStringField(TEXT("sha256"), Sha256);
	if (!ETag.IsEmpty())
	{
		MetaObj->SetStringField(TEXT("etag"), ETag);
	}

	FString MetaStr;
	FJsonSerializer::Serialize(MetaObj, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&MetaStr));
	FFileHelper::SaveStringToFile(MetaStr, *(DataPath + TEXT(".meta.json")));
	return true;
}

void FOnlineTitleFileWasm::EnumerateOpfsTitleHeaders(TArray<FCloudFileHeader>& OutHeaders) const
{
	OutHeaders.Reset();
	const FString RootDir = GetTitleCacheDir();
	TArray<FString> FoundFiles;
	IFileManager::Get().FindFilesRecursive(FoundFiles, *RootDir, TEXT("*"), true, false, false);

	FString NormalizedRoot = RootDir;
	FPaths::NormalizeDirectoryName(NormalizedRoot);
	if (!NormalizedRoot.EndsWith(TEXT("/")))
	{
		NormalizedRoot += TEXT("/");
	}

	for (FString& FullPath : FoundFiles)
	{
		FPaths::NormalizeFilename(FullPath);
		if (FullPath.EndsWith(TEXT(".meta.json")))
		{
			continue;
		}
		FString RelName = FullPath;
		if (!RelName.RemoveFromStart(NormalizedRoot))
		{
			RelName = FPaths::GetCleanFilename(FullPath);
		}
		const int64 Size = IFileManager::Get().FileSize(*FullPath);
		FCloudFileHeader& Header = OutHeaders.Emplace_GetRef(RelName, RelName, int32(FMath::Max<int64>(0, Size)));
		Header.HashType = FName(TEXT("SHA256"));

		FString MetaJson;
		if (FFileHelper::LoadFileToString(MetaJson, *(FullPath + TEXT(".meta.json"))))
		{
			TSharedPtr<FJsonObject> MetaObj;
			if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(MetaJson), MetaObj) && MetaObj.IsValid())
			{
				MetaObj->TryGetStringField(TEXT("sha256"), Header.Hash);
			}
		}
	}
}

bool FOnlineTitleFileWasm::GetFileContents(const FString& FileName, TArray<uint8>& FileContents)
{
	FString Sanitized;
	if (!WasmOnlineStorageUtils::SanitizeStorageFileName(FileName, Sanitized))
	{
		return false;
	}
	if (const FCachedTitleEntry* Found = CachedFiles.Find(Sanitized))
	{
		if (Found->File.AsyncState == EOnlineAsyncTaskState::Done)
		{
			FileContents = Found->File.Data;
			return true;
		}
	}
	return false;
}

bool FOnlineTitleFileWasm::ClearFiles()
{
	for (const TPair<FString, FCachedTitleEntry>& Pair : CachedFiles)
	{
		if (Pair.Value.File.AsyncState == EOnlineAsyncTaskState::InProgress)
		{
			return false;
		}
	}
	CachedFiles.Empty();
	return true;
}

bool FOnlineTitleFileWasm::ClearFile(const FString& FileName)
{
	FString Sanitized;
	if (!WasmOnlineStorageUtils::SanitizeStorageFileName(FileName, Sanitized))
	{
		return false;
	}
	if (const FCachedTitleEntry* Found = CachedFiles.Find(Sanitized))
	{
		if (Found->File.AsyncState == EOnlineAsyncTaskState::InProgress)
		{
			return false;
		}
		CachedFiles.Remove(Sanitized);
	}
	return true;
}

void FOnlineTitleFileWasm::DeleteCachedFiles(bool bSkipEnumerated)
{
	const FString RootDir = GetTitleCacheDir();
	if (!bSkipEnumerated)
	{
		IFileManager::Get().DeleteDirectory(*RootDir, false, true);
		return;
	}

	TSet<FString> EnumeratedSet;
	for (const FCloudFileHeader& Header : FileHeaders)
	{
		FString Sanitized;
		if (WasmOnlineStorageUtils::SanitizeStorageFileName(Header.FileName, Sanitized))
		{
			EnumeratedSet.Add(Sanitized);
		}
	}

	TArray<FString> FoundFiles;
	IFileManager::Get().FindFilesRecursive(FoundFiles, *RootDir, TEXT("*"), true, false, false);

	FString NormalizedRoot = RootDir;
	FPaths::NormalizeDirectoryName(NormalizedRoot);
	if (!NormalizedRoot.EndsWith(TEXT("/")))
	{
		NormalizedRoot += TEXT("/");
	}

	for (FString& FullPath : FoundFiles)
	{
		FPaths::NormalizeFilename(FullPath);
		FString BasePath = FullPath;
		BasePath.RemoveFromEnd(TEXT(".meta.json"));
		FString RelName = BasePath;
		RelName.RemoveFromStart(NormalizedRoot);
		if (!EnumeratedSet.Contains(RelName))
		{
			IFileManager::Get().Delete(*FullPath, false, true, true);
		}
	}
}

bool FOnlineTitleFileWasm::EnumerateFiles(const FPagedQuery& Page)
{
	const FString RestBase = ResolveTitleFileRestUrl();
	if (RestBase.IsEmpty())
	{
		EnumerateOpfsTitleHeaders(FileHeaders);
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak()]()
		{
			if (TSharedPtr<FOnlineTitleFileWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnEnumerateFilesCompleteDelegates(true, FString());
			}
		});
		return true;
	}

	FString Url = RestBase + FString::Printf(TEXT("?start=%d"), FMath::Max(0, Page.Start));
	if (Page.Count >= 0)
	{
		Url += FString::Printf(TEXT("&count=%d"), Page.Count);
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Url);
	Request->SetVerb(TEXT("GET"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	const FString Token = WasmSubsystem->GetBearerAccessToken(0);
	if (!Token.IsEmpty())
	{
		Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	}

	TWeakPtr<FOnlineTitleFileWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	Request->OnProcessRequestComplete().BindLambda([WeakThis](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		TSharedPtr<FOnlineTitleFileWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
		if (!Self.IsValid())
		{
			return;
		}

		if (!bConnected || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
		{
			Self->EnumerateOpfsTitleHeaders(Self->FileHeaders);
			const bool bHasCached = Self->FileHeaders.Num() > 0;
			Self->TriggerOnEnumerateFilesCompleteDelegates(bHasCached, bHasCached ? FString() : TEXT("TitleFile enumeration failed"));
			return;
		}

		Self->FileHeaders.Reset();
		const FString Content = Response->GetContentAsString();
		TArray<TSharedPtr<FJsonValue>> Items;
		TSharedPtr<FJsonObject> RootObj;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Content), RootObj) && RootObj.IsValid())
		{
			const TArray<TSharedPtr<FJsonValue>>* FilesArr = nullptr;
			if (RootObj->TryGetArrayField(TEXT("files"), FilesArr) && FilesArr)
			{
				Items = *FilesArr;
			}
		}
		else
		{
			FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Content), Items);
		}

		for (const TSharedPtr<FJsonValue>& Val : Items)
		{
			if (!Val.IsValid() || Val->Type != EJson::Object)
			{
				continue;
			}
			const TSharedPtr<FJsonObject> Obj = Val->AsObject();
			FString Name;
			if (!Obj->TryGetStringField(TEXT("fileName"), Name) && !Obj->TryGetStringField(TEXT("name"), Name))
			{
				continue;
			}
			int32 Size = 0;
			Obj->TryGetNumberField(TEXT("size"), Size);
			FCloudFileHeader& Header = Self->FileHeaders.Emplace_GetRef(Name, Name, Size);
			Obj->TryGetStringField(TEXT("url"), Header.URL);
			if (Obj->TryGetStringField(TEXT("sha256"), Header.Hash) && !Header.Hash.IsEmpty())
			{
				Header.HashType = FName(TEXT("SHA256"));
			}
		}
		Self->TriggerOnEnumerateFilesCompleteDelegates(true, FString());
	});

	Request->ProcessRequest();
	return true;
}

void FOnlineTitleFileWasm::GetFileList(TArray<FCloudFileHeader>& Files)
{
	Files = FileHeaders;
}

bool FOnlineTitleFileWasm::ReadFile(const FString& FileName)
{
	FString Sanitized;
	if (!WasmOnlineStorageUtils::SanitizeStorageFileName(FileName, Sanitized))
	{
		return false;
	}

	FCachedTitleEntry& Entry = CachedFiles.FindOrAdd(Sanitized);
	if (Entry.File.AsyncState == EOnlineAsyncTaskState::InProgress)
	{
		return true;
	}
	Entry.File.FileName = FileName;

	TArray<uint8> CachedBytes;
	FString CachedETag = Entry.ETag;
	FString CachedSha = Entry.Sha256Hex;
	const bool bHasLocalCache = LoadFromOpfsCache(Sanitized, CachedBytes, CachedETag, CachedSha);

	FString TargetUrl;
	for (const FCloudFileHeader& Header : FileHeaders)
	{
		if (Header.FileName.Equals(FileName, ESearchCase::IgnoreCase) && !Header.URL.IsEmpty())
		{
			TargetUrl = WasmSubsystem->GetEndpointConfig().ResolveHttpUrl(Header.URL);
			break;
		}
	}
	if (TargetUrl.IsEmpty())
	{
		TargetUrl = ResolveTitleFileRestUrl(Sanitized);
	}

	if (TargetUrl.IsEmpty())
	{
		if (bHasLocalCache)
		{
			const uint64 BytesCount = uint64(CachedBytes.Num());
			Entry.File.Data = MoveTemp(CachedBytes);
			Entry.ETag = CachedETag;
			Entry.Sha256Hex = CachedSha;
			Entry.File.AsyncState = EOnlineAsyncTaskState::Done;
			WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), FileName, BytesCount]()
			{
				if (TSharedPtr<FOnlineTitleFileWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
				{
					Self->TriggerOnReadFileProgressDelegates(FileName, BytesCount);
					Self->TriggerOnReadFileCompleteDelegates(true, FileName);
				}
			});
		}
		else
		{
			Entry.File.AsyncState = EOnlineAsyncTaskState::Failed;
			WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), FileName]()
			{
				if (TSharedPtr<FOnlineTitleFileWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
				{
					Self->TriggerOnReadFileCompleteDelegates(false, FileName);
				}
			});
		}
		return true;
	}

	Entry.File.AsyncState = EOnlineAsyncTaskState::InProgress;

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(TargetUrl);
	Request->SetVerb(TEXT("GET"));
	const FString Token = WasmSubsystem->GetBearerAccessToken(0);
	if (!Token.IsEmpty())
	{
		Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	}
	if (bHasLocalCache && !CachedETag.IsEmpty())
	{
		Request->SetHeader(TEXT("If-None-Match"), CachedETag);
	}

	TWeakPtr<FOnlineTitleFileWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	Request->OnRequestProgress64().BindLambda([WeakThis, FileName](FHttpRequestPtr, uint64, uint64 BytesReceived)
	{
		if (TSharedPtr<FOnlineTitleFileWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			Self->TriggerOnReadFileProgressDelegates(FileName, BytesReceived);
		}
	});

	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, FileName, Sanitized, bHasLocalCache, CachedBytes = MoveTemp(CachedBytes), CachedETag, CachedSha](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected) mutable
		{
			TSharedPtr<FOnlineTitleFileWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			FCachedTitleEntry& TargetEntry = Self->CachedFiles.FindOrAdd(Sanitized);
			const int32 Code = Response.IsValid() ? Response->GetResponseCode() : 0;

			if (bConnected && Code == EHttpResponseCodes::NotModified && bHasLocalCache)
			{
				TargetEntry.File.Data = MoveTemp(CachedBytes);
				TargetEntry.ETag = CachedETag;
				TargetEntry.Sha256Hex = CachedSha;
				TargetEntry.File.AsyncState = EOnlineAsyncTaskState::Done;
				Self->TriggerOnReadFileCompleteDelegates(true, FileName);
				return;
			}

			if (bConnected && Response.IsValid() && EHttpResponseCodes::IsOk(Code))
			{
				const TArray<uint8>& Content = Response->GetContent();
				const FString ComputedSha = WasmOnlineStorageUtils::ComputeSha256Hex(Content.GetData(), Content.Num());
				const FString ServerSha = Response->GetHeader(TEXT("X-Content-SHA256")).TrimStartAndEnd();
				if (!ServerSha.IsEmpty() && !ServerSha.Equals(ComputedSha, ESearchCase::IgnoreCase))
				{
					UE_LOG_ONLINE_TITLEFILE(Warning, TEXT("TitleFile '%s' SHA-256 verification failed."), *Sanitized);
					TargetEntry.File.AsyncState = EOnlineAsyncTaskState::Failed;
					Self->TriggerOnReadFileCompleteDelegates(false, FileName);
					return;
				}

				const FString NewETag = Response->GetHeader(TEXT("ETag")).TrimStartAndEnd();
				TargetEntry.File.Data = Content;
				TargetEntry.ETag = NewETag;
				TargetEntry.Sha256Hex = ComputedSha;
				TargetEntry.File.AsyncState = EOnlineAsyncTaskState::Done;
				Self->SaveToOpfsCache(Sanitized, Content, NewETag, ComputedSha);
				Self->TriggerOnReadFileCompleteDelegates(true, FileName);
				return;
			}

			if (bHasLocalCache && Code != EHttpResponseCodes::NotFound)
			{
				TargetEntry.File.Data = MoveTemp(CachedBytes);
				TargetEntry.ETag = CachedETag;
				TargetEntry.Sha256Hex = CachedSha;
				TargetEntry.File.AsyncState = EOnlineAsyncTaskState::Done;
				Self->TriggerOnReadFileCompleteDelegates(true, FileName);
				return;
			}

			TargetEntry.File.AsyncState = EOnlineAsyncTaskState::Failed;
			Self->TriggerOnReadFileCompleteDelegates(false, FileName);
		});

	Request->ProcessRequest();
	return true;
}
