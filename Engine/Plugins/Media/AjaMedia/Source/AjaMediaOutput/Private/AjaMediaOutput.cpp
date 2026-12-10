// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AjaMediaOutput.h"

#include "AjaDeviceProvider.h"
#include "AJALib.h"
#include "AjaMediaCapture.h"
#include "AjaMediaSettings.h"
#include "IAjaMediaModule.h"
#include "IMediaIOCoreModule.h"
#include "Modules/ModuleManager.h"
#include "UObject/EnterpriseObjectVersion.h"


#define LOCTEXT_NAMESPACE "AjaMediaOutput"


/* UAjaMediaOutput
*****************************************************************************/

UAjaMediaOutput::UAjaMediaOutput(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, bOutputWithAutoCirculating(false)
	, TimecodeFormat(EMediaIOTimecodeFormat::LTC)
	, PixelFormat(EAjaMediaOutputPixelFormat::PF_8BIT_YUV)
	, bOutputIn3GLevelB(false)
	, bInvertKeyOutput(false)
	, bOutputAudio(false)
	, NumberOfAJABuffers(2)
	, bInterlacedFieldsTimecodeNeedToMatch(false)
	, bWaitForSyncEvent(false)
	, bLogDropFrame(true)
	, bEncodeTimecodeInTexel(false)
{
}

bool UAjaMediaOutput::Validate(FString& OutFailureReason) const
{
	if (!Super::Validate(OutFailureReason))
	{
		return false;
	}
	
	if (!OutputConfiguration.IsValid())
	{
		OutFailureReason = FString::Printf(TEXT("The Configuration of '%s' is invalid ."), *GetName());
		return false;
	}

	IAjaMediaModule& MediaModule = FModuleManager::LoadModuleChecked<IAjaMediaModule>(TEXT("AjaMedia"));
	if (!MediaModule.IsInitialized())
	{
		OutFailureReason = FString::Printf(TEXT("Can't validate MediaOutput '%s'. The Aja library was not initialized."), *GetName());
		return false;
	}

	if (!MediaModule.CanBeUsed())
	{
		OutFailureReason = FString::Printf(TEXT("Can't validate MediaOutput '%s' because Aja card cannot be used. Are you in a Commandlet? You may override this behavior by launching with -ForceAjaUsage"), *GetName());
		return false;
	}

	AJA::AJADeviceScanner Scanner;
	AJA::AJADeviceScanner::DeviceInfo DeviceInfo;
	if (!Scanner.GetDeviceInfo(OutputConfiguration.MediaConfiguration.MediaConnection.Device.DeviceIdentifier, DeviceInfo))
	{
		OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' use the device '%s' that doesn't exist on this machine."), *GetName(), *OutputConfiguration.MediaConfiguration.MediaConnection.Device.DeviceName.ToString());
		return false;
	}

	if (!DeviceInfo.bIsSupported)
	{
		OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' use the device '%s' that is not supported by the AJA SDK."), *GetName(), *OutputConfiguration.MediaConfiguration.MediaConnection.Device.DeviceName.ToString());
		return false;
	}

	const bool bDeviceHasOutput = DeviceInfo.NumSdiOutput > 0; // || DeviceInfo.NumHdmiOutput > 0 we do not support HDMI output, you should use a normal graphic card.
	if (!bDeviceHasOutput)
	{
		OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' use the device '%s' that can't do playback."), *GetName(), *OutputConfiguration.MediaConfiguration.MediaConnection.Device.DeviceName.ToString());
		return false;
	}

	if (!DeviceInfo.bCanFrameStore1DoPlayback)
	{
		if (OutputConfiguration.MediaConfiguration.MediaConnection.PortIdentifier == 1)
		{
			OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' use the device '%s' that can't do playback on port 1."), *GetName(), *OutputConfiguration.MediaConfiguration.MediaConnection.Device.DeviceName.ToString());
			return false;
		}

		if (OutputConfiguration.OutputType == EMediaIOOutputType::FillAndKey && OutputConfiguration.MediaConfiguration.MediaConnection.PortIdentifier == 1)
		{
			OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' use the device '%s' that can't do playback on port 1."), *GetName(), *OutputConfiguration.MediaConfiguration.MediaConnection.Device.DeviceName.ToString());
			return false;
		}
	}

	if (OutputConfiguration.OutputType == EMediaIOOutputType::FillAndKey)
	{
		if (PixelFormat == EAjaMediaOutputPixelFormat::PF_10BIT_RGB_444)
		{
			OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' cannot use RGB 4:4:4 with Fill and Key; the RGB signal occupies both data streams of the SDI connector."), *GetName());
			return false;
		}
		// Even if YUV is selected we will later revert to RGBA to allow for Key, make sure we support it.
		if (PixelFormat == EAjaMediaOutputPixelFormat::PF_8BIT_YUV && !DeviceInfo.bSupportPixelFormat8bitARGB)
		{
			OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' use the device '%s' that doesn't support the 8bit ARGB pixel format."), *GetName(), *OutputConfiguration.MediaConfiguration.MediaConnection.Device.DeviceName.ToString());
			return false;
		}
		if (PixelFormat == EAjaMediaOutputPixelFormat::PF_10BIT_YUV && !DeviceInfo.bSupportPixelFormat10bitRGB)
		{
			OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' use the device '%s' that doesn't support the 10bit RGB pixel format."), *GetName(), *OutputConfiguration.MediaConfiguration.MediaConnection.Device.DeviceName.ToString());
			return false;
		}
	}
	else
	{
		if (PixelFormat == EAjaMediaOutputPixelFormat::PF_8BIT_YUV && !DeviceInfo.bSupportPixelFormat8bitYCBCR)
		{
			OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' use the device '%s' that doesn't support the 8bit YUV pixel format."), *GetName(), *OutputConfiguration.MediaConfiguration.MediaConnection.Device.DeviceName.ToString());
			return false;
		}
		if (PixelFormat == EAjaMediaOutputPixelFormat::PF_10BIT_YUV && !DeviceInfo.bSupportPixelFormat10bitYCBCR)
		{
			OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' use the device '%s' that doesn't support the 10bit YUV pixel format."), *GetName(), *OutputConfiguration.MediaConfiguration.MediaConnection.Device.DeviceName.ToString());
			return false;
		}
		const EMediaIOTransportType TransportType = OutputConfiguration.MediaConfiguration.MediaConnection.TransportType;
		if (PixelFormat == EAjaMediaOutputPixelFormat::PF_10BIT_RGB_444)
		{
			if (TransportType == EMediaIOTransportType::HDMI)
			{
				OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' requires an SDI connection for 10-bit RGB 4:4:4."), *GetName());
				return false;
			}
			const bool bDualLink = TransportType == EMediaIOTransportType::DualLink;
			const bool bQuadLink = TransportType == EMediaIOTransportType::QuadLink;
			const AJA::ETransportType AjaTransportType = bDualLink ? AJA::ETransportType::TT_SdiDual
				: bQuadLink ? (OutputConfiguration.MediaConfiguration.MediaConnection.QuadTransportType == EMediaIOQuadLinkTransportType::SquareDivision ? AJA::ETransportType::TT_SdiQuadSQ : AJA::ETransportType::TT_SdiQuadTSI)
				: AJA::ETransportType::TT_SdiSingle;
			if (!AJA::IsRGB444VideoFormatSupported(OutputConfiguration.MediaConfiguration.MediaMode.DeviceModeIdentifier, AjaTransportType))
			{
				OutFailureReason = bDualLink
					? FString::Printf(TEXT("The MediaOutput '%s' supports RGB 4:4:4 over dual link only for 1080 and 2K formats up to 30 frames per second."), *GetName())
					: bQuadLink
					? FString::Printf(TEXT("The MediaOutput '%s' supports RGB 4:4:4 over quad link only for UHD/4K formats up to 30 frames per second."), *GetName())
					: FString::Printf(TEXT("The MediaOutput '%s' supports RGB 4:4:4 on one connection only for 720p, 1080 and 2K up to 60 frames per second, and UHD/4K up to 30 frames per second."), *GetName());
				return false;
			}

			const AJA::AJAVideoFormats::VideoFormatDescriptor RGBDescriptor = AJA::AJAVideoFormats::GetVideoFormat(OutputConfiguration.MediaConfiguration.MediaMode.DeviceModeIdentifier);
			const bool bUHD = RGBDescriptor.bIs4K;
			const bool b6G = !bUHD && !bDualLink && !bQuadLink && RGBDescriptor.ResolutionHeight == 1080
				&& RGBDescriptor.FrameRateDenominator > 0 && double(RGBDescriptor.FrameRateNumerator) / double(RGBDescriptor.FrameRateDenominator) > 30.5;
			if (b6G && !DeviceInfo.bCanDo12GRouting)
			{
				OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' needs a card with 12G routing for 1080 and 2K RGB 4:4:4 above 30 frames per second."), *GetName());
				return false;
			}
			if (b6G && bOutputIn3GLevelB)
			{
				OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' can't use Output in 3G Level B above 30 frames per second, where RGB 4:4:4 uses one 6G link."), *GetName());
				return false;
			}
			if (bUHD && !bQuadLink && !DeviceInfo.bCanDo12GRouting)
			{
				OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' needs a card with 12G routing for UHD/4K RGB 4:4:4 on one connection; use quad link on other cards."), *GetName());
				return false;
			}
			if (bUHD && !bQuadLink && bOutputIn3GLevelB)
			{
				OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' can't use Output in 3G Level B with UHD/4K RGB 4:4:4."), *GetName());
				return false;
			}

			if (!bDualLink && !b6G && !bOutputIn3GLevelB && !DeviceInfo.bCanDoRGB444LevelA)
			{
				OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' uses a device that can't send RGB 4:4:4 as 3G Level A; enable Output in 3G Level B."), *GetName());
				return false;
			}

			const int32 PortIndex = OutputConfiguration.MediaConfiguration.MediaConnection.PortIdentifier - 1;
			if (bDualLink && PortIndex % 2 != 0)
			{
				OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' starts a dual link on SDI %d; dual link starts on an odd-numbered SDI port (1, 3, ...)."), *GetName(), PortIndex + 1);
				return false;
			}
			const uint32 RequiredPorts = (bQuadLink ? 0xFu : 0x1u) << FMath::Clamp(PortIndex, 0, 28);
			if (PortIndex < 0 || PortIndex >= 32 || (DeviceInfo.RGB444OutputPortMask & RequiredPorts) != RequiredPorts)
			{
				OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' uses an SDI port that can't send native 10-bit RGB 4:4:4 (it needs the 10-bit RGB frame buffer and a dual-link output widget)."), *GetName());
				return false;
			}
		}
	}

	// The device list offers RGB-only dual-link configurations, also as the fill of a Fill and Key output.
	if (PixelFormat != EAjaMediaOutputPixelFormat::PF_10BIT_RGB_444 && OutputConfiguration.MediaConfiguration.MediaConnection.TransportType == EMediaIOTransportType::DualLink
		&& !AJA::AJAVideoFormats::GetVideoFormat(OutputConfiguration.MediaConfiguration.MediaMode.DeviceModeIdentifier).bIs372DualLink)
	{
		OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' uses dual link with a format that YUV can't send over two links; YUV dual link needs a SMPTE 372 format (1080p50/60 Level B)."), *GetName());
		return false;
	}

	// RGB 4:4:4 picks Level A or Level B on its dual-link output; it doesn't use the Level A to B converter.
	if (bOutputIn3GLevelB && PixelFormat != EAjaMediaOutputPixelFormat::PF_10BIT_RGB_444)
	{
		if (!DeviceInfo.bCanDo3GLevelConversion)
		{
			OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' use the device '%s' that doesn't support the 3G level conversion."), *GetName(), *OutputConfiguration.MediaConfiguration.MediaConnection.Device.DeviceName.ToString());
			return false;
		}
		AJA::AJAVideoFormats::VideoFormatDescriptor Descriptor = AJA::AJAVideoFormats::GetVideoFormat(OutputConfiguration.MediaConfiguration.MediaMode.DeviceModeIdentifier);
		if (!Descriptor.bIsVideoFormatA)
		{
			OutFailureReason = FString::Printf(TEXT("The MediaOutput '%s' wants level A to level B conversion but it's not supported by the format."), *GetName());
			return false;
		}
	}

	return true;
}

FFrameRate UAjaMediaOutput::GetRequestedFrameRate() const
{
	return OutputConfiguration.MediaConfiguration.MediaMode.FrameRate;
}

FIntPoint UAjaMediaOutput::GetRequestedSize() const
{
	return OutputConfiguration.MediaConfiguration.MediaMode.Resolution;
}

EPixelFormat UAjaMediaOutput::GetRequestedPixelFormat() const
{
	EPixelFormat Result = EPixelFormat::PF_A2B10G10R10;
	switch (PixelFormat)
	{
	case EAjaMediaOutputPixelFormat::PF_8BIT_YUV:
		Result = EPixelFormat::PF_B8G8R8A8;
		break;
	case EAjaMediaOutputPixelFormat::PF_10BIT_YUV:
		Result = EPixelFormat::PF_A2B10G10R10;
		break;
	case EAjaMediaOutputPixelFormat::PF_10BIT_RGB_444:
		Result = EPixelFormat::PF_A2B10G10R10;
		break;
	}
	return Result;
}

EMediaCaptureConversionOperation UAjaMediaOutput::GetConversionOperation(EMediaCaptureSourceType InSourceType) const
{
	EMediaCaptureConversionOperation Result = EMediaCaptureConversionOperation::NONE;

	switch (PixelFormat)
	{
	case EAjaMediaOutputPixelFormat::PF_8BIT_YUV:
		if (OutputConfiguration.OutputType == EMediaIOOutputType::Fill)
		{
			Result = EMediaCaptureConversionOperation::RGBA8_TO_YUV_8BIT;
		}
		else if (OutputConfiguration.OutputType == EMediaIOOutputType::FillAndKey && bInvertKeyOutput)
		{
			Result = EMediaCaptureConversionOperation::INVERT_ALPHA;
		}
		else
		{
			Result = EMediaCaptureConversionOperation::NONE;
		}
		break;
	case EAjaMediaOutputPixelFormat::PF_10BIT_YUV:
		if (OutputConfiguration.OutputType == EMediaIOOutputType::Fill)
		{
			Result = EMediaCaptureConversionOperation::RGB10_TO_YUVv210_10BIT;
		}
		else if (OutputConfiguration.OutputType == EMediaIOOutputType::FillAndKey && bInvertKeyOutput)
		{
			Result = EMediaCaptureConversionOperation::INVERT_ALPHA;
		}
		else
		{
			Result = EMediaCaptureConversionOperation::NONE;
		}
		break;
	case EAjaMediaOutputPixelFormat::PF_10BIT_RGB_444:
		// SMPTE levels and the sRGB option, written in the card's 10-bit RGB word layout.
		Result = EMediaCaptureConversionOperation::RGB10_TO_RGB10_LE_444;
		break;
	}
	return Result;
}

#if WITH_EDITOR
FString UAjaMediaOutput::GetDescriptionString() const
{
	IMediaIOCoreDeviceProvider* DeviceProviderPtr = IMediaIOCoreModule::Get().GetDeviceProvider(FAjaDeviceProvider::GetProviderName());
	if (DeviceProviderPtr)
	{
		return DeviceProviderPtr->ToText(OutputConfiguration).ToString(); 
	}

	return Super::GetDescriptionString();
}

void UAjaMediaOutput::GetDetailsPanelInfoElements(TArray<FInfoElement>& OutInfoElements) const
{
	IMediaIOCoreDeviceProvider* DeviceProviderPtr = IMediaIOCoreModule::Get().GetDeviceProvider(FAjaDeviceProvider::GetProviderName());
	if (!DeviceProviderPtr)
	{
		return;
	}
	
	const FText ConfigHeader = LOCTEXT("MediaConfigurationHeader", "Media Configuration");

	const FText SourceText = FText::Format(LOCTEXT("TransportFormat", "{0} {1}"),
		DeviceProviderPtr->GetTransportName(OutputConfiguration.MediaConfiguration.MediaConnection.TransportType, OutputConfiguration.MediaConfiguration.MediaConnection.QuadTransportType),
		FText::AsNumber(OutputConfiguration.MediaConfiguration.MediaConnection.PortIdentifier));
	
	OutInfoElements.Add(FInfoElement(ConfigHeader, LOCTEXT("DeviceLabel", "Device"), FText::FromName(OutputConfiguration.MediaConfiguration.MediaConnection.Device.DeviceName)));
	OutInfoElements.Add(FInfoElement(ConfigHeader, LOCTEXT("SourceLabel", "Source"), SourceText));
	OutInfoElements.Add(FInfoElement(ConfigHeader, LOCTEXT("ResolutionLabel", "Resolution"), OutputConfiguration.MediaConfiguration.MediaMode.GetModeName()));
	OutInfoElements.Add(FInfoElement(ConfigHeader, LOCTEXT("StandardLabel", "Standard"), UEnum::GetDisplayValueAsText(OutputConfiguration.MediaConfiguration.MediaMode.Standard)));
	OutInfoElements.Add(FInfoElement(ConfigHeader, LOCTEXT("FramerateLabel", "Framerate"), OutputConfiguration.MediaConfiguration.MediaMode.FrameRate.ToPrettyText()));
}
#endif // WITH_EDITOR

UMediaCapture* UAjaMediaOutput::CreateMediaCaptureImpl()
{
	UMediaCapture* Result = NewObject<UAjaMediaCapture>();
	if (Result)
	{
		Result->SetMediaOutput(this);
	}
	return Result;
}

#if WITH_EDITOR
bool UAjaMediaOutput::CanEditChange(const FProperty* InProperty) const
{
	if (!Super::CanEditChange(InProperty))
	{
		return false;
	}

	if (InProperty->GetFName() == GET_MEMBER_NAME_CHECKED(UAjaMediaOutput, bEncodeTimecodeInTexel))
	{
		return TimecodeFormat != EMediaIOTimecodeFormat::None;
	}

	if (InProperty->GetFName() == GET_MEMBER_NAME_CHECKED(UAjaMediaOutput, bOutputIn3GLevelB))
	{
		if (PixelFormat == EAjaMediaOutputPixelFormat::PF_10BIT_RGB_444)
		{
			return true;
		}

		bool bValid = false;
		if (OutputConfiguration.IsValid())
		{
			AJA::AJAVideoFormats::VideoFormatDescriptor Descriptor = AJA::AJAVideoFormats::GetVideoFormat(OutputConfiguration.MediaConfiguration.MediaMode.DeviceModeIdentifier);
			bValid = Descriptor.bIsVideoFormatA;
		}
		return bValid;
	}

	if (InProperty->GetFName() == GET_MEMBER_NAME_CHECKED(UAjaMediaOutput, bInvertKeyOutput))
	{
		return (OutputConfiguration.OutputType == EMediaIOOutputType::FillAndKey);
	}

	if (InProperty->GetFName() == GET_MEMBER_NAME_CHECKED(UAjaMediaOutput, bInterlacedFieldsTimecodeNeedToMatch))
	{
		bool bValid = false;
		if (OutputConfiguration.IsValid() && TimecodeFormat != EMediaIOTimecodeFormat::None)
		{
			AJA::AJAVideoFormats::VideoFormatDescriptor Descriptor = AJA::AJAVideoFormats::GetVideoFormat(OutputConfiguration.MediaConfiguration.MediaMode.DeviceModeIdentifier);
			bValid = Descriptor.bIsInterlacedStandard;
		}
		return bValid;
	}

	return true;
}

void UAjaMediaOutput::PostEditChangeChainProperty(struct FPropertyChangedChainEvent& PropertyChangedEvent)
{
	if (PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(UAjaMediaOutput, TimecodeFormat))
	{
		if (TimecodeFormat == EMediaIOTimecodeFormat::None)
		{
			bEncodeTimecodeInTexel = false;
			bInterlacedFieldsTimecodeNeedToMatch = false;
		}
	}

	if (PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(UAjaMediaOutput, PixelFormat)
		&& PixelFormat != EAjaMediaOutputPixelFormat::PF_10BIT_RGB_444 && bOutputIn3GLevelB)
	{
		bOutputIn3GLevelB = OutputConfiguration.IsValid()
			&& AJA::AJAVideoFormats::GetVideoFormat(OutputConfiguration.MediaConfiguration.MediaMode.DeviceModeIdentifier).bIsVideoFormatA;
	}

	// RGB 4:4:4 on one 6G or 12G link (1080 and 2K above 30 frames per second, UHD/4K) has no Level B.
	if ((PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(UAjaMediaOutput, OutputConfiguration)
		|| PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(UAjaMediaOutput, PixelFormat))
		&& bOutputIn3GLevelB && PixelFormat == EAjaMediaOutputPixelFormat::PF_10BIT_RGB_444 && OutputConfiguration.IsValid())
	{
		const AJA::AJAVideoFormats::VideoFormatDescriptor Descriptor = AJA::AJAVideoFormats::GetVideoFormat(OutputConfiguration.MediaConfiguration.MediaMode.DeviceModeIdentifier);
		const EMediaIOTransportType TransportType = OutputConfiguration.MediaConfiguration.MediaConnection.TransportType;
		const bool bAbove30 = Descriptor.FrameRateDenominator > 0 && double(Descriptor.FrameRateNumerator) / double(Descriptor.FrameRateDenominator) > 30.5;
		if (TransportType != EMediaIOTransportType::QuadLink
			&& (Descriptor.bIs4K || (TransportType != EMediaIOTransportType::DualLink && Descriptor.ResolutionHeight == 1080 && bAbove30)))
		{
			bOutputIn3GLevelB = false;
		}
	}

	if (PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(UAjaMediaOutput, OutputConfiguration))
	{
		if (bOutputIn3GLevelB && PixelFormat != EAjaMediaOutputPixelFormat::PF_10BIT_RGB_444)
		{
			bOutputIn3GLevelB = false;
			if (OutputConfiguration.IsValid())
			{
				AJA::AJAVideoFormats::VideoFormatDescriptor Descriptor = AJA::AJAVideoFormats::GetVideoFormat(OutputConfiguration.MediaConfiguration.MediaMode.DeviceModeIdentifier);
				bOutputIn3GLevelB = Descriptor.bIsVideoFormatA;
			}
		}

		if (OutputConfiguration.OutputType == EMediaIOOutputType::Fill)
		{
			bInvertKeyOutput = false;
		}

		if (bInterlacedFieldsTimecodeNeedToMatch)
		{
			bInterlacedFieldsTimecodeNeedToMatch = false;
			if (OutputConfiguration.IsValid() && TimecodeFormat != EMediaIOTimecodeFormat::None)
			{
				AJA::AJAVideoFormats::VideoFormatDescriptor Descriptor = AJA::AJAVideoFormats::GetVideoFormat(OutputConfiguration.MediaConfiguration.MediaMode.DeviceModeIdentifier);
				bInterlacedFieldsTimecodeNeedToMatch = Descriptor.bIsInterlacedStandard;
			}
		}
	}

	Super::PostEditChangeChainProperty(PropertyChangedEvent);
}
#endif //WITH_EDITOR

#undef LOCTEXT_NAMESPACE
