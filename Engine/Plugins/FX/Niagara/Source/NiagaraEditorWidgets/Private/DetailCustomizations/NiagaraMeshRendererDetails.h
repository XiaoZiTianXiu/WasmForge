// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraRendererDetails.h"

class IPropertyHandle;
class IDetailChildrenBuilder;
class IDetailLayoutBuilder;

class FNiagaraMeshRendererDetails : public FNiagaraRendererDetails
{
public:	
	static TSharedRef<IDetailCustomization> MakeInstance();

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

private:
	void OnInvalidateDetails();
	void OnGenerateMeshWidget(TSharedRef<IPropertyHandle> Property, int32 Index, IDetailChildrenBuilder& ChildrenBuilder);

	void OnGenerateMaterialOverrideWidget(TSharedRef<IPropertyHandle> Property, int32 Index, IDetailChildrenBuilder& ChildrenBuilder);

	IDetailLayoutBuilder* LayoutBuilder = nullptr;
	bool bEnableMeshFlipbook = false;
	bool bEnableMaterialOverrides = false;
};