// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindProjectedAreaFit.h"

#if WITH_EDITOR

#include <limits>

namespace UE::DynamicWind
{
namespace
{
    constexpr int32 CoefficientCount = 6;
    constexpr double SqrtTwo = 1.4142135623730950488;

    struct FTensor
    {
        double Values[CoefficientCount] = {};
    };

    struct FSample
    {
        FTensor Basis;
        double Area = 0.0;
    };

    double Dot(const FTensor& A, const FTensor& B)
    {
        double Result = 0.0;
        for (int32 Index = 0; Index < CoefficientCount; ++Index)
        {
            Result += A.Values[Index] * B.Values[Index];
        }
        return Result;
    }

    FTensor MakeBasis(const FVector3f& Direction)
    {
        const FVector3d Unit = FVector3d(Direction) / FVector3d(Direction).Length();
        return {{Unit.X * Unit.X, Unit.Y * Unit.Y, Unit.Z * Unit.Z,
            SqrtTwo * Unit.X * Unit.Y, SqrtTwo * Unit.X * Unit.Z, SqrtTwo * Unit.Y * Unit.Z}};
    }

    template <int32 Size>
    void Diagonalize(double (&Matrix)[Size][Size], double (&Vectors)[Size][Size])
    {
        for (int32 Row = 0; Row < Size; ++Row)
        {
            for (int32 Column = 0; Column < Size; ++Column)
            {
                Vectors[Row][Column] = Row == Column ? 1.0 : 0.0;
            }
        }

        for (int32 Iteration = 0; Iteration < 32 * Size * Size; ++Iteration)
        {
            int32 P = 0;
            int32 Q = 1;
            double Largest = 0.0;
            double Magnitude = 0.0;
            for (int32 Row = 0; Row < Size; ++Row)
            {
                Magnitude = FMath::Max(Magnitude, FMath::Abs(Matrix[Row][Row]));
                for (int32 Column = Row + 1; Column < Size; ++Column)
                {
                    if (FMath::Abs(Matrix[Row][Column]) > Largest)
                    {
                        Largest = FMath::Abs(Matrix[Row][Column]);
                        P = Row;
                        Q = Column;
                    }
                }
            }

            if (Largest <= 1.0e-15 * FMath::Max(Magnitude, Largest))
            {
                break;
            }

            const double Angle = 0.5 * FMath::Atan2(2.0 * Matrix[P][Q], Matrix[Q][Q] - Matrix[P][P]);
            const double C = FMath::Cos(Angle);
            const double S = FMath::Sin(Angle);
            const double PP = Matrix[P][P];
            const double QQ = Matrix[Q][Q];
            const double PQ = Matrix[P][Q];
            Matrix[P][P] = C * C * PP - 2.0 * C * S * PQ + S * S * QQ;
            Matrix[Q][Q] = S * S * PP + 2.0 * C * S * PQ + C * C * QQ;
            Matrix[P][Q] = 0.0;
            Matrix[Q][P] = 0.0;
            for (int32 Index = 0; Index < Size; ++Index)
            {
                if (Index != P && Index != Q)
                {
                    const double IP = Matrix[Index][P];
                    const double IQ = Matrix[Index][Q];
                    Matrix[Index][P] = C * IP - S * IQ;
                    Matrix[P][Index] = Matrix[Index][P];
                    Matrix[Index][Q] = S * IP + C * IQ;
                    Matrix[Q][Index] = Matrix[Index][Q];
                }

                const double VP = Vectors[Index][P];
                const double VQ = Vectors[Index][Q];
                Vectors[Index][P] = C * VP - S * VQ;
                Vectors[Index][Q] = S * VP + C * VQ;
            }
        }
    }

    double ProjectPositiveSemidefinite(FTensor& Tensor)
    {
        double Matrix[3][3] =
        {
            {Tensor.Values[0], Tensor.Values[3] / SqrtTwo, Tensor.Values[4] / SqrtTwo},
            {Tensor.Values[3] / SqrtTwo, Tensor.Values[1], Tensor.Values[5] / SqrtTwo},
            {Tensor.Values[4] / SqrtTwo, Tensor.Values[5] / SqrtTwo, Tensor.Values[2]}
        };
        double Vectors[3][3];
        Diagonalize(Matrix, Vectors);
        const double MinimumEigenvalue = FMath::Min3(Matrix[0][0], Matrix[1][1], Matrix[2][2]);
        double Projected[3][3] = {};
        for (int32 Axis = 0; Axis < 3; ++Axis)
        {
            const double Eigenvalue = FMath::Max(0.0, Matrix[Axis][Axis]);
            for (int32 Row = 0; Row < 3; ++Row)
            {
                for (int32 Column = 0; Column < 3; ++Column)
                {
                    Projected[Row][Column] += Eigenvalue * Vectors[Row][Axis] * Vectors[Column][Axis];
                }
            }
        }
        Tensor = {{Projected[0][0], Projected[1][1], Projected[2][2],
            SqrtTwo * Projected[0][1], SqrtTwo * Projected[0][2], SqrtTwo * Projected[1][2]}};
        return MinimumEigenvalue;
    }

    double EvaluateError(const FTensor& Tensor, TConstArrayView<FSample> Samples)
    {
        double Error = 0.0;
        for (const FSample& Sample : Samples)
        {
            const double Residual = FMath::Sqrt(FMath::Max(0.0, Dot(Tensor, Sample.Basis))) - Sample.Area;
            Error += Residual * Residual;
        }
        return Error / Samples.Num();
    }

    void OptimizeAmplitude(FTensor& Tensor, TConstArrayView<FSample> Samples)
    {
        double Numerator = 0.0;
        double Denominator = 0.0;
        for (const FSample& Sample : Samples)
        {
            const double Prediction = FMath::Sqrt(FMath::Max(0.0, Dot(Tensor, Sample.Basis)));
            Numerator += Prediction * Sample.Area;
            Denominator += Prediction * Prediction;
        }

        if (Denominator > 0.0)
        {
            const double Amplitude = Numerator / Denominator;
            for (double& Value : Tensor.Values)
            {
                Value *= Amplitude * Amplitude;
            }
        }
    }

    FTensor Solve(TConstArrayView<FSample> Samples)
    {
        double Normal[CoefficientCount][CoefficientCount] = {};
        double RightHandSide[CoefficientCount] = {};
        for (const FSample& Sample : Samples)
        {
            for (int32 Row = 0; Row < CoefficientCount; ++Row)
            {
                RightHandSide[Row] += Sample.Basis.Values[Row] * Sample.Area * Sample.Area;
                for (int32 Column = 0; Column < CoefficientCount; ++Column)
                {
                    Normal[Row][Column] += Sample.Basis.Values[Row] * Sample.Basis.Values[Column];
                }
            }
        }

        double Vectors[CoefficientCount][CoefficientCount];
        Diagonalize(Normal, Vectors);
        double LargestEigenvalue = 0.0;
        for (int32 Axis = 0; Axis < CoefficientCount; ++Axis)
        {
            LargestEigenvalue = FMath::Max(LargestEigenvalue, Normal[Axis][Axis]);
        }
        FTensor Tensor;
        for (int32 Axis = 0; Axis < CoefficientCount; ++Axis)
        {
            if (Normal[Axis][Axis] > 1.0e-12 * LargestEigenvalue)
            {
                double Projection = 0.0;
                for (int32 Row = 0; Row < CoefficientCount; ++Row)
                {
                    Projection += Vectors[Row][Axis] * RightHandSide[Row];
                }
                for (int32 Row = 0; Row < CoefficientCount; ++Row)
                {
                    Tensor.Values[Row] += Vectors[Row][Axis] * Projection / Normal[Axis][Axis];
                }
            }
        }
        ProjectPositiveSemidefinite(Tensor);
        OptimizeAmplitude(Tensor, Samples);

        double Error = EvaluateError(Tensor, Samples);
        for (int32 Iteration = 0; Iteration < 64 && Error > 1.0e-20; ++Iteration)
        {
            FTensor Gradient;
            for (const FSample& Sample : Samples)
            {
                const double Prediction = FMath::Sqrt(FMath::Max(0.0, Dot(Tensor, Sample.Basis)));
                const double Factor = (1.0 - Sample.Area / FMath::Max(Prediction, 1.0e-10)) / Samples.Num();
                for (int32 Index = 0; Index < CoefficientCount; ++Index)
                {
                    Gradient.Values[Index] += Factor * Sample.Basis.Values[Index];
                }
            }

            double Step = 1.0 / FMath::Max(1.0, FMath::Sqrt(Dot(Gradient, Gradient)));
            bool bImproved = false;
            for (int32 Trial = 0; Trial < 24; ++Trial)
            {
                FTensor Candidate = Tensor;
                for (int32 Index = 0; Index < CoefficientCount; ++Index)
                {
                    Candidate.Values[Index] -= Step * Gradient.Values[Index];
                }
                ProjectPositiveSemidefinite(Candidate);
                OptimizeAmplitude(Candidate, Samples);
                const double CandidateError = EvaluateError(Candidate, Samples);
                if (FMath::IsFinite(CandidateError) && CandidateError < Error - 1.0e-14 * FMath::Max(Error, 1.0e-12))
                {
                    Tensor = Candidate;
                    Error = CandidateError;
                    bImproved = true;
                    break;
                }
                Step *= 0.5;
            }

            if (!bImproved)
            {
                break;
            }
        }
        return Tensor;
    }
}

FTensor GetShape(const FProjectedAreaFitResult& Result)
{
    return {{Result.TensorDiagonal.X, Result.TensorDiagonal.Y, Result.TensorDiagonal.Z,
        SqrtTwo * Result.TensorOffDiagonal.X, SqrtTwo * Result.TensorOffDiagonal.Y,
        SqrtTwo * Result.TensorOffDiagonal.Z}};
}

FProjectedAreaFitResult FitProjectedAreaTensor(
    TConstArrayView<FVector3f> Directions, TConstArrayView<double> AreasM2)
{
    if (Directions.Num() == 0 || Directions.Num() != AreasM2.Num())
    {
        return {};
    }

    double MaxArea = 0.0;
    for (int32 Index = 0; Index < Directions.Num(); ++Index)
    {
        const FVector3f& Direction = Directions[Index];
        if (!FMath::IsFinite(AreasM2[Index]) || AreasM2[Index] < 0.0
            || !FMath::IsFinite(Direction.X) || !FMath::IsFinite(Direction.Y) || !FMath::IsFinite(Direction.Z)
            || FVector3d(Direction).SquaredLength() <= 0.0)
        {
            return {};
        }
        MaxArea = FMath::Max(MaxArea, AreasM2[Index]);
    }
    if (MaxArea <= 0.0)
    {
        return {};
    }

    TArray<FSample, TInlineAllocator<128>> Samples;
    Samples.Reserve(Directions.Num());
    for (int32 Index = 0; Index < Directions.Num(); ++Index)
    {
        Samples.Add({MakeBasis(Directions[Index]), AreasM2[Index] / MaxArea});
    }

    const FTensor Tensor = Solve(Samples);
    const double MeanEigenvalue = (Tensor.Values[0] + Tensor.Values[1] + Tensor.Values[2]) / 3.0;
    if (!FMath::IsFinite(MeanEigenvalue) || MeanEigenvalue <= 0.0)
    {
        return {};
    }

    const double Scale = FMath::Sqrt(MeanEigenvalue) * MaxArea;
    if (!FMath::IsFinite(Scale) || Scale > std::numeric_limits<float>::max() || Scale <= 0.0)
    {
        return {};
    }

    FProjectedAreaFitResult Result;
    Result.AreaScaleM2 = static_cast<float>(Scale);
    if (Result.AreaScaleM2 <= 0.0f)
    {
        return {};
    }

    Result.TensorDiagonal = FVector3f(Tensor.Values[0] / MeanEigenvalue,
        Tensor.Values[1] / MeanEigenvalue, Tensor.Values[2] / MeanEigenvalue);
    Result.TensorOffDiagonal = FVector3f(Tensor.Values[3] / (SqrtTwo * MeanEigenvalue),
        Tensor.Values[4] / (SqrtTwo * MeanEigenvalue), Tensor.Values[5] / (SqrtTwo * MeanEigenvalue));

    FTensor RoundedShape = GetShape(Result);
    const double MinimumEigenvalue = ProjectPositiveSemidefinite(RoundedShape);
    if (MinimumEigenvalue < 0.0)
    {
        const float Correction = static_cast<float>(-MinimumEigenvalue + 2.0e-7);
        Result.TensorDiagonal += FVector3f(Correction);
        const float Normalization = 3.0f / (Result.TensorDiagonal.X + Result.TensorDiagonal.Y + Result.TensorDiagonal.Z);
        Result.TensorDiagonal *= Normalization;
        Result.TensorOffDiagonal *= Normalization;
    }

    const FTensor Shape = GetShape(Result);
    const double NormalizedScale = double(Result.AreaScaleM2) / MaxArea;
    double ErrorSum = 0.0;
    double MaximumError = 0.0;
    for (const FSample& Sample : Samples)
    {
        const double Prediction = NormalizedScale * FMath::Sqrt(FMath::Max(0.0, Dot(Shape, Sample.Basis)));
        const double Error = FMath::Abs(Prediction - Sample.Area);
        ErrorSum += Error * Error;
        MaximumError = FMath::Max(MaximumError, Error);
    }

    const double RmsError = FMath::Sqrt(ErrorSum / Samples.Num());
    if (!FMath::IsFinite(RmsError) || !FMath::IsFinite(MaximumError)
        || MaximumError > std::numeric_limits<float>::max())
    {
        return {};
    }

    Result.RelativeRmsError = static_cast<float>(RmsError);
    Result.MaxRelativeError = static_cast<float>(MaximumError);
    Result.bIsValid = true;
    return Result;
}
}

#endif // WITH_EDITOR
