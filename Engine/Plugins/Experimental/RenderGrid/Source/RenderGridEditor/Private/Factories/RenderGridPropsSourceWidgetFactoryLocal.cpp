// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/RenderGridPropsSourceWidgetFactoryLocal.h"
#include "UI/SRenderGridPropsLocal.h"
#include "RenderGrid/RenderGridPropsSource.h"


TSharedPtr<UE::RenderGrid::Private::SRenderGridPropsBase> UE::RenderGrid::Private::FRenderGridPropsSourceWidgetFactoryLocal::CreateInstance(URenderGridPropsSourceBase* PropsSource, TSharedPtr<IRenderGridEditor> BlueprintEditor)
{
	if (URenderGridPropsSourceLocal* InPropsSource = Cast<URenderGridPropsSourceLocal>(PropsSource))
	{
		return SNew(SRenderGridPropsLocal, BlueprintEditor, InPropsSource);
	}
	return nullptr;
}
