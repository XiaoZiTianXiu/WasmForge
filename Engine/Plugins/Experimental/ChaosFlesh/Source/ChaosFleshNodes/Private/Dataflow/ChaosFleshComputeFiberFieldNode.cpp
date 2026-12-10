// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/ChaosFleshComputeFiberFieldNode.h"

#include "Chaos/Math/Poisson.h"
#include "ChaosFlesh/ChaosFlesh.h"
#include "ChaosFlesh/TetAndSurfaceBindings.h"
#include "ChaosFlesh/TetrahedralCollection.h"
#include "GeometryCollection/Facades/CollectionMeshFacade.h"
#include "GeometryCollection/Facades/CollectionMuscleActivationFacade.h"
#include "GeometryCollection/Facades/CollectionTetrahedralBindingsFacade.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChaosFleshComputeFiberFieldNode)

#define LOCTEXT_NAMESPACE "DataflowGraphEditor"

void FComputeFiberFieldNode::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	if (Out->IsA(&Collection))
	{
		//
		// Gather inputs
		//
		FManagedArrayCollection InCollection = GetValue(Context, &Collection);
		if (!IsConnected(&OriginIndices) || !IsConnected(&InsertionIndices))
		{
			const FText ErrorMessage = LOCTEXT("IndicesNotConnected", "OriginIndices/InsertionIndices is not connected.");
			Context.Error(ErrorMessage, this, Out);
			SetValue(Context, MoveTemp(InCollection), &Collection);
			return;
		}
		TArray<int32> InOriginIndices = GetValue(Context, &OriginIndices);
		TArray<int32> InInsertionIndices = GetValue(Context, &InsertionIndices);

		// Tetrahedra
		const TManagedArray<FIntVector4>* Elements = InCollection.FindAttributeTyped<FIntVector4>(
			FTetrahedralCollection::TetrahedronAttribute, FTetrahedralCollection::TetrahedralGroup);
		if (!Elements)
		{
			const FText ErrorMessage = FText::Format(
				LOCTEXT("MissingElements", "ComputeFiberFieldNode: Failed to find geometry collection attr '{0}' in group '{1}'"),
				FText::FromName(FTetrahedralCollection::TetrahedronAttribute),
				FText::FromName(FTetrahedralCollection::TetrahedralGroup)
			);
			Context.Error(ErrorMessage, this, Out);
			SetValue(Context, MoveTemp(InCollection), &Collection);
			return;
		}

		// Vertices
		TManagedArray<FVector3f>* Vertex = InCollection.FindAttribute<FVector3f>("Vertex", "Vertices");
		if (!Vertex)
		{
			const FText ErrorMessage = LOCTEXT("NoVertexAttr", "Failed to find geometry collection attr 'Vertex' in group 'Vertices'");
			Context.Error(ErrorMessage, this, Out);
			SetValue(Context, MoveTemp(InCollection), &Collection);
			return;
		}

		// Incident elements
		TManagedArray<TArray<int32>>* IncidentElements = InCollection.FindAttribute<TArray<int32>>(
			FTetrahedralCollection::IncidentElementsAttribute, FGeometryCollection::VerticesGroup);
		if (!IncidentElements)
		{
			const FText ErrorMessage = FText::Format(
				LOCTEXT("MissingIncidentElements", "Failed to find geometry collection attr '{0}' in group '{1}'"),
				FText::FromName(FTetrahedralCollection::IncidentElementsAttribute),
				FText::FromName(FTetrahedralCollection::VerticesGroup)
			); 
			Context.Error(ErrorMessage, this, Out);
			SetValue(Context, MoveTemp(InCollection), &Collection);
			return;
		}
		TManagedArray<TArray<int32>>* IncidentElementsLocalIndex = InCollection.FindAttribute<TArray<int32>>(
			FTetrahedralCollection::IncidentElementsLocalIndexAttribute, FGeometryCollection::VerticesGroup);
		if (!IncidentElementsLocalIndex)
		{
			const FText ErrorMessage = FText::Format(
				LOCTEXT("MissingIncidentElementsIndex", "Failed to find geometry collection attr '{0}' in group '{1}'"),
				FText::FromName(FTetrahedralCollection::IncidentElementsLocalIndexAttribute),
				FText::FromName(FTetrahedralCollection::VerticesGroup)
			);
			Context.Error(ErrorMessage, this, Out);
			SetValue(Context, MoveTemp(InCollection), &Collection);
			return;
		}

		//
		// Pull Origin & Insertion data out of the geometry collection.  We may want other ways of specifying
		// these via an input on the node...
		//

		// Origin & Insertion
		const TManagedArray<int32>* Origin = nullptr;
		const TManagedArray<int32>* Insertion = nullptr;
		if (InOriginIndices.IsEmpty() || InInsertionIndices.IsEmpty())
		{
			// Origin & Insertion group
			if (OriginInsertionGroupName.IsEmpty())
			{
				const FText ErrorMessage = LOCTEXT("OriginNameEmpty", "Attr 'OriginInsertionGroupName' cannot be empty.");
				Context.Error(ErrorMessage, this, Out);
				SetValue(Context, MoveTemp(InCollection), &Collection);
				return;
			}

			// Origin vertices
			if (InOriginIndices.IsEmpty())
			{
				if (OriginVertexFieldName.IsEmpty())
				{
					const FText ErrorMessage = LOCTEXT("OriginVertexNameEmpty", "Attr 'OriginVertexFieldName' cannot be empty.");
					Context.Error(ErrorMessage, this, Out);
					SetValue(Context, MoveTemp(InCollection), &Collection);
					return;
				}
				Origin = InCollection.FindAttribute<int32>(FName(OriginVertexFieldName), FName(OriginInsertionGroupName));
				if (!Origin)
				{
					const FText ErrorMessage = FText::Format(
						LOCTEXT("MissingIncidentElementsIndex", "Failed to find geometry collection attr '{0}' in group '{1}'"),
						FText::FromString(OriginVertexFieldName),
						FText::FromString(OriginInsertionGroupName)
					);
					Context.Error(ErrorMessage, this, Out);
					SetValue(Context, MoveTemp(InCollection), &Collection);
					return;
				}
				else
				{
					InOriginIndices = Origin->GetConstArray();
				}
			}

			// Insertion vertices
			if (InInsertionIndices.IsEmpty())
			{
				if (InsertionVertexFieldName.IsEmpty())
				{
					const FText ErrorMessage = LOCTEXT("InsertionVertexNameEmpty", "Attr 'InsertionVertexFieldName' cannot be empty.");
					Context.Error(ErrorMessage, this, Out);
					SetValue(Context, MoveTemp(InCollection), &Collection);
					return;
				}
				Insertion = InCollection.FindAttribute<int32>(FName(InsertionVertexFieldName), FName(OriginInsertionGroupName));
				if (!Insertion)
				{
					const FText ErrorMessage = FText::Format(
						LOCTEXT("InsertionNameEmpty", "Failed to find geometry collection attr '{0}' in group '{1}'"),
						FText::FromString(InsertionVertexFieldName),
						FText::FromString(OriginInsertionGroupName)
					);
					Context.Error(ErrorMessage, this, Out);
					SetValue(Context, MoveTemp(InCollection), &Collection);
					return;
				}
				else
				{
					InInsertionIndices = Insertion->GetConstArray();
				}
			}
		}

		// Only solve for fiber field on muscle geometries
		TSet<int32> MuscleGeometries;
		GeometryCollection::Facades::FCollectionMeshFacade MeshFacade(InCollection);
		TArray<int32> GeometryIndex = MeshFacade.GetGeometryGroupIndexArray();
		for (int32 OriginIdx : InOriginIndices)
		{
			// Verify origins
			if (!Vertex->IsValidIndex(OriginIdx))
			{
				const FText ErrorMessage = FText::Format(
					LOCTEXT("InvalidOriginVertexIndex", "OriginIdx {0} is not a valid vertex index for vertex group size {1}"),
					FText::AsNumber(OriginIdx),
					FText::AsNumber(Vertex->Num())
				);
				Context.Error(ErrorMessage, this, Out);
				SetValue(Context, MoveTemp(InCollection), &Collection);
				return;
			}
			if (GeometryIndex.IsValidIndex(OriginIdx))
			{
				MuscleGeometries.Add(GeometryIndex[OriginIdx]);
			}
		}
		for (int32 InsertionIdx : InInsertionIndices)
		{
			// Verify insertions
			if (!Vertex->IsValidIndex(InsertionIdx))
			{
				const FText ErrorMessage = FText::Format(
					LOCTEXT("InvalidInsertionVertexIndex", "InsertionIdx {0} is not a valid vertex index for vertex group size {1}"),
					FText::AsNumber(InsertionIdx),
					FText::AsNumber(Vertex->Num())
					);
				Context.Error(ErrorMessage, this, Out);
				SetValue(Context, MoveTemp(InCollection), &Collection);
				return;
			}
			if (GeometryIndex.IsValidIndex(InsertionIdx))
			{
				MuscleGeometries.Add(GeometryIndex[InsertionIdx]);
			}
		}
		TArray<int32> MuscleElementIndices;
		TArray<FIntVector4> MuscleElements;

		TManagedArray<int32>* TetrahedronStart = InCollection.FindAttribute<int32>(
			FTetrahedralCollection::TetrahedronStartAttribute, FTetrahedralCollection::GeometryGroup);
		TManagedArray<int32>* TetrahedronCount = InCollection.FindAttribute<int32>(
			FTetrahedralCollection::TetrahedronCountAttribute, FTetrahedralCollection::GeometryGroup);
		TArray<TArray<int32>> MuscleConstraints;
		if (TetrahedronStart && TetrahedronCount)
		{
			for (int32 GeometryIdx : MuscleGeometries)
			{
				if (TetrahedronStart->IsValidIndex(GeometryIdx))
				{
					for (int32 ElemIdx = (*TetrahedronStart)[GeometryIdx]; ElemIdx < (*TetrahedronStart)[GeometryIdx] + (*TetrahedronCount)[GeometryIdx]; ++ElemIdx)
					{
						MuscleElementIndices.Add(ElemIdx);
						MuscleElements.Add((*Elements)[ElemIdx]);
					}
				}
			}
		}
		MuscleConstraints.SetNum(MuscleElements.Num());
		for (int32 LocalIdx = 0; LocalIdx < MuscleElements.Num(); ++LocalIdx)
		{
			for (int32 Index = 0; Index < 4; ++Index)
			{
				MuscleConstraints[LocalIdx].Add(MuscleElements[LocalIdx][Index]);
			}
		}
		TArray<TArray<int32>> MuscleIncidentElementsLocalIndex;
		TArray<TArray<int32>> MuscleIncidentElements = Chaos::Utilities::ComputeIncidentElements(MuscleConstraints, &MuscleIncidentElementsLocalIndex);

		//
		// Do the thing
		//
		TArray<FVector3f> MuscleFiberDirs;
		TArray<float> MuscleAttachmentScalarFieldTArray; //continuous field where origin = 1, insertion = 2, othernodes = 0
		Chaos::ComputeFiberField<float>(
			MuscleElements,
			Vertex->GetConstArray(),
			MuscleIncidentElements,
			MuscleIncidentElementsLocalIndex,
			InOriginIndices,
			InInsertionIndices,
			MuscleFiberDirs,
			MuscleAttachmentScalarFieldTArray,
			MaxIterations,
			Tolerance);

		//
		// Set output(s)
		//

		TManagedArray<FVector3f>& FiberDirections =
			InCollection.AddAttribute<FVector3f>("FiberDirection", FTetrahedralCollection::TetrahedralGroup);
		FiberDirections.Fill(FVector3f(0, 0, 0));
		for (int32 LocalIdx = 0; LocalIdx < MuscleElements.Num(); ++LocalIdx)
		{
			FiberDirections[MuscleElementIndices[LocalIdx]] = MuscleFiberDirs[LocalIdx];
		}

		if (bShowMuscleColor)
		{
			TManagedArray<FLinearColor>& Color =
				InCollection.AddAttribute<FLinearColor>("Color", FGeometryCollection::VerticesGroup);
			for (int32 Index = 0; Index < Color.Num(); ++Index)
			{
				const float Value = MuscleAttachmentScalarFieldTArray[Index];
				if (1 <= Value && Value <= 2) // 1 <= Value <= 2 if muscle with origin and insertion
				{
					Color[Index] = FLinearColor(FVector(Value - 1, 0, 2 - Value));
				}
			}
		}
		Out->SetValue(MoveTemp(InCollection), Context);
	}
}

TArray<int32>
FComputeFiberFieldNode::GetNonZeroIndices(const TArray<uint8>& Map) const
{
	int32 NumNonZero = 0;
	for (uint8 Value: Map)
	{
		if (Value)
		{
			NumNonZero++;
		}
	}
	TArray<int32> Indices; Indices.AddUninitialized(NumNonZero);
	int32 Idx = 0;
	for (int32 Index = 0; Index < Map.Num(); Index++)
	{
		if (Map[Index])
		{
			Indices[Idx++] = Index;
		}
	}
	return Indices;
}

// Resolves the origin/insertion vertex index arrays either from the node inputs or from named collection attributes.
// Returns false (after reporting an error/warning) if they cannot be resolved.
bool FComputeFiberStreamlineNode::ResolveOriginInsertionIndices(UE::Dataflow::FContext& Context, const FDataflowOutput* Out,
	const FManagedArrayCollection& InCollection, TArray<int32>& OutOrigin, TArray<int32>& OutInsertion) const
{
	OutOrigin = GetValue<TArray<int32>>(Context, &OriginIndices);
	OutInsertion = GetValue<TArray<int32>>(Context, &InsertionIndices);

	// Pull Origin & Insertion data out of the geometry collection when not provided directly via the inputs.
	const TManagedArray<int32>* Origin = nullptr;
	const TManagedArray<int32>* Insertion = nullptr;
	if (OutOrigin.IsEmpty() || OutInsertion.IsEmpty())
	{
		if (OriginInsertionGroupName.IsEmpty())
		{
			Context.Error(LOCTEXT("OriginInsertionGroupEmpty", "Attr 'OriginInsertionGroupName' cannot be empty."), this, Out);
			return false;
		}
		if (OutOrigin.IsEmpty())
		{
			if (OriginVertexFieldName.IsEmpty())
			{
				Context.Error(LOCTEXT("OriginVertexFieldEmpty", "Attr 'OriginVertexFieldName' cannot be empty."), this, Out);
				return false;
			}
			Origin = InCollection.FindAttribute<int32>(FName(OriginVertexFieldName), FName(OriginInsertionGroupName));
			if (!Origin)
			{
				const FText ErrorMessage = FText::Format(
					LOCTEXT("NullOrigin", "Failed to find geometry collection attr '{0}' in group '{1}'"),
					FText::FromString(OriginVertexFieldName),
					FText::FromString(OriginInsertionGroupName));
				Context.Error(ErrorMessage, this, Out);
				return false;
			}
		}
		if (OutInsertion.IsEmpty())
		{
			if (InsertionVertexFieldName.IsEmpty())
			{
				Context.Error(LOCTEXT("InsertionVertexFieldNameEmpty", "Attr 'InsertionVertexFieldName' cannot be empty."), this, Out);
				return false;
			}
			Insertion = InCollection.FindAttributeTyped<int32>(FName(InsertionVertexFieldName), FName(OriginInsertionGroupName));
			if (!Insertion)
			{
				const FText ErrorMessage = FText::Format(
					LOCTEXT("NullInsertion", "Failed to find geometry collection attr '{0}' in group '{1}'"),
					FText::FromString(InsertionVertexFieldName),
					FText::FromString(OriginInsertionGroupName));
				Context.Error(ErrorMessage, this, Out);
				return false;
			}
		}
	}

	if (Origin)
	{
		OutOrigin = Origin->GetConstArray();
	}
	if (Insertion)
	{
		OutInsertion = Insertion->GetConstArray();
	}
	if (OutOrigin.Num() == 0 || OutInsertion.Num() == 0)
	{
		Context.Warning(LOCTEXT("ZeroIndices", "Origin or Insertion array empty, no fiber to compute"), this, Out);
		return false;
	}
	return true;
}

void FComputeFiberStreamlineNode::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	if (Out->IsA(&Collection))
	{
		// Build the fiber streamlines and persist them (plus their tetrahedral bindings) into the output collection.
		FManagedArrayCollection InCollection = GetValue<FManagedArrayCollection>(Context, &Collection);
		TArray<int32> InOriginIndices, InInsertionIndices;
		if (!ResolveOriginInsertionIndices(Context, Out, InCollection, InOriginIndices, InInsertionIndices))
		{
			SetValue(Context, MoveTemp(InCollection), &Collection);
			return;
		}

		GeometryCollection::Facades::FMuscleActivationFacade MuscleActivation(InCollection);
		MuscleActivation.BuildStreamlines(InOriginIndices, InInsertionIndices, NumLinesMultiplier, MaxStreamlineIterations, MaxPointsPerLine);

		// Embed each rest-space streamline point in the tetrahedral simulation mesh so it can be re-evaluated against the deformed pose at runtime.
		const TManagedArray<FVector3f>* SimVertex = InCollection.FindAttribute<FVector3f>("Vertex", FGeometryCollection::VerticesGroup);
		const TManagedArray<FIntVector4>* Tetrahedron = InCollection.FindAttribute<FIntVector4>("Tetrahedron", "Tetrahedral");
		const TArray<FVector3f> StreamlinePoints = MuscleActivation.GetAllStreamlinePoints();
		if (SimVertex && Tetrahedron && StreamlinePoints.Num() > 0)
		{
			ChaosFlesh::FTetSurfaceBindingsParams BindParams;
			BindParams.SimVertices = SimVertex->GetConstArray();
			BindParams.Tetrahedra = Tetrahedron->GetConstArray();
			BindParams.RenderVertices = StreamlinePoints;
			BindParams.bDoSurfaceProjection = false; // Streamline points lie inside the tet mesh; no surface fallback needed.
			BindParams.bDoOrphanReparenting = true;

			ChaosFlesh::FTetSurfaceBindingsResult BindResult;
			ChaosFlesh::GenerateTetAndSurfaceBindings(BindParams, BindResult);

			GeometryCollection::Facades::FTetrahedralBindings TetBindings(InCollection);
			TetBindings.DefineSchema();
			const FName& MuscleStreamlineMeshId = GeometryCollection::Facades::FMuscleActivationFacade::StreamlineBindingsMeshId;
			if (TetBindings.ContainsBindingsGroup(/*TetMeshIdx = */ 0, MuscleStreamlineMeshId, /*LOD = */ 0))
			{
				// Make re-authoring idempotent.
				TetBindings.RemoveBindingsGroup(/*TetMeshIdx = */ 0, MuscleStreamlineMeshId, /*LOD = */ 0);
			}
			TetBindings.AddBindingsGroup(/*TetMeshIdx = */ 0, MuscleStreamlineMeshId, /*LOD = */ 0);
			TetBindings.SetBindingsData(BindResult.Parents, BindResult.Weights, BindResult.Offsets, BindResult.Masks);

			if (BindResult.NumOrphans > 0)
			{
				Context.Warning(FText::Format(LOCTEXT("StreamlineOrphans", "{0} streamline points could not be bound to a tetrahedron."), BindResult.NumOrphans), this, Out);
			}
		}

		SetValue(Context, MoveTemp(InCollection), &Collection);
	}
	else if (Out->IsA(&VectorField))
	{
		// Visualization output: rebuild the streamlines locally and emit them as a vector field.
		const FManagedArrayCollection& InCollection = GetValue<FManagedArrayCollection>(Context, &Collection);
		FFieldCollection OutVectorField;
		TArray<int32> InOriginIndices, InInsertionIndices;
		if (!ResolveOriginInsertionIndices(Context, Out, InCollection, InOriginIndices, InInsertionIndices))
		{
			SetValue(Context, MoveTemp(OutVectorField), &VectorField);
			return;
		}

		GeometryCollection::Facades::FMuscleActivationFacade MuscleActivation(InCollection);
		const TArray<GeometryCollection::Facades::FMuscleStreamlineData> Streamlines =
			MuscleActivation.BuildStreamlines(InOriginIndices, InInsertionIndices, NumLinesMultiplier, MaxStreamlineIterations, MaxPointsPerLine);

		for (const GeometryCollection::Facades::FMuscleStreamlineData& Streamline : Streamlines)
		{
			for (int32 k = 1; k < Streamline.Points.Num(); ++k)
			{
				OutVectorField.AddVectorToField(Streamline.Points[k - 1], Streamline.Points[k]);
			}
		}

		SetValue(Context, MoveTemp(OutVectorField), &VectorField);
	}
}

#undef LOCTEXT_NAMESPACE
