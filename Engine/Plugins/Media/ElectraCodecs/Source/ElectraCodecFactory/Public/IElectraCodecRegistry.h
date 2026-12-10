// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "Features/IModularFeature.h"

class IElectraCodecFactory;

class IElectraCodecRegistry
{
public:
	virtual ~IElectraCodecRegistry() = default;

	virtual void AddCodecFactory(TSharedPtr<IElectraCodecFactory, ESPMode::ThreadSafe> InCodecFactory) = 0;
};


class IElectraCodecModularFeature : public IModularFeature
{
public:
	virtual ~IElectraCodecModularFeature() = default;
	virtual void GetListOfFactories(TArray<TWeakPtr<IElectraCodecFactory, ESPMode::ThreadSafe>>& OutCodecFactories) = 0;
};
