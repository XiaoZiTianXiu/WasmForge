// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "MLDeformerGeomCacheEditorModel.h"

class UNeuralNetwork;
class UVertexDeltaModel;
class UNNEModelData;

namespace UE::VertexDeltaModel
{
	using namespace UE::MLDeformer;

	/** 
	 * The editor model for a UVertexDeltaModel.
	 */
	class VERTEXDELTAMODELEDITOR_API FVertexDeltaEditorModel 
		: public UE::MLDeformer::FMLDeformerGeomCacheEditorModel
	{
	public:
		// We need to implement this static MakeInstance method.
		static FMLDeformerEditorModel* MakeInstance();

		// FGCObject overrides.
		virtual FString GetReferencerName() const override	{ return TEXT("FVertexDeltaEditorModel"); }
		// ~END FGCObject overrides.
	
		// FMLDeformerEditorModel overrides.
		virtual ETrainingResult Train() override;
		virtual bool LoadTrainedNetwork() const override;
		virtual FString GetHeatMapDeformerGraphPath() const override;
		// ~END FMLDeformerEditorModel overrides.

		TObjectPtr<UNNEModelData> LoadNeuralNetworkFromOnnx(const FString& Filename) const;
		UVertexDeltaModel* GetVertexDeltaModel() const;
	};
}	// namespace UE::VertexDeltaModel
