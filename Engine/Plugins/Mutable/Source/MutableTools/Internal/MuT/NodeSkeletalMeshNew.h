// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NodeAnimClass.h"
#include "NodeMaterial.h"
#include "NodeScalar.h"
#include "NodeSkeletalMesh.h"
#include "MuR/Ptr.h"
#include "MuT/Node.h"
#include "MuT/NodeLOD.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{
	class NodeSkeletalMeshNew : public NodeSkeletalMesh
	{
	public:
		
		Ptr<NodeMaterial> OverlayMaterial;
		Ptr<NodeScalar> OverlayMaterialMaxDrawDistance;
		
		/** Post Process Anim Blueprint of the resulting skeletal mesh. */
		Ptr<NodeAnimClass> PostProcessAnimClass;

		TArray<Ptr<NodeLOD>> LODs;

		// Node interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }
	
	protected:
		virtual ~NodeSkeletalMeshNew() override {}

	private:
		static UE_API FNodeType StaticType;
	};
}


#undef UE_API

