// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/NodeColor.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{

    /** Perform a per - component arithmetic operation between two colors. 
	*/
	class NodeColorArithmeticOperation : public NodeColor
	{
	public:

		/** Possible arithmetic operations. */
		enum class EOperation
		{
			Add,
			Subtract,
			Multiply,
			Divide
		};

		EOperation Operation;
		Ptr<NodeColor> A;
		Ptr<NodeColor> B;

	public:

		/** Node type hierarchy data. */
		virtual const FNodeType* GetType() const { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeColorArithmeticOperation() = default;

	private:

		static UE_API FNodeType StaticType;

	};

	
}

#undef UE_API
