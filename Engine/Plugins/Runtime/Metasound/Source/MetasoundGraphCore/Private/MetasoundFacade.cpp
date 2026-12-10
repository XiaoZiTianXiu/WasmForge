// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetasoundFacade.h"

namespace Metasound
{
	FNodeFacade::FFactory::FFactory(FCreateOperatorFunction InCreateFunc)
	:	CreateFunc(InCreateFunc)
	{
	}

	TUniquePtr<IOperator> FNodeFacade::FFactory::CreateOperator(const FBuildOperatorParams& InParams, FBuildResults& OutResults)
	{
		return CreateFunc(InParams, OutResults);
	}

	/** Return a reference to the default operator factory. */
	FOperatorFactorySharedRef FNodeFacade::GetDefaultOperatorFactory() const
	{
		return Factory;
	}
}
