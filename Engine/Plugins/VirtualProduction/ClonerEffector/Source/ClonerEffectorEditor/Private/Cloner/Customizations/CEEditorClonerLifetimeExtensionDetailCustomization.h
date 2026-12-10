// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtrTemplatesFwd.h"

class FReply;
class IDetailCategoryBuilder;
class IPropertyHandle;
class UCEClonerLifetimeExtension;
struct EVisibility;

/** Used to customize cloner lifetime extension properties in details panel */
class FCEEditorClonerLifetimeExtensionDetailCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShared<FCEEditorClonerLifetimeExtensionDetailCustomization>();
	}

	//~ Begin IDetailCustomization
	virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder) override;
	//~ End IDetailCustomization

protected:
	EVisibility GetCurveVisibility(TWeakObjectPtr<UCEClonerLifetimeExtension> InExtensionWeak) const;

	TSharedPtr<IPropertyHandle> LifetimeEnabledPropertyHandle;
	TSharedPtr<IPropertyHandle> LifetimeScaleEnabledPropertyHandle;
};
