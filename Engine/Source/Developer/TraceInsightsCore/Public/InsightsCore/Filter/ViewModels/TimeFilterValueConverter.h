// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"

#include "InsightsCore/Filter/ViewModels/Filters.h"

#define UE_API TRACEINSIGHTSCORE_API

namespace UE::Insights
{

class FTimeFilterValueConverter : public IFilterValueConverter
{
public:
	UE_API virtual bool Convert(const FString& Input, double& Output, FText& OutError) const override;
	UE_API virtual FText GetTooltipText() const override;
	UE_API virtual FText GetHintText() const override;
};

} // namespace UE::Insights

#undef UE_API
