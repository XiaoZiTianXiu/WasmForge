// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/Node.h"
#include "MuT/NodeColor.h"
#include "MuT/NodeScalar.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{

	/** Obtain a color by sampling an image at specific homogeneous coordinates.
	*/
	class NodeColorFromScalars : public NodeColor
	{
	public:

		Ptr<NodeScalar> X;
		Ptr<NodeScalar> Y;
		Ptr<NodeScalar> Z;
		Ptr<NodeScalar> W;

	public:

		// Node interface
		virtual const FNodeType* GetType() const { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeColorFromScalars() = default;

	private:

		static UE_API FNodeType StaticType;

	};


}

#undef UE_API
