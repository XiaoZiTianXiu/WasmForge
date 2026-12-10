// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuT/NodeMatrix.h"
#include "MuT/NodeScalar.h"

#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{

	/** This node selects an output Matrix from a set of input Matrices based on a parameter. */
	class NodeMatrixSwitch : public NodeMatrix
	{
	public:

		Ptr<NodeScalar> Parameter;

		TArray<Ptr<NodeMatrix>> Options;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeMatrixSwitch() = default;

	private:

		static UE_API FNodeType StaticType;

	};

}

#undef UE_API
