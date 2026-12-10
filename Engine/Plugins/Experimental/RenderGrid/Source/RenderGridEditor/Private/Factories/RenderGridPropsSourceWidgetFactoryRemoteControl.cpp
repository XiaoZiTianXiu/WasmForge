// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/RenderGridPropsSourceWidgetFactoryRemoteControl.h"
#include "UI/SRenderGridPropsRemoteControl.h"
#include "RenderGrid/RenderGridPropsSource.h"


TSharedPtr<UE::RenderGrid::Private::SRenderGridPropsBase> UE::RenderGrid::Private::FRenderGridPropsSourceWidgetFactoryRemoteControl::CreateInstance(URenderGridPropsSourceBase* PropsSource, TSharedPtr<IRenderGridEditor> BlueprintEditor)
{
	if (URenderGridPropsSourceRemoteControl* InPropsSource = Cast<URenderGridPropsSourceRemoteControl>(PropsSource))
	{
		return SNew(SRenderGridPropsRemoteControl, BlueprintEditor, InPropsSource);
	}
	return nullptr;
}
