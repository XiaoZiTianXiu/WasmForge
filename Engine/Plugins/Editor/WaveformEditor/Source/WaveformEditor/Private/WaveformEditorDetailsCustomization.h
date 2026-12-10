// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "IWaveformEditorDetailsProvider.h"
#include "UObject/WeakObjectPtr.h"

class IDetailLayoutBuilder;

class FWaveformTransformationsDetailsCustomization : public IDetailCustomization
{
public:	
	/** IDetailCustomization interface */
	void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;
};


class FWaveformTransformationsDetailsProvider : public IDetailCustomization, public IWaveformEditorDetailsProvider
{
public:
	/** IDetailCustomization interface */
	void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;


	/** IWaveformEditorDetailsProvider interface */
	virtual void GetHandlesForUObjectProperties(const TObjectPtr<UObject> InUObject, TArray<TSharedRef<IPropertyHandle>>& OutPropertyHandles) override;

private:
	TSharedPtr<class IPropertyHandle> CachedTransformationsHandle;
};