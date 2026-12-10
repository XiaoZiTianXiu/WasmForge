// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"

class FEditorModeTools;
class IDetailKeyframeHandler;

class IAvaDetailsProvider
{
public:
	virtual FEditorModeTools* GetDetailsModeTools() const = 0;

	virtual TSharedPtr<IDetailKeyframeHandler> GetDetailsKeyframeHandler() const = 0;
};
