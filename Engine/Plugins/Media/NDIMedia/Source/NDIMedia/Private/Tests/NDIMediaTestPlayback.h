// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/CriticalSection.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "MediaPlayer.h"
#include "MediaTexture.h"
#include "Misc/Guid.h"
#include "NDIMediaAPI.h"
#include "NDIMediaModule.h"
#include "NDIMediaSource.h"
#include "NDISourceName.h"
#include "Player/NDISourceSettings.h"
#include "Player/NDIStreamReceiver.h"
#include "Player/NDIStreamReceiverManager.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "Tests/NDIMediaTestRuntime.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <atomic>

/**
 * Plays frames from a fake NDI receive function table through a UMediaPlayer and a UMediaTexture, and reads the texture
 * back. The frames come from the test instead of the network, so the tests are deterministic and need no sender.
 * Everything from the stream receiver on is the code a real stream goes through.
 */
namespace UE::NDIMedia::Tests
{
	/** Frames the fake receiver delivers in turn. */
	struct FFakeSource
	{
		/** Frames laid out as the NDI runtime delivers them, all with the same format and size. */
		TArray<TArray<uint8>> Frames;
		NDIlib_FourCC_video_type_e FourCC = NDIlib_FourCC_video_type_UYVY;
		int32 Width = 0;
		int32 Height = 0;
		int32 Stride = 0;
		int64 NDITimecode = 0;

		/** Deliver each frame as one field of interlaced video, alternating field 0 and field 1 from the first, instead of a progressive frame. */
		bool bFields = false;

		/** Deliver each frame as an interleaved frame, both fields woven line by line, as the runtime does for some color formats. */
		bool bInterleaved = false;

		/** Added to NDITimecode at each delivery (100 ns units), so that fields and frames carry their own time as from a real source. */
		int64 TimecodeStep = 0;

		/** Frame rate the frames are tagged with, in frames per second. */
		int32 FrameRate = 30;

		/** When set, the frames are tagged with AlternateFrameRate instead of FrameRate every other this many deliveries. */
		int32 FrameRateSwitchDeliveries = 0;
		int32 AlternateFrameRate = 60;

		/** When set, every other this many deliveries are AlternateFrame, AlternateWidth by AlternateHeight, instead of Frames. */
		int32 ResolutionSwitchDeliveries = 0;
		TArray<uint8> AlternateFrame;
		int32 AlternateWidth = 0;
		int32 AlternateHeight = 0;
		int32 AlternateStride = 0;

		/**
		 * When set, deliver this many progressive frames from Frames, twice Height high, then as many fields from
		 * FieldFrames, and so on, as from a source that keeps changing between progressive and interlaced video. With
		 * bInterleaved, FieldFrames hold interleaved frames, twice Height high, instead of fields.
		 */
		int32 ScanSwitchDeliveries = 0;
		TArray<TArray<uint8>> FieldFrames;
		int32 NextFieldFrame = 0;

		/**
		 * Seconds between frames: captures sooner than that get no frame. Zero delivers a frame on every capture, which the
		 * player's capture thread asks for about every millisecond.
		 */
		double FrameInterval = 1.0 / 60.0;

		/** FPlatformTime::Seconds() when each frame was last delivered, or zero if it never was. */
		TArray<double> DeliveryTimes;

		int32 NextFrame = 0;
		int64 Timestamp = 0;
		double LastDeliverySeconds = 0.0;

		/** Guards the delivery state above, which the player's capture thread changes while the test reads it. */
		mutable FCriticalSection DeliveryLock;

		/** Deliver a metadata frame on every metadata capture, as a source flooding metadata would. Set before opening. */
		bool bFloodMetadata = false;
		std::atomic<int64> MetadataDeliveries = 0;

		void SetFrames(TArray<TArray<uint8>>&& InFrames)
		{
			Frames = MoveTemp(InFrames);
			DeliveryTimes.Init(0.0, Frames.Num());
		}

		/** Number of frames delivered. */
		int64 GetDeliveries() const
		{
			FScopeLock Lock(&DeliveryLock);
			return Timestamp;
		}

		/** FPlatformTime::Seconds() when frame InIndex was last delivered, or zero if it never was. */
		double GetDeliveryTime(int32 InIndex) const
		{
			FScopeLock Lock(&DeliveryLock);
			return DeliveryTimes.IsValidIndex(InIndex) ? DeliveryTimes[InIndex] : 0.0;
		}
	};

	/** Video frames the fake runtime has delivered and not been given back yet, all sources together. */
	inline std::atomic<int32> FakeFramesHeld = 0;

	/** The source the next receiver instance created through the fake table reads from. */
	inline FFakeSource* PendingSource = nullptr;

	inline NDIlib_recv_instance_t FakeRecvCreate(const NDIlib_recv_create_v3_t*)
	{
		return reinterpret_cast<NDIlib_recv_instance_t>(PendingSource);
	}

	inline void FakeRecvConnect(NDIlib_recv_instance_t, const NDIlib_source_t*)
	{
	}

	inline void FakeRecvDestroy(NDIlib_recv_instance_t)
	{
	}

	inline NDIlib_frame_type_e FakeRecvCaptureV2(NDIlib_recv_instance_t InInstance, NDIlib_video_frame_v2_t* OutVideo, NDIlib_audio_frame_v2_t*, NDIlib_metadata_frame_t*, uint32_t)
	{
		FFakeSource* Source = reinterpret_cast<FFakeSource*>(InInstance);
		if (!Source || !OutVideo)
		{
			return NDIlib_frame_type_none;
		}

		FScopeLock Lock(&Source->DeliveryLock);
		if (Source->Frames.IsEmpty())
		{
			return NDIlib_frame_type_none;
		}

		const double Now = FPlatformTime::Seconds();
		if (Source->Timestamp > 0 && Now - Source->LastDeliverySeconds < Source->FrameInterval)
		{
			return NDIlib_frame_type_none;
		}

		const bool bScanSwitching = Source->ScanSwitchDeliveries > 0;
		const bool bSwitchedToFields = bScanSwitching && (Source->Timestamp / Source->ScanSwitchDeliveries) % 2 == 1;
		if (bSwitchedToFields && Source->FieldFrames.IsEmpty())
		{
			return NDIlib_frame_type_none;
		}

		TArray<uint8>* Frame = nullptr;
		if (bSwitchedToFields)
		{
			Frame = &Source->FieldFrames[Source->NextFieldFrame];
			Source->NextFieldFrame = (Source->NextFieldFrame + 1) % Source->FieldFrames.Num();
		}
		else
		{
			const int32 Index = Source->NextFrame;
			Source->NextFrame = (Index + 1) % Source->Frames.Num();
			Source->DeliveryTimes[Index] = Now;
			Frame = &Source->Frames[Index];
		}
		Source->LastDeliverySeconds = Now;

		const bool bAlternateSize = Source->ResolutionSwitchDeliveries > 0 && (Source->Timestamp / Source->ResolutionSwitchDeliveries) % 2 == 1;
		if (bAlternateSize)
		{
			Frame = &Source->AlternateFrame;
		}

		NDIlib_frame_format_type_e FrameFormatType = NDIlib_frame_format_type_progressive;
		if (bScanSwitching ? bSwitchedToFields && Source->bInterleaved : Source->bInterleaved)
		{
			FrameFormatType = NDIlib_frame_format_type_interleaved;
		}
		else if (bScanSwitching ? bSwitchedToFields : Source->bFields)
		{
			FrameFormatType = Source->Timestamp % 2 == 0 ? NDIlib_frame_format_type_field_0 : NDIlib_frame_format_type_field_1;
		}
		const int32 FrameHeight = bScanSwitching && (!bSwitchedToFields || Source->bInterleaved) ? 2 * Source->Height : Source->Height;

		// A new timestamp each time, so the receiver treats every capture as a new frame.
		const int64 Timecode = Source->NDITimecode + Source->TimecodeStep * Source->Timestamp;
		const bool bAlternateFrameRate = Source->FrameRateSwitchDeliveries > 0 && (Source->Timestamp / Source->FrameRateSwitchDeliveries) % 2 == 1;
		*OutVideo = NDIlib_video_frame_v2_t(bAlternateSize ? Source->AlternateWidth : Source->Width, bAlternateSize ? Source->AlternateHeight : FrameHeight,
			Source->FourCC, bAlternateFrameRate ? Source->AlternateFrameRate : Source->FrameRate, 1, 0.0f, FrameFormatType,
			Timecode, Frame->GetData(), bAlternateSize ? Source->AlternateStride : Source->Stride, nullptr, ++Source->Timestamp);
		++FakeFramesHeld;
		return NDIlib_frame_type_video;
	}

	inline NDIlib_frame_type_e FakeRecvCaptureV3(NDIlib_recv_instance_t InInstance, NDIlib_video_frame_v2_t*, NDIlib_audio_frame_v3_t*, NDIlib_metadata_frame_t* OutMetadata, uint32_t)
	{
		FFakeSource* Source = reinterpret_cast<FFakeSource*>(InInstance);
		if (!Source || !OutMetadata || !Source->bFloodMetadata)
		{
			return NDIlib_frame_type_none;
		}

		static char FloodData[] = "<ndi_test_flood/>";
		*OutMetadata = NDIlib_metadata_frame_t(static_cast<int>(sizeof(FloodData)), 0, FloodData);
		++Source->MetadataDeliveries;
		return NDIlib_frame_type_metadata;
	}

	inline void FakeRecvFreeVideo(NDIlib_recv_instance_t, const NDIlib_video_frame_v2_t*)
	{
		--FakeFramesHeld;
	}

	inline void FakeRecvFreeAudio(NDIlib_recv_instance_t, const NDIlib_audio_frame_v2_t*)
	{
	}

	inline void FakeRecvFreeMetadata(NDIlib_recv_instance_t, const NDIlib_metadata_frame_t*)
	{
	}

	inline bool FakeRecvSendMetadata(NDIlib_recv_instance_t, const NDIlib_metadata_frame_t*)
	{
		return false;
	}

	inline void FakeRecvGetPerformance(NDIlib_recv_instance_t, NDIlib_recv_performance_t* OutTotal, NDIlib_recv_performance_t* OutDropped)
	{
		if (OutTotal)
		{
			*OutTotal = NDIlib_recv_performance_t();
		}
		if (OutDropped)
		{
			*OutDropped = NDIlib_recv_performance_t();
		}
	}

	inline int FakeRecvGetNoConnections(NDIlib_recv_instance_t)
	{
		return 1;
	}

	/**
	 * A runtime library whose receive functions deliver the pending source's frames.
	 * Must outlive every receiver created with it.
	 */
	class FFakeLibrary
	{
	public:
		FFakeLibrary()
			: Library(MakeShared<FNDIMediaRuntimeLibrary>(FString()))
		{
			// Only the functions the stream receiver calls with frame sync off are set, so any other call fails on a null pointer
			// instead of reaching the real runtime with a fake instance.
			FMemory::Memzero(Table);
			Table.recv_create_v3 = &FakeRecvCreate;
			Table.recv_connect = &FakeRecvConnect;
			Table.recv_destroy = &FakeRecvDestroy;
			Table.recv_capture_v2 = &FakeRecvCaptureV2;
			Table.recv_capture_v3 = &FakeRecvCaptureV3;
			Table.recv_free_video_v2 = &FakeRecvFreeVideo;
			Table.recv_free_audio_v2 = &FakeRecvFreeAudio;
			Table.recv_free_metadata = &FakeRecvFreeMetadata;
			Table.recv_send_metadata = &FakeRecvSendMetadata;
			Table.recv_get_performance = &FakeRecvGetPerformance;
			Table.recv_get_no_connections = &FakeRecvGetNoConnections;
			Library->Lib = &Table;
		}

		~FFakeLibrary()
		{
			// The table is not a loaded runtime, so the library must not destroy it.
			Library->Lib = nullptr;
		}

		TSharedPtr<FNDIMediaRuntimeLibrary> Library;

	private:
		NDIlib_v5 Table;
	};

	/**
	 * Sets a console variable as a console command does, so that it wins over the command line, and puts back its value and
	 * the priority it was set with when destroyed.
	 */
	class FConsoleVariableOverride
	{
	public:
		FConsoleVariableOverride(IConsoleVariable& InVariable, bool bInValue)
			: Variable(InVariable)
			, PreviousValue(InVariable.GetString())
			, PreviousSetBy(static_cast<uint32>(InVariable.GetFlags()) & ECVF_SetByMask)
		{
			Variable.Set(bInValue, ECVF_SetByConsole);
		}

		~FConsoleVariableOverride()
		{
			Variable.Set(*PreviousValue, ECVF_SetByConsole);
			Variable.SetFlags(static_cast<EConsoleVariableFlags>((static_cast<uint32>(Variable.GetFlags()) & ~static_cast<uint32>(ECVF_SetByMask)) | PreviousSetBy));
		}

		FConsoleVariableOverride(const FConsoleVariableOverride&) = delete;
		FConsoleVariableOverride& operator=(const FConsoleVariableOverride&) = delete;

	private:
		IConsoleVariable& Variable;
		FString PreviousValue;
		uint32 PreviousSetBy;
	};

	/** A fake source played into a media texture, torn down even if the test times out. */
	struct FPlayback
	{
		~FPlayback()
		{
			if (MediaTexture)
			{
				MediaTexture->SetMediaPlayer(nullptr);
			}

			if (MediaPlayer)
			{
				MediaPlayer->Close();
			}

			if (Receiver)
			{
				// No render thread frame end may still be capturing from the fake source.
				FlushRenderingCommands();
				Receiver->Shutdown();
			}
		}

		// Declared first so it is destroyed last. Created by OpenFakeSource, once the warning it logs is expected.
		TUniquePtr<FFakeLibrary> FakeLibrary;
		FFakeSource Source;
		TSharedPtr<FNDIStreamReceiver> Receiver;

		/** OnEndFrameRT also captures from the receiver at the end of each render thread frame, as a timecode provider sharing it does. */
		FNDIStreamReceiver::ECaptureMode ReceiverCaptureMode = FNDIStreamReceiver::ECaptureMode::Manual;
		TStrongObjectPtr<UNDIMediaSource> MediaSource;
		TStrongObjectPtr<UMediaPlayer> MediaPlayer;
		TStrongObjectPtr<UMediaTexture> MediaTexture;

		/** Failures of the last check, reported if the output never matches. */
		TArray<FString> Failures;
	};

	enum class EOpenResult
	{
		Opened,
		/** The test cannot run here and has said why. */
		Skipped,
		Failed,
	};

	/**
	 * Registers a fake receiver for the playback's source, then opens it with a new NDI media source in a media player
	 * that plays into a media texture. InConfigure sets the media source options under test.
	 */
	inline EOpenResult OpenFakeSource(FAutomationTestBase& InTest, FPlayback& InPlayback, TFunctionRef<void(UNDIMediaSource&)> InConfigure)
	{
		// The player factory only plays ndi:// URLs while the runtime is loaded, even though the frames come from the fake table.
		if (!GetLoadedRuntimeOrSkip(InTest))
		{
			return EOpenResult::Skipped;
		}

		// The fake table has no frame sync functions, which the receiver calls when frame sync is on.
		const IConsoleVariable* UseFrameSync = IConsoleManager::Get().FindConsoleVariable(TEXT("NDIMediaReceiver.UseFrameSync"));
		if (UseFrameSync && UseFrameSync->GetBool())
		{
			InTest.AddWarning(TEXT("Skipped: the test does not cover NDIMediaReceiver.UseFrameSync."));
			return EOpenResult::Skipped;
		}

		FNDIMediaModule* Module = FNDIMediaModule::Get();
		if (!Module)
		{
			InTest.AddError(TEXT("The NDIMedia module is not loaded."));
			return EOpenResult::Failed;
		}

		// Constructing the fake library from an empty path is what keeps it from loading a second runtime.
		InTest.AddExpectedMessage(TEXT("Specified Path is empty"), ELogVerbosity::Warning);
		// The source is not on the network, which the media source reports each time it is opened.
		InTest.AddExpectedMessage(TEXT("that is not currently available"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 0);

		const FString SourceName = FString::Printf(TEXT("UE NDIMedia Test %s"), *FGuid::NewGuid().ToString());

		// A receiver registered for the source's full name is the one the player uses when it opens that source. The media
		// source below names the stream only, which is this machine's source of that name.
		FNDISourceSettings SourceSettings;
		SourceSettings.SourceName = UE::NDIMedia::GetFullSourceName(SourceName);
		InPlayback.FakeLibrary = MakeUnique<FFakeLibrary>();
		InPlayback.Receiver = MakeShared<FNDIStreamReceiver>(InPlayback.FakeLibrary->Library);
		PendingSource = &InPlayback.Source;
		const bool bReceiverInitialized = InPlayback.Receiver->Initialize(SourceSettings, InPlayback.ReceiverCaptureMode);
		PendingSource = nullptr;
		if (!InTest.TestTrue(TEXT("Fake receiver connects"), bReceiverInitialized)
			|| !InTest.TestTrue(TEXT("Fake receiver is registered"), Module->GetStreamReceiverManager().AddReceiver(InPlayback.Receiver)))
		{
			return EOpenResult::Failed;
		}

		InPlayback.MediaSource.Reset(NewObject<UNDIMediaSource>(GetTransientPackage()));
		UNDIMediaSource* MediaSource = InPlayback.MediaSource.Get();
		MediaSource->bAutoDetectInput = true;
		MediaSource->MediaConfiguration.bIsInput = true;
		MediaSource->MediaConfiguration.MediaConnection.Device.DeviceName = FName(*SourceName);
		MediaSource->MediaConfiguration.MediaConnection.Device.DeviceIdentifier = 1;
		MediaSource->MediaConfiguration.MediaConnection.PortIdentifier = 0;
		MediaSource->MediaConfiguration.MediaConnection.Protocol = TEXT("ndi");
		MediaSource->EvaluationType = EMediaIOSampleEvaluationType::PlatformTime;
		MediaSource->bLogDropFrame = false;
		InConfigure(*MediaSource);

		InPlayback.MediaPlayer.Reset(NewObject<UMediaPlayer>(GetTransientPackage()));
		InPlayback.MediaTexture.Reset(NewObject<UMediaTexture>(GetTransientPackage()));
		InPlayback.MediaTexture->SetMediaPlayer(InPlayback.MediaPlayer.Get());
		InPlayback.MediaTexture->UpdateResource();

		if (!InTest.TestTrue(TEXT("Player opens the fake source"), InPlayback.MediaPlayer->OpenSource(MediaSource)))
		{
			return EOpenResult::Failed;
		}

		return EOpenResult::Opened;
	}

	/** Reads the media texture's output back. Returns false if it has none yet. */
	inline bool ReadBack(UMediaTexture* InTexture, TArray<FLinearColor>& OutPixels, FIntPoint& OutSize)
	{
		FTextureResource* Resource = InTexture->GetResource();
		if (!Resource)
		{
			return false;
		}

		ENQUEUE_RENDER_COMMAND(NDIMediaTestReadBack)(
			[Resource, &OutPixels, &OutSize](FRHICommandListImmediate& RHICmdList)
			{
				if (FRHITexture* Texture = Resource->TextureRHI.GetReference())
				{
					OutSize = Texture->GetSizeXY();
					RHICmdList.ReadSurfaceData(Texture, FIntRect(FIntPoint::ZeroValue, OutSize), OutPixels, FReadSurfaceDataFlags(RCM_MinMax));
				}
			});
		FlushRenderingCommands();

		return !OutPixels.IsEmpty();
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
