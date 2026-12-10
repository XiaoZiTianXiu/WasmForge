// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PropertyBagDetails.h"
#include "Misc/Guid.h"

class IDetailLayoutBuilder;

namespace UE::SceneState::Editor
{

class FParameterDetails : public FPropertyBagInstanceDataDetails
{
public:
	static TSharedRef<SWidget> BuildHeader(IDetailLayoutBuilder& InDetailBuilder, const TSharedRef<IPropertyHandle>& InParametersHandle);

	explicit FParameterDetails(const TSharedRef<IPropertyHandle>& InStructProperty
		, const TSharedRef<IPropertyUtilities>& InPropUtils
		, const FGuid& InParametersId
		, bool bInFixedLayout);

	//~ Begin FPropertyBagInstanceDataDetails
	virtual void OnChildRowAdded(IDetailPropertyRow& InChildRow) override;
	//~ End FPropertyBagInstanceDataDetails

private:
	FGuid ParametersId;
};

} // UE::SceneState::Editor
