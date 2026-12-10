// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NDIMediaSubsystem.h"

#include "IMediaPlayer.h"
#include "MediaPlayer.h"
#include "MediaPlayerFacade.h"
#include "Misc/App.h"
#include "NDIMediaCapture.h"
#include "NDIMediaModule.h"
#include "NDIMediaOutput.h"
#include "NDITimecode.h"
#include "Player/NDIMediaStreamPlayer.h"
#include "Player/NDIMetadataFrame.h"
#include "Player/NDIStreamReceiver.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NDIMediaSubsystem)

namespace UE::NDIMediaSubsystem::Private
{
	TSharedPtr<FNDIStreamReceiver> FindReceiver(const UMediaPlayer* InMediaPlayer)
	{
		if (!InMediaPlayer)
		{
			return nullptr;
		}

		const TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> Player = InMediaPlayer->GetPlayerFacade()->GetPlayer();

		// The plugin GUID identifies the implementation, which is what makes the downcast safe.
		if (!Player || Player->GetPlayerPluginGUID() != FNDIMediaModule::PlayerPluginGUID)
		{
			return nullptr;
		}

		return StaticCastSharedPtr<FNDIMediaStreamPlayer>(Player)->GetReceiver();
	}

	/** The conversion divides by the rate, and drop-frame counting is only defined for the rates that use it. */
	bool IsValidTimecode(const FTimecode& InTimecode, const FFrameRate& InFrameRate)
	{
		return InFrameRate.IsValid() && InFrameRate.Numerator > 0
			&& (!InTimecode.bDropFrameFormat || FTimecode::IsDropFormatTimecodeSupported(InFrameRate));
	}
}

void UNDIMediaSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UNDIMediaSubsystem::HandleTicker));
}

void UNDIMediaSubsystem::Deinitialize()
{
	FTSTicker::RemoveTicker(TickerHandle);
	TickerHandle.Reset();

	Super::Deinitialize();
}

bool UNDIMediaSubsystem::SendMetadataToSender(UMediaPlayer* MediaPlayer, const FString& Data)
{
	// The same clock UNDIMediaCapture stamps on the video frames it sends.
	return SendMetadataToSenderAtTimecode(MediaPlayer, Data, FApp::GetTimecode(), FApp::GetTimecodeFrameRate());
}

bool UNDIMediaSubsystem::SendMetadataToSenderAtTimecode(UMediaPlayer* MediaPlayer, const FString& Data, const FTimecode& Timecode, const FFrameRate& FrameRate)
{
	if (!UE::NDIMediaSubsystem::Private::IsValidTimecode(Timecode, FrameRate))
	{
		return false;
	}

	const TSharedPtr<FNDIStreamReceiver> Receiver = UE::NDIMediaSubsystem::Private::FindReceiver(MediaPlayer);
	return Receiver && Receiver->SendMetadataFrame(Data, UE::NDIMedia::ToNDITimecode(Timecode, FrameRate));
}

bool UNDIMediaSubsystem::SendMetadataToReceivers(UNDIMediaOutput* MediaOutput, const FString& Data)
{
	// The same clock UNDIMediaCapture stamps on the video frames it sends.
	return SendMetadataToReceiversAtTimecode(MediaOutput, Data, FApp::GetTimecode(), FApp::GetTimecodeFrameRate());
}

bool UNDIMediaSubsystem::SendMetadataToReceiversAtTimecode(UNDIMediaOutput* MediaOutput, const FString& Data, const FTimecode& Timecode, const FFrameRate& FrameRate)
{
	if (MediaOutput == nullptr || !UE::NDIMediaSubsystem::Private::IsValidTimecode(Timecode, FrameRate))
	{
		return false;
	}

	const int64 NDITimecode = UE::NDIMedia::ToNDITimecode(Timecode, FrameRate);

	bool bSent = false;
	ForEachCapture(MediaOutput, [&Data, NDITimecode, &bSent](UNDIMediaCapture& InCapture)
		{
			bSent |= InCapture.SendMetadata(Data, NDITimecode);
		});
	return bSent;
}

void UNDIMediaSubsystem::SetFrameMetadata(UNDIMediaOutput* MediaOutput, const FString& Data)
{
	if (MediaOutput != nullptr)
	{
		// Entries of outputs that no longer exist can never be found again.
		for (auto It = FrameMetadata.CreateIterator(); It; ++It)
		{
			if (It.Key().ResolveObjectPtr() == nullptr)
			{
				It.RemoveCurrent();
			}
		}
		FrameMetadata.Add(MediaOutput, Data);
	}
}

void UNDIMediaSubsystem::ClearFrameMetadata(UNDIMediaOutput* MediaOutput)
{
	FrameMetadata.Remove(MediaOutput);
}

bool UNDIMediaSubsystem::GetTally(UNDIMediaOutput* MediaOutput, bool& bOnProgram, bool& bOnPreview) const
{
	bOnProgram = false;
	bOnPreview = false;
	if (MediaOutput == nullptr)
	{
		return false;
	}

	bool bCapturing = false;
	ForEachCapture(MediaOutput, [&bOnProgram, &bOnPreview, &bCapturing](UNDIMediaCapture& InCapture)
		{
			bool bCaptureOnProgram = false;
			bool bCaptureOnPreview = false;
			if (InCapture.GetTally(bCaptureOnProgram, bCaptureOnPreview))
			{
				bCapturing = true;
				bOnProgram |= bCaptureOnProgram;
				bOnPreview |= bCaptureOnPreview;
			}
		});
	return bCapturing;
}

int32 UNDIMediaSubsystem::GetNumberOfConnections(UNDIMediaOutput* MediaOutput) const
{
	if (MediaOutput == nullptr)
	{
		return 0;
	}

	int32 NumConnections = 0;
	ForEachCapture(MediaOutput, [&NumConnections](UNDIMediaCapture& InCapture)
		{
			NumConnections += InCapture.GetNumConnections();
		});
	return NumConnections;
}

const FString* UNDIMediaSubsystem::FindFrameMetadata(const UNDIMediaOutput* MediaOutput) const
{
	return MediaOutput ? FrameMetadata.Find(MediaOutput) : nullptr;
}

void UNDIMediaSubsystem::ForEachCapture(const UNDIMediaOutput* InMediaOutput, TFunctionRef<void(UNDIMediaCapture&)> InFunction) const
{
	for (const TWeakObjectPtr<UNDIMediaCapture>& WeakCapture : Captures)
	{
		UNDIMediaCapture* Capture = WeakCapture.Get();
		if (Capture && (InMediaOutput == nullptr || Capture->GetCapturedMediaOutput() == InMediaOutput))
		{
			InFunction(*Capture);
		}
	}
}

void UNDIMediaSubsystem::AddCapture(UNDIMediaCapture* InCapture)
{
	Captures.RemoveAll([](const TWeakObjectPtr<UNDIMediaCapture>& InWeakCapture) { return !InWeakCapture.IsValid(); });
	Captures.AddUnique(InCapture);
}

void UNDIMediaSubsystem::AddReceivedMetadata(UNDIMediaOutput* InMediaOutput, TArray<TPair<FString, int64>>&& InMetadata)
{
	for (TPair<FString, int64>& Frame : InMetadata)
	{
		ReceivedFromStoppedCaptures.Emplace(InMediaOutput, MoveTemp(Frame));
	}
}

void UNDIMediaSubsystem::RemoveCapture(UNDIMediaCapture* InCapture)
{
	Captures.RemoveAll([InCapture](const TWeakObjectPtr<UNDIMediaCapture>& InWeakCapture) { return !InWeakCapture.IsValid() || InWeakCapture.Get() == InCapture; });
}

bool UNDIMediaSubsystem::HandleTicker(float DeltaTime)
{
	// Drained whether or not anything listens, so metadata does not pile up in the NDI runtime.
	TArray<TPair<TWeakObjectPtr<UNDIMediaOutput>, TPair<FString, int64>>> Received = MoveTemp(ReceivedFromStoppedCaptures);
	ReceivedFromStoppedCaptures.Reset();
	ForEachCapture(nullptr, [&Received](UNDIMediaCapture& InCapture)
		{
			TArray<TPair<FString, int64>> Metadata;
			InCapture.PollReceivers(Metadata);

			UNDIMediaOutput* MediaOutput = InCapture.GetCapturedMediaOutput();
			for (TPair<FString, int64>& Frame : Metadata)
			{
				Received.Emplace(MediaOutput, MoveTemp(Frame));
			}
		});

	// Broadcast after polling, since a listener may start or stop captures, and may release an output still to come.
	for (const TPair<TWeakObjectPtr<UNDIMediaOutput>, TPair<FString, int64>>& Frame : Received)
	{
		UNDIMediaOutput* MediaOutput = Frame.Key.Get();
		if (MediaOutput == nullptr)
		{
			continue;
		}

		const FTimecode Timecode = UE::NDIMedia::FromNDITimecode(Frame.Value.Value, MediaOutput->FrameRate).Get(FApp::GetTimecode());
		OnMetadataFromReceivers.Broadcast(MediaOutput, Frame.Value.Key, Timecode);
	}

	return true;
}

FString UNDIMediaSubsystem::MakeMetadataElement(const FString& Element, const FString& ElementData)
{
	return UE::NDIMedia::Metadata::BuildElement(Element, ElementData);
}

FString UNDIMediaSubsystem::MakeMetadataElementWithAttributes(const FString& Element, const TMap<FString, FString>& Attributes)
{
	return UE::NDIMedia::Metadata::BuildElement(Element, Attributes);
}
