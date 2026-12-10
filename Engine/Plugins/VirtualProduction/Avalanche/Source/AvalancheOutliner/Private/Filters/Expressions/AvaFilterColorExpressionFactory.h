// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Filters/IAvaFilterExpressionFactory.h"

class FAvaFilterColorExpressionFactory final : public IAvaFilterExpressionFactory
{
public:
	static const FName KeyName;

	//~ Begin IAvaFilterExpressionFactory interface
	virtual FName GetFilterIdentifier() const override;
	virtual bool FilterExpression(const IAvaOutlinerItem& InItem, const FAvaTextFilterArgs& InArgs) const override;
	virtual bool SupportsComparisonOperation(const ETextFilterComparisonOperation& InComparisonOperation) const override;
	//~ End IAvaFilterExpressionFactory interface
};
