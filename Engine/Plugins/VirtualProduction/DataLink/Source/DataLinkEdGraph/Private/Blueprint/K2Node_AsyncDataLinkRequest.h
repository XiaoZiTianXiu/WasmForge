// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "K2Node_BaseAsyncTask.h"
#include "K2Node_AsyncDataLinkRequest.generated.h"

UCLASS()
class UK2Node_AsyncDataLinkRequest : public UK2Node_BaseAsyncTask
{
	GENERATED_BODY()

public:
	UK2Node_AsyncDataLinkRequest();

	UEdGraphPin* GetDataLinkInstancePin() const;
	UEdGraphPin* GetExecutionContextPin() const;
	UEdGraphPin* GetDataLinkSinkProviderPin() const;
	UEdGraphPin* GetOutputDataPin() const;
	UEdGraphPin* GetExecutionResultPin() const;
	UEdGraphPin* GetOnOutputDataPin() const;

protected:
	//~ Begin UK2Node
	virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& InActionRegistrar) const override;
	//~ End UK2Node
};
