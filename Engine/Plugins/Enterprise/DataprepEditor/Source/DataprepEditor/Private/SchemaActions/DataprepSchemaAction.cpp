// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SchemaActions/DataprepSchemaAction.h"

FDataprepSchemaAction::FDataprepSchemaAction(FText InActionCategory, FText InMenuDescription, FText InToolTip, const int32 InGrouping, FText InKeywords, const FOnExecuteAction& InAction, int32 InSectionID)
	: FEdGraphSchemaAction( FText(), MoveTemp(InMenuDescription), MoveTemp(InToolTip), InGrouping, MoveTemp(InKeywords), InSectionID )
	, ActionCategory( InActionCategory )
	, Action( InAction )
{}

bool FDataprepSchemaAction::ExecuteAction(const FDataprepSchemaActionContext& Context)
{
	return Action.ExecuteIfBound( Context );
}
