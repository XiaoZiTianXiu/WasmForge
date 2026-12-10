// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Input/Reply.h"

class IPropertyHandle;
class URivermaxMediaOutput;

class FRivermaxMediaDetailsCustomization : public IDetailCustomization
{
public:
	
	static TSharedRef<IDetailCustomization> MakeInstance();
	
	//~ Begin IDetailCustomization Interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	//~ End IDetailCustomization Interface

private:

	/** Shows up a path selection dialog and exports SDP there. Currently only works in Media Output and not in ndisplay. */
	FReply OnExportSDP(TWeakObjectPtr<URivermaxMediaOutput> WeakOutput);
};
