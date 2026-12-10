// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "Styling/SlateStyle.h"

class UE_DEPRECATED(5.8, "PIEPreviewDeviceProfileSelector is deprecated and will be removed. Please use the new Preview Json System to preview Devices") FPIEPreviewWindowCoreStyle
{

public:

	static PIEPREVIEWDEVICEPROFILESELECTOR_API TSharedRef<class ISlateStyle> Create(const FName& InStyleSetName = "FPIECoreStyle");
	
	static PIEPREVIEWDEVICEPROFILESELECTOR_API void InitializePIECoreStyle();
	
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	/** @return the singleton instance. */
	static const ISlateStyle& Get()
	{
		return *(Instance.Get());
	}
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
private:
		
	static PIEPREVIEWDEVICEPROFILESELECTOR_API TSharedPtr< class ISlateStyle > Instance;
};
#endif
