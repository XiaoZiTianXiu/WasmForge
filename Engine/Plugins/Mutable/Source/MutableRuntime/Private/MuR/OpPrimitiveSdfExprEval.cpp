// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/OpPrimitiveSdfExprEval.h"

#include "MuR/MutableTrace.h"

#include "MuR/PrimitiveExpr.h"
#include "MuR/MeshPrivate.h"

#include "Containers/Array.h"

#include "Math/Vector.h"

#include "Async/ParallelFor.h"

namespace UE::Mutable::Private
{

	enum class ESdfOpEvalType : uint8
	{
		NoOp,
		Halt,

		Min,
		Max,
		Subtract,
		XOr,

		Negate,

		EvalSphere,
		EvalPlane,
		EvalAABox,
		EvalOrientedBox,
		EvalCapsule,
	};

	struct alignas(4) FSdfExprEvalOpCode
	{
		ESdfOpEvalType OpType;
		
		uint8 DstReg;
		uint8 SrcReg;

		uint8 Unused;
	};

	uint32 GetOpEvalCost(ESdfOpEvalType OpType)
	{
		switch (OpType)
		{
			case ESdfOpEvalType::NoOp:
			case ESdfOpEvalType::Halt:            return 0;

			case ESdfOpEvalType::Min:
			case ESdfOpEvalType::Max:
			case ESdfOpEvalType::Subtract:        return 2;

			case ESdfOpEvalType::XOr:             return 4;

			case ESdfOpEvalType::Negate:          return 1;

			case ESdfOpEvalType::EvalPlane:       return 6;
			case ESdfOpEvalType::EvalSphere:      return 12;
			case ESdfOpEvalType::EvalAABox:       return 24;
			case ESdfOpEvalType::EvalOrientedBox: return 32;
			case ESdfOpEvalType::EvalCapsule:     return 24;

			default: check(false);                return 0;
		};
	}

	void EmitOpCode(FCompiledPrimitiveSdfExpr& Out, FSdfExprEvalOpCode OpCode)
	{
		int32 OutDataOffset = Out.ByteCode.AddUninitialized(sizeof(OpCode));
		FMemory::Memcpy(Out.ByteCode.GetData() + OutDataOffset, &OpCode, sizeof(OpCode));
		
		Out.EvalCost += GetOpEvalCost(OpCode.OpType); 
	}

	void EmitPrimitiveOpCode(FCompiledPrimitiveSdfExpr& Out, FPrimitiveExpr::FOpTreeNode& Node, TConstArrayView<FPrimitiveExpr::FPrimitiveUnion> Primitives, FSdfExprEvalOpCode OpCode)
	{
		FPrimitiveExpr::EPrimitiveType PrimitiveType = GetPrimitiveType(Node);

		switch (PrimitiveType)
		{
			case FPrimitiveExpr::EPrimitiveType::Sphere:
			{
				const FPrimitiveExpr::FSphere& Sphere = GetAsSphere(Node, Primitives);

				FVector4f EncodedSphere = FVector4f
				{
					Sphere.Position.X,
					Sphere.Position.Y,
					Sphere.Position.Z,
					Sphere.Radius    ,
				};

				int32 OutDataOffset = Out.ByteCode.AddUninitialized(sizeof(OpCode) + sizeof(EncodedSphere));
				FMemory::Memcpy(Out.ByteCode.GetData() + OutDataOffset, &OpCode, sizeof(OpCode));
				OutDataOffset += sizeof(OpCode);

				FMemory::Memcpy(Out.ByteCode.GetData() + OutDataOffset, &EncodedSphere, sizeof(EncodedSphere));

				break;
			} 
			case FPrimitiveExpr::EPrimitiveType::Plane:
			{
				const FPrimitiveExpr::FPlane& Plane = GetAsPlane(Node, Primitives);

				FVector3f EncodedPlane[2] = { Plane.Position, Plane.Normal.GetSafeNormal(UE_KINDA_SMALL_NUMBER, FVector3f::UpVector) };

				int32 OutDataOffset = Out.ByteCode.AddUninitialized(sizeof(OpCode) + sizeof(EncodedPlane));

				FMemory::Memcpy(Out.ByteCode.GetData() + OutDataOffset, &OpCode, sizeof(OpCode));
				OutDataOffset += sizeof(OpCode);

				FMemory::Memcpy(Out.ByteCode.GetData() + OutDataOffset, &EncodedPlane, sizeof(EncodedPlane));

				break;
			} 
			case FPrimitiveExpr::EPrimitiveType::OrientedBox:
			{
				const FPrimitiveExpr::FOrientedBox& OrientedBox = GetAsOrinetedBox(Node, Primitives);
				const FMatrix44f& Transform = OrientedBox.Transform;

				const FVector3f AbsAxisX = Transform.GetScaledAxis(EAxis::X).GetAbs();
				const FVector3f AbsAxisY = Transform.GetScaledAxis(EAxis::Y).GetAbs();
				const FVector3f AbsAxisZ = Transform.GetScaledAxis(EAxis::Z).GetAbs();

				float DominantComponentLenSqX = FMath::Square(AbsAxisX.GetMax());
				float DominantComponentLenSqY = FMath::Square(AbsAxisY.GetMax());
				float DominantComponentLenSqZ = FMath::Square(AbsAxisZ.GetMax());

				constexpr float AlignmetThreshold = 1.0f - 1.e-6f;
				const bool bAxisAligned = 
						(DominantComponentLenSqX >= FVector3f::DotProduct(AbsAxisX, AbsAxisX) * AlignmetThreshold) &
						(DominantComponentLenSqY >= FVector3f::DotProduct(AbsAxisY, AbsAxisY) * AlignmetThreshold) &
						(DominantComponentLenSqZ >= FVector3f::DotProduct(AbsAxisZ, AbsAxisZ) * AlignmetThreshold);

				if (bAxisAligned)
				{
					OpCode.OpType = ESdfOpEvalType::EvalAABox;

					const FVector3f Radius = 
						  AbsAxisX * OrientedBox.Radius.X + 
						  AbsAxisY * OrientedBox.Radius.Y +
						  AbsAxisZ * OrientedBox.Radius.Z;

					const FVector3f EncodedAABox[2] = { Transform.GetOrigin(), Radius };

					int32 OutDataOffset = Out.ByteCode.AddUninitialized(sizeof(OpCode) + sizeof(EncodedAABox));
					FMemory::Memcpy(Out.ByteCode.GetData() + OutDataOffset, &OpCode, sizeof(OpCode));
					OutDataOffset += sizeof(OpCode);

					FMemory::Memcpy(Out.ByteCode.GetData() + OutDataOffset, EncodedAABox, sizeof(EncodedAABox));
				}
				else
				{
					FMatrix44f EncodedOrientedBox = Transform.Inverse();
					EncodedOrientedBox.M[0][3] = OrientedBox.Radius.X;
					EncodedOrientedBox.M[1][3] = OrientedBox.Radius.Y;
					EncodedOrientedBox.M[2][3] = OrientedBox.Radius.Z;

					int32 OutDataOffset = Out.ByteCode.AddUninitialized(sizeof(OpCode) + sizeof(EncodedOrientedBox));

					FMemory::Memcpy(Out.ByteCode.GetData() + OutDataOffset, &OpCode, sizeof(OpCode));
					OutDataOffset += sizeof(OpCode);

					FMemory::Memcpy(Out.ByteCode.GetData() + OutDataOffset, &EncodedOrientedBox, sizeof(EncodedOrientedBox));
				}

				break;
			}
			case FPrimitiveExpr::EPrimitiveType::Capsule:
			{
				const FPrimitiveExpr::FCapsule& Capsule = GetAsCapsule(Node, Primitives);

				FMatrix44f EncodedCapsule = Capsule.Transform.Inverse();
				EncodedCapsule.M[0][3] = Capsule.HalfHeight;
				EncodedCapsule.M[1][3] = Capsule.Radius;

				int32 OutDataOffset = Out.ByteCode.AddUninitialized(sizeof(OpCode) + sizeof(EncodedCapsule));

				FMemory::Memcpy(Out.ByteCode.GetData() + OutDataOffset, &OpCode, sizeof(OpCode));
				OutDataOffset += sizeof(OpCode);

				FMemory::Memcpy(Out.ByteCode.GetData() + OutDataOffset, &EncodedCapsule, sizeof(EncodedCapsule));

				break;
			}
			default:
			{
				unimplemented();
				break;
			}
		};

		Out.EvalCost += GetOpEvalCost(OpCode.OpType); 
	}

	int32 AllocateRegister(TArray<int32, TInlineAllocator<64>>& InOutFreeList, int32& InOutLastFreeIndex)
	{
		if (InOutLastFreeIndex < 0)
		{
			InOutLastFreeIndex = InOutFreeList.Add(-1);
		}

		int32 AllocatedRegisterIndex = InOutLastFreeIndex;
		InOutLastFreeIndex = InOutFreeList[InOutLastFreeIndex];
		InOutFreeList[AllocatedRegisterIndex] = -1;

		return AllocatedRegisterIndex;
	}

	void FreeRegister(TArray<int32, TInlineAllocator<64>>& InOutFreeList, int32& InOutLastFreeIndex, int32 IndexToFree)
	{
		InOutFreeList[IndexToFree] = InOutLastFreeIndex;
		InOutLastFreeIndex = IndexToFree;
	}

	ESdfOpEvalType PrimitiveToSdfEvalOp(FPrimitiveExpr::EPrimitiveType PrimitiveType)
	{
		switch (PrimitiveType)
		{
			case FPrimitiveExpr::EPrimitiveType::Plane:
			{
				return ESdfOpEvalType::EvalPlane;	
			}
			case FPrimitiveExpr::EPrimitiveType::Sphere:
			{
				return ESdfOpEvalType::EvalSphere;
			}
			case FPrimitiveExpr::EPrimitiveType::OrientedBox:
			{
				return ESdfOpEvalType::EvalOrientedBox;
			}
			case FPrimitiveExpr::EPrimitiveType::Capsule:
			{
				return ESdfOpEvalType::EvalCapsule;
			}
			default:
			{
				unimplemented();
				return ESdfOpEvalType::NoOp;
			}
		};
	}

	ESdfOpEvalType OpTypeToSdfEvalOp(FPrimitiveExpr::EOpType OpType)
	{
		switch (OpType)
		{
			case FPrimitiveExpr::EOpType::Union:
			{
				return ESdfOpEvalType::Min;	
			}
			case FPrimitiveExpr::EOpType::Intersection:
			{
				return ESdfOpEvalType::Max;
			}
			case FPrimitiveExpr::EOpType::Subtraction:
			{
				return ESdfOpEvalType::Subtract;
			}
			case FPrimitiveExpr::EOpType::Negate:
			{
				return ESdfOpEvalType::Negate;
			}
			case FPrimitiveExpr::EOpType::ExclusiveOr:
			{
				return ESdfOpEvalType::XOr;
			}
			default:
			{
				unimplemented();
				return ESdfOpEvalType::NoOp;
			}
		};
	}

	void CompilePrimitiveExprForSdfEvaluation(FCompiledPrimitiveSdfExpr& Out, const FPrimitiveExpr& In)
	{
		MUTABLE_CPUPROFILER_SCOPE(CompilePrimitiveExpr)

		Out.ByteCode.Empty();
		Out.EvalCost = 0;
		Out.NumRegisters = 0;

		if (In.OpTree.IsEmpty())
		{
			return;
		};

		struct FWorkingData
		{
			int32 OutRegister = 0;
			
		} WorkingData;

		struct FStackFrame
		{
			int32 Stage;
			int32 NodeIndex;
			int32 OutRegister = 0;
		};

		int32 LastFreeRegister = -1;
		TArray<int32, TInlineAllocator<64>> RegisterFreeList;

		TArray<FStackFrame, TInlineAllocator<128>> Stack;
	
		Stack.Push(FStackFrame { .Stage = 0, .NodeIndex = 0 } );

		for (;;)
		{
			int32 FrameIndex = Stack.Num() - 1;
			FPrimitiveExpr::FOpTreeNode Node = In.OpTree[Stack[FrameIndex].NodeIndex];

			if (IsPrimitiveNode(Node))
			{
				WorkingData.OutRegister = AllocateRegister(RegisterFreeList, LastFreeRegister);

				EmitPrimitiveOpCode(Out, Node, In.Primitives, FSdfExprEvalOpCode
				{
					.OpType = PrimitiveToSdfEvalOp(GetPrimitiveType(Node)),
					.DstReg = static_cast<uint8>(WorkingData.OutRegister),
				});

				Stack.Pop(EAllowShrinking::No);
			}
			else
			{
				if (Node.NumOperants == 1)
				{
					if (Stack[FrameIndex].Stage == 0)
					{
						Stack.Push(FStackFrame { .Stage = 0, .NodeIndex = Node.Operants[0] });
						Stack[FrameIndex].Stage = 1;
					}
					else
					{
						check(!IsPrimitiveNode(Node));

						EmitOpCode(Out, FSdfExprEvalOpCode 
						{ 
							.OpType = OpTypeToSdfEvalOp(GetOpType(Node)),
							.DstReg = static_cast<uint8>(WorkingData.OutRegister),
							.SrcReg = static_cast<uint8>(WorkingData.OutRegister),
						});

						Stack.Pop(EAllowShrinking::No);
					}
				}
				else
				{
					switch(Stack[FrameIndex].Stage)
					{
						case 0:
						{
							Stack.Push(FStackFrame { .Stage = 0, .NodeIndex = Node.Operants[0] });
							Stack[FrameIndex].Stage = 1;

							break;
						}
						case 1:
						{
							Stack[FrameIndex].OutRegister  = WorkingData.OutRegister;

							Stack.Push(FStackFrame { .Stage = 0, .NodeIndex = Node.Operants[1] });
							Stack[FrameIndex].Stage = 2;

							break;
						}
						case 2:
						{
							FreeRegister(RegisterFreeList, LastFreeRegister, WorkingData.OutRegister);
						
							EmitOpCode(Out, FSdfExprEvalOpCode 
							{ 
								.OpType = OpTypeToSdfEvalOp(GetOpType(Node)),
								.DstReg = static_cast<uint8>(Stack[FrameIndex].OutRegister),
								.SrcReg = static_cast<uint8>(WorkingData.OutRegister),
							});
							
							WorkingData.OutRegister = Stack[FrameIndex].OutRegister;
			
							Stack.Pop(EAllowShrinking::No);
							
							break;
						}
						default:
						{
							unimplemented();
							break;
						}
					}
				}
			}

			if (Stack.IsEmpty())
			{
				break;
			}
		}
		
		Out.NumRegisters   = RegisterFreeList.Num();
		Out.ResultRegister = WorkingData.OutRegister;
	}

	struct alignas(PLATFORM_CACHE_LINE_SIZE) FTemporalRegister
	{
		static constexpr int32 NumRegisters = 16;
		VectorRegister4Float Data[NumRegisters];
	};

	struct VectorSoAVec3f
	{
		FTemporalRegister X;
		FTemporalRegister Y;
		FTemporalRegister Z;
	};

	// SDF primitives and operators adapted from https://iquilezles.org/articles/distfunctions/

	void EvalNegate(FTemporalRegister* Dst, const FTemporalRegister* A, int32 NumVecs)
	{
		for (int32 ElemIdx = 0; ElemIdx < NumVecs; ++ElemIdx)
		{
			Dst->Data[ElemIdx] = VectorNegate(A->Data[ElemIdx]);
		}
	}

	void EvalMin(FTemporalRegister* Dst, const FTemporalRegister* A, const FTemporalRegister* B, int32 NumVecs)
	{
		for (int32 ElemIdx = 0; ElemIdx < NumVecs; ++ElemIdx)
		{
			Dst->Data[ElemIdx] = VectorMin(A->Data[ElemIdx], B->Data[ElemIdx]);
		}
	}

	void EvalMax(FTemporalRegister* Dst, const FTemporalRegister* A, const FTemporalRegister* B, int32 NumVecs)
	{
		for (int32 ElemIdx = 0; ElemIdx < NumVecs; ++ElemIdx)
		{
			Dst->Data[ElemIdx] = VectorMax(A->Data[ElemIdx], B->Data[ElemIdx]);
		}
	}

	void EvalSubtract(FTemporalRegister* Dst, const FTemporalRegister* A, const FTemporalRegister* B, int32 NumVecs)
	{
		for (int32 ElemIdx = 0; ElemIdx < NumVecs; ++ElemIdx)
		{
			Dst->Data[ElemIdx] = VectorMax(A->Data[ElemIdx], VectorNegate(B->Data[ElemIdx]));
		}
	}

	void EvalXOr(FTemporalRegister* Dst, const FTemporalRegister* A, const FTemporalRegister* B, int32 NumVecs)
	{
		for (int32 ElemIdx = 0; ElemIdx < NumVecs; ++ElemIdx)
		{
			VectorRegister4Float AReg = A->Data[ElemIdx];
			VectorRegister4Float BReg = B->Data[ElemIdx];

			Dst->Data[ElemIdx] = VectorMax(VectorMin(AReg, BReg), VectorNegate(VectorMax(AReg, BReg)));
		}
	}


	const uint8* ConsumeAndEvalPlane(const uint8* ExprHead, const VectorSoAVec3f& Points, FTemporalRegister* Dst, int32 NumVecs)
	{
		FVector3f EncodedPlane[2];

		FMemory::Memcpy(EncodedPlane, ExprHead, sizeof(EncodedPlane));
		ExprHead += sizeof(EncodedPlane);
	
		VectorRegister4Float PlanePositionX = VectorSet1(EncodedPlane[0].X);
		VectorRegister4Float PlanePositionY = VectorSet1(EncodedPlane[0].Y);
		VectorRegister4Float PlanePositionZ = VectorSet1(EncodedPlane[0].Z);

		VectorRegister4Float PlaneNormalX = VectorSet1(EncodedPlane[1].X);
		VectorRegister4Float PlaneNormalY = VectorSet1(EncodedPlane[1].Y);
		VectorRegister4Float PlaneNormalZ = VectorSet1(EncodedPlane[1].Z);

		for (int32 ElemIdx = 0; ElemIdx < NumVecs; ++ElemIdx)
		{
			// PlanePointVec = Point - PlanePosition; 
			VectorRegister4Float PlanePointVecX = VectorSubtract(Points.X.Data[ElemIdx], PlanePositionX);
			VectorRegister4Float PlanePointVecY = VectorSubtract(Points.Y.Data[ElemIdx], PlanePositionY);
			VectorRegister4Float PlanePointVecZ = VectorSubtract(Points.Z.Data[ElemIdx], PlanePositionZ);

			// Distance = Dot(PlanePointVec, PlaneNormal);
			Dst->Data[ElemIdx] =
					VectorMultiplyAdd(PlanePointVecZ, PlaneNormalZ, VectorMultiplyAdd(PlanePointVecY, PlaneNormalY, VectorMultiply(PlanePointVecX, PlaneNormalX)));
		}

		return ExprHead;
	}

	const uint8* ConsumeAndEvalShpere(const uint8* ExprHead, const VectorSoAVec3f& Points, FTemporalRegister* Dst, int32 NumVecs)
	{
		FVector4f EncodedSphere;

		FMemory::Memcpy(&EncodedSphere, ExprHead, sizeof(FVector4f));
		ExprHead += sizeof(FVector4f);
	
		VectorRegister4Float SpherePositionX = VectorSet1(EncodedSphere.X);
		VectorRegister4Float SpherePositionY = VectorSet1(EncodedSphere.Y);
		VectorRegister4Float SpherePositionZ = VectorSet1(EncodedSphere.Z);
		VectorRegister4Float SphereRadius    = VectorSet1(EncodedSphere.W);

		for (int32 ElemIdx = 0; ElemIdx < NumVecs; ++ElemIdx)
		{
			// CeneterVec = SpherePosition - Point; 
			VectorRegister4Float CenterVecX = VectorSubtract(SpherePositionX, Points.X.Data[ElemIdx]);
			VectorRegister4Float CenterVecY = VectorSubtract(SpherePositionY, Points.Y.Data[ElemIdx]);
			VectorRegister4Float CenterVecZ = VectorSubtract(SpherePositionZ, Points.Z.Data[ElemIdx]);

			// CenterVecLen = Sqrt(Dot(CenterVec, CeneterVec));
			VectorRegister4Float CenterVecLen = VectorSqrt(
					VectorMultiplyAdd(CenterVecZ, CenterVecZ, VectorMultiplyAdd(CenterVecY, CenterVecY, VectorMultiply(CenterVecX, CenterVecX))));

			Dst->Data[ElemIdx] = VectorSubtract(CenterVecLen, SphereRadius);
		}

		return ExprHead;
	}

	const uint8* ConsumeAndEvalAABBox(const uint8* ExprHead, const VectorSoAVec3f& Points, FTemporalRegister* Dst, int32 NumVecs)
	{
		FVector3f EncodedBox[2];

		FMemory::Memcpy(&EncodedBox, ExprHead, sizeof(EncodedBox));
		ExprHead += sizeof(EncodedBox);
	
		VectorRegister4Float BoxPosX = VectorSet1(EncodedBox[0].X);
		VectorRegister4Float BoxPosY = VectorSet1(EncodedBox[0].Y);
		VectorRegister4Float BoxPosZ = VectorSet1(EncodedBox[0].Z);

		VectorRegister4Float BoxRadiusX = VectorSet1(EncodedBox[1].X);
		VectorRegister4Float BoxRadiusY = VectorSet1(EncodedBox[1].Y);
		VectorRegister4Float BoxRadiusZ = VectorSet1(EncodedBox[1].Z);

		for (int32 ElemIdx = 0; ElemIdx < NumVecs; ++ElemIdx)
		{
			const VectorRegister4Float& X = Points.X.Data[ElemIdx]; 
			const VectorRegister4Float& Y = Points.Y.Data[ElemIdx]; 
			const VectorRegister4Float& Z = Points.Z.Data[ElemIdx]; 
		
			VectorRegister4Float QX = VectorSubtract(VectorAbs(VectorSubtract(X, BoxPosX)), BoxRadiusX);
			VectorRegister4Float QY = VectorSubtract(VectorAbs(VectorSubtract(Y, BoxPosY)), BoxRadiusY);
			VectorRegister4Float QZ = VectorSubtract(VectorAbs(VectorSubtract(Z, BoxPosZ)), BoxRadiusZ);

			VectorRegister4Float B = VectorMin(VectorMax(VectorMax(QX, QY), QZ), GlobalVectorConstants::FloatZero);

			VectorRegister4Float ClampedQX = VectorMax(QX, GlobalVectorConstants::FloatZero);
			VectorRegister4Float ClampedQY = VectorMax(QY, GlobalVectorConstants::FloatZero);
			VectorRegister4Float ClampedQZ = VectorMax(QZ, GlobalVectorConstants::FloatZero);

			// ClampedQLen = Sqrt(Dot(ClampedQ, ClampedQ));
			VectorRegister4Float QLength = VectorSqrt(
					VectorMultiplyAdd(ClampedQZ, ClampedQZ, VectorMultiplyAdd(ClampedQY, ClampedQY, VectorMultiply(ClampedQX, ClampedQX))));

			Dst->Data[ElemIdx] = VectorAdd(QLength, B);
		}

		return ExprHead;
	}


	const uint8* ConsumeAndEvalOrientedBox(const uint8* ExprHead, const VectorSoAVec3f& Points, FTemporalRegister* Dst, int32 NumVecs)
	{
		FMatrix44f EncodedBox;
		FMemory::Memcpy(&EncodedBox, ExprHead, sizeof(EncodedBox));
		ExprHead += sizeof(EncodedBox);
	
		const VectorRegister4Float T00 = VectorSet1(EncodedBox.M[0][0]);
		const VectorRegister4Float T10 = VectorSet1(EncodedBox.M[1][0]);
		const VectorRegister4Float T20 = VectorSet1(EncodedBox.M[2][0]);
		const VectorRegister4Float T30 = VectorSet1(EncodedBox.M[3][0]);

		const VectorRegister4Float T01 = VectorSet1(EncodedBox.M[0][1]);
		const VectorRegister4Float T11 = VectorSet1(EncodedBox.M[1][1]);
		const VectorRegister4Float T21 = VectorSet1(EncodedBox.M[2][1]);
		const VectorRegister4Float T31 = VectorSet1(EncodedBox.M[3][1]);

		const VectorRegister4Float T02 = VectorSet1(EncodedBox.M[0][2]);
		const VectorRegister4Float T12 = VectorSet1(EncodedBox.M[1][2]);
		const VectorRegister4Float T22 = VectorSet1(EncodedBox.M[2][2]);
		const VectorRegister4Float T32 = VectorSet1(EncodedBox.M[3][2]);

		const VectorRegister4Float RX  = VectorSet1(EncodedBox.M[0][3]);
		const VectorRegister4Float RY  = VectorSet1(EncodedBox.M[1][3]);
		const VectorRegister4Float RZ  = VectorSet1(EncodedBox.M[2][3]);

		for (int32 ElemIdx = 0; ElemIdx < NumVecs; ++ElemIdx)
		{
			const VectorRegister4Float& X = Points.X.Data[ElemIdx]; 
			const VectorRegister4Float& Y = Points.Y.Data[ElemIdx]; 
			const VectorRegister4Float& Z = Points.Z.Data[ElemIdx]; 
		
			VectorRegister4Float TransformedPointX = VectorMultiplyAdd(X, T00, VectorMultiplyAdd(Y, T10, VectorMultiplyAdd(Z, T20, T30)));
			VectorRegister4Float TransformedPointY = VectorMultiplyAdd(X, T01, VectorMultiplyAdd(Y, T11, VectorMultiplyAdd(Z, T21, T31)));
			VectorRegister4Float TransformedPointZ = VectorMultiplyAdd(X, T02, VectorMultiplyAdd(Y, T12, VectorMultiplyAdd(Z, T22, T32)));

			VectorRegister4Float QX = VectorSubtract(VectorAbs(TransformedPointX), RX);
			VectorRegister4Float QY = VectorSubtract(VectorAbs(TransformedPointY), RY);
			VectorRegister4Float QZ = VectorSubtract(VectorAbs(TransformedPointZ), RZ);

			VectorRegister4Float B = VectorMin(VectorMax(VectorMax(QX, QY), QZ), GlobalVectorConstants::FloatZero);

			VectorRegister4Float ClampedQX = VectorMax(QX, GlobalVectorConstants::FloatZero);
			VectorRegister4Float ClampedQY = VectorMax(QY, GlobalVectorConstants::FloatZero);
			VectorRegister4Float ClampedQZ = VectorMax(QZ, GlobalVectorConstants::FloatZero);

			// ClampedQLen = Sqrt(Dot(ClampedQ, ClampedQ));
			VectorRegister4Float QLength = VectorSqrt(
					VectorMultiplyAdd(ClampedQZ, ClampedQZ, VectorMultiplyAdd(ClampedQY, ClampedQY, VectorMultiply(ClampedQX, ClampedQX))));

			Dst->Data[ElemIdx] = VectorAdd(QLength, B);
		}

		return ExprHead;
	}

	const uint8* ConsumeAndEvalCapsule(const uint8* ExprHead, const VectorSoAVec3f& Points, FTemporalRegister* Dst, int32 NumVecs)
	{
		FMatrix44f EncodedCapsule;
		FMemory::Memcpy(&EncodedCapsule, ExprHead, sizeof(EncodedCapsule));
		ExprHead += sizeof(EncodedCapsule);
	
		const VectorRegister4Float T00 = VectorSet1(EncodedCapsule.M[0][0]);
		const VectorRegister4Float T10 = VectorSet1(EncodedCapsule.M[1][0]);
		const VectorRegister4Float T20 = VectorSet1(EncodedCapsule.M[2][0]);
		const VectorRegister4Float T30 = VectorSet1(EncodedCapsule.M[3][0]);

		const VectorRegister4Float T01 = VectorSet1(EncodedCapsule.M[0][1]);
		const VectorRegister4Float T11 = VectorSet1(EncodedCapsule.M[1][1]);
		const VectorRegister4Float T21 = VectorSet1(EncodedCapsule.M[2][1]);
		const VectorRegister4Float T31 = VectorSet1(EncodedCapsule.M[3][1]);

		const VectorRegister4Float T02 = VectorSet1(EncodedCapsule.M[0][2]);
		const VectorRegister4Float T12 = VectorSet1(EncodedCapsule.M[1][2]);
		const VectorRegister4Float T22 = VectorSet1(EncodedCapsule.M[2][2]);
		const VectorRegister4Float T32 = VectorSet1(EncodedCapsule.M[3][2]);

		const VectorRegister4Float HalfHeight      = VectorSet1(EncodedCapsule.M[0][3]);
		const VectorRegister4Float MinusHalfHeight = VectorNegate(HalfHeight);
		const VectorRegister4Float Radius		   = VectorSet1(EncodedCapsule.M[1][3]);

		for (int32 ElemIdx = 0; ElemIdx < NumVecs; ++ElemIdx)
		{
			const VectorRegister4Float& X = Points.X.Data[ElemIdx]; 
			const VectorRegister4Float& Y = Points.Y.Data[ElemIdx]; 
			const VectorRegister4Float& Z = Points.Z.Data[ElemIdx]; 
		
			VectorRegister4Float PX = VectorMultiplyAdd(X, T00, VectorMultiplyAdd(Y, T10, VectorMultiplyAdd(Z, T20, T30)));
			VectorRegister4Float PY = VectorMultiplyAdd(X, T01, VectorMultiplyAdd(Y, T11, VectorMultiplyAdd(Z, T21, T31)));
			VectorRegister4Float PZ = VectorMultiplyAdd(X, T02, VectorMultiplyAdd(Y, T12, VectorMultiplyAdd(Z, T22, T32)));

			PZ = VectorSubtract(PZ, VectorMin(VectorMax(PZ, MinusHalfHeight), HalfHeight));

			// PLength = Sqrt(Dot(P, P));
			VectorRegister4Float PLength = VectorSqrt(
					VectorMultiplyAdd(PX, PX, VectorMultiplyAdd(PY, PY, VectorMultiply(PZ, PZ))));

			Dst->Data[ElemIdx] = VectorSubtract(PLength, Radius);
		}

		return ExprHead;
	}

	// Transpose the positions into a SoA form so the distance computations can be vectorized efficiency.
	void PrepareWavePositions(VectorSoAVec3f& Result, TConstArrayView<FVector3f> WavePoints)
	{
		int32 NumElems = WavePoints.Num();

		VectorRegister4Float Vecs[4];
		VectorRegister4Float Temp[4];

		int32 SoAVecIndex = 0;
		int32 I = 0;
		for (; I < NumElems - 4; I += 4, ++SoAVecIndex)
		{
			Vecs[0] = VectorLoad(&WavePoints[I + 0].X); 
			Vecs[1] = VectorLoad(&WavePoints[I + 1].X); 
			Vecs[2] = VectorLoad(&WavePoints[I + 2].X); 
			Vecs[3] = VectorLoad(&WavePoints[I + 3].X); 

			VectorDeinterleave(Temp[0], Temp[1], Vecs[0], Vecs[1]);
			VectorDeinterleave(Temp[2], Temp[3], Vecs[2], Vecs[3]);

			VectorDeinterleave(Result.X.Data[SoAVecIndex], Result.Z.Data[SoAVecIndex], Temp[0], Temp[2]);
			VectorDeinterleave(Result.Y.Data[SoAVecIndex], Vecs[3]                   , Temp[1], Temp[3]);
		}

		int32 LoadVecIndex = 0;
		for (; I < NumElems; ++I)
		{
			Vecs[LoadVecIndex++] = MakeVectorRegisterFloat(WavePoints[I].X, WavePoints[I].Y, WavePoints[I].Z, 0.0f);
		}

		for (; LoadVecIndex < 4; ++LoadVecIndex)
		{
			Vecs[LoadVecIndex] = GlobalVectorConstants::FloatZero;
		}

		VectorDeinterleave(Temp[0], Temp[1], Vecs[0], Vecs[1]);
		VectorDeinterleave(Temp[2], Temp[3], Vecs[2], Vecs[3]);

		VectorDeinterleave(Result.X.Data[SoAVecIndex], Result.Z.Data[SoAVecIndex], Temp[0], Temp[2]);
		VectorDeinterleave(Result.Y.Data[SoAVecIndex], Vecs[3]                   , Temp[1], Temp[3]);
	}

	void SetInOutTestBits(int32 Offset, int32 NumElems, FTemporalRegister* DistanceResult, TBitArray<>& Bits)
	{
		checkSlow((Offset % NumBitsPerDWORD) == 0);
		checkSlow(Offset + NumElems <= Bits.Num());

		constexpr int32 NumVecsPerDword = NumBitsPerDWORD / 4;

		uint32* RESTRICT BitArrayDwords = Bits.GetData() + (Offset / NumBitsPerDWORD);

		const int32 NumVecs   = FMath::DivideAndRoundUp(NumElems, 4);
		const int32 NumDwords = FMath::DivideAndRoundUp(NumElems, NumBitsPerDWORD);

		for (int32 DwordIdx = 0; DwordIdx < NumDwords; ++DwordIdx)
		{
			const int32 VecBase        = DwordIdx * NumVecsPerDword;
			const int32 NumVecsInDword = FMath::Min(NumVecsPerDword, NumVecs - VecBase);

			uint32 Dword = 0;
			
			for (int32 VecIdx = 0; VecIdx < NumVecsInDword; ++VecIdx)
			{
				const VectorRegister4Float IsInside =
						VectorCompareLT(DistanceResult->Data[VecBase + VecIdx], GlobalVectorConstants::FloatZero);

				Dword |= uint32(VectorMaskBits(IsInside)) << (VecIdx * 4);
			}

			const int32 NumBitsInDword = FMath::Min(NumBitsPerDWORD, NumElems - DwordIdx * NumBitsPerDWORD);

			if (NumBitsInDword == NumBitsPerDWORD)
			{
				BitArrayDwords[DwordIdx] = Dword;
			}
			else
			{
				// Make sure the tail bits are zeroed.
				const uint32 ValidMask = (1U << NumBitsInDword) - 1U;
				BitArrayDwords[DwordIdx] = (BitArrayDwords[DwordIdx] & ~ValidMask) | (Dword & ValidMask);
			}
		}
	}

	void EvalSdfExprInOutTest(TConstArrayView<FVector3f> Points, const FCompiledPrimitiveSdfExpr& SdfExpr, TBitArray<>& Result)
	{
		MUTABLE_CPUPROFILER_SCOPE(EvalSdfExprInOutTest)

		check(Points.Num() == Result.Num());

		if (Points.IsEmpty() || SdfExpr.ByteCode.IsEmpty())
		{
			return;
		}

		constexpr int32 MinCostToParallelize = 1024 * 8;

		constexpr int32 WaveSizeInElems = FTemporalRegister::NumRegisters * 4;
		constexpr int32 BatchSizeInWaves = 64;

		constexpr int32 TargetCostPerBatch = 64 * 1024;
		const int32 MinWavesPerBatch = FMath::Clamp(TargetCostPerBatch / FMath::Max(1U, SdfExpr.EvalCost), 1, BatchSizeInWaves);

		const int32 NumWaves   = FMath::DivideAndRoundUp(Points.Num(), WaveSizeInElems);
		const int32 NumWorkers = FMath::Max(1, int32(LowLevelTasks::FScheduler::Get().GetNumWorkers()) - 1);

		const int32 EvalCost = NumWaves*SdfExpr.EvalCost;

		const bool bParallelize = EvalCost >= MinCostToParallelize;

		// When not parallelizing all waves have to fit in the single batch, otherwise the batch slicing below
		// leaves the tail waves unevaluated.
		const int32 WavesPerBatch = bParallelize
				? FMath::Clamp(FMath::DivideAndRoundUp(NumWaves, NumWorkers * 4), MinWavesPerBatch, BatchSizeInWaves)
				: NumWaves;

		const int32 NumBatches = FMath::DivideAndRoundUp(NumWaves, WavesPerBatch);

		static_assert(WaveSizeInElems % NumBitsPerDWORD == 0,
			"Wave size must be a multiple of NumBitsPerDWORD so TBitArray words are only touched by one batch.");

		struct FSdfEvalContext
		{
			VectorSoAVec3f SoAPoints;
			TArray<FTemporalRegister, TInlineAllocator<8>> RegisterBank;
		};
	
		TArray<FSdfEvalContext, TInlineAllocator<4>> ScratchMemory;

		ParallelForWithTaskContext(TEXT("EvalSdfExprInOutTestParallelFor"), ScratchMemory, NumBatches,
		[
			NumRegisters = SdfExpr.NumRegisters
		](int32 ContextIndex, int32 NumContexts)
		{
			FSdfEvalContext Result;
			Result.RegisterBank.SetNumUninitialized(NumRegisters);

			return Result;
		},
		[
			&Result,
			Points,
			&SdfExpr,
			WavesPerBatch
		](FSdfEvalContext& Context, int32 BatchId)
		{
			TArray<FTemporalRegister, TInlineAllocator<8>>& RegisterBank = Context.RegisterBank;

			const uint8* ExprBegin = SdfExpr.ByteCode.GetData();
			const uint8* ExprEnd   = ExprBegin + SdfExpr.ByteCode.Num();

			int32 BatchBegin = BatchId*WavesPerBatch*WaveSizeInElems;
			int32 BatchEnd   = FMath::Min(BatchBegin + WavesPerBatch*WaveSizeInElems, Points.Num());

			TConstArrayView<FVector3f> BatchPoints = TConstArrayView<FVector3f>(Points.GetData() + BatchBegin, BatchEnd - BatchBegin); 

			const int32 NumWaves = FMath::DivideAndRoundUp<int32>(BatchPoints.Num(), WaveSizeInElems);

			VectorSoAVec3f& SoAPoints = Context.SoAPoints;
			for (int32 WaveIndex = 0; WaveIndex < NumWaves; ++WaveIndex)
			{
				const int32 WaveBegin    = WaveIndex*WaveSizeInElems;
				const int32 WaveEnd      = FMath::Min(WaveBegin + WaveSizeInElems, BatchPoints.Num()); 
				const int32 NumWaveElems = WaveEnd - WaveBegin;
				const int32 NumWaveVecs  = FMath::DivideAndRoundUp(NumWaveElems, 4);

				TConstArrayView<FVector3f> WavePoints = TConstArrayView<FVector3f>(BatchPoints.GetData() + WaveBegin, NumWaveElems);

				PrepareWavePositions(SoAPoints, WavePoints);

				for (const uint8* ExprHead = ExprBegin; ExprHead != ExprEnd; )
				{
					FSdfExprEvalOpCode OpCode;
					FMemory::Memcpy(&OpCode, ExprHead, sizeof(OpCode));
					ExprHead += sizeof(OpCode);

					const FTemporalRegister* SrcReg = &RegisterBank[OpCode.SrcReg];
						  FTemporalRegister* DstReg = &RegisterBank[OpCode.DstReg];			

					switch (OpCode.OpType)
					{
						case ESdfOpEvalType::NoOp:
						{
							break;
						}
						case ESdfOpEvalType::Halt:
						{
							ExprHead = ExprEnd;
							break;
						}
						case ESdfOpEvalType::Negate:
						{
							EvalNegate(DstReg, SrcReg, NumWaveVecs); 
							break;
						}
						case ESdfOpEvalType::Min:
						{
							EvalMin(DstReg, DstReg, SrcReg, NumWaveVecs); 
							break; 
						}
						case ESdfOpEvalType::Max:
						{
							EvalMax(DstReg, DstReg, SrcReg, NumWaveVecs); 
							break;
						}
						case ESdfOpEvalType::Subtract:
						{
							EvalSubtract(DstReg, DstReg, SrcReg, NumWaveVecs);
							break;
						}
						case ESdfOpEvalType::XOr:
						{
							EvalXOr(DstReg, DstReg, SrcReg, NumWaveVecs);
							break;
						}
						case ESdfOpEvalType::EvalPlane: 
						{
							ExprHead = ConsumeAndEvalPlane(ExprHead, SoAPoints, DstReg, NumWaveVecs); 
							break;
						}
						case ESdfOpEvalType::EvalSphere:
						{
							ExprHead = ConsumeAndEvalShpere(ExprHead, SoAPoints, DstReg, NumWaveVecs); 
							break;
						}
						case ESdfOpEvalType::EvalAABox:
						{
							ExprHead = ConsumeAndEvalAABBox(ExprHead, SoAPoints, DstReg, NumWaveVecs); 
							break;
						}
						case ESdfOpEvalType::EvalOrientedBox:
						{
							ExprHead = ConsumeAndEvalOrientedBox(ExprHead, SoAPoints, DstReg, NumWaveVecs); 
							break;
						}
						case ESdfOpEvalType::EvalCapsule:
						{
							ExprHead = ConsumeAndEvalCapsule(ExprHead, SoAPoints, DstReg, NumWaveVecs); 
							break;
						}
						default: 
						{
							check(false); 
							ExprHead = ExprEnd;
							break;
						}
					};
				}

				SetInOutTestBits(BatchBegin + WaveBegin, NumWaveElems, &RegisterBank[SdfExpr.ResultRegister], Result);
			}
		});
	}


	void MeshClipClassifyVerticesWithSdfEvaluation(TBitArray<>& OutResult, TNotNull<const FMesh*> Mesh, const FCompiledPrimitiveSdfExpr& SdfExpr)
	{
		MeshBufferIteratorConst<EMeshBufferFormat::Float32, float, 3> BasePositionIter(Mesh->GetVertexBuffers(), EMeshBufferSemantic::Position);
		
		if (!BasePositionIter.ptr())
		{
			return;
		}

		TArrayView<const FVector3f> PositionsView = TArrayView<const FVector3f>(reinterpret_cast<const FVector3f*>(BasePositionIter.ptr()), Mesh->GetVertexCount());

		OutResult.Init(false, PositionsView.Num());

		EvalSdfExprInOutTest(PositionsView, SdfExpr, OutResult);
	}

}
