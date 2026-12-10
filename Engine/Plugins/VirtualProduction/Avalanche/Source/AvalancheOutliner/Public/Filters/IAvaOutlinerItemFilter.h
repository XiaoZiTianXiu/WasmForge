// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaOutlinerDefines.h"
#include "Misc/IFilter.h"
#include "Templates/SharedPointer.h"

class FName;
class FText;
struct FSlateBrush;

class IAvaOutlinerItemFilter
	: public IFilter<FAvaOutlinerFilterType>
	, public TSharedFromThis<IAvaOutlinerItemFilter>
{
public:
	/** Gets a Unique Identifier for the Filter*/
	virtual FName GetFilterId() const = 0;

	/** Gets a the Filter Icon Brush to represent in the Outliner */
	virtual const FSlateBrush* GetIconBrush() const = 0;

	/**Gets the Filter Tooltip to show in the Outliner */
	virtual FText GetTooltipText() const = 0;
};
