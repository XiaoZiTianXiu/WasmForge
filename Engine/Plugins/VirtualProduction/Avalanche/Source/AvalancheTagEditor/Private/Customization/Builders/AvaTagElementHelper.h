// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class IPropertyHandle;
class SWidget;

/** Helper class to re-use same functionality across Node Builders and Customizations */
class FAvaTagElementHelper : public TSharedFromThis<FAvaTagElementHelper>
{
public:
	TSharedRef<SWidget> CreatePropertyButtonsWidget(TSharedPtr<IPropertyHandle> InElementHandle);

	bool CanDeleteItem(const TSharedPtr<IPropertyHandle>& InElementHandle) const;

	void DeleteItem(TSharedPtr<IPropertyHandle> InElementHandle);

	void SearchForReferences(TSharedPtr<IPropertyHandle> InTagIdHandle);
};
