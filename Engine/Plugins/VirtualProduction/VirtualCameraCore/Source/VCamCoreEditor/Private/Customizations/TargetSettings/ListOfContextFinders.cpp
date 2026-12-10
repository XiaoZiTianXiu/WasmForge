// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ListOfContextFinders.h"

#include "IPropertyUtilities.h"
#include "PropertyHandle.h"

namespace UE::VCamCoreEditor::ConnectionTargetContextFinding
{
	void FListOfContextFinders::FindAndProcessContext(
		const TSharedRef<IPropertyHandle>& ConnectionTargetSettingsStructHandle,
		IPropertyUtilities& PropertyUtils,
		TFunctionRef<void(const FVCamConnection& Connection)> ProcessWithContext,
		TFunctionRef<void()> ProcessWithoutContext)
	{
		bool bFoundVCamConnection = false;
		auto ProcessWithContextWrapper = [ProcessWithContext, &bFoundVCamConnection](const FVCamConnection& Connection) mutable
		{
			bFoundVCamConnection = true;
			ProcessWithContext(Connection);
		};
		auto DoNothing = [](){};
		
		for (int32 i = 0; i < Implementations.Num() && !bFoundVCamConnection; ++i)
		{
			const TSharedRef<IContextFinderForConnectionTargetSettings>& Implementation = Implementations[i];
			Implementation->FindAndProcessContext(ConnectionTargetSettingsStructHandle, PropertyUtils, ProcessWithContextWrapper, DoNothing);
		}

		if (!bFoundVCamConnection)
		{
			ProcessWithoutContext();
		}
	}
}
