// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Set.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "UtilsCodecs.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::PixelStreaming2
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2ToEpicRtcVideoCodec, "System.Plugins.PixelStreaming2.FPS2ToEpicRtcVideoCodec", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2ToEpicRtcVideoCodec::RunTest(const FString& Parameters)
	{
		TestEqual(TEXT("VP8"), static_cast<int32>(ToEpicRtcVideoCodec(EVideoCodec::VP8)), static_cast<int32>(EpicRtcVideoCodec::VP8));
		TestEqual(TEXT("VP9"), static_cast<int32>(ToEpicRtcVideoCodec(EVideoCodec::VP9)), static_cast<int32>(EpicRtcVideoCodec::VP9));
		TestEqual(TEXT("H264"), static_cast<int32>(ToEpicRtcVideoCodec(EVideoCodec::H264)), static_cast<int32>(EpicRtcVideoCodec::H264));
		TestEqual(TEXT("AV1"), static_cast<int32>(ToEpicRtcVideoCodec(EVideoCodec::AV1)), static_cast<int32>(EpicRtcVideoCodec::AV1));
		return true;
	}
} // namespace UE::PixelStreaming2

#endif // WITH_DEV_AUTOMATION_TESTS
