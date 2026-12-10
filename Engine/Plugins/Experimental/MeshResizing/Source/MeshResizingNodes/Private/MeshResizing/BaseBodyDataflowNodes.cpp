// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MeshResizing/BaseBodyDataflowNodes.h"
#include "MeshResizing/BaseBodyTools.h"
#include "Dataflow/DataflowCore.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshModel.h"
#include "MeshDescriptionToDynamicMesh.h"
#include "SkeletalMeshLODModelToDynamicMesh.h"
#include "SkeletalMeshLODRenderDataToDynamicMesh.h"
#include "UDynamicMesh.h"
#include "Dataflow/DataflowAnyTypeRegistry.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BaseBodyDataflowNodes)

namespace UE::MeshResizing
{
	void RegisterBaseBodyDataflowNodes()
	{
		DATAFLOW_NODE_REGISTER_CREATION_FACTORY(FGenerateResizableProxyDataflowNode);
		DATAFLOW_NODE_REGISTER_CREATION_FACTORY(FGenerateInterpolatedProxyDataflowNode);
	}
}

// -----------------------------------------------------------------------------------------------------------------------------------

void FGenerateResizableProxyDataflowNode::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	if (Out->IsA(&TargetProxyMesh))
	{
		if (TObjectPtr<UDynamicMesh> InSourceMesh = GetValue<TObjectPtr<UDynamicMesh>>(Context, &SourceMesh))
		{
			if (TObjectPtr<UDynamicMesh> InTargetMesh = GetValue<TObjectPtr<UDynamicMesh>>(Context, &TargetMesh))
			{
				const UE::Geometry::FDynamicMesh3& SourceDynMesh = InSourceMesh->GetMeshRef();
				const UE::Geometry::FDynamicMesh3& TargetDynMesh = InTargetMesh->GetMeshRef();

				TObjectPtr<UDynamicMesh> NewTargetMesh = NewObject<UDynamicMesh>();
				NewTargetMesh->Reset();
				UE::Geometry::FDynamicMesh3& NewTargetDynMesh = NewTargetMesh->GetMeshRef();

				if (UE::MeshResizing::FBaseBodyTools::GenerateResizableProxyFromVertexMappingData(SourceDynMesh, FName(*SourceMappingData), TargetDynMesh, FName(*TargetMappingData), NewTargetDynMesh))
				{
					SetValue(Context, NewTargetMesh, &TargetProxyMesh);
					return;
				}
			}
		}
		SetValue(Context, TObjectPtr<UDynamicMesh>(NewObject<UDynamicMesh>()), &TargetProxyMesh);
	}
	else if (Out->IsA(&SourceProxyMesh))
	{
		SafeForwardInput(Context, &SourceMesh, &SourceProxyMesh);
	}
	else if (Out->IsA(&ProxyMaterialArray))
	{
		SafeForwardInput(Context, &SourceMaterialArray, &ProxyMaterialArray);
	}
}

void FGenerateInterpolatedProxyDataflowNode::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	if (Out->IsA(&ProxyMesh))
	{
		if (BlendAlpha == 0.f)
		{
			SafeForwardInput(Context, &SourceMesh, &ProxyMesh);
		}
		else if (BlendAlpha == 1.f)
		{
			SafeForwardInput(Context, &TargetMesh, &ProxyMesh);
		}
		else
		{
			if (TObjectPtr<UDynamicMesh> InSourceMesh = GetValue<TObjectPtr<UDynamicMesh>>(Context, &SourceMesh))
			{
				if (TObjectPtr<UDynamicMesh> InTargetMesh = GetValue<TObjectPtr<UDynamicMesh>>(Context, &TargetMesh))
				{
					const UE::Geometry::FDynamicMesh3& SourceDynMesh = InSourceMesh->GetMeshRef();
					const UE::Geometry::FDynamicMesh3& TargetDynMesh = InTargetMesh->GetMeshRef();

					TObjectPtr<UDynamicMesh> NewTargetMesh = NewObject<UDynamicMesh>();
					NewTargetMesh->Reset();
					UE::Geometry::FDynamicMesh3& NewTargetDynMesh = NewTargetMesh->GetMeshRef();

					if (UE::MeshResizing::FBaseBodyTools::InterpolateResizableProxy(SourceDynMesh, TargetDynMesh, BlendAlpha, NewTargetDynMesh))
					{
						SetValue(Context, NewTargetMesh, &ProxyMesh);
						return;
					}
				}
			}
			SetValue(Context, TObjectPtr<UDynamicMesh>(NewObject<UDynamicMesh>()), &ProxyMesh);
		}
	}
	else if (Out->IsA(&ProxyMaterialArray))
	{
		SafeForwardInput(Context, &SourceMaterialArray, &ProxyMaterialArray);
	}
}