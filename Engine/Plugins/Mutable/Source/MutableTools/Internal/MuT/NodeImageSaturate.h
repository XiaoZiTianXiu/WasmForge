// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/Node.h"
#include "MuT/NodeImage.h"
#include "MuT/NodeScalar.h"

#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{

	/** Change the saturation of an image.This node can be used to increase the saturation with a
	* factor bigger than 1, or to decrease it or desaturate it completely with a factor smaller
	* than 1 or 0.
	*/
	class NodeImageSaturate : public NodeImage
	{
	public:

		Ptr<NodeImage> Source;

		Ptr<NodeScalar> Factor;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeImageSaturate() = default;

	private:

		static UE_API FNodeType StaticType;

	};

}

#undef UE_API
