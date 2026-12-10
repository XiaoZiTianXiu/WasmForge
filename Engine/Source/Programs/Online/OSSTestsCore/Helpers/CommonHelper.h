// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

template<typename TBaseInnerStep>
struct FInnerStepArrayBuilder
{
	FInnerStepArrayBuilder()
	{}

	template<typename T, typename... TArguments>
	FInnerStepArrayBuilder&& EmplaceInnerStep(TArguments&&... Args)
	{
		Steps.Emplace(new T(std::forward<TArguments>(Args)...));	
		return std::move(*this);
	}

	TArray<TUniquePtr<TBaseInnerStep>> Steps;
};
