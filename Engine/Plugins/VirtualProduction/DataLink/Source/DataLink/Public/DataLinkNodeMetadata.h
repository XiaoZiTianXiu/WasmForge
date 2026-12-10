// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR
#include "Internationalization/Text.h"
#endif

#if WITH_EDITOR
/** Metadata of a Node for Editor-side representation. */
struct FDataLinkNodeMetadata
{
	FDataLinkNodeMetadata& SetDisplayName(const FText& InDisplayName)
	{
		DisplayName = InDisplayName;
		return *this;
	}

	FDataLinkNodeMetadata& SetTooltipText(const FText& InDescription)
	{
		TooltipText = InDescription;
		return *this;
	}

	const FText& GetDisplayName() const
	{
		return DisplayName;
	}

	const FText& GetTooltipText() const
	{
		return TooltipText;
	}

private:
	/** Display name of the Node */
	FText DisplayName;

	/** Description for the node. Used for the Tooltip text of nodes */
	FText TooltipText;
};
#endif
