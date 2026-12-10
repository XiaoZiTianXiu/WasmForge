// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PropertyHandle.h"
#include "IDetailCustomization.h"

struct FNiagaraStatelessSpawnInfo;

class FNiagaraSpawnInfoDetailCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

	EVisibility GetLoopCountLimitVisibility() const;

private:
	TSharedPtr<IPropertyHandle> SpawnTypeProperty;
};
