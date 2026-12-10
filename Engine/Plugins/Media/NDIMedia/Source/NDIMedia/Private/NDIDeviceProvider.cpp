// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NDIDeviceProvider.h"

#include "Internationalization/Text.h"
#include "MediaIOCoreDefinitions.h"
#include "NDIMediaModule.h"
#include "NDISourceFinder.h"
#include "NDISourceName.h"

#define LOCTEXT_NAMESPACE "NDIDeviceProvider"

namespace UE::NDIDeviceProvider::Private
{
	TSharedPtr<FNDISourceFinder> GetFindInstance()
	{
		if (FNDIMediaModule* NdiModule = FNDIMediaModule::Get())
		{
			return NdiModule->GetFindInstance();
		}
		return nullptr;
	}

	/**
	 * The sources to choose from: the discovered sources, then "localhost (Stream)" for each one on this machine. A source is
	 * identified by its place in this list.
	 */
	TArray<FString> GetSourceNames()
	{
		TArray<FString> Names;
		TArray<FString> LocalNames;
		if (const TSharedPtr<FNDISourceFinder> FindInstance = GetFindInstance())
		{
			for (const FNDISourceFinder::FNDISourceInfo& Source : FindInstance->GetSources())
			{
				Names.Add(Source.Name);

				FString LocalName = UE::NDIMedia::GetLocalSourceName(Source.Name);
				if (!LocalName.IsEmpty())
				{
					LocalNames.Add(MoveTemp(LocalName));
				}
			}
		}
		Names.Append(MoveTemp(LocalNames));
		return Names;
	}
}

FName FNDIDeviceProvider::GetProviderName()
{
	static FName NAME_Provider = "NDI";
	return NAME_Provider;
}

FName FNDIDeviceProvider::GetProtocolName()
{
	static FName NAME_Protocol = "ndi";
	return NAME_Protocol;
}

FName FNDIDeviceProvider::GetFName()
{
	return GetProviderName();
}

bool FNDIDeviceProvider::IsSameDevice(const FMediaIODevice& InDevice, const FMediaIODevice& InOtherDevice) const
{
	// A source's identifier is its place in the list, which changes as sources come and go; its name doesn't.
	return InDevice.DeviceName == InOtherDevice.DeviceName;
}

#if WITH_EDITOR
FText FNDIDeviceProvider::GetDeviceTooltip(const FMediaIODevice& InDevice) const
{
	const FString DeviceName = InDevice.DeviceName.ToString();
	const FString FullName = UE::NDIMedia::GetFullSourceName(DeviceName);
	if (UE::NDIMedia::GetLocalSourceName(FullName) != DeviceName)
	{
		return FText::GetEmpty();
	}
	return FText::Format(LOCTEXT("LocalDeviceTooltip", "{0} on this machine. Saved with this name, a media source plays the stream of that name on the machine that opens it.")
		, FText::FromString(FullName));
}
#endif

TArray<FMediaIOConnection> FNDIDeviceProvider::GetConnections() const
{
	return TArray<FMediaIOConnection>();
}

TArray<FMediaIOConfiguration> FNDIDeviceProvider::GetConfigurations() const
{
	return GetConfigurations(true, true);
}

TArray<FMediaIOConfiguration> FNDIDeviceProvider::GetConfigurations(bool bInAllowInput, bool /*bInAllowOutput*/) const
{
	TArray<FMediaIOConfiguration> Results;
	if (bInAllowInput)
	{
		const TArray<FString> SourceNames = UE::NDIDeviceProvider::Private::GetSourceNames();
		for (int32 Index = 0; Index < SourceNames.Num(); ++Index)
		{
			FMediaIOConfiguration MediaConfiguration = GetDefaultConfiguration();
			MediaConfiguration.bIsInput = true;
			// Remark: we would also like to keep the URL, but it can be recovered again, so source name is sufficient for now.
			MediaConfiguration.MediaConnection.Device.DeviceName = *SourceNames[Index];
			MediaConfiguration.MediaConnection.Device.DeviceIdentifier = Index;
			MediaConfiguration.MediaConnection.Protocol = GetProtocolName();
			MediaConfiguration.MediaConnection.PortIdentifier = 0;

			Results.Add(MediaConfiguration);
		}
	}
	return Results;
}

TArray<FMediaIOInputConfiguration> FNDIDeviceProvider::GetInputConfigurations() const
{
	TArray<FMediaIOInputConfiguration> Results;

	TArray<FMediaIOConfiguration> Configs = GetConfigurations(/*bInAllowInput*/true, /*bInAllowOutput*/false);

	FMediaIOInputConfiguration DefaultInputConfiguration = GetDefaultInputConfiguration();
	DefaultInputConfiguration.KeyPortIdentifier = 0;
	DefaultInputConfiguration.InputType = EMediaIOInputType::FillAndKey; // NDI supports alpha channel
	
	for (const FMediaIOConfiguration& Config : Configs)
	{
		DefaultInputConfiguration.MediaConfiguration = Config;
		Results.Add(DefaultInputConfiguration);
	}
	return Results;

}

TArray<FMediaIOOutputConfiguration> FNDIDeviceProvider::GetOutputConfigurations() const
{
	return TArray<FMediaIOOutputConfiguration>();
}

TArray<FMediaIOVideoTimecodeConfiguration> FNDIDeviceProvider::GetTimecodeConfigurations() const
{
	TArray<FMediaIOVideoTimecodeConfiguration> MediaConfigurations;
	{
		TArray<FMediaIOConfiguration> InputConfigurations = GetConfigurations(true, false);

		FMediaIOVideoTimecodeConfiguration DefaultTimecodeConfiguration;
		MediaConfigurations.Reset(InputConfigurations.Num());
		for (const FMediaIOConfiguration& InputConfiguration : InputConfigurations)
		{
			DefaultTimecodeConfiguration.MediaConfiguration = InputConfiguration;
			DefaultTimecodeConfiguration.TimecodeFormat = EMediaIOAutoDetectableTimecodeFormat::LTC;	// todo: verify this
			MediaConfigurations.Add(DefaultTimecodeConfiguration);
		}
	}
	return MediaConfigurations;
}

TArray<FMediaIODevice> FNDIDeviceProvider::GetDevices() const
{
	TArray<FMediaIODevice> Results;

	const TArray<FString> SourceNames = UE::NDIDeviceProvider::Private::GetSourceNames();
	for (int32 Index = 0; Index < SourceNames.Num(); ++Index)
	{
		FMediaIODevice Device;
		Device.DeviceName = *SourceNames[Index];
		Device.DeviceIdentifier = Index;
		Results.Add(Device);
	}

	return Results;
}


TArray<FMediaIOMode> FNDIDeviceProvider::GetModes(const FMediaIODevice& InDevice, bool bInOutput) const
{
	TArray<FMediaIOMode> Results;
	return Results;
}

FMediaIOConfiguration FNDIDeviceProvider::GetDefaultConfiguration() const
{
	FMediaIOConfiguration Configuration;
	Configuration.bIsInput = true;
	Configuration.MediaConnection.Device.DeviceIdentifier = 1;
	Configuration.MediaConnection.Protocol = GetProtocolName();
	Configuration.MediaConnection.PortIdentifier = 0;
	Configuration.MediaMode = GetDefaultMode();
	return Configuration;
}


FMediaIOMode FNDIDeviceProvider::GetDefaultMode() const
{
	FMediaIOMode Mode;
	Mode.DeviceModeIdentifier = 0;	// Unused, but can't be invalid.
	Mode.FrameRate = FFrameRate(30, 1);
	Mode.Resolution = FIntPoint(1920, 1080);
	Mode.Standard = EMediaIOStandardType::Progressive;
	return Mode;
}


FMediaIOInputConfiguration FNDIDeviceProvider::GetDefaultInputConfiguration() const
{
	FMediaIOInputConfiguration Configuration;
	Configuration.MediaConfiguration = GetDefaultConfiguration();
	Configuration.MediaConfiguration.bIsInput = true;
	Configuration.InputType = EMediaIOInputType::FillAndKey;
	return Configuration;
}

FMediaIOOutputConfiguration FNDIDeviceProvider::GetDefaultOutputConfiguration() const
{
	FMediaIOOutputConfiguration Configuration;
	Configuration.MediaConfiguration = GetDefaultConfiguration();
	Configuration.MediaConfiguration.bIsInput = false;
	Configuration.OutputReference = EMediaIOReferenceType::FreeRun;
	Configuration.OutputType = EMediaIOOutputType::FillAndKey;
	return Configuration;
}

FMediaIOVideoTimecodeConfiguration FNDIDeviceProvider::GetDefaultTimecodeConfiguration() const
{
	FMediaIOVideoTimecodeConfiguration Configuration;
	Configuration.MediaConfiguration = GetDefaultConfiguration();
	return Configuration;
}

FText FNDIDeviceProvider::ToText(const FMediaIOConfiguration& InConfiguration, bool bInIsAutoDetected) const
{
	if (bInIsAutoDetected)
	{
		return FText::Format(LOCTEXT("FMediaIOAutoConfigurationToText", "{0} - {1} [device{2}/auto]")
				, InConfiguration.bIsInput ? LOCTEXT("In", "In") : LOCTEXT("Out", "Out")
				, FText::FromName(InConfiguration.MediaConnection.Device.DeviceName)
				, FText::AsNumber(InConfiguration.MediaConnection.Device.DeviceIdentifier)
				);
	}
	if (InConfiguration.IsValid())
	{
		return FText::Format(LOCTEXT("FMediaIOConfigurationToText", "[{0}] - {1} [device{2}/{3}]")
			, InConfiguration.bIsInput ? LOCTEXT("In", "In") : LOCTEXT("Out", "Out")
			, FText::FromName(InConfiguration.MediaConnection.Device.DeviceName)
			, FText::AsNumber(InConfiguration.MediaConnection.Device.DeviceIdentifier)
			, InConfiguration.MediaMode.GetModeName()
		);
	}
	return LOCTEXT("Invalid", "<Invalid>");
}


FText FNDIDeviceProvider::ToText(const FMediaIOConnection& InConnection) const
{
	if (InConnection.IsValid())
	{
		return FText::Format(LOCTEXT("FMediaIOConnectionToText", "{0} [device{1}]")
			, FText::FromName(InConnection.Device.DeviceName)
			, FText::AsNumber(InConnection.Device.DeviceIdentifier)
		);
	}
	return LOCTEXT("Invalid", "<Invalid>");
}

FText FNDIDeviceProvider::ToText(const FMediaIOOutputConfiguration& InConfiguration) const
{
	if (InConfiguration.IsValid())
	{
		return FText::Format(LOCTEXT("FMediaIOOutputConfigurationToText", "{0} - {1} [device{2}/{3}/{4}]")
			, InConfiguration.OutputType == EMediaIOOutputType::Fill ? LOCTEXT("Fill", "Fill") : LOCTEXT("FillAndKey", "Fill&Key")
			, FText::FromName(InConfiguration.MediaConfiguration.MediaConnection.Device.DeviceName)
			, FText::AsNumber(InConfiguration.MediaConfiguration.MediaConnection.Device.DeviceIdentifier)
			, GetTransportName(InConfiguration.MediaConfiguration.MediaConnection.TransportType, InConfiguration.MediaConfiguration.MediaConnection.QuadTransportType)
			, InConfiguration.MediaConfiguration.MediaMode.GetModeName()
		);
	}
	return LOCTEXT("Invalid", "<Invalid>");
}

#undef LOCTEXT_NAMESPACE
