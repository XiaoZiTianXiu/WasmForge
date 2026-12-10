// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Engine/TimerHandle.h"

namespace UE::ControlRigEditor
{
	class FAnimDetailProxyManagerDetails 
		: public IDetailCustomization
	{
	public:
		/** Creates an instance of this details customization */
		static TSharedRef<IDetailCustomization> MakeInstance();

	protected:
		//~ Begin IDetailCustomization interface
		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;
		//~ End IDetailCustomization interface
	};
}
