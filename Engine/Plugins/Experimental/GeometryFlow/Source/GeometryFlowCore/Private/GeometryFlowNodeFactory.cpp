// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryFlowNodeFactory.h"
#include "Misc/LazySingleton.h"


UE::GeometryFlow::FNodeFactory& UE::GeometryFlow::FNodeFactory::GetInstance()
{
	return TLazySingleton< UE::GeometryFlow::FNodeFactory >::Get();
};

void UE::GeometryFlow::FNodeFactory::TearDown()
{
	TLazySingleton< UE::GeometryFlow::FNodeFactory >::TearDown();
};