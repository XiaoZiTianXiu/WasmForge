// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Command.h"
#include "Common.h"

#include "Async/Async.h"
#include "Async/Mutex.h"
#include "Containers/Queue.h"
#include "HAL/FileManager.h"
#include "IO/IoBuffer.h"
#include "IO/IoChunkEncoding.h"
#include "IO/IoStore.h"
#include "IO/IoStoreOnDemand.h"
#include "IO/Serialization/OnDemandContainerToc.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/KeyChainUtilities.h"
#include "Misc/Paths.h"
#include "Misc/PathViews.h"
#include "S3/S3Client.h"
#include "Serialization/CompactBinarySerialization.h"
#include "Serialization/CompactBinaryWriter.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/LargeMemoryWriter.h"
#include "UploadQueue.h"
#include "Upload.h"
#include "HAL/PlatformFileManager.h"
#include "Ssl.h"

namespace UE::IoStore::Tool
{

////////////////////////////////////////////////////////////////////////////////
struct FPullParams
{
	FString DestinationDirectory;
	FString TocPath;

	FString ServiceUrl;
	FString MirrorUrl;
	FString Bucket;
	FString BucketPrefix;
	FString IasPrefix;
	FString IadPrefix;
	FString AccessKey;
	FString SecretKey;
	FString SessionToken;
	FString TargetPlatform;
	FString CredentialsFile;
	FString CredentialsFileKeyName;
	FString EncryptionKeyName;
	FString HostGroupName;
	int32 MaxConcurrentDownloads = 16;
	bool GenerateTestChunksOnly = false;

	FIoStatus Validate() const;
};

FIoStatus FPullParams::Validate() const
{
	if (!AccessKey.IsEmpty() && SecretKey.IsEmpty())
	{
		return FIoStatus(EIoErrorCode::InvalidParameter, TEXT("Invalid secret key"));
	}
	else if (AccessKey.IsEmpty() && !SecretKey.IsEmpty())
	{
		return FIoStatus(EIoErrorCode::InvalidParameter, TEXT("Invalid access key"));
	}

	if (!CredentialsFile.IsEmpty() && CredentialsFileKeyName.IsEmpty())
	{
		return FIoStatus(EIoErrorCode::InvalidParameter, TEXT("Invalid credential file key name"));
	}

	if (ServiceUrl.IsEmpty())
	{
		return FIoStatus(EIoErrorCode::InvalidParameter, TEXT("Service URL needs to be specified"));
	}

	return FIoStatus::Ok;
}

////////////////////////////////////////////////////////////////////////////////
struct FTocInfo
{
	FIoHash Hash = FIoHash::Zero;
	FString Path;
	uint64	Size = 0;
};

////////////////////////////////////////////////////////////////////////////////
struct FPullResult
{
	bool		Success;
};

static FPullParams BuildPullParams(const FContext& Context)
{
	FPullParams Ret;

	Ret.TocPath						= Context.Get<FStringView>(TEXT("TocPath"),							Ret.TocPath);
	Ret.ServiceUrl					= Context.Get<FStringView>(TEXT("-ServiceUrl"),						Ret.ServiceUrl);
	Ret.Bucket						= Context.Get<FStringView>(TEXT("-Bucket"),							Ret.Bucket);
	Ret.BucketPrefix				= Context.Get<FStringView>(TEXT("-BucketPrefix"),					Ret.BucketPrefix);
	Ret.AccessKey					= Context.Get<FStringView>(TEXT("-AccessKey"),						Ret.AccessKey);
	Ret.SecretKey					= Context.Get<FStringView>(TEXT("-SecretKey"),						Ret.SecretKey);
	Ret.DestinationDirectory		= Context.Get<FStringView>(TEXT("-DestinationDir"),					Ret.DestinationDirectory);
	Ret.CredentialsFile				= Context.Get<FStringView>(TEXT("-CredentialsFile"),				Ret.CredentialsFile);
	Ret.CredentialsFileKeyName		= Context.Get<FStringView>(TEXT("-CredentialsFileKeyName"),			Ret.CredentialsFileKeyName);
	Ret.MirrorUrl					= Context.Get<FStringView>(TEXT("-MirrorUrl"),						Ret.MirrorUrl);
	Ret.MaxConcurrentDownloads		= Context.Get<int32>(TEXT("-MaxConcurrentDownloads"),				16);
	Ret.IasPrefix					= Context.Get<FStringView>(TEXT("-IasBucketPrefix"),				Ret.IasPrefix);
	Ret.IadPrefix					= Context.Get<FStringView>(TEXT("-IadBucketPrefix"),				Ret.IadPrefix);
	Ret.GenerateTestChunksOnly		= Context.Get<bool>(TEXT("-GenerateTestChunksOnly"),				Ret.GenerateTestChunksOnly);

	return Ret;
}

static TArray<UE::IoStore::Serialization::V2::FOnDemandTocReader> GetToc(const FString& Path)
{
	using namespace UE::IoStore::Serialization;
	using namespace UE::IoStore::Serialization::V2;

	TArray<FString> TocFilePaths;
	if (IFileManager::Get().FileExists(*Path))
	{
		TocFilePaths.Add(Path);
	}
	else
	{
		TArray<FString> Filenames;
		IFileManager::Get().FindFiles(Filenames, *Path, FOnDemandFileExt::Toc);
		for (const FString& Filename : Filenames)
		{
			TocFilePaths.Add(Path / Filename);
		}
	}

	TArray<FOnDemandTocReader>  TocReaders;
	for (const FString& TocPath : TocFilePaths)
	{
		TIoStatusOr<FOnDemandTocReader> Reader = FOnDemandTocReader::Read(TocPath);
		if (Reader.IsOk())
		{
			UE_LOGF(LogIoStoreOnDemand, Display, "Loaded TOC file '%ls'", *TocPath);
			TocReaders.Add(Reader.ConsumeValueOrDie());
		}
		else
		{
			UE_LOGF(LogIoStoreOnDemand, Error, "Failed to read TOC file at '%ls', reason: '%ls'", *TocPath, *Reader.Status().ToString());
		}
	}

	return TocReaders;
}

static void DownloadContainer(const UE::IoStore::Serialization::V2::FOnDemandTocReader& TocReader, FS3Client& Client, const FPullParams& Params, FTransferQueue& Queue)
{
	using namespace UE::IoStore::Serialization;
	using namespace UE::IoStore::Serialization::V2;

	FString RelativePath = TEXT("Chunks");
	RelativePath.ToLowerInline();

	for (const FOnDemandContainerEntry& ContainerEntry : TocReader.Containers())
	{
		FOnDemandTocStorage Storage;
		TIoStatusOr<FOnDemandContainerTocView> ContainerResult = TocReader.ReadContainer(ContainerEntry, Storage, EOnDemandTocReaderOptions::None);
		if (!ContainerResult.IsOk())
		{
			UE_LOGF(LogIoStoreOnDemand, Error, "Failed to read container '%s'", TocReader.GetString(ContainerEntry.ContainerName).GetData());
			continue;
		}

		FOnDemandContainerTocView Container = ContainerResult.ConsumeValueOrDie();
		FString BucketPrefix = Params.BucketPrefix;
		if (Container.Header.ContainerFlags() == FOnDemandContainerTocHeaderView::EContainerFlags::InstallOnDemand && !Params.IadPrefix.IsEmpty())
		{
			BucketPrefix = Params.IadPrefix;
		}
		else if (Container.Header.ContainerFlags() == FOnDemandContainerTocHeaderView::EContainerFlags::StreamOnDemand && !Params.IasPrefix.IsEmpty())
		{
			BucketPrefix = Params.IasPrefix;
		}
		
		for (const FOnDemandPartitionEntry& PartitionEntry : Container.PartitionEntries)
		{
			const FString Hash = LexToString(PartitionEntry.Hash);

			TStringBuilder<256> Key;
			Key << BucketPrefix
				<< TEXT("/")
				<< RelativePath
				<< TEXT("/") << Hash.Left(2)
				<< TEXT("/") << Hash
				<< UE::IoStore::Serialization::FOnDemandFileExt::Partition;

			Queue.Enqueue(Key);
		}
	}
}

static TIoStatusOr<FPullResult> PullCdnSnapshot(const FPullParams& Params)
{
	FPullResult Result { .Success = false };

	FS3ClientConfig Config;
	Config.ServiceUrl = Params.ServiceUrl;
	
	TArray<UE::IoStore::Serialization::V2::FOnDemandTocReader> TocReaders = GetToc(Params.TocPath);
	if (TocReaders.IsEmpty())
	{
		UE_LOGF(LogIoStoreOnDemand, Error, "Failed to find container TOC files under '%ls'", *Params.TocPath);
		return FIoStatus(EIoErrorCode::FileNotOpen, TEXT("Failed to find the on demand TOC file"));
	}

	FS3ClientCredentials Credentials;
	if (!Params.CredentialsFile.IsEmpty())
	{
		UE_LOGF(LogIoStoreOnDemand, Display, "Loading credentials file '%ls'", *Params.CredentialsFile);
		FS3CredentialsProfileStore CredentialsStore = FS3CredentialsProfileStore::FromFile(Params.CredentialsFile);
		if (!CredentialsStore.TryGetCredentials(Params.CredentialsFileKeyName, Credentials))
		{
			return FIoStatus(EIoErrorCode::InvalidParameter, TEXT("Failed to find valid credentials in the credentials file"));
		}
		else
		{
			UE_LOGF(LogIoStoreOnDemand, Display, "Found credentials for '%ls'", *Params.CredentialsFileKeyName);
		}
	}
	else if (!Params.AccessKey.IsEmpty())
	{
		Credentials = FS3ClientCredentials(Params.AccessKey, Params.SecretKey, Params.SessionToken);
	}

	FS3Client Client(Config, Credentials);

	TSharedPtr<FTransferQueue> CdnMirrorQueue;
	TUniquePtr<FS3Client> CdnMirror;
	if (!Params.MirrorUrl.IsEmpty())
	{
		Config.ServiceUrl = Params.MirrorUrl;
		CdnMirror.Reset(new FS3Client(Config, Credentials));
		CdnMirrorQueue = MakeShared<FTransferQueue>(*CdnMirror, TEXT(""), Params.MaxConcurrentDownloads);
	

		if (!Params.GenerateTestChunksOnly)
		{
			auto DownloadCallback = [CdnMirrorQueue, DestinationDirectory = Params.DestinationDirectory](FS3Client& InClient, const FString& Bucket, const FTransferQueue::FQueueEntry& Entry) -> bool
			{
				FS3GetObjectResponse Response = InClient.GetObject(FS3GetObjectRequest{ TEXT(""), Entry.Key });
				if (!Response.IsOk())
				{
					TStringBuilder<256> ResponseErrorMsg;
					Response.GetErrorResponse(ResponseErrorMsg);
					UE_LOGF(LogIoStoreOnDemand, Warning, "Failed to fetch partition '%ls', reason: %ls", *Entry.Key, ResponseErrorMsg.ToString());
					return false;
				}
				else
				{
					UE_LOGF(LogIoStoreOnDemand, Display, "Downloaded '%ls'", *Entry.Key);
				}

				if (!DestinationDirectory.IsEmpty())
				{
					TUniquePtr<FArchive> DestFile(IFileManager::Get().CreateFileWriter(*FPaths::Combine(DestinationDirectory, Entry.Key)));
					if (DestFile)
					{
						TArray<uint8> Buf;
						DestFile->Serialize(const_cast<void*>(Response.GetBody().GetData()), Response.GetBody().GetSize());
					}
				}

				if (CdnMirrorQueue)
				{
					FIoBuffer Buffer(FIoBuffer::Clone, Response.GetBody().GetData(), Response.GetBody().GetSize());
					CdnMirrorQueue->Enqueue(Entry.Key, Buffer);
				}

				return true;
			};

			FTransferQueue DownloadQueue(Client, Params.Bucket, Params.MaxConcurrentDownloads, DownloadCallback);

			for (auto& Reader : TocReaders)
			{
				DownloadContainer(Reader, Client, Params, DownloadQueue);
			}

			if (!DownloadQueue.Flush())
			{
				return FIoStatus(EIoErrorCode::WriteError, TEXT("Failed to download chunks"));
			}

			if (!CdnMirrorQueue->Flush())
			{
				return FIoStatus(EIoErrorCode::WriteError, TEXT("Failed to upload chunks"));
			}
		}

		FString IasPrefix = FString::Printf(TEXT("%s/chunks"), *Params.IasPrefix);
		FString IadPrefix = FString::Printf(TEXT("%s/chunks"), *Params.IadPrefix);
		UE::IoStore::Tool::Upload::GenerateTestChunks(*CdnMirror, Params.Bucket, IasPrefix);
		UE::IoStore::Tool::Upload::GenerateTestChunks(*CdnMirror, Params.Bucket, IadPrefix);
	}

	return Result;
}

static int32 PullCdnCommandEntry(const FContext& Context)
{
	// The FsslModule requries to be initialized on the game thread, so do it here before having to invoke any S3 http requests on worker threads
	FSslModule::Get();

	FPullParams Params = BuildPullParams(Context);

	TIoStatusOr<FPullResult> Result = PullCdnSnapshot(Params);

	return 0;
}

extern FArgumentSet S3Arguments;

static FCommand PullCdnCommand(
	PullCdnCommandEntry,
	TEXT("MirrorCdn"),
	TEXT("Used to pull a snapshot of a CDN bucket"),
	{
		TArgument<FStringView>(TEXT("TocPath"),					TEXT("Bucket-relative path of the TOC to download")),
		TArgument<FStringView>(TEXT("-DestinationDir"),			TEXT("Directory to save to")),
		TArgument<int32>(TEXT("-MaxConcurrentDownloads"),		TEXT("Number of downloads to run concurrently")),
		TArgument<FStringView>(TEXT("-BucketPrefix"),			TEXT("Path to prefix to bucket objects")),
		TArgument<FStringView>(TEXT("-MirrorUrl"),				TEXT("URL to the S3 instance to upload to")),
		TArgument<FStringView>(TEXT("-IasBucketPrefix"),		TEXT("Bucket prefix for IAS content")),
		TArgument<FStringView>(TEXT("-IadBucketPrefix"),		TEXT("Bucket prefix for IAD content")),
		TArgument<bool>(TEXT("-GenerateTestChunksOnly"),			TEXT("Only generate test io chunks")),
		S3Arguments
	}
);

} // namespace UE::IoStore::Tool