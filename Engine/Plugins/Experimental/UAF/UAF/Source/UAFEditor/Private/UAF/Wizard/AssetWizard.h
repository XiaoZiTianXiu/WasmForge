// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UUAFTemplateDataAsset;
class UUAFTemplateConfig;
class UWorkspace;

namespace UE::UAF::Editor
{
	class FAssetWizard
	{
	public:
		static void Launch();
		
	private:
		static void ShowTemplatePicker();

		static void CreateAssets(const TObjectPtr<const UUAFTemplateDataAsset> Template, const TObjectPtr<const UUAFTemplateConfig> TemplateConfig);
	};
}