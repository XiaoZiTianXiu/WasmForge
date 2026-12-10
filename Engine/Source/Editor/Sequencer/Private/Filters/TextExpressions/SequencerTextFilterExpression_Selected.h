// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Filters/SequencerTextFilterExpressionContext.h"

class FSequencerTextFilterExpression_Selected : public FSequencerTextFilterExpressionContext
{
public:
	FSequencerTextFilterExpression_Selected(ISequencerTrackFilters& InFilterInterface);
	virtual ~FSequencerTextFilterExpression_Selected() override;

	//~ Begin FSequencerTextFilterExpressionContext
	virtual TSet<FName> GetKeys() const override;
	virtual ESequencerTextFilterValueType GetValueType() const override;
	virtual FText GetDescription() const override;
	//~ End FSequencerTextFilterExpressionContext

	//~ Begin ITextFilterExpressionContext
	virtual bool TestComplexExpression(const FName& InKey
		, const FTextFilterString& InValue
		, const ETextFilterComparisonOperation InComparisonOperation
		, const ETextFilterTextComparisonMode InTextComparisonMode) const override;
	//~ End ITextFilterExpressionContext

protected:
	void BindSelectionChanged();
	void UnbindSelectionChanged();

	void OnSelectionChanged(UObject* const InObject);

	FDelegateHandle OnSelectionChangedHandle;
};
