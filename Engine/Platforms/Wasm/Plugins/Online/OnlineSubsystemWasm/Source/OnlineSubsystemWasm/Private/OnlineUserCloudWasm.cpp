// Copyright Epic Games, Inc. All Rights Reserved.

#include "OnlineUserCloudWasm.h"
#include "OnlineSubsystemWasm.h"

#include "GenericPlatform/GenericPlatformHttp.h"
#include "HAL/FileManager.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

FOnlineUserCloudWasm::FOnlineUserCloudWasm(FOnlineSubsystemWasm* InSubsystem)
	: WasmSubsystem(InSubsystem)
{
}

FOnlineUserCloudWasm::~FOnlineUserCloudWasm()
{
	for (TPair<FString, FUserCloudBucket>& BucketPair : UserBuckets)
	{
		for (TPair<FString, TSharedPtr<IHttpRequest, ESPMode::ThreadSafe>>& ReqPair : BucketPair.Value.ActiveWrites)
		{
			if (ReqPair.Value.IsValid())
			{
				ReqPair.Value->CancelRequest();
			}
		}
	}
	UserBuckets.Empty();
}

FString FOnlineUserCloudWasm::GetUserCacheDir(const FUniqueNetId& UserId) const
{
	return FPaths::ProjectSavedDir() / TEXT("OnlineCloud") / WasmOnlineStorageUtils::SanitizeBucketComponent(UserId.ToString());
}

FString FOnlineUserCloudWasm::ResolveUserCloudRestUrl(const FUniqueNetId& UserId, const FString& SanitizedFileName) const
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

	FString Url = Base + TEXT("/cloud/") + FGenericPlatformHttp::UrlEncode(UserId.ToString());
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

bool FOnlineUserCloudWasm::LoadFromOpfsCache(const FUniqueNetId& UserId, const FString& SanitizedFileName, TArray<uint8>& OutData, FString& OutETag, FString& OutSha256) const
{
	const FString DataPath = GetUserCacheDir(UserId) / SanitizedFileName;
	if (!FFileHelper::LoadFileToArray(OutData, *DataPath))
	{
		return false;
	}

	OutETag.Empty();
	OutSha256.Empty();
	const FString MetaPath = DataPath + TEXT(".meta.json");
	FString MetaJson;
	if (FFileHelper::LoadFileToString(MetaJson, *MetaPath))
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
		UE_LOG_ONLINE_CLOUD(Warning, TEXT("OPFS cached cloud file '%s' failed SHA-256 verification; evicting."), *SanitizedFileName);
		OutData.Empty();
		return false;
	}
	OutSha256 = ComputedSha;
	return true;
}

bool FOnlineUserCloudWasm::SaveToOpfsCache(const FUniqueNetId& UserId, const FString& SanitizedFileName, const TArray<uint8>& Data, const FString& ETag, const FString& Sha256) const
{
	const FString DataPath = GetUserCacheDir(UserId) / SanitizedFileName;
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

bool FOnlineUserCloudWasm::DeleteFromOpfsCache(const FUniqueNetId& UserId, const FString& SanitizedFileName) const
{
	const FString DataPath = GetUserCacheDir(UserId) / SanitizedFileName;
	const bool bDeletedData = IFileManager::Get().Delete(*DataPath, false, true, true);
	IFileManager::Get().Delete(*(DataPath + TEXT(".meta.json")), false, true, true);
	return bDeletedData;
}

void FOnlineUserCloudWasm::EnumerateOpfsCacheHeaders(const FUniqueNetId& UserId, TArray<FCloudFileHeader>& OutHeaders) const
{
	OutHeaders.Reset();
	const FString RootDir = GetUserCacheDir(UserId);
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

bool FOnlineUserCloudWasm::GetFileContents(const FUniqueNetId& UserId, const FString& FileName, TArray<uint8>& FileContents)
{
	FString Sanitized;
	if (!WasmOnlineStorageUtils::SanitizeStorageFileName(FileName, Sanitized))
	{
		return false;
	}
	if (const FUserCloudBucket* Bucket = UserBuckets.Find(UserId.ToString()))
	{
		if (const FCachedCloudEntry* Entry = Bucket->Entries.Find(Sanitized))
		{
			if (Entry->File.AsyncState == EOnlineAsyncTaskState::Done)
			{
				FileContents = Entry->File.Data;
				return true;
			}
		}
	}
	return false;
}

bool FOnlineUserCloudWasm::ClearFiles(const FUniqueNetId& UserId)
{
	FUserCloudBucket* Bucket = UserBuckets.Find(UserId.ToString());
	if (!Bucket)
	{
		return true;
	}
	for (const TPair<FString, FCachedCloudEntry>& Pair : Bucket->Entries)
	{
		if (Pair.Value.File.AsyncState == EOnlineAsyncTaskState::InProgress)
		{
			return false;
		}
	}
	Bucket->Entries.Empty();
	return true;
}

bool FOnlineUserCloudWasm::ClearFile(const FUniqueNetId& UserId, const FString& FileName)
{
	FString Sanitized;
	if (!WasmOnlineStorageUtils::SanitizeStorageFileName(FileName, Sanitized))
	{
		return false;
	}
	FUserCloudBucket* Bucket = UserBuckets.Find(UserId.ToString());
	if (!Bucket)
	{
		return true;
	}
	if (const FCachedCloudEntry* Entry = Bucket->Entries.Find(Sanitized))
	{
		if (Entry->File.AsyncState == EOnlineAsyncTaskState::InProgress)
		{
			return false;
		}
		Bucket->Entries.Remove(Sanitized);
	}
	return true;
}

void FOnlineUserCloudWasm::EnumerateUserFiles(const FUniqueNetId& UserId)
{
	if (!UserId.IsValid())
	{
		FUniqueNetIdWasmRef EmptyId = FUniqueNetIdWasm::EmptyId();
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), EmptyId]()
		{
			if (TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnEnumerateUserFilesCompleteDelegates(false, *EmptyId);
			}
		});
		return;
	}

	FUniqueNetIdWasmRef UserIdCopy = FUniqueNetIdWasm::Create(UserId.ToString());
	const FString RestUrl = ResolveUserCloudRestUrl(UserId);
	if (RestUrl.IsEmpty())
	{
		FUserCloudBucket& Bucket = UserBuckets.FindOrAdd(UserId.ToString());
		EnumerateOpfsCacheHeaders(UserId, Bucket.Headers);
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), UserIdCopy]()
		{
			if (TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnEnumerateUserFilesCompleteDelegates(true, *UserIdCopy);
			}
		});
		return;
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RestUrl);
	Request->SetVerb(TEXT("GET"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	const FString Token = WasmSubsystem->GetBearerAccessTokenForUser(UserId);
	if (!Token.IsEmpty())
	{
		Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	}

	TWeakPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, UserIdCopy](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
		{
			TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
			if (!Self.IsValid())
			{
				return;
			}
			FUserCloudBucket& Bucket = Self->UserBuckets.FindOrAdd(UserIdCopy->ToString());
			if (!bConnected || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
			{
				Self->EnumerateOpfsCacheHeaders(*UserIdCopy, Bucket.Headers);
				Self->TriggerOnEnumerateUserFilesCompleteDelegates(Bucket.Headers.Num() > 0, *UserIdCopy);
				return;
			}

			Bucket.Headers.Reset();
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
				const TSharedPtr<FJsonObject> FileObj = Val->AsObject();
				FString Name;
				if (!FileObj->TryGetStringField(TEXT("fileName"), Name) && !FileObj->TryGetStringField(TEXT("name"), Name))
				{
					continue;
				}
				int32 Size = 0;
				FileObj->TryGetNumberField(TEXT("size"), Size);
				FCloudFileHeader& Header = Bucket.Headers.Emplace_GetRef(Name, Name, Size);
				if (FileObj->TryGetStringField(TEXT("sha256"), Header.Hash) && !Header.Hash.IsEmpty())
				{
					Header.HashType = FName(TEXT("SHA256"));
				}
			}
			Self->TriggerOnEnumerateUserFilesCompleteDelegates(true, *UserIdCopy);
		});

	Request->ProcessRequest();
}

void FOnlineUserCloudWasm::GetUserFileList(const FUniqueNetId& UserId, TArray<FCloudFileHeader>& UserFiles)
{
	if (const FUserCloudBucket* Bucket = UserBuckets.Find(UserId.ToString()))
	{
		UserFiles = Bucket->Headers;
	}
	else
	{
		UserFiles.Reset();
	}
}

bool FOnlineUserCloudWasm::ReadUserFile(const FUniqueNetId& UserId, const FString& FileName)
{
	FString Sanitized;
	if (!UserId.IsValid() || !WasmOnlineStorageUtils::SanitizeStorageFileName(FileName, Sanitized))
	{
		return false;
	}

	FUniqueNetIdWasmRef UserIdCopy = FUniqueNetIdWasm::Create(UserId.ToString());
	FUserCloudBucket& Bucket = UserBuckets.FindOrAdd(UserId.ToString());
	FCachedCloudEntry& Entry = Bucket.Entries.FindOrAdd(Sanitized);
	if (Entry.File.AsyncState == EOnlineAsyncTaskState::InProgress)
	{
		return true;
	}
	Entry.File.FileName = FileName;

	TArray<uint8> CachedBytes;
	FString CachedETag = Entry.ETag;
	FString CachedSha = Entry.Sha256Hex;
	const bool bHasLocalCache = LoadFromOpfsCache(UserId, Sanitized, CachedBytes, CachedETag, CachedSha);

	const FString RestUrl = ResolveUserCloudRestUrl(UserId, Sanitized);
	if (RestUrl.IsEmpty())
	{
		if (bHasLocalCache)
		{
			Entry.File.Data = MoveTemp(CachedBytes);
			Entry.ETag = CachedETag;
			Entry.Sha256Hex = CachedSha;
			Entry.File.AsyncState = EOnlineAsyncTaskState::Done;
		}
		else
		{
			Entry.File.AsyncState = EOnlineAsyncTaskState::Failed;
		}
		const bool bOk = bHasLocalCache;
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), bOk, UserIdCopy, FileName]()
		{
			if (TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnReadUserFileCompleteDelegates(bOk, *UserIdCopy, FileName);
			}
		});
		return true;
	}

	Entry.File.AsyncState = EOnlineAsyncTaskState::InProgress;

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RestUrl);
	Request->SetVerb(TEXT("GET"));
	const FString Token = WasmSubsystem->GetBearerAccessTokenForUser(UserId);
	if (!Token.IsEmpty())
	{
		Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	}
	if (bHasLocalCache && !CachedETag.IsEmpty())
	{
		Request->SetHeader(TEXT("If-None-Match"), CachedETag);
	}

	TWeakPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, UserIdCopy, FileName, Sanitized, bHasLocalCache, CachedBytes = MoveTemp(CachedBytes), CachedETag, CachedSha](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected) mutable
		{
			TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			FUserCloudBucket& TargetBucket = Self->UserBuckets.FindOrAdd(UserIdCopy->ToString());
			FCachedCloudEntry& TargetEntry = TargetBucket.Entries.FindOrAdd(Sanitized);

			const int32 Code = Response.IsValid() ? Response->GetResponseCode() : 0;
			if (bConnected && Code == EHttpResponseCodes::NotModified && bHasLocalCache)
			{
				TargetEntry.File.Data = MoveTemp(CachedBytes);
				TargetEntry.ETag = CachedETag;
				TargetEntry.Sha256Hex = CachedSha;
				TargetEntry.File.AsyncState = EOnlineAsyncTaskState::Done;
				Self->TriggerOnReadUserFileCompleteDelegates(true, *UserIdCopy, FileName);
				return;
			}

			if (bConnected && Response.IsValid() && EHttpResponseCodes::IsOk(Code))
			{
				const TArray<uint8>& Content = Response->GetContent();
				const FString ComputedSha = WasmOnlineStorageUtils::ComputeSha256Hex(Content.GetData(), Content.Num());
				const FString ServerSha = Response->GetHeader(TEXT("X-Content-SHA256")).TrimStartAndEnd();
				if (!ServerSha.IsEmpty() && !ServerSha.Equals(ComputedSha, ESearchCase::IgnoreCase))
				{
					UE_LOG_ONLINE_CLOUD(Warning, TEXT("Cloud file '%s' SHA-256 mismatch from server."), *Sanitized);
					TargetEntry.File.AsyncState = EOnlineAsyncTaskState::Failed;
					Self->TriggerOnReadUserFileCompleteDelegates(false, *UserIdCopy, FileName);
					return;
				}

				const FString NewETag = Response->GetHeader(TEXT("ETag")).TrimStartAndEnd();
				TargetEntry.File.Data = Content;
				TargetEntry.ETag = NewETag;
				TargetEntry.Sha256Hex = ComputedSha;
				TargetEntry.File.AsyncState = EOnlineAsyncTaskState::Done;
				Self->SaveToOpfsCache(*UserIdCopy, Sanitized, Content, NewETag, ComputedSha);
				Self->TriggerOnReadUserFileCompleteDelegates(true, *UserIdCopy, FileName);
				return;
			}

			if (bHasLocalCache && Code != EHttpResponseCodes::NotFound)
			{
				TargetEntry.File.Data = MoveTemp(CachedBytes);
				TargetEntry.ETag = CachedETag;
				TargetEntry.Sha256Hex = CachedSha;
				TargetEntry.File.AsyncState = EOnlineAsyncTaskState::Done;
				Self->TriggerOnReadUserFileCompleteDelegates(true, *UserIdCopy, FileName);
				return;
			}

			TargetEntry.File.AsyncState = EOnlineAsyncTaskState::Failed;
			Self->TriggerOnReadUserFileCompleteDelegates(false, *UserIdCopy, FileName);
		});

	Request->ProcessRequest();
	return true;
}

bool FOnlineUserCloudWasm::WriteUserFile(const FUniqueNetId& UserId, const FString& FileName, TArray<uint8>& FileContents, bool bCompressBeforeUpload)
{
	FString Sanitized;
	if (!UserId.IsValid() || !WasmOnlineStorageUtils::SanitizeStorageFileName(FileName, Sanitized))
	{
		return false;
	}

	FUniqueNetIdWasmRef UserIdCopy = FUniqueNetIdWasm::Create(UserId.ToString());
	FUserCloudBucket& Bucket = UserBuckets.FindOrAdd(UserId.ToString());
	if (Bucket.ActiveWrites.Contains(Sanitized))
	{
		return false;
	}

	FCachedCloudEntry& Entry = Bucket.Entries.FindOrAdd(Sanitized);
	const FString PriorETag = Entry.ETag;
	const FString Sha256Hex = WasmOnlineStorageUtils::ComputeSha256Hex(FileContents.GetData(), FileContents.Num());

	Entry.File.FileName = FileName;
	Entry.File.Data = FileContents;
	Entry.Sha256Hex = Sha256Hex;
	Entry.File.AsyncState = EOnlineAsyncTaskState::Done;

	// Write-through to OPFS local cache immediately for offline resilience.
	const bool bSavedLocal = SaveToOpfsCache(UserId, Sanitized, FileContents, PriorETag, Sha256Hex);

	const FString RestUrl = ResolveUserCloudRestUrl(UserId, Sanitized);
	if (RestUrl.IsEmpty())
	{
		const uint64 TotalWritten = uint64(FileContents.Num());
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), bSavedLocal, TotalWritten, UserIdCopy, FileName]()
		{
			if (TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				if (bSavedLocal)
				{
					Self->TriggerOnWriteUserFileProgress64Delegates(TotalWritten, *UserIdCopy, FileName);
				}
				Self->TriggerOnWriteUserFileCompleteDelegates(bSavedLocal, *UserIdCopy, FileName);
			}
		});
		return true;
	}

	TArray<uint8> UploadPayload;
	bool bGzipEncoded = false;
	if (bCompressBeforeUpload && FileContents.Num() > 0)
	{
		int32 CompressedSize = FCompression::CompressMemoryBound(NAME_Gzip, FileContents.Num());
		UploadPayload.SetNumUninitialized(CompressedSize);
		if (FCompression::CompressMemory(NAME_Gzip, UploadPayload.GetData(), CompressedSize, FileContents.GetData(), FileContents.Num()))
		{
			UploadPayload.SetNum(CompressedSize);
			bGzipEncoded = true;
		}
		else
		{
			UploadPayload = FileContents;
		}
	}
	else
	{
		UploadPayload = FileContents;
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RestUrl);
	Request->SetVerb(TEXT("PUT"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/octet-stream"));
	Request->SetHeader(TEXT("X-Content-SHA256"), Sha256Hex);
	if (bGzipEncoded)
	{
		Request->SetHeader(TEXT("Content-Encoding"), TEXT("gzip"));
	}
	if (!PriorETag.IsEmpty())
	{
		Request->SetHeader(TEXT("If-Match"), PriorETag);
	}
	const FString Token = WasmSubsystem->GetBearerAccessTokenForUser(UserId);
	if (!Token.IsEmpty())
	{
		Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	}
	Request->SetContent(MoveTemp(UploadPayload));

	TWeakPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	Request->OnRequestProgress64().BindLambda([WeakThis, UserIdCopy, FileName](FHttpRequestPtr, uint64 BytesSent, uint64)
	{
		if (TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			Self->TriggerOnWriteUserFileProgress64Delegates(BytesSent, *UserIdCopy, FileName);
		}
	});

	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, UserIdCopy, FileName, Sanitized, Sha256Hex](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
		{
			TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			FUserCloudBucket& TargetBucket = Self->UserBuckets.FindOrAdd(UserIdCopy->ToString());
			if (!TargetBucket.ActiveWrites.Remove(Sanitized))
			{
				// Canceled via CancelWriteUserFile.
				return;
			}

			const int32 Code = Response.IsValid() ? Response->GetResponseCode() : 0;
			if (Code == EHttpResponseCodes::PrecondFailed)
			{
				UE_LOG_ONLINE_CLOUD(Warning, TEXT("Cloud file '%s' write rejected due to ETag conflict (HTTP 412)."), *Sanitized);
				Self->TriggerOnWriteUserFileCompleteDelegates(false, *UserIdCopy, FileName);
				return;
			}

			const bool bOk = bConnected && Response.IsValid() && EHttpResponseCodes::IsOk(Code);
			if (bOk)
			{
				const FString NewETag = Response->GetHeader(TEXT("ETag")).TrimStartAndEnd();
				if (FCachedCloudEntry* Cached = TargetBucket.Entries.Find(Sanitized))
				{
					Cached->ETag = NewETag;
					Self->SaveToOpfsCache(*UserIdCopy, Sanitized, Cached->File.Data, NewETag, Sha256Hex);
				}
			}
			Self->TriggerOnWriteUserFileCompleteDelegates(bOk, *UserIdCopy, FileName);
		});

	Bucket.ActiveWrites.Add(Sanitized, Request);
	Request->ProcessRequest();
	return true;
}

void FOnlineUserCloudWasm::CancelWriteUserFile(const FUniqueNetId& UserId, const FString& FileName)
{
	FString Sanitized;
	FUniqueNetIdWasmRef UserIdCopy = FUniqueNetIdWasm::Create(UserId.ToString());
	bool bCanceled = false;

	if (WasmOnlineStorageUtils::SanitizeStorageFileName(FileName, Sanitized))
	{
		if (FUserCloudBucket* Bucket = UserBuckets.Find(UserId.ToString()))
		{
			TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> InFlight;
			if (Bucket->ActiveWrites.RemoveAndCopyValue(Sanitized, InFlight) && InFlight.IsValid())
			{
				InFlight->CancelRequest();
				bCanceled = true;
			}
		}
	}

	WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), bCanceled, UserIdCopy, FileName]()
	{
		if (TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			Self->TriggerOnWriteUserFileCanceledDelegates(bCanceled, *UserIdCopy, FileName);
		}
	});
}

bool FOnlineUserCloudWasm::DeleteUserFile(const FUniqueNetId& UserId, const FString& FileName, bool bShouldCloudDelete, bool bShouldLocallyDelete)
{
	FString Sanitized;
	if (!UserId.IsValid() || !WasmOnlineStorageUtils::SanitizeStorageFileName(FileName, Sanitized))
	{
		return false;
	}

	FUniqueNetIdWasmRef UserIdCopy = FUniqueNetIdWasm::Create(UserId.ToString());
	bool bLocalOk = true;
	if (bShouldLocallyDelete)
	{
		ClearFile(UserId, FileName);
		DeleteFromOpfsCache(UserId, Sanitized);
	}

	const FString RestUrl = bShouldCloudDelete ? ResolveUserCloudRestUrl(UserId, Sanitized) : FString();
	if (!bShouldCloudDelete || RestUrl.IsEmpty())
	{
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), bLocalOk, UserIdCopy, FileName]()
		{
			if (TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				Self->TriggerOnDeleteUserFileCompleteDelegates(bLocalOk, *UserIdCopy, FileName);
			}
		});
		return true;
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RestUrl);
	Request->SetVerb(TEXT("DELETE"));
	const FString Token = WasmSubsystem->GetBearerAccessTokenForUser(UserId);
	if (!Token.IsEmpty())
	{
		Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	}

	TWeakPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	Request->OnProcessRequestComplete().BindLambda([WeakThis, UserIdCopy, FileName](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		if (TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
		{
			const int32 Code = Response.IsValid() ? Response->GetResponseCode() : 0;
			const bool bOk = bConnected && Response.IsValid() && (EHttpResponseCodes::IsOk(Code) || Code == EHttpResponseCodes::NotFound);
			Self->TriggerOnDeleteUserFileCompleteDelegates(bOk, *UserIdCopy, FileName);
		}
	});
	Request->ProcessRequest();
	return true;
}

bool FOnlineUserCloudWasm::RequestUsageInfo(const FUniqueNetId& UserId)
{
	if (!UserId.IsValid())
	{
		return false;
	}

	FUniqueNetIdWasmRef UserIdCopy = FUniqueNetIdWasm::Create(UserId.ToString());
	const FString RestUrl = ResolveUserCloudRestUrl(UserId);

	auto ComputeLocalUsage = [this, &UserId]() -> int64
	{
		TArray<FCloudFileHeader> LocalHeaders;
		EnumerateOpfsCacheHeaders(UserId, LocalHeaders);
		int64 Total = 0;
		for (const FCloudFileHeader& H : LocalHeaders)
		{
			Total += H.FileSize;
		}
		return Total;
	};

	if (RestUrl.IsEmpty())
	{
		const int64 Used = ComputeLocalUsage();
		WasmSubsystem->ExecuteNextTick([WeakThis = AsWeak(), UserIdCopy, Used]()
		{
			if (TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin())
			{
				TOptional<int64> Quota;
				Self->TriggerOnRequestUsageInfoCompleteDelegates(true, *UserIdCopy, Used, Quota);
			}
		});
		return true;
	}

	TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(RestUrl + TEXT("?usage=1"));
	Request->SetVerb(TEXT("GET"));
	Request->SetHeader(TEXT("Accept"), TEXT("application/json"));
	const FString Token = WasmSubsystem->GetBearerAccessTokenForUser(UserId);
	if (!Token.IsEmpty())
	{
		Request->SetHeader(TEXT("Authorization"), TEXT("Bearer ") + Token);
	}

	TWeakPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> WeakThis = AsWeak();
	const int64 FallbackLocalBytes = ComputeLocalUsage();
	Request->OnProcessRequestComplete().BindLambda([WeakThis, UserIdCopy, FallbackLocalBytes](FHttpRequestPtr, FHttpResponsePtr Response, bool bConnected)
	{
		TSharedPtr<FOnlineUserCloudWasm, ESPMode::ThreadSafe> Self = WeakThis.Pin();
		if (!Self.IsValid())
		{
			return;
		}

		int64 BytesUsed = FallbackLocalBytes;
		TOptional<int64> TotalQuota;
		bool bOk = false;
		if (bConnected && Response.IsValid() && EHttpResponseCodes::IsOk(Response->GetResponseCode()))
		{
			TSharedPtr<FJsonObject> JsonObj;
			if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), JsonObj) && JsonObj.IsValid())
			{
				double UsedNum = 0.0;
				if (JsonObj->TryGetNumberField(TEXT("bytesUsed"), UsedNum))
				{
					BytesUsed = int64(UsedNum);
				}
				double QuotaNum = 0.0;
				if (JsonObj->TryGetNumberField(TEXT("totalQuota"), QuotaNum) && QuotaNum > 0.0)
				{
					TotalQuota = int64(QuotaNum);
				}
				bOk = true;
			}
		}
		Self->TriggerOnRequestUsageInfoCompleteDelegates(bOk, *UserIdCopy, BytesUsed, TotalQuota);
	});
	Request->ProcessRequest();
	return true;
}

void FOnlineUserCloudWasm::DumpCloudState(const FUniqueNetId& UserId)
{
	const FUserCloudBucket* Bucket = UserBuckets.Find(UserId.ToString());
	UE_LOG_ONLINE_CLOUD(Log, TEXT("Wasm UserCloud state for %s: %d headers, %d cached entries"),
		*UserId.ToDebugString(),
		Bucket ? Bucket->Headers.Num() : 0,
		Bucket ? Bucket->Entries.Num() : 0);
}

void FOnlineUserCloudWasm::DumpCloudFileState(const FUniqueNetId& UserId, const FString& FileName)
{
	FString Sanitized;
	if (!WasmOnlineStorageUtils::SanitizeStorageFileName(FileName, Sanitized))
	{
		return;
	}
	if (const FUserCloudBucket* Bucket = UserBuckets.Find(UserId.ToString()))
	{
		if (const FCachedCloudEntry* Entry = Bucket->Entries.Find(Sanitized))
		{
			UE_LOG_ONLINE_CLOUD(Log, TEXT("Wasm UserCloud file '%s': %d bytes, state=%d, sha256=%s"),
				*Sanitized, Entry->File.Data.Num(), int32(Entry->File.AsyncState), *Entry->Sha256Hex);
			return;
		}
	}
	UE_LOG_ONLINE_CLOUD(Log, TEXT("Wasm UserCloud file '%s': not in memory cache"), *Sanitized);
}
