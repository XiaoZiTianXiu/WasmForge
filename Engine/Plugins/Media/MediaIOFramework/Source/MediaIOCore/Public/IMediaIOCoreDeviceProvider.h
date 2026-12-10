// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MediaIOCoreDefinitions.h"

#define UE_API MEDIAIOCORE_API

class UMediaSource;

class IMediaIOCoreDeviceProvider
{
public:
	virtual FName GetFName() = 0;

	virtual TArray<FMediaIOConnection> GetConnections() const = 0;
	virtual TArray<FMediaIOConfiguration> GetConfigurations() const = 0;
	virtual TArray<FMediaIOConfiguration> GetConfigurations(bool bAllowInput, bool bAllowOutput) const = 0;
	virtual TArray<FMediaIODevice> GetDevices() const = 0;
	virtual TArray<FMediaIOMode> GetModes(const FMediaIODevice& InDevice, bool bInOutput) const = 0;
	virtual TArray<FMediaIOInputConfiguration> GetInputConfigurations() const = 0;
	virtual TArray<FMediaIOOutputConfiguration> GetOutputConfigurations() const = 0;
	virtual TArray<FMediaIOVideoTimecodeConfiguration> GetTimecodeConfigurations() const = 0;

	virtual FMediaIOConfiguration GetDefaultConfiguration() const = 0;
	virtual FMediaIOMode GetDefaultMode() const = 0;
	virtual FMediaIOInputConfiguration GetDefaultInputConfiguration() const = 0;
	virtual FMediaIOOutputConfiguration GetDefaultOutputConfiguration() const = 0;
	virtual FMediaIOVideoTimecodeConfiguration GetDefaultTimecodeConfiguration() const = 0;

	virtual UMediaSource* CreateMediaSource(const FMediaIOConfiguration& InConfiguration,
		UObject* Outer) const { return nullptr; }

	UE_API virtual FText ToText(const FMediaIOConfiguration& InConfiguration, bool bInIsAutoDetected = false) const;
	UE_API virtual FText ToText(const FMediaIOConnection& InConnection) const;
	UE_API virtual FText ToText(const FMediaIODevice& InDevice) const;
	UE_API virtual FText ToText(const FMediaIOMode& InMode) const;
	UE_API virtual FText ToText(const FMediaIOInputConfiguration& InMode) const;
	UE_API virtual FText ToText(const FMediaIOOutputConfiguration& InMode) const;

	/**
	 * Whether two devices of this provider are the same device. The editor's device selectors use it to find the saved
	 * device among the listed ones. By default, devices with the same identifier are the same.
	 */
	virtual bool IsSameDevice(const FMediaIODevice& InDevice, const FMediaIODevice& InOtherDevice) const { return InDevice == InOtherDevice; }

	/** Returns the device in InListedDevices that IsSameDevice says is InDevice, or nullptr if there is none. */
	UE_API const FMediaIODevice* FindListedDevice(const FMediaIODevice& InDevice, TConstArrayView<FMediaIODevice> InListedDevices) const;

	/** Returns the smallest identifier, from 0, that none of InDevices has. */
	static UE_API int32 GetUnusedDeviceIdentifier(TConstArrayView<FMediaIODevice> InDevices);

	static UE_API FText GetTransportName(EMediaIOTransportType InLinkType, EMediaIOQuadLinkTransportType InQuadLinkType);

#if WITH_EDITOR
	virtual bool ShowInputTransportInSelector() const { return true; }
	virtual bool ShowOutputTransportInSelector() const { return true; }
	virtual bool ShowInputKeyInSelector() const { return true; }
	virtual bool ShowOutputKeyInSelector() const { return true; }
	virtual bool ShowReferenceInSelector() const { return true; }

	/** The tooltip of a device in the editor's device selectors. Empty text keeps the selector's own tooltip. */
	virtual FText GetDeviceTooltip(const FMediaIODevice& InDevice) const { return FText::GetEmpty(); }
#endif
};

#undef UE_API
