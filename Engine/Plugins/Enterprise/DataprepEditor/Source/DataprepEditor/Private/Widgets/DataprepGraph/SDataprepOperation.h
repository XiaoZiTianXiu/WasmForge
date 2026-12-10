// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DataprepGraph/SDataprepActionBlock.h"

#include "UObject/GCObject.h"

class UDataprepOperation;
struct FDataprepSchemaActionContext;

class SDataprepOperation : public SDataprepActionBlock, public FGCObject
{
	SLATE_BEGIN_ARGS(SDataprepOperation) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UDataprepOperation* InOperation, const TSharedRef<FDataprepSchemaActionContext>& InDataprepActionContext);

protected:

	// SDataprepActionBlock interface
	virtual FSlateColor GetOutlineColor() const override;
	virtual FText GetBlockTitle() const override;
	virtual TSharedRef<SWidget> GetContentWidget() override;
	//~ end of SDataprepActionBlock interface

private:

	FText GetTooltipText() const;

	//~ FGCObject interface
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override
	{
		return TEXT("SDataprepOperation");
	}

	TObjectPtr<UDataprepOperation> Operation;
};
