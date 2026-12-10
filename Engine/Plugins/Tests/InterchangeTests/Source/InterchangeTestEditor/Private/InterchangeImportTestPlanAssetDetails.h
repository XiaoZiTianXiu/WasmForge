// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "IDetailCustomization.h"
#include "Input/Reply.h"
#include "UObject/WeakObjectPtr.h"
#include "Templates/SharedPointer.h"

class UInterchangeImportTestPlan;

class FInterchangeImportTestPlanAssetDetailsCustomization : public IDetailCustomization
{
public:
	/** Makes a new instance of this detail layout class for a specific detail view requesting it */
	static TSharedRef<IDetailCustomization> MakeInstance();

	/** IDetailCustomization interface */
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	/** End IDetailCustomization interface */

private:
	FInterchangeImportTestPlanAssetDetailsCustomization();

	void CustomizeAutomationCategory();
private:
	TWeakObjectPtr<UInterchangeImportTestPlan> InterchangeImportTestPlan;

	IDetailLayoutBuilder* CachedDetailBuilder;	// The detail builder for this customisation
};