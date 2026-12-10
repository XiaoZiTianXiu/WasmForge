// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/GCObject.h"
#include "Widgets/SCompoundWidget.h"

class FMenuBuilder;
class SComboButton;
class UDataprepObjectSelectionFilter;

template<class t>
class SComboBox;

struct FDataprepParametrizationActionData;

class SDataprepObjectSelectionFilter : public SCompoundWidget, public FGCObject
{
	SLATE_BEGIN_ARGS(SDataprepObjectSelectionFilter) {}
	SLATE_END_ARGS();

	void Construct(const FArguments& InArgs, UDataprepObjectSelectionFilter& InFilter);

private:

	TObjectPtr<UDataprepObjectSelectionFilter> Filter;

	//~ FGCObject interface
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override
	{
		return TEXT("SDataprepObjectSelectionFilter");
	}
	//~ End FGCObject interface
};
