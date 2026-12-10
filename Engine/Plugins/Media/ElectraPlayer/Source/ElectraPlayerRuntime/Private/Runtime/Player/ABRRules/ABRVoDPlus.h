// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Player/ABRRules/ABRInternal.h"

namespace Electra
{

class IABROnDemandPlus : public IABRRule
{
public:
	static IABROnDemandPlus* Create(IABRInfoInterface* InIInfo, EMediaFormatType InFormatType, EABRPresentationType InPresentationType);
	virtual ~IABROnDemandPlus() = default;
};

} // namespace Electra
