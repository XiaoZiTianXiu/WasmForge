// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

struct FDataprepSchemaAction;
struct FGraphActionListBuilderBase;

/**
 * The DataprepActionCollector is an interface for the SDataprepActionMenu
 */
class IDataprepMenuActionCollector
{
public:

	virtual ~IDataprepMenuActionCollector() {}

	/** The function that will be called to collect all the actions */
	virtual TArray<TSharedPtr<FDataprepSchemaAction>> CollectActions() = 0;

	/** Should the categories be auto expended */
	virtual bool ShouldAutoExpand() = 0;
};
