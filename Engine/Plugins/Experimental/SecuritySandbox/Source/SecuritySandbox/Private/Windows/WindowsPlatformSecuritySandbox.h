// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "GenericPlatform/GenericPlatformSecuritySandbox.h"

class FWindowsPlatformSecuritySandbox : public FGenericPlatformSecuritySandbox
{
public:
	virtual ~FWindowsPlatformSecuritySandbox() {}
	virtual void PlatformRestrictSelf() override;

private:
	void SetLowIntegrityLevel();
	void SetProcessMitigations();
	void ApplyJobRestrictions();

	void CustomHandlerForURL(const FString& URL, FString* ErrorMsg);

	typedef FGenericPlatformSecuritySandbox Super;

	bool bNeedsCustomHandlerForURL = false;
};
