// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AJALib.h"
#include "Helpers.h"

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace AJA::Private
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(
		FAjaRGB444RoutingTest,
		"Plugins.Media.Aja.RGB444.Routing",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::SmokeFilter)

	bool FAjaRGB444RoutingTest::RunTest(const FString& Parameters)
	{
		constexpr ETransportType Single = ETransportType::TT_SdiSingle;
		constexpr ETransportType Dual = ETransportType::TT_SdiDual;
		TestTrue(TEXT("1080p30 fits one 3G link"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080p_3000, Single));
		TestTrue(TEXT("2K 1080p24 fits one 3G link"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080p_2K_2400, Single));
		TestTrue(TEXT("1080i59.94 fits one 3G link"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080i_5994, Single));
		TestTrue(TEXT("1080PsF25 fits one 3G link"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080psf_2500_2, Single));
		TestTrue(TEXT("720p59.94 fits one 3G link"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_720p_5994, Single));
		TestTrue(TEXT("1080p59.94 fits one 6G link"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080p_5994_A, Single));
		TestTrue(TEXT("1080p59.94 needs a 6G link"), Helpers::Is6GRGB444Format(NTV2_FORMAT_1080p_5994_A));
		TestFalse(TEXT("1080p30 fits a 3G link"), Helpers::Is6GRGB444Format(NTV2_FORMAT_1080p_3000));
		TestFalse(TEXT("1080p59.94 Level B is a YUV dual-stream format"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080p_5994_B, Single));
		TestTrue(TEXT("2K 1080p59.94 fits one 6G link"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080p_2K_5994_A, Single));
		TestFalse(TEXT("1080p59.94 over two 3G links is not supported"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080p_5994_A, Dual));
		TestFalse(TEXT("2K 1080p60 over two 3G links is not supported"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080p_2K_6000_A, Dual));
		TestTrue(TEXT("2K 1080p24 fits two HD-SDI links"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080p_2K_2400, Dual));
		TestTrue(TEXT("1080p30 fits two HD-SDI links (SMPTE 372)"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080p_3000, Dual));
		TestFalse(TEXT("The Level B variant of 1080p60 is a YUV dual-stream format"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080p_6000_B, Dual));
		TestFalse(TEXT("720p uses one link"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_720p_5994, Dual));
		TestTrue(TEXT("UHD p30 fits one 12G link"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_3840x2160p_3000, Single));
		TestTrue(TEXT("4K p24 fits one 12G link"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_4096x2160p_2400, Single));
		TestFalse(TEXT("UHD p59.94 has no RGB 4:4:4 routing"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_3840x2160p_5994, Single));
		TestFalse(TEXT("4K p48 exceeds one 12G link"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_4096x2160p_4800, Single));
		TestFalse(TEXT("Quad-format UHD p59.94 has no RGB 4:4:4 routing"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_4x1920x1080p_5994, Single));
		TestFalse(TEXT("UHD is not a two-connector format"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_4x1920x1080p_2997, Dual));
		TestFalse(TEXT("1080 is not a quad-link format"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_1080p_3000, ETransportType::TT_SdiQuadSQ));
		TestTrue(TEXT("UHD p30 fits four 3G links, square division"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_4x1920x1080p_3000, ETransportType::TT_SdiQuadSQ));
		TestTrue(TEXT("UHD p30 fits four 3G links, two-sample interleave"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_4x1920x1080p_3000, ETransportType::TT_SdiQuadTSI));
		TestFalse(TEXT("UHD p59.94 over four 3G links has no RGB 4:4:4 routing"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_4x1920x1080p_5994, ETransportType::TT_SdiQuadTSI));
		TestFalse(TEXT("UHD p30 on one 12G connector without 12G routing is refused"), Helpers::IsRGB444VideoFormatSupported(NTV2_FORMAT_4x1920x1080p_3000, ETransportType::TT_SdiSingle4kTSI));

		TestEqual(TEXT("RGB framebuffer and RGB wire use the dual-link widget"),
			Helpers::GetSdiRoutingMode(true, true, false), ESdiRoutingMode::RGB444DualLink);
		TestEqual(TEXT("YUV framebuffer and wire retain direct routing"),
			Helpers::GetSdiRoutingMode(false, false, false), ESdiRoutingMode::Direct);
		TestEqual(TEXT("A color mismatch retains CSC routing"),
			Helpers::GetSdiRoutingMode(true, false, false), ESdiRoutingMode::ColorSpaceConverter);
		TestEqual(TEXT("Fill-and-key retains CSC routing"),
			Helpers::GetSdiRoutingMode(true, true, true), ESdiRoutingMode::ColorSpaceConverter);

		// Auto-detect reads the format on the first connector.
		NTV2VideoFormat Detected = NTV2_FORMAT_1080p_3000;
		TestTrue(TEXT("A detected quadrant converts for square division"), Helpers::ConvertDetectedFormatForTransport(ETransportType::TT_SdiQuadSQ, true, Detected));
		TestTrue(TEXT("The detected quadrant becomes a UHD p30 format"), Helpers::IsRGB444VideoFormatSupported(Detected, ETransportType::TT_SdiQuadSQ));
		Detected = NTV2_FORMAT_3840x2160p_3000;
		TestTrue(TEXT("A detected UHD format converts for two-sample interleave"), Helpers::ConvertDetectedFormatForTransport(ETransportType::TT_SdiQuadTSI, true, Detected));
		TestEqual(TEXT("A detected UHD format is kept"), int32(Detected), int32(NTV2_FORMAT_3840x2160p_3000));
		Detected = NTV2_FORMAT_1080p_6000_B;
		TestTrue(TEXT("A detected Level B format converts for one link"), Helpers::ConvertDetectedFormatForTransport(Single, false, Detected));
		TestEqual(TEXT("One link is configured for Level A"), int32(Detected), int32(NTV2_FORMAT_1080p_6000_A));
		Detected = NTV2_FORMAT_1080p_3000;
		TestTrue(TEXT("RGB dual link keeps the detected format"), Helpers::ConvertDetectedFormatForTransport(Dual, true, Detected));
		TestEqual(TEXT("RGB dual link keeps 1080p30"), int32(Detected), int32(NTV2_FORMAT_1080p_3000));
		Detected = NTV2_FORMAT_1080psf_3000_2;
		TestTrue(TEXT("A detected SMPTE 372 link converts for YUV dual link"), Helpers::ConvertDetectedFormatForTransport(Dual, false, Detected));
		TestEqual(TEXT("YUV dual link is configured for 1080p60 Level B"), int32(Detected), int32(NTV2_FORMAT_1080p_6000_B));
		Detected = NTV2_FORMAT_1080p_6000_B;
		TestTrue(TEXT("A detected SMPTE 372 format is kept for YUV dual link"), Helpers::ConvertDetectedFormatForTransport(Dual, false, Detected));
		TestEqual(TEXT("YUV dual link keeps 1080p60 Level B"), int32(Detected), int32(NTV2_FORMAT_1080p_6000_B));
		Detected = NTV2_FORMAT_1080p_3000;
		TestFalse(TEXT("YUV dual link refuses a signal that isn't SMPTE 372"), Helpers::ConvertDetectedFormatForTransport(Dual, false, Detected));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(
		FAjaRGB444VPIDTest,
		"Plugins.Media.Aja.RGB444.VPID",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::SmokeFilter)

	bool FAjaRGB444VPIDTest::RunTest(const FString& Parameters)
	{
		std::string FailureReason;
		CNTV2VPID VPID;
		VPID.SetVersion(VPIDVersion_1)
			.SetStandard(VPIDStandard_1080_3Ga)
			.SetSampling(VPIDSampling_GBR_444)
			.SetBitDepth(VPIDBitDepth_10)
			.SetRGBRange(NTV2_VPID_Range_Narrow);
		TestTrue(TEXT("SMPTE-range 10-bit GBR 4:4:4 VPID is accepted"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiSingle, FailureReason));

		VPID.SetStandard(VPIDStandard_1080_DualLink_3Gb);
		TestTrue(TEXT("3G Level B dual-link VPID is accepted"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiSingle, FailureReason));

		VPID.SetSampling(VPIDSampling_GBRA_4444);
		TestTrue(TEXT("GBRA 4:4:4:4 VPID is accepted"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiSingle, FailureReason));
		VPID.SetSampling(VPIDSampling_GBR_444);

		VPID.SetStandard(VPIDStandard_2160_Single_12Gb);
		TestTrue(TEXT("UHD single-link 12G VPID is accepted on one connector"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiSingle, FailureReason));
		TestFalse(TEXT("UHD single-link 12G VPID is rejected on two connectors"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiDual, FailureReason));
		TestFalse(TEXT("UHD single-link 12G VPID is rejected on four connectors"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiQuadSQ, FailureReason));
		VPID.SetStandard(VPIDStandard_2160_QuadDualLink_3Gb);
		TestTrue(TEXT("Quad-link 3G Level B VPID is accepted on four connectors"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiQuadTSI, FailureReason));
		TestFalse(TEXT("Quad-link VPID is rejected on one connector"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiSingle, FailureReason));

		VPID.SetStandard(VPIDStandard_1080_Single_6Gb);
		TestTrue(TEXT("1080 single-link 6G VPID is accepted on one connector"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiSingle, FailureReason));

		VPID.SetStandard(VPIDStandard_720_3Ga);
		TestTrue(TEXT("720p Level A VPID is accepted"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiSingle, FailureReason));

		VPID.SetStandard(VPIDStandard_1080_DualLink);
		TestFalse(TEXT("Two-cable dual-link VPID is rejected on one connector"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiSingle, FailureReason));
		TestTrue(TEXT("Two-cable SMPTE 372 VPID is accepted on two connectors"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiDual, FailureReason));
		VPID.SetStandard(VPIDStandard_1080_Dual_3Ga);
		TestFalse(TEXT("Two 3G links are rejected on two connectors"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiDual, FailureReason));
		TestFalse(TEXT("Two 3G links are rejected on one connector"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiSingle, FailureReason));
		VPID.SetStandard(VPIDStandard_1080_3Ga);
		TestFalse(TEXT("A one-connector VPID is rejected on two connectors"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiDual, FailureReason));

		VPID.SetStandard(VPIDStandard_1080_3Ga).SetSampling(VPIDSampling_YUV_422);
		TestFalse(TEXT("YUV VPID is rejected"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiSingle, FailureReason));

		VPID.SetSampling(VPIDSampling_GBR_444).SetRGBRange(NTV2_VPID_Range_Full);
		bool bFullRange = false;
		TestTrue(TEXT("Full-range RGB VPID is accepted"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiSingle, FailureReason, &bFullRange));
		TestTrue(TEXT("Full-range RGB VPID reports full range"), bFullRange);
		VPID.SetRGBRange(NTV2_VPID_Range_Narrow);
		TestTrue(TEXT("SMPTE-range RGB VPID is accepted"), Helpers::ValidateRGB444VPID(VPID.GetVPID(), ETransportType::TT_SdiSingle, FailureReason, &bFullRange));
		TestFalse(TEXT("SMPTE-range RGB VPID reports SMPTE levels"), bFullRange);

		// VPIDs received from another vendor's 1080p30 dual-link and UHD p30 quad-link RGB 4:4:4 outputs.
		const ULWord DualInOrder[2] = { 0x87C72601, 0x87C72641 };
		const ULWord DualSwapped[2] = { 0x87C72641, 0x87C72601 };
		const ULWord DualUnnumbered[2] = { 0x87C72601, 0x87C72601 };
		TestTrue(TEXT("Dual link A then B is in order"), Helpers::AreRGB444LinksInOrder(DualInOrder, 2, ETransportType::TT_SdiDual));
		TestFalse(TEXT("Dual link B then A is refused"), Helpers::AreRGB444LinksInOrder(DualSwapped, 2, ETransportType::TT_SdiDual));
		TestTrue(TEXT("Unnumbered dual links are accepted"), Helpers::AreRGB444LinksInOrder(DualUnnumbered, 2, ETransportType::TT_SdiDual));
		const ULWord TsiInOrder[4] = { 0x97C78601, 0x97C78641, 0x97C78681, 0x97C786C1 };
		const ULWord TsiReversed[4] = { 0x97C786C1, 0x97C78681, 0x97C78641, 0x97C78601 };
		const ULWord TsiDuplicated[4] = { 0x97C78601, 0x97C78641, 0x97C78601, 0x97C786C1 };
		TestTrue(TEXT("Two-sample-interleave links 1-4 are in order"), Helpers::AreRGB444LinksInOrder(TsiInOrder, 4, ETransportType::TT_SdiQuadTSI));
		TestFalse(TEXT("Two-sample-interleave links in reverse order are refused"), Helpers::AreRGB444LinksInOrder(TsiReversed, 4, ETransportType::TT_SdiQuadTSI));
		TestFalse(TEXT("A duplicated two-sample-interleave link is refused"), Helpers::AreRGB444LinksInOrder(TsiDuplicated, 4, ETransportType::TT_SdiQuadTSI));
		TestTrue(TEXT("Square division doesn't number its links"), Helpers::AreRGB444LinksInOrder(TsiReversed, 4, ETransportType::TT_SdiQuadSQ));

		constexpr ULWord SquareDivisionVPID = 0x89C78601;
		TestTrue(TEXT("A square-division VPID is accepted for square division"), Helpers::ValidateRGB444VPID(SquareDivisionVPID, ETransportType::TT_SdiQuadSQ, FailureReason));
		TestFalse(TEXT("A square-division VPID is refused for two-sample interleave"), Helpers::ValidateRGB444VPID(SquareDivisionVPID, ETransportType::TT_SdiQuadTSI, FailureReason));
		TestTrue(TEXT("A two-sample-interleave VPID is accepted for two-sample interleave"), Helpers::ValidateRGB444VPID(TsiInOrder[0], ETransportType::TT_SdiQuadTSI, FailureReason));
		TestFalse(TEXT("A two-sample-interleave VPID is refused for square division"), Helpers::ValidateRGB444VPID(TsiInOrder[0], ETransportType::TT_SdiQuadSQ, FailureReason));

		// Both data streams of 3G Level B connectors, as received from devices; they number the second stream differently.
		TestTrue(TEXT("Level B streams numbered 1 and 2 declare the same signal"), Helpers::DeclareSameRGB444Signal(0x8AC72601, 0x8AC72641));
		TestTrue(TEXT("Level B quad-link streams with the same VPID declare the same signal"), Helpers::DeclareSameRGB444Signal(0x98C72601, 0x98C72601));
		TestTrue(TEXT("Level B quad-link streams flagged apart declare the same signal"), Helpers::DeclareSameRGB444Signal(0x98C72205, 0x98C72225));
		TestFalse(TEXT("A YUV second stream is a different signal"), Helpers::DeclareSameRGB444Signal(0x8AC72601, 0x8AC72041));
		TestFalse(TEXT("A second stream at another rate is a different signal"), Helpers::DeclareSameRGB444Signal(0x8AC72601, 0x8AC62641));
		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
