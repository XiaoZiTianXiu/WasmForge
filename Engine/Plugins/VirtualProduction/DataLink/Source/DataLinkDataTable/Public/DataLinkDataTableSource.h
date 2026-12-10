// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DataLinkNode.h"
#include "Engine/DataTable.h"
#include "DataLinkDataTableSource.generated.h"

namespace UE::DataLinkDataTable
{
    const FLazyName InputRow(TEXT("InputRow"));
}

UCLASS(MinimalAPI, Category="Data Table", DisplayName="Data Table")
class UDataLinkDataTableSource : public UDataLinkNode
{
    GENERATED_BODY()

protected:
    //~ Begin UDataLinkNode
    DATALINKDATATABLE_API virtual void OnBuildPins(FDataLinkPinBuilder& Inputs, FDataLinkPinBuilder& Outputs) const override;
    DATALINKDATATABLE_API virtual EDataLinkExecutionReply OnExecute(FDataLinkExecutor& InExecutor) const override;
    //~ End UDataLinkNode
};
