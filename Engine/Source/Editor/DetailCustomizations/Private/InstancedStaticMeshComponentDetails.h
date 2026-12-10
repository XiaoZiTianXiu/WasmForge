// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "IDetailCustomization.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class FReply;
class IDetailLayoutBuilder;
class UInstancedStaticMeshComponent;

class FInstancedStaticMeshComponentDetails : public IDetailCustomization
{
public:
	/** Makes a new instance of this detail layout class for a specific detail view requesting it */
	static TSharedRef<IDetailCustomization> MakeInstance();

	/** IDetailCustomization interface */
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	virtual void CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& DetailBuilder) override;

private:
	FReply OnShowHideAllInstancesClicked();
	bool IsShowHideAllInstancesEnabled() const;
	FText GetShowHideAllInstancesText() const;

private:
	/** Indicate whether we're currently forcing the display of the instance list or not */
	bool bForceShowAllInstances = false;
	/** Component being edited */
	TWeakObjectPtr<UInstancedStaticMeshComponent> ComponentBeingCustomized;
	/** Current number of instances to show in the display panel */
	int32 NumInstances = 0;
	/** The detail builder for this customization */
	TWeakPtr<IDetailLayoutBuilder> CachedDetailBuilder;
};

