// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuR/Types.h"
#include "MuT/NodeSkeletalMeshObject.h"
#include "MuT/Node.h"
#include "MuR/PassthroughObject.h"


#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{
	// TODO GMT Hack. This node should not exist.
	class NodeSkeletalMeshObjectCast : public NodeSkeletalMeshObject
	{
	public:

		Ptr<NodeSkeletalMeshObject> Object;

		// Node interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		inline ~NodeSkeletalMeshObjectCast() = default;

	private:

		static UE_API FNodeType StaticType;

	};
}

#undef UE_API
	
