// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Types/ISlateMetaData.h"

/**
 * UI Capabilities are objects that can be stored as meta data on widgets created through TEDS UI and
 * describe the functionality offered by the widget. This allows arbitrary widgets to describe themselves
 * and allows users of TEDS UI to call into or register with the widget.
 */
class UE_DEPRECATED(5.8, "Please store metadata in columns instead of using UI capabilities") ITypedElementUiCapability : public ISlateMetaData
{
public:
	SLATE_METADATA_TYPE(ITypedElementUiCapability, ISlateMetaData)

	~ITypedElementUiCapability() override = default;
};