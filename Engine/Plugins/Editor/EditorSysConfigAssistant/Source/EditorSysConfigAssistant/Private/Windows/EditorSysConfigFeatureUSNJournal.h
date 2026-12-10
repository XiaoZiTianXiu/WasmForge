// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if PLATFORM_WINDOWS

#include "EditorSysConfigFeature.h"
#include "Templates/SharedPointer.h"

class FEditorSysConfigFeatureUSNJournal : public IEditorSysConfigFeature
{
public:
	virtual ~FEditorSysConfigFeatureUSNJournal() = default;

	virtual FText GetDisplayName() const override;
	virtual FText GetDisplayDescription() const override;
	virtual FGuid GetVersion() const override;
	virtual EEditorSysConfigFeatureRemediationFlags GetRemediationFlags() const override;

	virtual void StartSystemCheck() override;
	virtual void ApplySysConfigChanges(TArray<FString>& OutElevatedCommands) override;

private:
	FString VolumeName;
};

#endif // PLATFORM_WINDOWS