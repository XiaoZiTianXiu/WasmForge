// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuT/NodeImage.h"
#include "MuT/NodeImageObject.h"

#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{

	/** Uses an image object where an image is expected. The engine texture is handed over untouched, its pixel data is not read. */
	class NodeImageToMutable : public NodeImage
	{
	public:
		Ptr<NodeImageObject> Object;

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:
		/** Forbidden. Manage with the Ptr<> template. */
		virtual ~NodeImageToMutable() override = default;

	private:
		static UE_API FNodeType StaticType;
	};
}

#undef UE_API
