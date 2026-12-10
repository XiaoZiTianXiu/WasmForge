// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuT/NodeSkeletalMesh.h"

#include "MuR/Operations.h"
#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/Node.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{
	/** Node that remaps the texture coordinates channels of a skeletal mesh. */
	class NodeSkeletalMeshRemapUVs : public NodeSkeletalMesh
	{
	public:

		Ptr<NodeSkeletalMesh> Source;

		/** Source texture coordinates channel of every target channel, or MUTABLE_REMAP_UVS_NONE to set it to zero. */
		int8 UVSources[MUTABLE_MAX_UV_CHANNELS] = { 0, 1, 2, 3 };

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		virtual ~NodeSkeletalMeshRemapUVs() override = default;

	private:

		static UE_API FNodeType StaticType;

	};
}


#undef UE_API
