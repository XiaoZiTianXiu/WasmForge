// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NavigationToolDefines.h"
#include "SNavigationToolLabelItem.h"

struct FInlineEditableTextBlockStyle;

namespace UE::SequenceNavigator
{

class FNavigationToolComponent;
class SNavigationToolTreeRow;

class SNavigationToolLabelComponent : public SNavigationToolLabelItem
{
public:
	SLATE_BEGIN_ARGS(SNavigationToolLabelComponent) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs
		, const FNavigationToolViewModelPtr& InItem
		, const TSharedRef<SNavigationToolTreeRow>& InRowWidget);

	//~ Begin SNavigationToolLabelItem
	virtual const FInlineEditableTextBlockStyle* GetTextBlockStyle() const override;
	//~ End SNavigationToolLabelItem
};

} // namespace UE::SequenceNavigator
