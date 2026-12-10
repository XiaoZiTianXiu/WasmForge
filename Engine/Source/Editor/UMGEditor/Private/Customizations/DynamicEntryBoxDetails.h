// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Customizations/DynamicEntryWidgetDetailsBase.h"

class IPropertyHandle;
class UDynamicEntryBoxBase;

//////////////////////////////////////////////////////////////////////////
// FDynamicEntryBoxBaseDetails
//////////////////////////////////////////////////////////////////////////

class FDynamicEntryBoxBaseDetails : public FDynamicEntryWidgetDetailsBase
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	/* Main customization of details */
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;

protected:
	TWeakObjectPtr<UDynamicEntryBoxBase> EntryBox;

private:
	bool CanEditSpacingPattern() const;
	bool CanEditEntrySpacing() const;
	bool CanEditAlignment() const;
	bool CanEditMaxElementSize() const;
};

//////////////////////////////////////////////////////////////////////////
// FDynamicEntryBoxDetails
//////////////////////////////////////////////////////////////////////////

class FDynamicEntryBoxDetails : public FDynamicEntryBoxBaseDetails
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	/* Main customization of details */
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;
};
