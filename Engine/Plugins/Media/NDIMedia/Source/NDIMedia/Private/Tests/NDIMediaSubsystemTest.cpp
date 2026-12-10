// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/StringConv.h"
#include "Engine/Engine.h"
#include "MediaPlayer.h"
#include "Misc/App.h"
#include "Misc/Guid.h"
#include "NDIMediaAPI.h"
#include "NDIMediaModule.h"
#include "NDIMediaSubsystem.h"
#include "NDITimecode.h"
#include "Player/NDIMetadataFrame.h"
#include "Tests/NDIMediaTestRuntime.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "XmlFile.h"

namespace UE::NDIMedia::Subsystem::Tests
{
	// Distinct from anything the NDI runtime exchanges on its own over the same connection.
	const TCHAR* const RawElement = TEXT("ue_ndimedia_test_raw");
	const TCHAR* const DataElement = TEXT("ue_ndimedia_test_element");
	const TCHAR* const AttributesElement = TEXT("ue_ndimedia_test_attributes");
	const TCHAR* const RejectedElement = TEXT("ue_ndimedia_test_rejected");

	constexpr float ConnectTimeoutSeconds = 10.0f;
	constexpr float ReceiveTimeoutSeconds = 5.0f;

	// 01:02:03:04 at 30 fps, as computed by hand in NDITimecodeTest.cpp.
	const FTimecode GivenTimecode(1, 2, 3, 4, false);
	const FFrameRate GivenFrameRate(30, 1);
	constexpr int64 GivenNDITimecode = 37231333332;

	UNDIMediaSubsystem* GetSubsystem()
	{
		return GEngine ? GEngine->GetEngineSubsystem<UNDIMediaSubsystem>() : nullptr;
	}

	int64 GetEngineNDITimecode()
	{
		return UE::NDIMedia::ToNDITimecode(FApp::GetTimecode(), FApp::GetTimecodeFrameRate());
	}

	/** An in-process NDI sender and a media player connected to it, torn down even if the test times out. */
	struct FRoundTrip
	{
		~FRoundTrip()
		{
			if (MediaPlayer)
			{
				MediaPlayer->Close();
			}

			if (Sender)
			{
				NdiLib->Lib->send_destroy(Sender);
			}
		}

		TSharedPtr<FNDIMediaRuntimeLibrary> NdiLib;
		NDIlib_send_instance_t Sender = nullptr;
		TStrongObjectPtr<UMediaPlayer> MediaPlayer;
		bool bConnected = false;

		/** Timecode each frame was sent with, keyed by root element. */
		TMap<FString, int64> SentTimecodes;

		/** Frames received by the sender, keyed by root element. */
		TMap<FString, FString> ReceivedFrames;

		/** Timecode each frame arrived with, keyed by root element. */
		TMap<FString, int64> ReceivedTimecodes;

		/** Frames received by the sender that FXmlFile could not parse. */
		TArray<FString> MalformedFrames;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDIMediaSubsystemNoReceiverTest, "System.Plugins.NDIMedia.Subsystem.NoReceiver", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDIMediaSubsystemNoReceiverTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::Subsystem::Tests;

	UNDIMediaSubsystem* Subsystem = GetSubsystem();
	if (!TestNotNull(TEXT("Subsystem exists"), Subsystem))
	{
		return false;
	}

	TestFalse(TEXT("A null player has no sender"), Subsystem->SendMetadataToSender(nullptr, TEXT("<tally/>")));
	TestFalse(TEXT("A null player has no sender (at timecode)"), Subsystem->SendMetadataToSenderAtTimecode(nullptr, TEXT("<tally/>"), GivenTimecode, GivenFrameRate));

	const TStrongObjectPtr<UMediaPlayer> MediaPlayer(NewObject<UMediaPlayer>(GetTransientPackage()));

	TestFalse(TEXT("A closed player has no sender"), Subsystem->SendMetadataToSender(MediaPlayer.Get(), TEXT("<tally/>")));
	TestFalse(TEXT("A closed player has no sender (at timecode)"), Subsystem->SendMetadataToSenderAtTimecode(MediaPlayer.Get(), TEXT("<tally/>"), GivenTimecode, GivenFrameRate));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNDIMediaSubsystemSendToSenderTest, "System.Plugins.NDIMedia.Subsystem.SendToSender", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNDIMediaSubsystemSendToSenderTest::RunTest(const FString& Parameters)
{
	using namespace UE::NDIMedia::Subsystem::Tests;

	if (!TestNotNull(TEXT("Subsystem exists"), GetSubsystem()))
	{
		return false;
	}

	const TSharedRef<FRoundTrip> RoundTrip = MakeShared<FRoundTrip>();
	RoundTrip->NdiLib = UE::NDIMedia::Tests::GetLoadedRuntimeOrSkip(*this);
	if (!RoundTrip->NdiLib)
	{
		return true;
	}

	const FString SenderName = FString::Printf(TEXT("UE NDIMedia Metadata Test %s"), *FGuid::NewGuid().ToString());
	const FTCHARToUTF8 SenderNameUtf8(*SenderName);

	NDIlib_send_create_t SendSettings;
	SendSettings.p_ndi_name = SenderNameUtf8.Get();
	SendSettings.clock_video = false;
	SendSettings.clock_audio = false;

	RoundTrip->Sender = RoundTrip->NdiLib->Lib->send_create(&SendSettings);
	if (!TestTrue(TEXT("Sender is created"), RoundTrip->Sender != nullptr))
	{
		return false;
	}

	// The runtime qualifies the sender name with the machine name, and receivers connect to that full name.
	const FString SourceName = UTF8_TO_TCHAR(RoundTrip->NdiLib->Lib->send_get_source_name(RoundTrip->Sender)->p_ndi_name);

	RoundTrip->MediaPlayer.Reset(NewObject<UMediaPlayer>(GetTransientPackage()));
	if (!TestTrue(TEXT("Player opens the sender"), RoundTrip->MediaPlayer->OpenUrl(TEXT("ndi://") + SourceName)))
	{
		return false;
	}

	const FString RawData = FString::Printf(TEXT("<%s id=\"1\"/>"), RawElement);
	const FString ElementData = TEXT("A & <B>");
	const TMap<FString, FString> Attributes = { { TEXT("value"), TEXT("Cam \"A\" & <B> 'C'") } };

	// Single attribute, so the expected string does not depend on TMap iteration order.
	const TMap<FString, FString> ExpectedFrames =
	{
		{ RawElement, RawData },
		{ DataElement, UE::NDIMedia::Metadata::BuildElement(DataElement, ElementData) },
		{ AttributesElement, UE::NDIMedia::Metadata::BuildElement(AttributesElement, Attributes) }
	};

	// The receiver connects asynchronously, and sending fails until it does. FApp's timecode only changes
	// between frames, so reading it next to the send gives the timecode the send used.
	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[RoundTrip, Attributes]()
		{
			RoundTrip->SentTimecodes.Add(AttributesElement, GetEngineNDITimecode());
			RoundTrip->bConnected = GetSubsystem()->SendMetadataToSender(RoundTrip->MediaPlayer.Get(), UNDIMediaSubsystem::MakeMetadataElementWithAttributes(AttributesElement, Attributes));
			return RoundTrip->bConnected;
		},
		[this]()
		{
			AddError(TEXT("Timed out waiting for the player to connect to the sender."));
			return true;
		},
		ConnectTimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, RoundTrip, RawData, ElementData]()
	{
		if (RoundTrip->bConnected)
		{
			RoundTrip->SentTimecodes.Add(RawElement, GetEngineNDITimecode());
			TestTrue(TEXT("Raw frame is sent"), GetSubsystem()->SendMetadataToSender(RoundTrip->MediaPlayer.Get(), RawData));

			// Rejected while connected, so false can only come from the validation. Frames arrive in order, so a
			// rejected frame that was sent anyway would reach the sender before the element frame that follows.
			const FString RejectedData = FString::Printf(TEXT("<%s/>"), RejectedElement);
			FFrameRate NegativeFrameRate;
			NegativeFrameRate.Numerator = -30;
			NegativeFrameRate.Denominator = 1;
			TestFalse(TEXT("A zero frame rate is rejected"), GetSubsystem()->SendMetadataToSenderAtTimecode(RoundTrip->MediaPlayer.Get(), RejectedData, GivenTimecode, FFrameRate(0, 1)));
			TestFalse(TEXT("A negative frame rate is rejected"), GetSubsystem()->SendMetadataToSenderAtTimecode(RoundTrip->MediaPlayer.Get(), RejectedData, GivenTimecode, NegativeFrameRate));
			TestFalse(TEXT("A drop-frame timecode at a rate without drop-frame is rejected"), GetSubsystem()->SendMetadataToSenderAtTimecode(RoundTrip->MediaPlayer.Get(), RejectedData, FTimecode(1, 0, 0, 0, true), FFrameRate(25, 1)));

			RoundTrip->SentTimecodes.Add(DataElement, GivenNDITimecode);
			TestTrue(TEXT("Element frame is sent at the given timecode"), GetSubsystem()->SendMetadataToSenderAtTimecode(RoundTrip->MediaPlayer.Get(), UNDIMediaSubsystem::MakeMetadataElement(DataElement, ElementData), GivenTimecode, GivenFrameRate));
		}
		return true;
	}));

	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand(
		[RoundTrip, ExpectedFrames]()
		{
			if (!RoundTrip->bConnected)
			{
				return true;
			}

			const NDIlib_v5* Lib = RoundTrip->NdiLib->Lib;
			NDIlib_metadata_frame_t Frame;

			while (Lib->send_capture(RoundTrip->Sender, &Frame, 0) == NDIlib_frame_type_metadata)
			{
				const FString Data = UTF8_TO_TCHAR(Frame.p_data);
				const int64 Timecode = Frame.timecode;
				Lib->send_free_metadata(RoundTrip->Sender, &Frame);

				const FXmlFile Xml(Data, EConstructMethod::ConstructFromBuffer);
				if (Xml.IsValid() && Xml.GetRootNode())
				{
					RoundTrip->ReceivedFrames.Add(Xml.GetRootNode()->GetTag(), Data);
					RoundTrip->ReceivedTimecodes.Add(Xml.GetRootNode()->GetTag(), Timecode);
				}
				else
				{
					RoundTrip->MalformedFrames.Add(Data);
				}
			}

			for (const TPair<FString, FString>& Expected : ExpectedFrames)
			{
				if (!RoundTrip->ReceivedFrames.Contains(Expected.Key))
				{
					return false;
				}
			}
			return true;
		},
		[this]()
		{
			AddError(TEXT("Timed out waiting for the sender to receive every frame."));
			return true;
		},
		ReceiveTimeoutSeconds));

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, RoundTrip, ExpectedFrames, Attributes]()
	{
		if (!RoundTrip->bConnected)
		{
			return true;
		}

		for (const FString& Malformed : RoundTrip->MalformedFrames)
		{
			AddError(FString::Printf(TEXT("Sender received a frame that is not well-formed XML: %s"), *Malformed));
		}

		TestFalse(TEXT("Rejected frames never reach the sender"), RoundTrip->ReceivedFrames.Contains(RejectedElement));

		for (const TPair<FString, FString>& Expected : ExpectedFrames)
		{
			if (const FString* Received = RoundTrip->ReceivedFrames.Find(Expected.Key))
			{
				TestEqual(*FString::Printf(TEXT("Sender receives '%s' unchanged"), *Expected.Key), *Received, Expected.Value);
				TestEqual(*FString::Printf(TEXT("Sender receives '%s' with the timecode it was sent with"), *Expected.Key), RoundTrip->ReceivedTimecodes.FindRef(Expected.Key), RoundTrip->SentTimecodes.FindRef(Expected.Key));
			}
		}

		if (const FString* Received = RoundTrip->ReceivedFrames.Find(AttributesElement))
		{
			const FXmlFile Xml(*Received, EConstructMethod::ConstructFromBuffer);
			const FString* Value = Attributes.Find(TEXT("value"));
			TestEqual(TEXT("An XML parser recovers the escaped attribute value"), Xml.GetRootNode()->GetAttribute(TEXT("value")), *Value);
		}

		return true;
	}));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
