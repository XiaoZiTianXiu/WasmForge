// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/RenderGridPropsSourceFactoryLocal.h"
#include "RenderGrid/RenderGridPropsSource.h"


URenderGridPropsSourceBase* UE::RenderGrid::Private::FRenderGridPropsSourceFactoryLocal::CreateInstance(UObject* PropsSourceOrigin)
{
	URenderGridPropsSourceLocal* PropsSource = NewObject<URenderGridPropsSourceLocal>();
	PropsSource->SetSourceOrigin(PropsSourceOrigin);
	return PropsSource;
}
