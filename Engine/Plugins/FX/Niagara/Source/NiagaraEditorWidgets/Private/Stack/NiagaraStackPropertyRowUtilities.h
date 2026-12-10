// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailTreeNode.h"
#include "Stack/SNiagaraStackTableRow.h"
#include "Templates/SharedPointer.h"

class FMenuBuilder;
class UNiagaraStackPropertyRow;

class FNiagaraStackPropertyRowUtilities
{
public:
	static SNiagaraStackTableRow::FOnFillRowContextMenu CreateOnFillRowContextMenu(UNiagaraStackPropertyRow& PropertyRow, const FNodeWidgetActions& GeneratedPropertyNodeWidgetActions);

private:
	static void OnFillPropertyRowContextMenu(FMenuBuilder& MenuBuilder, TWeakObjectPtr<UNiagaraStackPropertyRow> PropertyRowWeak, FNodeWidgetActions PropertyNodeWidgetActions);
};