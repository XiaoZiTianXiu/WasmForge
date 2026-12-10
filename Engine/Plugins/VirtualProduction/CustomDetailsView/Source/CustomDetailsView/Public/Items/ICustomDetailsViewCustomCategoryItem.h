// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"

class ICustomDetailsViewItem;
class FText;
class SWidget;
enum class EDetailNodeType;

class ICustomDetailsViewCustomCategoryItem
{
public:
	virtual ~ICustomDetailsViewCustomCategoryItem() = default;

	/** Sets the text that will appear in the name column. */
	virtual void SetLabel(const FText& InLabel) = 0;

	/** Sets the tooltip that will appear in the name column. */
	virtual void SetToolTip(const FText& InToolTip) = 0;

	virtual TSharedRef<ICustomDetailsViewItem> AsItem() = 0;
};
