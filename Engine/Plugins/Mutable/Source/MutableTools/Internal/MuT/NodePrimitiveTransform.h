// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuT/NodeMatrix.h"
#include "MuT/NodePrimitive.h"

#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{
	/** Transform each primitive in an expression while preserving its degrees of freedom. */
	class NodePrimitiveTransform : public NodePrimitive
	{
	public:

		Ptr<NodePrimitive> Source;
		Ptr<NodeMatrix> Matrix;

		// Node interface
		const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		virtual ~NodePrimitiveTransform() override = default;

	private:

		static UE_API FNodeType StaticType;
	};
}

#undef UE_API
