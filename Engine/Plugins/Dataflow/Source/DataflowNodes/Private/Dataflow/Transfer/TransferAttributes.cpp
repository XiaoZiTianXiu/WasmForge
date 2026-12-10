// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/Transfer/TransferAttributes.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/DynamicMeshAABBTree3.h"
#include "DynamicMesh/MeshNormals.h"
#include "Util/ProgressCancel.h"
#include "Async/ParallelFor.h"
#include "TransformTypes.h"
#include "Operations/InpaintVertexValues.h"
#include "Misc/ScopeExit.h"

using namespace UE::Geometry;

namespace UE::Transfer::Private 
{
	static FVector3f ToVector3f(const FVector3d& InVector)
	{
		return FVector3f(static_cast<float>(InVector.X), static_cast<float>(InVector.Y), static_cast<float>(InVector.Z));
	}

	struct FTaskContext
	{
		TArray<int32> ElementIDs;
	};

	static int32 PackMatchedFlags(const TArray<uint8>& InMatchedFlags, TBitArray<>& OutBitArray)
	{
		int32 NumMatched = 0;
		OutBitArray.Init(false, InMatchedFlags.Num());
		for (int32 Index = 0; Index < InMatchedFlags.Num(); ++Index)
		{
			if (InMatchedFlags[Index] != 0)
			{
				OutBitArray[Index] = true;
				++NumMatched;
			}
		}
		return NumMatched;
	}
}

FTransferAttributes::FTransferAttributes(const FDynamicMesh3* InSourceMesh, const FDynamicMeshAABBTree3* InSourceBVH)
	: SourceMesh(InSourceMesh)
	, SourceBVH(InSourceBVH)
	, InternalSourceBVH(SourceBVH ? nullptr : MakeUnique<FDynamicMeshAABBTree3>(SourceMesh))
{}

FTransferAttributes::~FTransferAttributes() 
{}

bool FTransferAttributes::Cancelled()
{
	return (Progress == nullptr) ? false : Progress->Cancelled();
}

EOperationValidationResult FTransferAttributes::Validate()
{	
	if (SourceMesh == nullptr) 
	{
		return EOperationValidationResult::Failed_UnknownReason;
	}

	if (SourceBVH == nullptr && InternalSourceBVH.IsValid() == false) 
	{
		return EOperationValidationResult::Failed_UnknownReason;
	}

	if (!SourceMesh->HasAttributes()) 
	{
		return EOperationValidationResult::Failed_UnknownReason;
	}

	if (VertexProxies.IsEmpty() && TriangleProxies.IsEmpty())
	{
		return EOperationValidationResult::Failed_UnknownReason;
	}
	
	return EOperationValidationResult::Ok;
}

namespace UE::Transfer::Private
{
	struct FGetOrCreateAttribute
	{
		FGetOrCreateAttribute(FDynamicMesh3& InDstMesh)
			: DstMesh( InDstMesh )
		{
			check(DstMesh.Attributes());
		}

		bool operator()(FSkinWeightsProxy& Proxy) const
		{
			return Proxy.GetOrCreateDestAttribute(DstMesh);
		}

		bool operator()(FMorphTargetProxy& Proxy) const
		{
			return Proxy.GetOrCreateDestAttribute(DstMesh);
		}
		
		bool operator()(FPolygroupProxy& Proxy) const
		{
			return Proxy.GetOrCreateDestAttribute(DstMesh);
		}

		bool operator()(FDefaultPolygroupProxy& Proxy) const
		{
			return Proxy.GetOrCreateDestAttribute(DstMesh);
		}
		
		bool operator()(FTriangleLabelProxy& Proxy) const
		{
			return Proxy.GetOrCreateDestAttribute(DstMesh);
		}
		
		FDynamicMesh3& DstMesh;
	};
}

bool FTransferAttributes::TransferAttributesToMesh(FDynamicMesh3& InOutTargetMesh)
{	
	using namespace Transfer::Private;
 
	if (Validate() != EOperationValidationResult::Ok) 
	{
		return false;
	}
 
	if (!InOutTargetMesh.HasAttributes())
	{
		InOutTargetMesh.EnableAttributes(); 
	}
 
	// If we need to compare normals, make sure both the target and the source meshes have per-vertex normals data
	TUniquePtr<FMeshNormals> InternalTargetMeshNormals;
	if (NormalThreshold >= 0)
	{
		if (!SourceMesh->HasVertexNormals() && !InternalSourceMeshNormals)
		{
			// only do this once for the source mesh in case of subsequent calls to the method
			InternalSourceMeshNormals = MakeUnique<FMeshNormals>(SourceMesh);
			InternalSourceMeshNormals->ComputeVertexNormals();
		}
 
		if (!InOutTargetMesh.HasVertexNormals())
		{
			InternalTargetMeshNormals = MakeUnique<FMeshNormals>(&InOutTargetMesh);
			InternalTargetMeshNormals->ComputeVertexNormals();
		}
	}
	
	// create destination attributes
	{
		FGetOrCreateAttribute GetOrCreateAttribute(InOutTargetMesh);
		for (FVertexProxy& Proxy: VertexProxies)
		{
			Visit(GetOrCreateAttribute, Proxy);
		}
		for (FTriangleProxy& Proxy: TriangleProxies)
		{
			Visit(GetOrCreateAttribute, Proxy);
		}
	}
 
	bool bSucceeded = false;
 
	if (TransferMethod == ETransferMethod::ClosestPointOnSurface)
	{
		bSucceeded = TransferUsingClosestPoint(InOutTargetMesh, InternalTargetMeshNormals);
	} 
	else if (TransferMethod == ETransferMethod::Inpaint)
	{
		bSucceeded = TransferUsingInpaint(InOutTargetMesh, InternalTargetMeshNormals);
	}
	else 
	{
		checkNoEntry(); // unsupported method
	}
 
	if (Cancelled() || !bSucceeded)
	{
		return false;
	}
		
	return true;
}

FClosestSample FTransferAttributes::GetClosestSample(const FVector3d& InPoint, const FVector3f& InNormal, TFunctionRef<FVector3f(const FClosestSample&)> GetSourceNormal) const
{	
	using namespace Transfer::Private;

	FClosestSample Sample;

	// Find the containing triangle and the barycentric coordinates of the closest point	
	if (FindClosestPointOnSourceSurface(InPoint, TargetToWorld, Sample.TriID, Sample.Bary))
	{
		if (SearchRadius < 0 && NormalThreshold < 0)
		{
			// If the radius and normals are ignored, simply interpolate the values and return the result
			return Sample;
		}
	
		bool bPassedRadiusCheck = true;
		if (SearchRadius >= 0)
		{
			const FVector3d MatchedPoint = SourceMesh->GetTriBaryPoint(Sample.TriID,  Sample.Bary[0],  Sample.Bary[1],  Sample.Bary[2]);
			bPassedRadiusCheck = (InPoint - MatchedPoint).Length() <= SearchRadius;
		}

		bool bPassedNormalsCheck = true;
		if (NormalThreshold >= 0)
		{
			const FVector3f MatchedNormal = GetSourceNormal(Sample);
			const FVector3f InNormalNormalized = Normalized(InNormal);
			const double NormalAngle = static_cast<double>(FMathf::ACos(FMath::Clamp(InNormalNormalized.Dot(MatchedNormal), -1.0f, 1.0f)));
			bPassedNormalsCheck = NormalAngle <= NormalThreshold;

			if (!bPassedNormalsCheck && LayeredMeshSupport)
			{
				// try again with a flipped normal
				bPassedNormalsCheck = (TMathUtil<double>::Pi - NormalAngle) <= NormalThreshold;
			}
		}
	
		if (!bPassedRadiusCheck || !bPassedNormalsCheck)
		{
			Sample.TriID = IndexConstants::InvalidID;
		}
	}
	
	return Sample;
}

FVector3f FTransferAttributes::SourceInterpolatedVertexNormal(const FClosestSample& Sample) const
{
	using namespace Transfer::Private;

	FVector3f Normal0 = FVector3f::UnitY(), Normal1 = FVector3f::UnitY(), Normal2 = FVector3f::UnitY();
	const bool bHasSourceNormals = SourceMesh->HasVertexNormals();
	if (ensure(bHasSourceNormals || InternalSourceMeshNormals.IsValid()))
	{
		const FIndex3i TriVertices = SourceMesh->GetTriangle(Sample.TriID);
		Normal0 = bHasSourceNormals ? SourceMesh->GetVertexNormal(TriVertices[0]) : ToVector3f(InternalSourceMeshNormals->GetNormals()[TriVertices[0]]);
		Normal1 = bHasSourceNormals ? SourceMesh->GetVertexNormal(TriVertices[1]) : ToVector3f(InternalSourceMeshNormals->GetNormals()[TriVertices[1]]);
		Normal2 = bHasSourceNormals ? SourceMesh->GetVertexNormal(TriVertices[2]) : ToVector3f(InternalSourceMeshNormals->GetNormals()[TriVertices[2]]);
	}

	const FVector3f BaryF = ToVector3f(Sample.Bary);
	return Normalized(BaryF[0] * Normal0 + BaryF[1] * Normal1 + BaryF[2] * Normal2);
}

FVector3f FTransferAttributes::SourceFaceNormal(const FClosestSample& Sample) const
{
	using namespace Transfer::Private;

	return ToVector3f(SourceMesh->GetTriNormal(Sample.TriID));
}

bool FTransferAttributes::FindClosestPointOnSourceSurface(const FVector3d& InPoint, const FTransformSRT3d& InToWorld, int32& NearTriID, FVector3d& Bary) const
{
	IMeshSpatial::FQueryOptions Options;
	double NearestDistSqr;
	
	const FVector3d WorldPoint = InToWorld.TransformPosition(InPoint);
	if (SourceBVH != nullptr) 
	{ 
		NearTriID = SourceBVH->FindNearestTriangle(WorldPoint, NearestDistSqr, Options);
	}
	else 
	{
		NearTriID = InternalSourceBVH->FindNearestTriangle(WorldPoint, NearestDistSqr, Options);
	}

	if (!ensure(NearTriID != IndexConstants::InvalidID))
	{
		return false;
	}

	const FDistPoint3Triangle3d Query = TMeshQueries<FDynamicMesh3>::TriangleDistance(*SourceMesh, NearTriID, WorldPoint);
	Bary = Query.TriangleBaryCoords;

	return true;
}

namespace UE::Transfer::Private
{
	struct FSample
	{
		int32 TriID; 
		FVector3d Bary;
	};
	
	struct FClosestTransfer
	{
		FClosestTransfer(const FDynamicMesh3& InSrcMesh, const int32 InElementID, const FClosestSample& InSample)
			: ElementID(InElementID)
			, Sample(InSample)
			, Triangle(InSample.TriID != IndexConstants::InvalidID ? InSrcMesh.GetTriangle(InSample.TriID) : FIndex3i::Invalid())
			, BaryWeights(ToVector3f(InSample.Bary))
		{
			ensure(InElementID != IndexConstants::InvalidID);
		}

		void operator()(const FSkinWeightsProxy& Proxy) const
		{
			Proxy.Transfer(ElementID, Triangle, BaryWeights);
		}

		void operator()(const FMorphTargetProxy& Proxy) const
		{
			Proxy.Transfer(ElementID, Triangle, BaryWeights);
		}

		void operator()(const FPolygroupProxy& Proxy) const
		{
			Proxy.Transfer(Sample.TriID, ElementID);
		}

		void operator()(FDefaultPolygroupProxy& Proxy) const
		{
			Proxy.Transfer(Sample.TriID, ElementID);
		}

		void operator()(const FTriangleLabelProxy& Proxy) const
		{
			Proxy.Transfer(Sample.TriID, ElementID);
		}
		
		const int32 ElementID = IndexConstants::InvalidID;
		const FClosestSample& Sample;
		const FIndex3i Triangle;
		const FVector3f BaryWeights;
	};
}

bool FTransferAttributes::TransferUsingClosestPoint(FDynamicMesh3& InOutTargetMesh, const TUniquePtr<FMeshNormals>& InTargetMeshNormals)
{
	if (!ensure(TransferMethod == ETransferMethod::ClosestPointOnSurface))
	{
		return false;
	}
	
	bool bSucceeded = true;
	
	if (!VertexProxies.IsEmpty())
	{
		// compute the transfer only for the subset of vertices if necessary  
		const bool bUseSubset = !TargetVerticesSubset.IsEmpty();
		const int32 NumVerticesToTransfer = bUseSubset ? TargetVerticesSubset.Num() : InOutTargetMesh.MaxVertexID();
		
		const int32 NumMatched = TransferVerticesUsingClosestPoint(InOutTargetMesh, InTargetMeshNormals);
			
		// If the caller requested to simply find the closest point for all vertices then the number of matched vertices
		// must be equal to the target mesh vertex count
		if (SearchRadius < 0 && NormalThreshold < 0)
		{
			bSucceeded &= NumMatched == NumVerticesToTransfer;
		}
	}
		
	if (!TriangleProxies.IsEmpty())
	{
		// compute the transfer only for the subset of triangles if necessary  
		const bool bUseSubset = !TargetTrianglesSubset.IsEmpty();
		const int32 NumTrianglesToTransfer = bUseSubset ? TargetTrianglesSubset.Num() : InOutTargetMesh.MaxTriangleID();
		
		const int32 NumMatched = TransferTrianglesUsingClosestPoint(InOutTargetMesh);
			
		// If the caller requested to simply find the closest point for all triangles then the number of matched triangles
		// must be equal to the target mesh triangle count
		if (SearchRadius < 0 && NormalThreshold < 0)
		{
			bSucceeded &= NumMatched == NumTrianglesToTransfer;
		}
	}
	
	return bSucceeded;
}

int32 FTransferAttributes::TransferVerticesUsingClosestPoint(FDynamicMesh3& InOutTargetMesh, const TUniquePtr<FMeshNormals>& InTargetMeshNormals)
{
	using namespace Transfer::Private;
	
	// compute the transfer only for the subset of vertices if necessary  
	const bool bUseSubset = !TargetVerticesSubset.IsEmpty();
	const int32 NumVerticesToTransfer = bUseSubset ? TargetVerticesSubset.Num() : InOutTargetMesh.MaxVertexID();

	TArray<uint8> MatchedFlags;
	MatchedFlags.SetNumZeroed(InOutTargetMesh.MaxVertexID());

	TFunction<FVector3f(const int32)> GetNormal = [](const int32 VertexID)
	{
		return FVector3f::UnitY();
	};
	
	if (NormalThreshold >= 0) 
	{
		const bool bHasNormals = InOutTargetMesh.HasVertexNormals();
		if (ensure(bHasNormals || InTargetMeshNormals))
		{
			if (bHasNormals)
			{
				GetNormal = [&InOutTargetMesh](const int32 VertexID)
				{
					return InOutTargetMesh.GetVertexNormal(VertexID);
				};
			}
			else
			{
				GetNormal = [&InTargetMeshNormals](const int32 VertexID)
				{
					return ToVector3f(InTargetMeshNormals->GetNormals()[VertexID]);
				};
			}
		}
	}

	ParallelFor(NumVerticesToTransfer, [this, &InOutTargetMesh, &GetNormal, &MatchedFlags, bUseSubset](int32 InVertexID)
	{
		if (Cancelled()) 
		{
			return;
		}

		const int32 VertexID = bUseSubset ? TargetVerticesSubset[InVertexID] : InVertexID;
		if (InOutTargetMesh.IsVertex(VertexID)) 
		{
			const FVector3d Point = InOutTargetMesh.GetVertexRef(VertexID);
			const FVector3f Normal = GetNormal(VertexID);
			
			const FClosestSample Sample = GetClosestSample(Point, Normal, [this](const FClosestSample& MatchedSample)
			{
				return SourceInterpolatedVertexNormal(MatchedSample);
			});
			if (Sample.TriID != IndexConstants::InvalidID)
			{
				FClosestTransfer ClosestTransfer(*SourceMesh, VertexID, Sample);
				for (FVertexProxy& Proxy: VertexProxies)
				{
					 Visit(ClosestTransfer, Proxy);
				}	
				MatchedFlags[VertexID] = 1;
			}
		}

	}, bUseParallel ? EParallelForFlags::None : EParallelForFlags::ForceSingleThread);

	return PackMatchedFlags(MatchedFlags, MatchedVertices);
}

namespace UE::Transfer::Private
{
	struct FFinalizeTriangleProxy
	{
		explicit FFinalizeTriangleProxy(FDynamicMesh3& InDstMesh)
			: DstMesh(InDstMesh)
		{}

		void operator()(FDefaultPolygroupProxy& Proxy) const
		{
			Proxy.FinalizeDestAttribute(DstMesh);
		}

		template<typename ProxyType>
		void operator()(ProxyType&) const
		{}

		FDynamicMesh3& DstMesh;
	};
}

int32 FTransferAttributes::TransferTrianglesUsingClosestPoint(FDynamicMesh3& InOutTargetMesh)
{
	using namespace Transfer::Private;
	
	// compute the transfer only for the subset of triangles if necessary  
	const bool bUseSubset = !TargetTrianglesSubset.IsEmpty();
	const int32 NumTrianglesToTransfer = bUseSubset ? TargetTrianglesSubset.Num() : InOutTargetMesh.MaxTriangleID();

	TArray<uint8> MatchedFlags;
	MatchedFlags.SetNumZeroed(InOutTargetMesh.MaxTriangleID());

	ParallelFor(NumTrianglesToTransfer, [this, &InOutTargetMesh, &MatchedFlags, bUseSubset](int32 InTriangleID)
	{
		if (Cancelled()) 
		{
			return;
		}

		const int32 TriangleID = bUseSubset ? TargetTrianglesSubset[InTriangleID] : InTriangleID;
		if (InOutTargetMesh.IsTriangle(TriangleID)) 
		{
			FVector3d Normal;
			double Area;
			FVector3d Centroid;
			InOutTargetMesh.GetTriInfo(TriangleID, Normal, Area, Centroid);
			
			const FClosestSample Sample = GetClosestSample(Centroid, ToVector3f(Normal), [this](const FClosestSample& MatchedSample)
			{
				return SourceFaceNormal(MatchedSample);
			});
			if (Sample.TriID != IndexConstants::InvalidID)
			{
				FClosestTransfer ClosestTransfer(*SourceMesh, TriangleID, Sample);
				for (FTriangleProxy& Proxy: TriangleProxies)
				{
					 Visit(ClosestTransfer, Proxy);
				}	
				MatchedFlags[TriangleID] = 1;
			}
		}

	}, bUseParallel ? EParallelForFlags::None : EParallelForFlags::ForceSingleThread);

	// proxies that cannot be written from the parallel loop apply their buffered values here
	FFinalizeTriangleProxy Finalize(InOutTargetMesh);
	for (FTriangleProxy& Proxy: TriangleProxies)
	{
		Visit(Finalize, Proxy);
	}

	return PackMatchedFlags(MatchedFlags, MatchedTriangles);
}

namespace UE::Transfer::Private
{
	struct FInpaintGather
	{
		explicit FInpaintGather(TConstArrayView<int32> InFixedVertices)
			: FixedVertices(InFixedVertices)
		{}

		template<typename ProxyType>
		void Gather(const ProxyType& Proxy)
		{
			NumChannels = Proxy.GetNumInpaintChannels();
			if (NumChannels > 0)
			{
				for (const int32 VertexID : FixedVertices)
				{
					Proxy.GatherInpaintConstraint(VertexID, Constraints);
				}
			}
		}

		void operator()(const FSkinWeightsProxy& Proxy)
		{
			Gather(Proxy);
		}
		
		void operator()(const FMorphTargetProxy& Proxy)
		{
			Gather(Proxy);
		}

		TConstArrayView<int32> FixedVertices;
		int32 NumChannels = 0;
		TArray<FInpaintVertexValueEntry> Constraints;
	};

	struct FInpaintApply
	{
		explicit FInpaintApply(TConstArrayView<FInpaintVertexValueEntry> InSolved)
			: Solved(InSolved)
		{}

		template<typename ProxyType>
		void Apply(const ProxyType& Proxy) const
		{
			TArray<TPair<int32, double>> Channels;
			const int32 Num = Solved.Num();
			int32 Idx = 0;
			while (Idx < Num)
			{
				const int32 VertexID = Solved[Idx].VertexID;
				Channels.Reset();
				while (Idx < Num && Solved[Idx].VertexID == VertexID)
				{
					Channels.Emplace(Solved[Idx].Channel, Solved[Idx].Value);
					++Idx;
				}
				Proxy.ApplyInpaintValues(VertexID, Channels);
			}
		}

		void operator()(const FSkinWeightsProxy& Proxy) const
		{
			Apply(Proxy);
		}
		
		void operator()(const FMorphTargetProxy& Proxy) const
		{
			Apply(Proxy);
		}

		TConstArrayView<FInpaintVertexValueEntry> Solved;
	};
}

bool FTransferAttributes::TransferUsingInpaint(FDynamicMesh3& InOutTargetMesh, const TUniquePtr<FMeshNormals>& InTargetMeshNormals)
{
	using namespace Transfer::Private;

	if (!ensure(TransferMethod == ETransferMethod::Inpaint))
	{
		return false;
	}

	bool bSucceeded = true;

	// Triangle attributes (polygroups, labels) are discrete and cannot be smoothly interpolated
	// transfer them with the closest-point method for now
	// todo: use a closest path instead
	
	if (!TriangleProxies.IsEmpty())
	{
		const bool bUseSubset = !TargetTrianglesSubset.IsEmpty();
		const int32 NumTrianglesToTransfer = bUseSubset ? TargetTrianglesSubset.Num() : InOutTargetMesh.MaxTriangleID();
		const int32 NumMatched = TransferTrianglesUsingClosestPoint(InOutTargetMesh);
		if (SearchRadius < 0.0 && NormalThreshold < 0.0)
		{
			bSucceeded &= NumMatched == NumTrianglesToTransfer;
		}
	}

	if (VertexProxies.IsEmpty())
	{
		return bSucceeded;
	}

	// Inpaint reads constraints from across the whole mesh (including regions a vertex subset would exclude),
	// so the subset is not yet supported here: clear it for the duration and warn if one was set.
	// todo: support vertex subset by using a temp attribute to store the data like FTransferBoneWeights does
	
	ensureMsgf(TargetVerticesSubset.IsEmpty(), TEXT("FTransferAttributes: TargetVerticesSubset is not supported yet when TransferMethod == Inpaint."));
	TArray<int32> SavedVerticesSubset = MoveTemp(TargetVerticesSubset);
	TargetVerticesSubset.Reset();
	ON_SCOPE_EXIT
	{
		TargetVerticesSubset = MoveTemp(SavedVerticesSubset);
	};

	TransferVerticesUsingClosestPoint(InOutTargetMesh, InTargetMeshNormals);
	
	if (Cancelled())
	{
		return false;
	}

	const int32 MaxVertexID = InOutTargetMesh.MaxVertexID();
	if (ForceInpaint.Num() == MaxVertexID)
	{
		for (int32 VertexID = 0; VertexID < MaxVertexID; ++VertexID)
		{
			if (MatchedVertices[VertexID] && ForceInpaint[VertexID] != 0)
			{
				MatchedVertices[VertexID] = false;
			}
		}
	}

	// Collect the fixed vertices to constrain the solve.
	TArray<int32> FixedVertices;
	FixedVertices.Reserve(MatchedVertices.CountSetBits());
	for (int32 VertexID = 0; VertexID < MaxVertexID; ++VertexID)
	{
		if (InOutTargetMesh.IsVertex(VertexID) && MatchedVertices[VertexID])
		{
			FixedVertices.Add(VertexID);
		}
	}

	const int32 NumMatched = FixedVertices.Num();
	if (NumMatched == 0)
	{
		// Nothing matched so there is nothing to inpaint from.
		return false;
	}
	
	if (NumMatched == InOutTargetMesh.VertexCount())
	{
		// Every vertex already received a directly-copied value, no inpaint needed.
		return bSucceeded;
	}

	// The energy matrix and its factorization depend only on the mesh connectivity and the fixed-vertex
	// set, both of which are the same for every proxy. Precompute them once so each proxy's solve only
	// has to vary the channel count and the fixed values.
	FInpaintVertexValuesOptions Options;
	Options.bUseIntrinsicLaplacian = bUseIntrinsicLaplacian;
	Options.bUseParallel = bUseParallel;
	Options.Progress = Progress;

	FInpaintSolver Solver;
	if (!Solver.Precompute(InOutTargetMesh, FixedVertices, Options))
	{
		return false;
	}

	// For each vertex proxy: gather constraints from the matched vertices, solve, and write back the result.
	for (FVertexProxy& Proxy : VertexProxies)
	{
		FInpaintGather Gather(FixedVertices);
		Visit(Gather, Proxy);
		
		if (Gather.NumChannels > 0)
		{
			TArray<FInpaintVertexValueEntry> Solved;
			if (!Solver.Solve(Gather.NumChannels, Gather.Constraints, Solved))
			{
				bSucceeded = false;
				continue;
			}

			FInpaintApply Apply(Solved);
			Visit(Apply, Proxy);
		}
	}

	return bSucceeded;
}