// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNEDenoiserIOMappingData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(NNEDenoiserIOMappingData)

namespace UE::NNEDenoiser
{
	
EResourceName ToResourceName(EInputResourceName Name)
{
	switch(Name)
	{
		case EInputResourceName::Color: return EResourceName::Color;
		case EInputResourceName::Albedo: return EResourceName::Albedo;
		case EInputResourceName::Normal: return EResourceName::Normal;
		case EInputResourceName::Output: return EResourceName::Output;
		default: checkNoEntry();
	}
	return EResourceName::Color;
}

EResourceName ToResourceName(EOutputResourceName Name)
{
	switch(Name)
	{
		case EOutputResourceName::Output: return EResourceName::Output;
		default: checkNoEntry();
	}
	return EResourceName::Color;
}

EResourceName ToResourceName(ETemporalInputResourceName Name)
{
	switch(Name)
	{
		case ETemporalInputResourceName::Color: return EResourceName::Color;
		case ETemporalInputResourceName::Albedo: return EResourceName::Albedo;
		case ETemporalInputResourceName::Normal: return EResourceName::Normal;
		case ETemporalInputResourceName::Flow: return EResourceName::Flow;
		case ETemporalInputResourceName::Output: return EResourceName::Output;
		default: checkNoEntry();
	}
	return EResourceName::Color;
}

EResourceName ToResourceName(ETemporalOutputResourceName Name)
{
	switch(Name)
	{
		case ETemporalOutputResourceName::Output: return EResourceName::Output;
		default: checkNoEntry();
	}
	return EResourceName::Color;
}

} // namespace UE::NNEDenoiser
