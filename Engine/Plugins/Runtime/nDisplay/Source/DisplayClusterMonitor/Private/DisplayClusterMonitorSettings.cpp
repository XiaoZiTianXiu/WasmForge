// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterMonitorSettings.h"

#include "DisplayClusterMonitorLog.h"

#if WITH_EDITOR
void UDisplayClusterMonitorSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Persist like the Project Settings window does, so script edits outlive the session
	if (!TryUpdateDefaultConfigFile(FString(), false))
	{
		UE_LOGF(LogDisplayClusterMonitor, Error, "Couldn't save the nDisplay Monitor settings to %ls (is it read-only?); the change applies to this session only", *GetDefaultConfigFilename());
	}
}
#endif
