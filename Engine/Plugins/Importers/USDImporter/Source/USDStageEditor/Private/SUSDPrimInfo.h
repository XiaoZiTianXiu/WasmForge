// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

#include "UsdWrappers/ForwardDeclarations.h"

#if USE_USD_SDK

class SUsdPrimInfo : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SUsdPrimInfo)
	{
	}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetPrimPath(const UE::FUsdStageWeak& UsdStage, const TCHAR* PrimPath);

private:
	friend class SUsdStage;
	TSharedPtr<class SUsdObjectFieldList> PropertiesList;
	TSharedPtr<class SUsdObjectFieldList> PropertyMetadataPanel;
	TSharedPtr<class SUsdIntegrationsPanel> IntegrationsPanel;
	TSharedPtr<class SVariantsList> VariantsList;
	TSharedPtr<class SUsdReferencesList> ReferencesList;
};

#endif	  // #if USE_USD_SDK
