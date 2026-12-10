// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AjaCoreModule.h"
#include "Misc/FrameRate.h"

#define MSWindows 1
#define AJA_WINDOWS 1
#define AJA_NO_AUTOIMPORT 1

THIRD_PARTY_INCLUDES_START

__pragma(warning(disable: 4263))  /* Member function does not override any base class virtual member function. */
__pragma(warning(disable: 4264))  /* No override available for virtual member function from base. */

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#pragma warning(push)
#pragma warning(disable : 4005)
#endif //PLATFORM_WINDOWS

#include "ntv2testpatterngen.h"
#include "ajabase/common/timecodeburn.h"
#include "ajabase/system/process.h"
#include "ajabase/system/atomic.h"
#include "ajabase/system/lock.h"
#include "ajabase/system/event.h"
#include "ajabase/system/memory.h"
#include "ajabase/system/thread.h"
#include "ajabase/system/systemtime.h"

#include "ajantv2/includes/ntv2utils.h"
#include "ajantv2/includes/ntv2enums.h"
#include "ajantv2/includes/ntv2devicescanner.h"
#include "ajantv2/includes/ntv2card.h"
#include "ajantv2/includes/ntv2devicefeatures.h"
#include "ajantv2/includes/ntv2formatdescriptor.h"
#include "ajantv2/includes/ntv2rp188.h"
#include "ajantv2/includes/ntv2vpid.h"

#if PLATFORM_WINDOWS
#pragma warning(pop)
#include "Windows/HideWindowsPlatformTypes.h"
#endif //PLATFORM_WINDOWS

THIRD_PARTY_INCLUDES_END

#include "AJALib.h"
#include <optional>

namespace AJA
{
	namespace Private
	{
		enum class ERP188Source
		{
			LTC = 0,
			VITC1 = 1,
			VITC2 = 2
		};

		enum class EAnalogLTCSource
		{
			LTC1 = 0,
			LTC2 //Max number of LTC from aja API
		};

		enum class ESdiRoutingMode : uint8
		{
			Direct,
			ColorSpaceConverter,
			RGB444DualLink,
		};

#ifdef NDEBUG
//#define AJA_CHECK(FUNCTION) { if (!(FUNCTION)) { *reinterpret_cast<char*>(0) = 0; } }
#define AJA_CHECK ensure
#else
#define AJA_CHECK check
#endif

#define AJA_TEST_MEMORY_BUFFER  0
#define AJA_TEST_MEMORY_END_TAG 0x89

		struct Helpers
		{
			static bool GetTimecode(CNTV2Card* InCard, NTV2Channel InChannel, const NTV2VideoFormat InVideoFormat, uint32_t InFrameIndex, ETimecodeFormat InTimecodeFormat, bool bLogError, FTimecode& OutTimecode);
			static bool GetTimecode(CNTV2Card* InCard, EAnalogLTCSource AnalogLTCInput, const NTV2VideoFormat InVideoFormat, bool bInLogError, FTimecode& OutTimecode);
			static ETimecodeFormat GetTimecodeFormat(CNTV2Card* InCard, NTV2Channel InChannel);

			/* Output timecode will be usable directly by UE.
			 * If frame rate is greater than 30, frame number will be expanded to have a linear frame number up to frame rate -1. i.e. 0, 1, 2.., 59 
			 */
			static FTimecode ConvertTimecodeFromRP188(const RP188_STRUCT& InRP188, const NTV2VideoFormat InVideoFormat);
			static FTimecode ConvertTimecodeFromRP188(const NTV2_RP188& InRP188, const NTV2VideoFormat InVideoFormat);
			static NTV2_RP188 ConvertTimecodeToRP188(const FTimecode& Timecode);

			static NTV2FrameBufferFormat ConvertPixelFormatToFrameBufferFormat(EPixelFormat InPixelFormat);
			static EPixelFormat ConvertFrameBufferFormatToPixelFormat(NTV2FrameBufferFormat InPixelFormat);
			static AJA_PixelFormat ConvertToPixelFormat(EPixelFormat InPixelFormat);
			
			/** Convert HDR transfer characteristics from Unreal to Aja format. */
			static NTV2HDRXferChars ConvertToAjaHDRXferChars(EAjaHDRMetadataEOTF HDRXferChars);
			/** Convert HDR transfer characteristics from Aja to Unreal format. */
			static EAjaHDRMetadataEOTF ConvertFromAjaHDRXferChars(NTV2HDRXferChars XferChar);
			/** Convert HDR colorimetry from Unreal to Aja format. */
			static NTV2HDRColorimetry ConvertToAjaHDRColorimetry(EAjaHDRMetadataGamut Colorimetry);
			/** Convert HDR colorimetry from Aja to unreal format. */
			static EAjaHDRMetadataGamut ConvertFromAjaHDRColorimetry(NTV2HDRColorimetry);
			/** Convert HDR luminance from Unreal to Aja format. */
			static NTV2HDRLuminance ConvertToAjaHDRLuminance(EAjaHDRMetadataLuminance HDRLuminance);
			/** Convert HDR luminance from Aja to Unreal format. */
			static EAjaHDRMetadataLuminance ConvertFromAjaHDRLuminance(NTV2HDRLuminance AjaHDRLuminance);
			
			static NTV2FrameRate ConvertToFrameRate(uint32_t InNumerator, uint32_t InDenominator);
			static FFrameRate ConvertToUnrealFramerate(NTV2VideoFormat InVideoFormat);
			static TimecodeFormat ConvertToTimecodeFormat(NTV2VideoFormat InVideoFormat);

			static bool TryVideoFormatIndexToNTV2VideoFormat(FAJAVideoFormat InVideoFormatIndex, NTV2VideoFormat& OutFoundVideoFormat);
			static bool GetInputVideoFormat(CNTV2Card* InCard, ETransportType InTransportType, NTV2Channel InChannel, NTV2InputSource InInputSource, NTV2VideoFormat InExpectedVideoFormat, NTV2VideoFormat& OutFoundVideoFormat, bool bSetSDIConversion, std::string& OutFailedReason, bool bEnforceExpectedFormat = true);
			/** Fetch HDR Metadata from VPID registers. */
			static bool GetInputHDRMetadata(CNTV2Card* InCard, NTV2Channel InChannel, FAjaHDROptions& OutHDRMetadata, bool bIsRGB = false);
			static std::optional<NTV2VideoFormat> GetInputVideoFormat(CNTV2Card* InCard, ETransportType InTransportType, NTV2Channel InChannel, NTV2InputSource InInputSource, NTV2VideoFormat InExpectedVideoFormat, bool bSetSDIConversion, std::string& OutFailedReason);
			static bool CompareFormats(NTV2VideoFormat LHS, NTV2VideoFormat& RHS, std::string& OutFailedReason);
			/** Whether the format can carry 10-bit RGB 4:4:4 on the transport, before any device capability is checked. */
			static bool IsRGB444VideoFormatSupported(NTV2VideoFormat InVideoFormat, ETransportType InTransportType);
			/** 1080 and 2K above 30 fps: RGB 4:4:4 on one connector needs a 6G link. */
			static bool Is6GRGB444Format(NTV2VideoFormat InVideoFormat);
			static bool HasRGB444RoutingWidget(CNTV2Card* InCard, NTV2Channel InChannel, bool bIsInput);
			static bool ValidateRGB444Configuration(CNTV2Card* InCard, ETransportType InTransportType, NTV2Channel InChannel, NTV2VideoFormat InVideoFormat, bool bIsInput, std::string& OutFailedReason);
			/** Checks the link A VPID of an RGB 4:4:4 input: GBR or GBRA sampling, 10 bits, and a standard that matches the transport. OutFullRange, when given, receives whether it declares full range. */
			static bool ValidateRGB444VPID(ULWord InVPID, ETransportType InTransportType, std::string& OutFailedReason, bool* OutFullRange = nullptr);
			/** For dual link and two-sample interleave: true when the VPIDs received on consecutive connectors number their links in order, or don't number them. */
			static bool AreRGB444LinksInOrder(const ULWord* InVPIDs, int32_t InNumberOfConnectors, ETransportType InTransportType);
			/** True when two RGB 4:4:4 VPIDs declare the same standard, sampling, depth, range, rate and scan; the link number is not compared. */
			static bool DeclareSameRGB444Signal(ULWord InVPID, ULWord InOtherVPID);
			static bool ValidateRGB444InputSignal(CNTV2Card* InCard, ETransportType InTransportType, NTV2Channel InChannel, std::string& OutFailedReason, bool* OutFullRange = nullptr);
			static ESdiRoutingMode GetSdiRoutingMode(bool bIsFrameBufferRGB, bool bIsSignalRGB, bool bWillUseKey);
			static void RouteSdiSignal(CNTV2Card* InCard, ETransportType InTransportType, NTV2Channel InChannel, NTV2VideoFormat InVideoFormat, NTV2FrameBufferFormat InPixelFormat, bool bIsInput, bool bIsInputColorRgb, bool bWillUseKey);
			/** Routes RGB 4:4:4 over four SDI connectors: one dual-link widget per connector, fed by four frame stores (square division) or by two through the 425 muxes (two-sample interleave). */
			static void RouteRGB444QuadLink(CNTV2Card* InCard, ETransportType InTransportType, NTV2Channel InChannel, bool bIsInput);
			/**
			 * Sets the SDI level of an RGB 4:4:4 output. One connector: 3G Level A (needs the RGB Level A converter) or Level B dual-link,
			 * 6G above 30 fps, 12G for UHD/4K. Two connectors: SMPTE 372, one HD-SDI link each. Four: 3G Level A or B on each link.
			 * Returns false if the device refuses.
			 */
			static bool SetRGB444OutputLevel(CNTV2Card* InCard, ETransportType InTransportType, NTV2Channel InChannel, NTV2VideoFormat InVideoFormat, bool bLevelB);
			/** Clear the RGB 4:4:4 output settings an earlier capture may have left on the card, before routing another signal. */
			static void ResetRGB444OutputLevel(CNTV2Card* InCard, ETransportType InTransportType, NTV2Channel InChannel, NTV2VideoFormat InVideoFormat);
			static void RouteHdmiSignal(CNTV2Card* InCard, ETransportType InTransportType, NTV2InputSource InputSource, NTV2Channel InChannel, NTV2FrameBufferFormat InPixelFormat, bool bIsInput);
			static void RouteKeySignal(CNTV2Card* InCard, ETransportType InTransportType, NTV2Channel InChannel, NTV2Channel InKeyChannel, NTV2FrameBufferFormat InPixelFormat, bool bIsInput);
			static NTV2InputCrosspointID Get425MuxInput(const NTV2Channel inChannel);
			static NTV2OutputCrosspointID Get425MuxOutput(const NTV2Channel inChannel, const bool inIsRGB);
			static NTV2InputCrosspointID Get4KHDMI425MuxInput(const NTV2InputSource InInputSource, const UWord inQuadrant);
			static NTV2OutputCrosspointID Get4KHDMI425MuxOutput(const NTV2InputSource InInputSource, const UWord inQuadrant, const bool inIsRGB);

			static bool SetSDIOutLevelAtoLevelBConversion(CNTV2Card* InCard, ETransportType InTransportType, NTV2Channel InChannel, NTV2VideoFormat InFormat, bool bValue);
			static void SetSDIInLevelBtoLevelAConversion(CNTV2Card* InCard, ETransportType InTransportType, NTV2Channel InChannel, NTV2VideoFormat InFormat, NTV2VideoFormat& OutFormat);

			static bool ConvertTransportForDevice(CNTV2Card* InCard, uint32_t DeviceIndex, ETransportType& InOutTransportType, NTV2VideoFormat DesiredVideoFormat);

			static NTV2Channel GetTransportTypeChannel(ETransportType InTransportType, NTV2Channel InChannel);
			static int32_t GetNumberOfLinkChannel(ETransportType InTransportType);
			static bool IsTsiRouting(ETransportType InTransportType);
			static bool IsSdiTransport(ETransportType InTransportType);
			static bool IsHdmiTransport(ETransportType InTransportType);
			static const char* TransportTypeToString(ETransportType InTransportType);
			static const char* ReferenceTypeToString(EAJAReferenceType InReferenceType);

			static NTV2VideoFormat Get372Format(NTV2VideoFormat InFormat);
			static NTV2VideoFormat GetLevelA(NTV2VideoFormat InFormat);
			/** Converts an auto-detected format, read on the first connector, to the format of the whole transport. False when a YUV dual-link input detects a signal that isn't SMPTE 372. */
			static bool ConvertDetectedFormatForTransport(ETransportType InTransportType, bool bIsRGB444Signal, NTV2VideoFormat& InOutFormat);
			static NTV2VideoFormat GetSDI4kTSIFormat(NTV2VideoFormat InFormat);

			static bool IsCurrentInputField(CNTV2Card* InCard, NTV2Channel InChannel, NTV2FieldID InFieldId);
			static bool IsCurrentOutputField(CNTV2Card* InCard, NTV2Channel InChannel, NTV2FieldID InFieldId);

			static FTimecode AdjustTimecodeForUE(CNTV2Card* InCard, NTV2Channel InChannel, NTV2VideoFormat InVideoFormat, const FTimecode& InTimecode, const FTimecode& InPreviousTimecode, ULWord& InOutPreviousVerticalInterruptCount);
			static FTimecode AdjustTimecodeFromUE(NTV2VideoFormat InVideoFormat, const FTimecode& InTimecode);
			static bool IsDesiredTimecodePresent(CNTV2Card* InCard, NTV2Channel InChannel, ETimecodeFormat InDesiredFormat, const ULWord InDBBRegister, bool bInLogError);

			static NTV2Channel GetOverrideChannel(NTV2InputSource InInputSource, NTV2Channel InChannel, ETransportType InTransportType);
		};
	}
}
