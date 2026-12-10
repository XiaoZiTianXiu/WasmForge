// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/UnrealTemplate.h"

namespace UE::ControlRigEditor
{
class FFlyoutOverlayManager;

/** Keeps the flyout widget at the temporary override position until this object is destroyed, at which point it calls StopTemporaryWidgetPosition. */
class FFlyoutTemporaryPositionOverride : public FNoncopyable
{
	friend class FFlyoutOverlayManager;
	struct FPrivateToken { explicit FPrivateToken() = default; };
	
	FFlyoutOverlayManager* ManagerToRestore;
	

	void Cancel() { ManagerToRestore = nullptr; }
	bool IsCancelled() const { return ManagerToRestore == nullptr; }

public:
	
	FFlyoutTemporaryPositionOverride(FPrivateToken, FFlyoutOverlayManager& InManager);
	FFlyoutTemporaryPositionOverride(FFlyoutTemporaryPositionOverride&& Other);
	FFlyoutTemporaryPositionOverride& operator=(FFlyoutTemporaryPositionOverride&& Other) = delete;

	~FFlyoutTemporaryPositionOverride();
};
}