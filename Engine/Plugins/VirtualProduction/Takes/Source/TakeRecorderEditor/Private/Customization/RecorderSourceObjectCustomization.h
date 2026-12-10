// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "IDetailsView.h"

namespace UE::TakeRecorder
{
class FRecorderSourceObjectCustomization : public IDetailCustomization
{
public:

	//~ Begin IDetailCustomization Interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	//~ End IDetailCustomization Interface

private:
	
	FText ComputeTitle(const TSharedPtr<const IDetailsView>& DetailsView) const;
};
}
