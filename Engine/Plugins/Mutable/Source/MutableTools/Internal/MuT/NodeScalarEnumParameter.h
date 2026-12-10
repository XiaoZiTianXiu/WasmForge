// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/Node.h"
#include "MuT/NodeScalar.h"

#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{

	/** Node that defines a scalar model parameter to be selected from a set of named values. */
	class NodeScalarEnumParameter : public NodeScalar
	{
	public:

		FString Name;
		FString UID;
		int32 DefaultValue = 0;

		struct FOption
		{
			FString Name;
			float Value = 0.0f;
		};

		TArray<FOption> Options;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeScalarEnumParameter() = default;

	private:

		static UE_API FNodeType StaticType;

	};

}

#undef UE_API
