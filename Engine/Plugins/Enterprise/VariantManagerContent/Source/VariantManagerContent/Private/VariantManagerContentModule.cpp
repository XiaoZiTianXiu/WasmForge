// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VariantManagerContentModule.h"


#define LOCTEXT_NAMESPACE "VariantManagerContentModule"


class FVariantManagerContentModule : public IVariantManagerContentModule
{
public:
	virtual void StartupModule() override
	{
	}

	virtual void ShutdownModule() override
	{
	}
};

IMPLEMENT_MODULE(FVariantManagerContentModule, VariantManagerContent);

#undef LOCTEXT_NAMESPACE
