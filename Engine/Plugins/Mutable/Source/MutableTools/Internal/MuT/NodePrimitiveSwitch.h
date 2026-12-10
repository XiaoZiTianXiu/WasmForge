// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuT/NodePrimitive.h"
#include "MuT/NodeScalar.h"

#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{

	class NodePrimitiveSwitch : public NodePrimitive
	{
	public:

		Ptr<NodeScalar> Parameter;
		TArray<Ptr<NodePrimitive>> Options;

		// Node interface
		const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		virtual ~NodePrimitiveSwitch() override = default;

	private:

		static UE_API FNodeType StaticType;
	};

}

#undef UE_API
