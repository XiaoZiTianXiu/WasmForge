// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTagAliasMapBuilder.h"
#include "IDetailChildrenBuilder.h"

void FAvaTagAliasMapBuilder::GenerateChildContent(IDetailChildrenBuilder& InChildrenBuilder)
{
	ForEachChildProperty(
		[&InChildrenBuilder](const TSharedRef<IPropertyHandle>& InChildHandle)
		{
			InChildrenBuilder.AddProperty(InChildHandle);
		});
}
