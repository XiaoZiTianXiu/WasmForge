// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "TestUtils.h"
#include "DirectionUtils.h"

namespace UE::PixelStreaming
{
    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVideoSendOnlyTest, "System.Plugins.PixelStreaming.FVideoSendOnlyTest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FVideoSendOnlyTest::RunTest(const FString& Parameters)
	{
        SetDisableTransmitVideo(false);
		DoDirectionTest(cricket::MediaType::MEDIA_TYPE_VIDEO, webrtc::RtpTransceiverDirection::kSendOnly);

        return true;
	}

    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVideoInactiveTest, "System.Plugins.PixelStreaming.FVideoInactiveTest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FVideoInactiveTest::RunTest(const FString& Parameters)
	{
        SetDisableTransmitVideo(true);
		DoDirectionTest(cricket::MediaType::MEDIA_TYPE_VIDEO, webrtc::RtpTransceiverDirection::kInactive);

        return true;
	}
} // namespace UE::PixelStreaming

#endif // WITH_DEV_AUTOMATION_TESTS