// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Utf8String.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "UtilsString.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::PixelStreaming2
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2UtilsStringEnumToString, "System.Plugins.PixelStreaming2.FPS2UtilsStringEnumToString", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2UtilsStringEnumToString::RunTest(const FString& Parameters)
	{
		// EpicRtcPixelFormat
		TestEqual(TEXT("PixelFormat::Native"), ToString(EpicRtcPixelFormat::Native), FString(TEXT("Native")));
		TestEqual(TEXT("PixelFormat::I420"), ToString(EpicRtcPixelFormat::I420), FString(TEXT("I420")));
		TestEqual(TEXT("PixelFormat::I420A"), ToString(EpicRtcPixelFormat::I420A), FString(TEXT("I420A")));
		TestEqual(TEXT("PixelFormat::I422"), ToString(EpicRtcPixelFormat::I422), FString(TEXT("I422")));
		TestEqual(TEXT("PixelFormat::I444"), ToString(EpicRtcPixelFormat::I444), FString(TEXT("I444")));
		TestEqual(TEXT("PixelFormat::I010"), ToString(EpicRtcPixelFormat::I010), FString(TEXT("I010")));
		TestEqual(TEXT("PixelFormat::I210"), ToString(EpicRtcPixelFormat::I210), FString(TEXT("I210")));
		TestEqual(TEXT("PixelFormat::NV12"), ToString(EpicRtcPixelFormat::NV12), FString(TEXT("NV12")));
		TestEqual(TEXT("PixelFormat unknown fallback"), ToString(static_cast<EpicRtcPixelFormat>(0xFF)), FString(TEXT("Unknown")));

		// EpicRtcErrorCode (subset of the interesting ones)
		TestEqual(TEXT("ErrorCode::Ok"), ToString(EpicRtcErrorCode::Ok), FString(TEXT("Ok")));
		TestEqual(TEXT("ErrorCode::GeneralError"), ToString(EpicRtcErrorCode::GeneralError), FString(TEXT("GeneralError")));
		TestEqual(TEXT("ErrorCode::BadState"), ToString(EpicRtcErrorCode::BadState), FString(TEXT("BadState")));
		TestEqual(TEXT("ErrorCode::Timeout"), ToString(EpicRtcErrorCode::Timeout), FString(TEXT("Timeout")));
		TestEqual(TEXT("ErrorCode::Unsupported"), ToString(EpicRtcErrorCode::Unsupported), FString(TEXT("Unsupported")));
		TestEqual(TEXT("ErrorCode::ImATeapot"), ToString(EpicRtcErrorCode::ImATeapot), FString(TEXT("ImATeapot")));
		TestEqual(TEXT("ErrorCode::SessionCannotCreateRoom"), ToString(EpicRtcErrorCode::SessionCannotCreateRoom), FString(TEXT("SessionCannotCreateRoom")));
		TestEqual(TEXT("ErrorCode unknown fallback"), ToString(static_cast<EpicRtcErrorCode>(0xFFFF)), FString(TEXT("Unknown")));

		// EpicRtcQualityLimitationReason
		TestEqual(TEXT("QualityLimitation::None"), ToString(EpicRtcQualityLimitationReason::None), FString(TEXT("None")));
		TestEqual(TEXT("QualityLimitation::CPU"), ToString(EpicRtcQualityLimitationReason::CPU), FString(TEXT("CPU")));
		TestEqual(TEXT("QualityLimitation::Bandwidth"), ToString(EpicRtcQualityLimitationReason::Bandwidth), FString(TEXT("Bandwidth")));
		TestEqual(TEXT("QualityLimitation::Other"), ToString(EpicRtcQualityLimitationReason::Other), FString(TEXT("Other")));
		TestEqual(TEXT("QualityLimitation unknown fallback"), ToString(static_cast<EpicRtcQualityLimitationReason>(0xFF)), FString(TEXT("Unknown")));

		// EpicRtcVideoCodec
		TestEqual(TEXT("VideoCodec::AV1"), ToString(EpicRtcVideoCodec::AV1), FString(TEXT("AV1")));
		TestEqual(TEXT("VideoCodec::H264"), ToString(EpicRtcVideoCodec::H264), FString(TEXT("H264")));
		TestEqual(TEXT("VideoCodec::VP8"), ToString(EpicRtcVideoCodec::VP8), FString(TEXT("VP8")));
		TestEqual(TEXT("VideoCodec::VP9"), ToString(EpicRtcVideoCodec::VP9), FString(TEXT("VP9")));
		TestEqual(TEXT("VideoCodec unknown fallback"), ToString(static_cast<EpicRtcVideoCodec>(0xFF)), FString(TEXT("Unknown")));

		// EpicRtcRoomState
		TestEqual(TEXT("RoomState::New"), ToString(EpicRtcRoomState::New), FString(TEXT("New")));
		TestEqual(TEXT("RoomState::Pending"), ToString(EpicRtcRoomState::Pending), FString(TEXT("Pending")));
		TestEqual(TEXT("RoomState::Joined"), ToString(EpicRtcRoomState::Joined), FString(TEXT("Joined")));
		TestEqual(TEXT("RoomState::Left"), ToString(EpicRtcRoomState::Left), FString(TEXT("Left")));
		TestEqual(TEXT("RoomState::Failed"), ToString(EpicRtcRoomState::Failed), FString(TEXT("Failed")));
		TestEqual(TEXT("RoomState::Exiting"), ToString(EpicRtcRoomState::Exiting), FString(TEXT("Exiting")));
		TestEqual(TEXT("RoomState unknown fallback"), ToString(static_cast<EpicRtcRoomState>(0xFF)), FString(TEXT("Unknown")));

		// EpicRtcTrackState
		TestEqual(TEXT("TrackState::New"), ToString(EpicRtcTrackState::New), FString(TEXT("New")));
		TestEqual(TEXT("TrackState::Active"), ToString(EpicRtcTrackState::Active), FString(TEXT("Active")));
		TestEqual(TEXT("TrackState::Stopped"), ToString(EpicRtcTrackState::Stopped), FString(TEXT("Stopped")));
		TestEqual(TEXT("TrackState unknown fallback"), ToString(static_cast<EpicRtcTrackState>(0xFF)), FString(TEXT("Unknown")));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2UtilsStringJsonToString, "System.Plugins.PixelStreaming2.FPS2UtilsStringJsonToString", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2UtilsStringJsonToString::RunTest(const FString& Parameters)
	{
		TSharedPtr<FJsonObject> Obj = MakeShared<FJsonObject>();
		Obj->SetStringField(TEXT("name"), TEXT("foo"));
		Obj->SetNumberField(TEXT("count"), 3);

		const FString Pretty = ToString(Obj, true);
		const FString Condensed = ToString(Obj, false);

		TestTrue(TEXT("Pretty output contains newlines"), Pretty.Contains(TEXT("\n")));
		TestFalse(TEXT("Condensed output has no newlines"), Condensed.Contains(TEXT("\n")));
		TestTrue(TEXT("Condensed output contains name field"), Condensed.Contains(TEXT("\"name\":\"foo\"")));
		TestTrue(TEXT("Condensed output contains count field"), Condensed.Contains(TEXT("\"count\":3")));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2UtilsStringEpicRtcStringViewRoundTrip, "System.Plugins.PixelStreaming2.FPS2UtilsStringEpicRtcStringViewRoundTrip", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2UtilsStringEpicRtcStringViewRoundTrip::RunTest(const FString& Parameters)
	{
		// Keep the source alive for the lifetime of the view.
		FUtf8String Src = FUtf8String("hello");
		EpicRtcStringView View = ToEpicRtcStringView(Src);
		TestEqual(TEXT("View length matches source"), static_cast<int32>(View._length), static_cast<int32>(Src.Len()));
		TestEqual(TEXT("View round-trip matches source"), ToString(View), FString(TEXT("hello")));

		FUtf8String Empty = FUtf8String("");
		EpicRtcStringView EmptyView = ToEpicRtcStringView(Empty);
		TestEqual(TEXT("Empty view has zero length"), static_cast<int32>(EmptyView._length), 0);
		TestEqual(TEXT("Empty view round-trips to empty"), ToString(EmptyView), FString(TEXT("")));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2UtilsStringReadString, "System.Plugins.PixelStreaming2.FPS2UtilsStringReadString", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2UtilsStringReadString::RunTest(const FString& Parameters)
	{
		// Build a buffer containing two UTF-16 strings back-to-back, each prefixed by a
		// little-endian uint16 byte-length.
		const FString FirstExpected = TEXT("Test");
		const FString SecondExpected = TEXT("ab");

		auto AppendString = [](TArray<uint8>& Out, const FString& S) {
			const uint16 BytesLen = static_cast<uint16>(S.Len() * sizeof(TCHAR));
			Out.Add(static_cast<uint8>(BytesLen & 0xFF));
			Out.Add(static_cast<uint8>((BytesLen >> 8) & 0xFF));
			const uint8* CharBytes = reinterpret_cast<const uint8*>(*S);
			Out.Append(CharBytes, BytesLen);
		};

		TArray<uint8> Buffer;
		AppendString(Buffer, FirstExpected);
		AppendString(Buffer, SecondExpected);

		const uint8* Data = Buffer.GetData();
		uint32_t Size = static_cast<uint32_t>(Buffer.Num());
		const uint8* OriginalStart = Data;
		const uint32_t OriginalSize = Size;

		const FString First = ReadString(Data, Size);
		TestEqual(TEXT("First string decoded"), First, FirstExpected);

		const uint32_t FirstConsumed = 2u + static_cast<uint32_t>(FirstExpected.Len() * sizeof(TCHAR));
		TestEqual(TEXT("Size decremented by first string"), static_cast<int32>(OriginalSize - Size), static_cast<int32>(FirstConsumed));
		TestEqual(TEXT("Data advanced by first string"), static_cast<int32>(Data - OriginalStart), static_cast<int32>(FirstConsumed));

		const FString Second = ReadString(Data, Size);
		TestEqual(TEXT("Second string decoded"), Second, SecondExpected);
		TestEqual(TEXT("Size drained to zero"), static_cast<int32>(Size), 0);

		return true;
	}
} // namespace UE::PixelStreaming2

#endif // WITH_DEV_AUTOMATION_TESTS
