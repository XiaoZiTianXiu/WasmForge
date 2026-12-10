// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorSupport/ICompositingEditor.h"
#include "Features/IModularFeatures.h"

ICompositingEditor* ICompositingEditor::Get()
{
	IModularFeatures& ModularFeatureManager = IModularFeatures::Get();
	if (ModularFeatureManager.GetModularFeatureImplementationCount(ICompositingEditor::GetModularFeatureName()) > 0)
	{
		return &ModularFeatureManager.GetModularFeature<ICompositingEditor>(ICompositingEditor::GetModularFeatureName());
	}
	return nullptr;
}
