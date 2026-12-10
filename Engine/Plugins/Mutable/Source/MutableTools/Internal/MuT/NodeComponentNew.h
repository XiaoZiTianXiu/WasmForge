// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuT/NodeComponent.h"

#include "MuR/ComponentId.h"
#include "MuR/Ptr.h"
#include "MuT/NodeSkeletalMeshObject.h"
#include "MuT/NodeAnimClass.h"
#include "MuT/Node.h"
#include "MuT/NodeMaterial.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{

	class NodeComponentNew : public NodeComponent
	{
	public:

		/** Externally managed id assigned to this component. */
		FComponentId Id = INDEX_NONE;

		Ptr<NodeMaterial> OverlayMaterial;

		Ptr<NodeSkeletalMeshObject> SkeletalMeshObject;

		Ptr<NodeAnimClass> AnimClass;

		/** Overrides the Post Process Anim Blueprint of the skeletal mesh. */
		Ptr<NodeAnimClass> PostProcessAnimClass;

		/** Map where the key is the target Material slot and the value the replacement material to be used in the target material slot*/
		TMap<const FName, Ptr<NodeMaterial>> OverrideMaterials;
		
		/** Map where the key is the target Material slot and the value the material to be rendered on top in the target material slot*/
		TMap<const FName, Ptr<NodeMaterial>> OverlayMaterials;
		
		//-----------------------------------------------------------------------------------------
        // Node interface
		//-----------------------------------------------------------------------------------------		

		virtual const FNodeType* GetType() const override { return GetStaticType(); }
		static const FNodeType* GetStaticType() { return &StaticType; }

		//-----------------------------------------------------------------------------------------
		// NodeComponent interface
		//-----------------------------------------------------------------------------------------		
		virtual const class NodeComponentNew* GetParentComponentNew() const override { return this;  }

		//-----------------------------------------------------------------------------------------
        // Own interface
		//-----------------------------------------------------------------------------------------

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeComponentNew() = default;

	private:

		static UE_API FNodeType StaticType;
		
	};

}

#undef UE_API
