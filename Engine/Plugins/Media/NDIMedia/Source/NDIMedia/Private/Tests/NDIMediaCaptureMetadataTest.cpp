// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/StringConv.h"
#include "Engine/Engine.h"
#include "Engine/TextureRenderTarget2D.h"
#include "MediaCapture.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "NDIMediaAPI.h"
#include "NDIMediaModule.h"
#include "NDIMediaOutput.h"
#include "NDIMediaSubsystem.h"
#include "Tests/NDIMediaTestMetadataListener.h"
#include "Tests/NDIMediaTestRuntime.h"
#include "UObject/GarbageCollectionGlobals.h"
#include "UObject/Package.h"
#include "UObject/ReachabilityAnalysis.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

namespace UE::NDIMedia::CaptureMetadata::Tests
{
	// Distinct from anything the NDI runtime exchanges on its own over the same connection.
	const TCHAR* const FrameData = TEXT("<ue_ndimedia_test_frame id=\"1\"/>");
	const TCHAR* const StandaloneData = TEXT("<ue_ndimedia_test_standalone id=\"2\"/>");
	const TCHAR* const UpstreamData = TEXT("<ue_ndimedia_test_upstream id=\"3\"/>");

	constexpr float TimeoutSeconds = 10.0f;

	UNDIMediaSubsystem* GetSubsystem()
	{
		return GEngine ? GEngine->GetEngineSubsystem<UNDIMediaSubsystem>() : nullptr;
	}

	/** An NDI Media Output capturing a render target and an in-process NDI receiver of it, torn down even if the test times out. */
	struct FCaptureRoundTrip
	{
		~FCaptureRoundTrip()
		{
			if (UNDIMediaSubsystem* Subsystem = GetSubsystem())
			{
				if (Listener)
				{
					Subsystem->OnMetadataFromReceivers.RemoveAll(Listener.Get());
				}
				Subsystem->ClearFrameMetadata(MediaOutput.Get());
			}

			if (Capture)
			{
				Capture->StopCapture(false);
			}

			if (Receiver)
			{
				NdiLib->Lib->recv_destroy(Receiver);
			}

			if (Finder)
			{
				NdiLib->Lib->find_destroy(Finder);
			}
		}

		/** Takes every frame the receiver has, keeping what the test checks. */
		void DrainReceiver()
		{
			if (!Receiver)
			{
				return;
			}

			const NDIlib_v5* Lib = NdiLib->Lib;
			for (;;)
			{
				NDIlib_video_frame_v2_t VideoFrame;
				NDIlib_metadata_frame_t MetadataFrame;
				const NDIlib_frame_type_e FrameType = Lib->recv_capture_v3(Receiver, &VideoFrame, nullptr, &MetadataFrame, 0);

				if (FrameType == NDIlib_frame_type_video)
				{
					const FString Metadata = VideoFrame.p_metadata ? UTF8_TO_TCHAR(VideoFrame.p_metadata) : TEXT("");
					Lib->recv_free_video_v2(Receiver, &VideoFrame);

					bReceivedFrameMetadata |= Metadata.Equals(FrameData, ESearchCase::CaseSensitive);
					bReceivedFrameAfterClear |= (bFrameMetadataCleared && Metadata.IsEmpty());
				}
				else if (FrameType == NDIlib_frame_type_metadata)
				{
					const FString Metadata = MetadataFrame.p_data ? UTF8_TO_TCHAR(MetadataFrame.p_data) : TEXT("");
					Lib->recv_free_metadata(Receiver, &MetadataFrame);

					bReceivedStandalone |= Metadata.Equals(StandaloneData, ESearchCase::CaseSensitive);
				}
				else if (FrameType != NDIlib_frame_type_status_change)
				{
					break;
				}
			}
		}

		TSharedPtr<FNDIMediaRuntimeLibrary> NdiLib;
		TStrongObjectPtr<UNDIMediaOutput> MediaOutput;
		TStrongObjectPtr<UTextureRenderTarget2D> RenderTarget;
		TStrongObjectPtr<UMediaCapture> Capture;
		TStrongObjectPtr<UNDIMediaTestMetadataListener> Listener;
		NDIlib_find_instance_t Finder = nullptr;
		NDIlib_recv_instance_t Receiver = nullptr;

		bool bReceivedFrameMetadata = false;
		bool bReceivedStandalone = false;
		bool bFrameMetadataCleared = false;
		bool bReceivedFrameAfterClear = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDIMediaCaptureMetadataTest, "System.Plugins.NDIMedia.Capture.Metadata",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FNDIMediaCaptureMetadataTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::CaptureMetadata::Tests;

	UNDIMediaSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		AddError(TEXT("The NDI Media Subsystem does not exist."));
		return false;
	}

	const TSharedRef<FCaptureRoundTrip> RoundTrip = MakeShared<FCaptureRoundTrip>();
	RoundTrip->NdiLib = UE::NDIMedia::Tests::GetLoadedRuntimeOrSkip(*this);
	if (!RoundTrip->NdiLib)
	{
		return true;
	}

	TestFalse(TEXT("A null output is not captured"), Subsystem->SendMetadataToReceivers(nullptr, StandaloneData));

	const FString SourceName = FString::Printf(TEXT("UE NDIMedia Capture Test %s"), *FGuid::NewGuid().ToString());

	RoundTrip->MediaOutput.Reset(NewObject<UNDIMediaOutput>(GetTransientPackage()));
	RoundTrip->MediaOutput->SourceName = SourceName;
	RoundTrip->MediaOutput->FrameRate = FFrameRate(30, 1);
	RoundTrip->MediaOutput->bOverrideDesiredSize = true;
	RoundTrip->MediaOutput->DesiredSize = FIntPoint(64, 64);

	TestFalse(TEXT("An output that is not captured has no receivers to send to"), Subsystem->SendMetadataToReceivers(RoundTrip->MediaOutput.Get(), StandaloneData));

	RoundTrip->Listener.Reset(NewObject<UNDIMediaTestMetadataListener>(GetTransientPackage()));
	Subsystem->OnMetadataFromReceivers.AddDynamic(RoundTrip->Listener.Get(), &UNDIMediaTestMetadataListener::HandleMetadataFromReceivers);

	// Set before the capture starts, so it also covers metadata set ahead of a capture.
	Subsystem->SetFrameMetadata(RoundTrip->MediaOutput.Get(), FrameData);

	RoundTrip->RenderTarget.Reset(NewObject<UTextureRenderTarget2D>(GetTransientPackage()));
	RoundTrip->RenderTarget->InitCustomFormat(64, 64, PF_B8G8R8A8, false);
	RoundTrip->RenderTarget->UpdateResourceImmediate(true);

	RoundTrip->Capture.Reset(RoundTrip->MediaOutput->CreateMediaCapture());
	if (!RoundTrip->Capture)
	{
		AddError(TEXT("The NDI Media Output did not create a capture."));
		return false;
	}

	// Listeners of the capture starting can already send through the subsystem.
	bool bSentWhenCapturing = false;
	const FDelegateHandle StateChangedHandle = RoundTrip->Capture->OnStateChangedNative.AddLambda([&RoundTrip, &bSentWhenCapturing]()
		{
			if (RoundTrip->Capture->GetState() == EMediaCaptureState::Capturing)
			{
				bSentWhenCapturing = GetSubsystem()->SendMetadataToReceivers(RoundTrip->MediaOutput.Get(), StandaloneData);
			}
		});
	const bool bStarted = RoundTrip->Capture->CaptureTextureRenderTarget2D(RoundTrip->RenderTarget.Get(), FMediaCaptureOptions());
	RoundTrip->Capture->OnStateChangedNative.Remove(StateChangedHandle);

	if (!TestTrue(TEXT("Capture starts"), bStarted))
	{
		return false;
	}
	TestTrue(TEXT("Metadata is sent when the capture reports it started"), bSentWhenCapturing);

	NDIlib_find_create_t FindSettings;
	RoundTrip->Finder = RoundTrip->NdiLib->Lib->find_create_v2(&FindSettings);
	if (!RoundTrip->Finder)
	{
		AddError(TEXT("The NDI runtime did not create a finder."));
		return false;
	}

	// The runtime qualifies the sender name with the machine name, so the finder gives the name to connect to.
	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[this, RoundTrip, SourceName]()
		{
			const NDIlib_v5* Lib = RoundTrip->NdiLib->Lib;
			uint32_t NumSources = 0;
			const NDIlib_source_t* Sources = Lib->find_get_current_sources(RoundTrip->Finder, &NumSources);

			for (uint32_t Index = 0; Index < NumSources; ++Index)
			{
				if (FString(UTF8_TO_TCHAR(Sources[Index].p_ndi_name)).EndsWith(FString::Printf(TEXT("(%s)"), *SourceName)))
				{
					NDIlib_recv_create_v3_t ReceiveSettings;
					ReceiveSettings.source_to_connect_to = Sources[Index];
					ReceiveSettings.color_format = NDIlib_recv_color_format_fastest;
					RoundTrip->Receiver = Lib->recv_create_v3(&ReceiveSettings);
					if (!RoundTrip->Receiver)
					{
						AddError(TEXT("The NDI runtime did not create a receiver."));
					}
					return true;
				}
			}
			return false;
		},
		[this]()
		{
			AddError(TEXT("Timed out waiting for the capture to appear as an NDI source."));
			return true;
		},
		TimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[RoundTrip]()
		{
			RoundTrip->DrainReceiver();
			return !RoundTrip->Receiver || RoundTrip->bReceivedFrameMetadata;
		},
		[this]()
		{
			AddError(TEXT("Timed out waiting for a video frame with the frame metadata."));
			return true;
		},
		TimeoutSeconds));

	// Sent until it arrives, since frames sent before the receiver connects are lost.
	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[this, RoundTrip]()
		{
			if (!RoundTrip->Receiver)
			{
				return true;
			}

			TestTrue(TEXT("Standalone metadata is sent"), GetSubsystem()->SendMetadataToReceivers(RoundTrip->MediaOutput.Get(), StandaloneData));
			RoundTrip->DrainReceiver();
			return RoundTrip->bReceivedStandalone;
		},
		[this]()
		{
			AddError(TEXT("Timed out waiting for the receiver to get the standalone metadata."));
			return true;
		},
		TimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[RoundTrip]()
		{
			if (!RoundTrip->Receiver)
			{
				return true;
			}

			const FTCHARToUTF8 Utf8Upstream(UpstreamData);
			NDIlib_metadata_frame_t MetadataFrame;
			MetadataFrame.p_data = const_cast<char*>(Utf8Upstream.Get());
			MetadataFrame.length = Utf8Upstream.Length() + 1;
			RoundTrip->NdiLib->Lib->recv_send_metadata(RoundTrip->Receiver, &MetadataFrame);

			const NDIlib_tally_t Tally(true, false);
			RoundTrip->NdiLib->Lib->recv_set_tally(RoundTrip->Receiver, &Tally);

			bool bOnProgram = false;
			bool bOnPreview = false;
			GetSubsystem()->GetTally(RoundTrip->MediaOutput.Get(), bOnProgram, bOnPreview);

			const bool bReceivedUpstream = RoundTrip->Listener->Received.ContainsByPredicate([&RoundTrip](const TTuple<const UNDIMediaOutput*, FString>& InReceived)
				{
					return InReceived.Get<0>() == RoundTrip->MediaOutput.Get() && InReceived.Get<1>().Equals(UpstreamData, ESearchCase::CaseSensitive);
				});
			return bReceivedUpstream && bOnProgram;
		},
		[this]()
		{
			AddError(TEXT("Timed out waiting for the receiver's metadata and tally to reach the output."));
			return true;
		},
		TimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, RoundTrip]()
	{
		if (RoundTrip->Receiver)
		{
			bool bOnProgram = false;
			bool bOnPreview = false;
			TestTrue(TEXT("Tally is reported while capturing"), GetSubsystem()->GetTally(RoundTrip->MediaOutput.Get(), bOnProgram, bOnPreview));
			TestFalse(TEXT("Receiver did not set preview"), bOnPreview);
			TestTrue(TEXT("Receiver is connected"), GetSubsystem()->GetNumberOfConnections(RoundTrip->MediaOutput.Get()) >= 1);

			GetSubsystem()->ClearFrameMetadata(RoundTrip->MediaOutput.Get());
			RoundTrip->bFrameMetadataCleared = true;
		}
		return true;
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[RoundTrip]()
		{
			RoundTrip->DrainReceiver();
			return !RoundTrip->Receiver || RoundTrip->bReceivedFrameAfterClear;
		},
		[this]()
		{
			AddError(TEXT("Timed out waiting for a video frame without metadata after clearing it."));
			return true;
		},
		TimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, RoundTrip]()
	{
		RoundTrip->Capture->StopCapture(false);
		TestFalse(TEXT("A stopped capture has no receivers to send to"), GetSubsystem()->SendMetadataToReceivers(RoundTrip->MediaOutput.Get(), StandaloneData));
		return true;
	}));

	return true;
}

#if UE_WITH_GC_BARRIER

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDIMediaCaptureIncrementalGCTest, "System.Plugins.NDIMedia.Capture.IncrementalGC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FNDIMediaCaptureIncrementalGCTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::CaptureMetadata::Tests;

	UNDIMediaSubsystem* Subsystem = GetSubsystem();
	if (!Subsystem)
	{
		AddError(TEXT("The NDI Media Subsystem does not exist."));
		return false;
	}

	if (!UE::NDIMedia::Tests::GetLoadedRuntimeOrSkip(*this))
	{
		return true;
	}

	const TStrongObjectPtr<UNDIMediaOutput> MediaOutput(NewObject<UNDIMediaOutput>(GetTransientPackage()));
	MediaOutput->SourceName = FString::Printf(TEXT("UE NDIMedia GC Test %s"), *FGuid::NewGuid().ToString());
	MediaOutput->bOverrideDesiredSize = true;
	MediaOutput->DesiredSize = FIntPoint(64, 64);

	const TStrongObjectPtr<UTextureRenderTarget2D> RenderTarget(NewObject<UTextureRenderTarget2D>(GetTransientPackage()));
	RenderTarget->InitCustomFormat(64, 64, PF_B8G8R8A8, false);
	RenderTarget->UpdateResourceImmediate(true);

	// Started, so the subsystem holds it, and left running, since a capture nothing references is destroyed unstopped.
	const TWeakObjectPtr<UMediaCapture> Capture = MediaOutput->CreateMediaCapture();
	if (!Capture.IsValid())
	{
		AddError(TEXT("The NDI Media Output did not create a capture."));
		return false;
	}
	if (!TestTrue(TEXT("Capture starts"), Capture->CaptureTextureRenderTarget2D(RenderTarget.Get(), FMediaCaptureOptions())))
	{
		Capture->StopCapture(false);
		return false;
	}
	ON_SCOPE_EXIT
	{
		if (UMediaCapture* RemainingCapture = Capture.Get())
		{
			RemainingCapture->StopCapture(false);
		}
	};

	bool bOnProgram = false;
	bool bOnPreview = false;
	TestTrue(TEXT("The subsystem finds the started capture"), Subsystem->GetTally(MediaOutput.Get(), bOnProgram, bOnPreview));
	AddExpectedMessage(TEXT("will be destroyed and the capture was not stopped"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	const bool bWasIncremental = GetIncrementalReachabilityAnalysisEnabled();
	const float PreviousTimeLimit = GetReachabilityAnalysisTimeLimit();
	ON_SCOPE_EXIT
	{
		if (IsIncrementalReachabilityAnalysisPending())
		{
			FinalizeIncrementalReachabilityAnalysis();
		}
		SetIncrementalReachabilityAnalysisEnabled(bWasIncremental);
		SetReachabilityAnalysisTimeLimit(PreviousTimeLimit);
	};

	// A short time limit spreads reachability analysis over many steps, like it spreads over frames in a game.
	SetIncrementalReachabilityAnalysisEnabled(true);
	SetReachabilityAnalysisTimeLimit(0.0001f);

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, false);
	if (!IsIncrementalReachabilityAnalysisPending())
	{
		AddWarning(TEXT("Reachability analysis finished in one step, so the subsystem could not be queried during it."));
	}

	// The subsystem queries its captures every frame, so it does so between the steps too.
	while (IsIncrementalReachabilityAnalysisPending())
	{
		Subsystem->GetTally(MediaOutput.Get(), bOnProgram, bOnPreview);
		PerformIncrementalReachabilityAnalysis(GetReachabilityAnalysisTimeLimit());
	}
	IncrementalPurgeGarbage(false);

	TestFalse(TEXT("A started capture nothing references is collected while the subsystem queries captures"), Capture.IsValid());

	return true;
}

#endif // UE_WITH_GC_BARRIER

#endif // WITH_DEV_AUTOMATION_TESTS
