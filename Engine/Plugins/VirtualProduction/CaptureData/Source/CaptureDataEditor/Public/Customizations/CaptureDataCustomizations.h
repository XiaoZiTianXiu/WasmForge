// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "IDetailCustomization.h"

#define UE_API CAPTUREDATAEDITOR_API

class IDetailLayoutBuilder;
class UFootageCaptureData;

class FFootageCaptureDataCustomization
	: public IDetailCustomization
{
public:
	static UE_API TSharedRef<IDetailCustomization> MakeInstance();

	//~Begin IDetailCustomization interface
	UE_API virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder) override;
	//~End IDetailCustomization interface

private:
	/** Adds a top-of-panel warning banner (live visibility) when any sequence's frame rate is suspicious, pointing at the Frame Rates section where it is corrected. */
	void AddSuspiciousFrameRateBanner(IDetailLayoutBuilder& InDetailBuilder, UFootageCaptureData* InFootageCaptureData);

	/** Adds a per-sequence frame-rate override section; each sequence's suspicion is signaled live via color and a warning icon. */
	void CustomizeFrameRates(IDetailLayoutBuilder& InDetailBuilder, UFootageCaptureData* InFootageCaptureData);

	/** Rebuilds the Metadata struct as a group so the display-only FrameRate mirror can be omitted from the panel while its siblings stay editable. */
	void CustomizeMetadata(IDetailLayoutBuilder& InDetailBuilder);
};

#undef UE_API
