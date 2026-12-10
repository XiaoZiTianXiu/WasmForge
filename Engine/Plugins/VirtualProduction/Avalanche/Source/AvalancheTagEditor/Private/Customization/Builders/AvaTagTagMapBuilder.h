// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaTagMapBuilder.h"

class FAvaTagElementHelper;

/** Map builder for the Tag Map */
class FAvaTagTagMapBuilder : public FAvaTagMapBuilder
{
public:
	explicit FAvaTagTagMapBuilder(const TSharedRef<IPropertyHandle>& InMapProperty);

	//~ Begin IDetailCustomNodeBuilder
	virtual void GenerateChildContent(IDetailChildrenBuilder& InChildrenBuilder) override;
	//~ End IDetailCustomNodeBuilder

private:
	TSharedRef<FAvaTagElementHelper> TagElementHelper;
};
