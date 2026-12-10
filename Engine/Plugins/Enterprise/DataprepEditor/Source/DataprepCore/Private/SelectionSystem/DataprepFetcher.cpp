// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SelectionSystem/DataprepFetcher.h"

FText UDataprepFetcher::GetDisplayFetcherName_Implementation() const 
{
	return GetClass()->GetDisplayNameText();
}

FText UDataprepFetcher::GetNodeDisplayFetcherName_Implementation() const
{
	return GetClass()->GetDisplayNameText();
}

FText UDataprepFetcher::GetTooltipText_Implementation() const
{
	return GetClass()->GetToolTipText();
}

FText UDataprepFetcher::GetAdditionalKeyword_Implementation() const
{
	return {};
}
