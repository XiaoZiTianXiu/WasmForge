// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/PassthroughObject.h"
#include "MuT/Node.h"
#include "MuT/NodeImageObject.h"

#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{

	/** Engine texture referenced by its passthrough id. It is loaded at runtime and handed over untouched. */
	class NodeImageObjectReference : public NodeImageObject
	{
	public:
		PASSTHROUGH_ID ObjectId = PASSTHROUGH_ID_INVALID;

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:
		/** Forbidden. Manage with the Ptr<> template. */
		virtual ~NodeImageObjectReference() override = default;

	private:
		static UE_API FNodeType StaticType;
	};
}

#undef UE_API
