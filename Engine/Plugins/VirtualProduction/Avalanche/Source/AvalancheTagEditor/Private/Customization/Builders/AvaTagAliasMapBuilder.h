// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaTagMapBuilder.h"

/** Map builder for the Alias Map */
class FAvaTagAliasMapBuilder : public FAvaTagMapBuilder
{
public:
	explicit FAvaTagAliasMapBuilder(const TSharedRef<IPropertyHandle>& InMapProperty)
		: FAvaTagMapBuilder(InMapProperty)
	{
	}

	//~ Begin IDetailCustomNodeBuilder
	virtual void GenerateChildContent(IDetailChildrenBuilder& InChildrenBuilder) override;
	//~ End IDetailCustomNodeBuilder
};
