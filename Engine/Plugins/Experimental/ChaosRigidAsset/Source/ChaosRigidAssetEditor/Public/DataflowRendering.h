// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Dataflow/DataflowRenderingFactory.h"

namespace UE::Chaos::RigidAsset
{
	class FAggregateGeometryGeomRenderCallbacks : public UE::Dataflow::FRenderingFactory::ICallbackInterface
	{
	public:

		static UE::Dataflow::FRenderKey StaticGetRenderKey();

		UE::Dataflow::FRenderKey GetRenderKey() const override;
		bool CanRender(const UE::Dataflow::IDataflowConstructionViewMode& ViewMode) const override;
		void Render(GeometryCollection::Facades::FRenderingFacade& RenderingFacade, const UE::Dataflow::FGraphRenderingState& State) override;

	};

	class FBoneSelectionRenderCallbacks : public UE::Dataflow::FRenderingFactory::ICallbackInterface
	{
	public:

		static UE::Dataflow::FRenderKey StaticGetRenderKey();

		UE::Dataflow::FRenderKey GetRenderKey() const override;
		bool CanRender(const UE::Dataflow::IDataflowConstructionViewMode& ViewMode) const override;
		void Render(GeometryCollection::Facades::FRenderingFacade& RenderingFacade, const UE::Dataflow::FGraphRenderingState& State) override;
	};

	class FPhysAssetStateRenderCallbacks : public UE::Dataflow::FRenderingFactory::ICallbackInterface
	{
	public:

		static UE::Dataflow::FRenderKey StaticGetRenderKey();

		UE::Dataflow::FRenderKey GetRenderKey() const override;
		bool CanRender(const UE::Dataflow::IDataflowConstructionViewMode& ViewMode) const override;
		void Render(GeometryCollection::Facades::FRenderingFacade& RenderingFacade, const UE::Dataflow::FGraphRenderingState& State) override;
	};
}
