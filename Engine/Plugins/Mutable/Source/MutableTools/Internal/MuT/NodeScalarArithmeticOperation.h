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

    /** Perform an arithmetic operation between two scalars. */
    class NodeScalarArithmeticOperation : public NodeScalar
	{
	public:

		/** Possible arithmetic operations. */
		typedef enum
		{
			AO_ADD = 0,
			AO_SUBTRACT,
			AO_MULTIPLY,
			AO_DIVIDE,
			_AO_COUNT
		} EOperation;

		EOperation Operation;
		Ptr<NodeScalar> A;
		Ptr<NodeScalar> B;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeScalarArithmeticOperation() = default;

	private:

		static UE_API FNodeType StaticType;

	};

}

#undef UE_API
