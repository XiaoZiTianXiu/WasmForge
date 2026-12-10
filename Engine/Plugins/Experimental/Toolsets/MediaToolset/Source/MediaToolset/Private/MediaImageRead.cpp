// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaToolsetInternal.h"
#include "ToolsetRegistry/ToolCallAsyncResultImage.h"
#include "ToolsetRegistry/ToolsetImage.h"
#include "CoreGlobals.h"
#include "Containers/Array.h"
#include "HAL/FileManager.h"
#include "HAL/UnrealMemory.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "Misc/Base64.h"
#include "Serialization/Archive.h"
#include "Tasks/Task.h"
#include "Templates/Function.h"
#include "Templates/UniquePtr.h"
#include "UObject/StrongObjectPtr.h"
#include <atomic>

namespace UE::MediaToolset::Private
{
	static constexpr int64 MaximumImageFileBytes = 64 * 1024 * 1024;
	static constexpr int64 FileReadBufferBytes = 64 * 1024;
	static bool TryReadImageFile(const FString& FullPath, TFunctionRef<bool()> IsCancellationRequested, FToolsetImage& OutImage, FString& OutError)
	{
		TUniquePtr<FArchive> Archive(IFileManager::Get().CreateFileReader(*FullPath));
		if (!Archive)
		{
			OutError = FString::Printf(TEXT("Could not read '%s'."), *FullPath);
			return false;
		}
		const int64 FileSize = Archive->TotalSize();
		if (FileSize < 0)
		{
			OutError = FString::Printf(TEXT("Could not read '%s'."), *FullPath);
			return false;
		}
		if (FileSize > MaximumImageFileBytes)
		{
			OutError = FString::Printf(TEXT("Image file '%s' exceeds 64 MiB."), *FullPath);
			return false;
		}
		TArray<uint8> Bytes;
		Bytes.SetNumUninitialized(static_cast<int32>(FileSize));
		int64 BytesRead = 0;
		while (BytesRead < FileSize)
		{
			if (IsCancellationRequested())
			{
				OutError = TEXT("Image read was canceled.");
				return false;
			}
			const int64 BytesToRead = FMath::Min<int64>(FileReadBufferBytes, FileSize - BytesRead);
			Archive->Serialize(Bytes.GetData() + BytesRead, BytesToRead);
			if (Archive->IsError())
			{
				OutError = FString::Printf(TEXT("Could not read '%s'."), *FullPath);
				return false;
			}
			BytesRead += BytesToRead;
		}
		if (IsCancellationRequested())
		{
			OutError = TEXT("Image read was canceled.");
			return false;
		}
		if (Bytes.Num() >= 8 && FMemory::Memcmp(Bytes.GetData(), "\x89PNG\r\n\x1a\n", 8) == 0)
		{
			OutImage.MimeType = TEXT("image/png");
		}
		else if (Bytes.Num() >= 3 && Bytes[0] == 0xff && Bytes[1] == 0xd8 && Bytes[2] == 0xff)
		{
			OutImage.MimeType = TEXT("image/jpeg");
		}
		else if (Bytes.Num() >= 6 && (FMemory::Memcmp(Bytes.GetData(), "GIF87a", 6) == 0 || FMemory::Memcmp(Bytes.GetData(), "GIF89a", 6) == 0))
		{
			OutImage.MimeType = TEXT("image/gif");
		}
		else if (Bytes.Num() >= 2 && Bytes[0] == 'B' && Bytes[1] == 'M')
		{
			OutImage.MimeType = TEXT("image/bmp");
		}
		else if (Bytes.Num() >= 12 && FMemory::Memcmp(Bytes.GetData(), "RIFF", 4) == 0 && FMemory::Memcmp(Bytes.GetData() + 8, "WEBP", 4) == 0)
		{
			OutImage.MimeType = TEXT("image/webp");
		}
		if (OutImage.MimeType.IsEmpty())
		{
			OutError = FString::Printf(TEXT("File '%s' is not a PNG, JPEG, GIF, BMP, or WebP image."), *FullPath);
			return false;
		}
		OutImage.Data = FBase64::Encode(Bytes);
		return true;
	}

	struct FImageReadWork
	{
		std::atomic<bool> bCanceled{false};
		FToolsetImage Image;
		FString Error;
	};

	class FImageReadRequest final : public FMediaRequest
	{
	public:
		FImageReadRequest(const FString& FullPath, UToolCallAsyncResultImage* InResult)
			: Result(InResult), Work(MakeShared<FImageReadWork, ESPMode::ThreadSafe>())
		{
			Task = UE::Tasks::Launch(TEXT("MediaToolset.ReadImage"), [FullPath, Work = Work]()
			{
				if (Work->bCanceled.load())
				{
					Work->Error = TEXT("Image read was canceled.");
					return;
				}
				TryReadImageFile(FullPath, [Work]() { return Work->bCanceled.load(); }, Work->Image, Work->Error);
			}, UE::Tasks::ETaskPriority::BackgroundNormal);
		}

		virtual bool Tick() override
		{
			check(IsInGameThread());
			if (bFinished)
			{
				return false;
			}
			if (CanTouchResultObject() && Result->IsCanceled())
			{
				Cancel();
			}
			if (!Task.IsCompleted())
			{
				return true;
			}
			bFinished = true;
			Task = {};
			if (CanTouchResultObject())
			{
				if (Work->bCanceled.load())
				{
					Result->SetError(TEXT("Image read was canceled."));
				}
				else if (!Work->Error.IsEmpty())
				{
					Result->SetError(Work->Error);
				}
				else
				{
					Result->SetValue(Work->Image);
				}
			}
			return false;
		}

		virtual void Cancel() override
		{
			Work->bCanceled.store(true);
		}

		virtual void Drain() override
		{
			check(IsInGameThread());
			if (bFinished)
			{
				return;
			}
			// Wait() runs the task in place when it can retract it, so without this a drain can
			// spend a whole file read on the game thread only to discard it as a cancellation.
			Cancel();
			Task.Wait();
			Task = {};
			bFinished = true;
			if (CanTouchResultObject())
			{
				Result->SetError(TEXT("Image read was canceled."));
			}
		}
	private:
		TStrongObjectPtr<UToolCallAsyncResultImage> Result;
		TSharedRef<FImageReadWork, ESPMode::ThreadSafe> Work;
		UE::Tasks::FTask Task;
		bool bFinished = false;
	};

	void StartImageRead(const FString& FullPath, UToolCallAsyncResultImage* Result)
	{
		GetMediaRequests().AddRequest(MakeShared<FImageReadRequest>(FullPath, Result));
	}
}
