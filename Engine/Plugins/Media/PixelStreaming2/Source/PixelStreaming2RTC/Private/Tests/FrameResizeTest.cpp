// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CodecUtils.h"
#include "Logging.h"
#include "TestUtils.h"
#include "UtilsCoder.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::PixelStreaming2
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2VP8FrameResizeTest, "System.Plugins.PixelStreaming2.FPS2VP8FrameResizeTest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2VP8FrameResizeTest::RunTest(const FString& Parameters)
	{
        if (!IsCodecSupported(EVideoCodec::VP8))
        {
            AddExpectedError(TEXT("VP8 codec is not supported on this platform/configuration. Skipping test."), EAutomationExpectedMessageFlags::MatchType::Exact, 1, false);
            UE_LOGF(LogPixelStreaming2RTC, Warning, "VP8 codec is not supported on this platform/configuration. Skipping test.");
            return true;
        }

        TArray<TSharedRef<IGuardCVarValue>> Guards = {
            MakeShared<TGuardCVarValue<FString>>(UPixelStreaming2PluginSettings::CVarEncoderCodec, UE::PixelStreaming2::GetCVarStringFromEnum(EVideoCodec::VP8)),
            MakeShared<TGuardCVarValue<bool>>(UPixelStreaming2PluginSettings::CVarWebRTCNegotiateCodecs, false)
        };
        
		DoFrameResizeMultipleTimesTest();
        ADD_LATENT_AUTOMATION_COMMAND(FReleaseScopedGuards(MoveTemp(Guards)))
		return true;
	}

    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2VP9FrameResizeTest, "System.Plugins.PixelStreaming2.FPS2VP9FrameResizeTest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2VP9FrameResizeTest::RunTest(const FString& Parameters)
	{
        if (!IsCodecSupported(EVideoCodec::VP9))
        {
            AddExpectedError(TEXT("VP9 codec is not supported on this platform/configuration. Skipping test."), EAutomationExpectedMessageFlags::MatchType::Exact, 1, false);
            UE_LOGF(LogPixelStreaming2RTC, Warning, "VP9 codec is not supported on this platform/configuration. Skipping test.");
            return true;
        }

        TArray<TSharedRef<IGuardCVarValue>> Guards = {
            MakeShared<TGuardCVarValue<FString>>(UPixelStreaming2PluginSettings::CVarEncoderCodec, UE::PixelStreaming2::GetCVarStringFromEnum(EVideoCodec::VP9)),
            MakeShared<TGuardCVarValue<bool>>(UPixelStreaming2PluginSettings::CVarWebRTCNegotiateCodecs, false)
        };
        
		DoFrameResizeMultipleTimesTest();
        ADD_LATENT_AUTOMATION_COMMAND(FReleaseScopedGuards(MoveTemp(Guards)))
		return true;
	}

    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2AV1FrameResizeTest, "System.Plugins.PixelStreaming2.FPS2AV1FrameResizeTest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2AV1FrameResizeTest::RunTest(const FString& Parameters)
	{
        if (!IsCodecSupported(EVideoCodec::AV1))
        {
            AddExpectedError(TEXT("AV1 codec is not supported on this platform/configuration. Skipping test."), EAutomationExpectedMessageFlags::MatchType::Exact, 1, false);
            UE_LOGF(LogPixelStreaming2RTC, Warning, "AV1 codec is not supported on this platform/configuration. Skipping test.");
            return true;
        }

        TArray<TSharedRef<IGuardCVarValue>> Guards = {
            MakeShared<TGuardCVarValue<FString>>(UPixelStreaming2PluginSettings::CVarEncoderCodec, UE::PixelStreaming2::GetCVarStringFromEnum(EVideoCodec::AV1)),
            MakeShared<TGuardCVarValue<bool>>(UPixelStreaming2PluginSettings::CVarWebRTCNegotiateCodecs, false)
        };
        
		DoFrameResizeMultipleTimesTest();
        ADD_LATENT_AUTOMATION_COMMAND(FReleaseScopedGuards(MoveTemp(Guards)))
		return true;
	}

    IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2H264FrameResizeTest, "System.Plugins.PixelStreaming2.FPS2H264FrameResizeTest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2H264FrameResizeTest::RunTest(const FString& Parameters)
	{
        if (!IsCodecSupported(EVideoCodec::H264))
        {
            AddExpectedError(TEXT("H264 codec is not supported on this platform/configuration. Skipping test."), EAutomationExpectedMessageFlags::MatchType::Exact, 1, false);
            UE_LOGF(LogPixelStreaming2RTC, Warning, "H264 codec is not supported on this platform/configuration. Skipping test.");
            return true;
        }

        TArray<TSharedRef<IGuardCVarValue>> Guards = {
            MakeShared<TGuardCVarValue<FString>>(UPixelStreaming2PluginSettings::CVarEncoderCodec, UE::PixelStreaming2::GetCVarStringFromEnum(EVideoCodec::H264)),
            MakeShared<TGuardCVarValue<bool>>(UPixelStreaming2PluginSettings::CVarWebRTCNegotiateCodecs, false)
        };
        
		DoFrameResizeMultipleTimesTest();
        ADD_LATENT_AUTOMATION_COMMAND(FReleaseScopedGuards(MoveTemp(Guards)))
		return true;
	}

} // namespace UE::PixelStreaming2

#endif // WITH_DEV_AUTOMATION_TESTS