// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LiveLinkDeviceCapability.h"
#include "LiveLinkDeviceCapability_Recording.generated.h"


UINTERFACE()
class LIVELINKDEVICE_API ULiveLinkDeviceCapability_Recording : public ULiveLinkDeviceCapability
{
	GENERATED_BODY()

public:
	const FName Column_RecordingStatus;

	ULiveLinkDeviceCapability_Recording();

	virtual void OnDeviceSubsystemInitialized() override;
	virtual void OnDeviceSubsystemDeinitializing() override;

	virtual SHeaderRow::FColumn::FArguments& GenerateHeaderForColumn(
		const FName InColumnId,
		SHeaderRow::FColumn::FArguments& InArgs
	) override;
	virtual TSharedPtr<SWidget> GenerateWidgetForColumn(
		const FName InColumnId,
		const FLiveLinkDeviceWidgetArguments& InArgs,
		ULiveLinkDevice* InDevice
	) override;

protected:
	void HandleRecordingStarted();
	void HandleRecordingStopped();
};


class LIVELINKDEVICE_API ILiveLinkDeviceCapability_Recording : public ILiveLinkDeviceCapability
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Live Link Device|Recording")
	bool StartRecording();
	virtual bool StartRecording_Implementation() = 0;

	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Live Link Device|Recording")
	bool StopRecording();
	virtual bool StopRecording_Implementation() = 0;

	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Live Link Device|Recording")
	bool IsRecording() const;
	virtual bool IsRecording_Implementation() const = 0;
};
