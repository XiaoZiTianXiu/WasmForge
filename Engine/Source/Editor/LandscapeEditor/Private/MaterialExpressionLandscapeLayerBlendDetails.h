// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "IDetailCustomization.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class IDetailLayoutBuilder;
class IPropertyHandle;
class UMaterialExpressionLandscapeLayerBlend;
enum class ECheckBoxState : uint8;

class FMaterialExpressionLandscapeLayerBlendDetails : public IDetailCustomization
{
public:
	/** Makes a new instance of this detail layout class for a specific detail view requesting it */
	static TSharedRef<IDetailCustomization> MakeInstance();

	/** IDetailCustomization interface */
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;

private:
	ECheckBoxState IsUseLegacyBlendBehaviorChecked() const;
	void OnUseLegacyBlendBehaviorCheckStateChanged(ECheckBoxState InNewState);

	TArray<TWeakObjectPtr<UMaterialExpressionLandscapeLayerBlend>> CustomizedObjects;
	TSharedPtr<IPropertyHandle> LegacyBlendBehaviorHandle;
};

