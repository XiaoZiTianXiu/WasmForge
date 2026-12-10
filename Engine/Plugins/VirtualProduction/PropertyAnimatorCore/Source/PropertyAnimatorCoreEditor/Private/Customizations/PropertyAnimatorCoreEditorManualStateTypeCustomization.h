// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"
#include "Templates/SharedPointer.h"

class FReply;
class IPropertyHandle;
enum class EPropertyAnimatorCoreManualStatus : uint8;
struct FSlateColor;

/** Type customization for EPropertyAnimatorCoreManualStatus to show a player */
class FPropertyAnimatorCoreEditorManualStateTypeCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance()
	{
		return MakeShared<FPropertyAnimatorCoreEditorManualStateTypeCustomization>();
	}

	//~ Begin IPropertyTypeCustomization
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InRow, IPropertyTypeCustomizationUtils& InUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InBuilder, IPropertyTypeCustomizationUtils& InUtils) override;
	//~ End IPropertyTypeCustomization

protected:
	FReply SetPlaybackStatus(EPropertyAnimatorCoreManualStatus InStatus);
	FReply ResetPlaybackStatus();
	bool IsPlaybackStatusAllowed(EPropertyAnimatorCoreManualStatus InStatus) const;
	FSlateColor IsPlaybackStatusActive(EPropertyAnimatorCoreManualStatus InStatus) const;

	TSharedPtr<IPropertyHandle> StatusPropertyHandle;
	TSharedPtr<IPropertyHandle> CustomTimePropertyHandle;
};
