// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

template <typename OutputType, typename... InputTypes>
class TGLTFConverter
{
	typedef TTuple<InputTypes...> InputTupleType;

public:

	virtual ~TGLTFConverter() = default;

	OutputType Get(InputTypes... Inputs)
	{
		Sanitize(Inputs...);
		InputTupleType InputTuple(MoveTemp(Inputs)...);
		const uint32 InputHash = GetTypeHash(InputTuple);

		if (OutputType* CachedOutput = CachedOutputs.FindByHash(InputHash, InputTuple))
		{
			return *CachedOutput;
		}

		return {};
	}

	OutputType GetOrAdd(InputTypes... Inputs)
	{
		Sanitize(Inputs...);
		InputTupleType InputTuple(MoveTemp(Inputs)...);
		const uint32 InputHash = GetTypeHash(InputTuple);

		if (OutputType* CachedOutput = CachedOutputs.FindByHash(InputHash, InputTuple))
		{
			return *CachedOutput;
		}

		OutputType NewOutput = InputTuple.ApplyAfter(&TGLTFConverter::Convert, this);
		CachedOutputs.AddByHash(InputHash, MoveTemp(InputTuple), NewOutput);
		return NewOutput;
	}

	const TMap<InputTupleType, OutputType>& GetOutputs() const
	{
		return CachedOutputs;
	}

protected:

	virtual void Sanitize(InputTypes&... Inputs) { }

	virtual OutputType Convert(InputTypes... Inputs) = 0;

private:

	TMap<InputTupleType, OutputType> CachedOutputs;
};
