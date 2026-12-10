// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "STransformedWaveformViewPanel.h"
#include "WaveformEditorSequenceDataProvider.h"

struct FTransformedWaveformView
{
	TSharedPtr<STransformedWaveformViewPanel> ViewWidget;
	TSharedPtr<FWaveformEditorSequenceDataProvider> DataProvider;

	bool IsValid()
	{
		return ViewWidget.IsValid() && DataProvider.IsValid();
	}
};