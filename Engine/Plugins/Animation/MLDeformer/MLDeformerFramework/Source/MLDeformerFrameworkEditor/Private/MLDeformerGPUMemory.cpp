// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MLDeformerScriptingSubsystem.h"

#include "Components/ExternalMorphSet.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Set.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "MLDeformerAsset.h"
#include "MLDeformerModel.h"
#include "MLDeformerMorphModel.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphResources.h"
#include "Rendering/MorphTargetVertexInfoBuffers.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "RenderingThread.h"
#include "RHIResources.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "SkeletalMeshDeformerHelpers.h"
#include "SkeletalRenderPublic.h"

FString UMLDeformerScriptingSubsystem::GetGPUMemoryStats(UMLDeformerAsset* Asset, USkeletalMeshComponent* Component)
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	UMLDeformerModel* Model = Asset ? Asset->GetModel() : nullptr;
	if (!Asset || !Model)
	{
		Result->SetBoolField(TEXT("success"), false);
		Result->SetStringField(TEXT("error"), TEXT("An asset with an active model is required."));
	}
	else
	{
		Result->SetBoolField(TEXT("success"), true);
		Result->SetStringField(TEXT("asset"), Asset->GetPathName());
		Result->SetStringField(TEXT("unit"), TEXT("bytes"));
		Result->SetStringField(TEXT("measurement"), TEXT("Logical RHI buffer sizes, not physical VRAM residency or allocator overhead"));
		Result->SetStringField(TEXT("scope"), TEXT("Asset vertex map and all external morph LODs. Optional component current position, tangent and color outputs. Excludes skeletal mesh, previous-frame outputs, skin cache and graph scratch resources."));
		Result->SetStringField(TEXT("ownership"), TEXT("Asset buffers are shared across instances. Sum each asset once, then add component outputs separately."));
		const UMLDeformerMorphModel* MorphModel = Cast<UMLDeformerMorphModel>(Model);
		TArray<TSharedPtr<FExternalMorphSet>> MorphSets;
		if (MorphModel)
		{
			MorphSets.Reserve(MorphModel->GetNumLODs());
			for (int32 LODIndex = 0; LODIndex < MorphModel->GetNumLODs(); ++LODIndex)
			{
				MorphSets.Add(MorphModel->GetMorphTargetSet(LODIndex));
			}
		}
		const UE::MLDeformer::FVertexMapBuffer* VertexMap = &Model->GetVertexMapBuffer();
		FSkeletalMeshObject* MeshObject = Component ? Component->MeshObject : nullptr;
		const int32 ComponentLOD = Component ? Component->GetPredictedLODLevel() : INDEX_NONE;
		const bool bReadComponent = Component && MeshObject && ComponentLOD >= 0 && Component->GetSkeletalMeshRenderData() && Component->GetSkeletalMeshRenderData()->LODRenderData.IsValidIndex(ComponentLOD);
		Result->SetBoolField(TEXT("component_available"), bReadComponent);
		if (Component)
		{
			Result->SetStringField(TEXT("component"), Component->GetPathName());
			Result->SetNumberField(TEXT("component_lod"), ComponentLOD);
		}
		ENQUEUE_RENDER_COMMAND(ReadMLDeformerMemory)(
			[Result, VertexMap, MorphSets = MoveTemp(MorphSets), MeshObject, ComponentLOD, bReadComponent](FRHICommandListImmediate& RHICmdList)
			{
				TSet<FRHIBuffer*> CountedBuffers;
				CountedBuffers.Reserve(MorphSets.Num() + 4);
				const auto CountBuffer = [&CountedBuffers](FRHIBuffer* Buffer) -> uint64
				{
					if (!Buffer || CountedBuffers.Contains(Buffer))
					{
						return 0;
					}
					CountedBuffers.Add(Buffer);
					return Buffer->GetSize();
				};
				const uint64 VertexMapBytes = CountBuffer(VertexMap->VertexBufferRHI.GetReference());
				uint64 MorphBytes = 0;
				bool bAllMorphBuffersReady = true;
				TArray<TSharedPtr<FJsonValue>> LODs;
				LODs.Reserve(MorphSets.Num());
				for (int32 LODIndex = 0; LODIndex < MorphSets.Num(); ++LODIndex)
				{
					TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
					Entry->SetNumberField(TEXT("lod"), LODIndex);
					const TSharedPtr<FExternalMorphSet>& MorphSet = MorphSets[LODIndex];
					const FRHIBuffer* Buffer = MorphSet ? MorphSet->MorphBuffers.MorphDataBuffer.GetReference() : nullptr;
					const uint64 Bytes = MorphSet ? CountBuffer(MorphSet->MorphBuffers.MorphDataBuffer.GetReference()) : 0;
					const bool bReady = Buffer != nullptr;
					bAllMorphBuffersReady &= bReady;
					MorphBytes += Bytes;
					Entry->SetBoolField(TEXT("initialized"), bReady);
					Entry->SetNumberField(TEXT("allocated_bytes"), Buffer ? static_cast<double>(Buffer->GetSize()) : 0.0);
					Entry->SetNumberField(TEXT("unique_allocated_bytes"), static_cast<double>(Bytes));
					Entry->SetNumberField(TEXT("cpu_payload_bytes"), MorphSet ? static_cast<double>(MorphSet->MorphBuffers.GetMorphDataSizeInBytes()) : 0.0);
					if (MorphSet)
					{
						Entry->SetNumberField(TEXT("position_precision"), MorphSet->MorphBuffers.GetPositionPrecision());
						Entry->SetNumberField(TEXT("tangent_z_precision"), MorphSet->MorphBuffers.GetTangentZPrecision());
					}
					LODs.Add(MakeShared<FJsonValueObject>(Entry));
				}
				Result->SetArrayField(TEXT("external_morph_lods"), LODs);
				Result->SetBoolField(TEXT("all_external_morph_buffers_initialized"), bAllMorphBuffersReady);
				Result->SetBoolField(TEXT("vertex_map_initialized"), VertexMap->VertexBufferRHI.IsValid());
				Result->SetNumberField(TEXT("vertex_map_bytes"), static_cast<double>(VertexMapBytes));
				Result->SetNumberField(TEXT("external_morph_bytes"), static_cast<double>(MorphBytes));
				Result->SetNumberField(TEXT("asset_shared_bytes"), static_cast<double>(VertexMapBytes + MorphBytes));
				uint64 OutputBytes = 0;
				if (bReadComponent && MeshObject)
				{
					FRDGBuilder GraphBuilder(RHICmdList);
					FRDGBuffer* Buffers[] =
					{
						FSkeletalMeshDeformerHelpers::GetAllocatedPositionBuffer(GraphBuilder, MeshObject, ComponentLOD),
						FSkeletalMeshDeformerHelpers::GetAllocatedTangentBuffer(GraphBuilder, MeshObject, ComponentLOD),
						FSkeletalMeshDeformerHelpers::GetAllocatedColorBuffer(GraphBuilder, MeshObject, ComponentLOD)
					};
					const TCHAR* Names[] = { TEXT("position_output_bytes"), TEXT("tangent_output_bytes"), TEXT("color_output_bytes") };
					for (int32 BufferIndex = 0; BufferIndex < UE_ARRAY_COUNT(Buffers); ++BufferIndex)
					{
						FRDGBuffer* Buffer = Buffers[BufferIndex];
						const uint64 Bytes = Buffer ? CountBuffer(Buffer->GetRHIUnchecked()) : 0;
						OutputBytes += Bytes;
						Result->SetNumberField(Names[BufferIndex], static_cast<double>(Bytes));
					}
					GraphBuilder.Execute();
				}
				Result->SetNumberField(TEXT("component_current_output_bytes"), static_cast<double>(OutputBytes));
				Result->SetNumberField(TEXT("total_known_buffer_bytes"), static_cast<double>(VertexMapBytes + MorphBytes + OutputBytes));
			});
		FlushRenderingCommands();
	}
	FString Output;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Output);
	FJsonSerializer::Serialize(Result, Writer);
	return Output;
}
