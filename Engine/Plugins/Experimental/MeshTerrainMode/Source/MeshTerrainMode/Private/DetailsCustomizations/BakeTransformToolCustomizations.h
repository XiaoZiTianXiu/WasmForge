// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"

class IPropertyHandle;
class FPropertyRestriction;

namespace UE::MeshTerrain
{

// Customization for UBakeTransformToolProperties
class FBakeTransformToolDetails : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

protected:
	void EvaluateBakeScaleMethodRestrictions(TSharedRef<IPropertyHandle> AllowNoScale, TSharedRef<IPropertyHandle> BakeScaleHandle);

	/** Property restriction applied to the EBakeScaleMethod enum dropdown box */
	TSharedPtr<FPropertyRestriction> BakeScaleMethodEnumRestriction;
};

}