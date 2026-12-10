// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaRundownRCFieldItem.h"

struct FRemoteControlFunction;
class FReply;

class FAvaRundownRCFunctionItem : public FAvaRundownRCFieldItem
{
public:
	static TSharedPtr<FAvaRundownRCFunctionItem> CreateItem(const TSharedRef<SAvaRundownPageRemoteControlProps>& InPropertyPanel
		, const TSharedRef<FRemoteControlFunction>& InFunctionEntity
		, bool bInControlled);

private:
	void Initialize();

	FText GetLabel() const;

	FReply OnFunctionButtonClicked() const;
};
