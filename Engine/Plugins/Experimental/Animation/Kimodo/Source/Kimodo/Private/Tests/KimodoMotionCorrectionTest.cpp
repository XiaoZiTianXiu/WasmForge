// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "KimodoCorrectionTestData.h"
#include "AnimGenOfflineCoordinatePolicy.h"
#include "AnimGenOfflineBoneMath.h"
#include "Misc/AutomationTest.h"
#include "MotionCorrection/AnimProcessing/TrajectoryCorrector.h"
#include "MotionCorrection/AnimProcessing/Utility.h"

// 1. Build difference matrices with velocity and acceleration weights and verify their coefficients and weight count boundaries.
// 2. Supply undersized weight vectors and verify the matrices fall back to unweighted coefficients.
// 3. Solve scalar trajectories and compare weighted and fallback analytical solutions while verifying exact endpoint pins.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoVelocityWeightTest, "Animation.AnimGenOffline.Kimodo.Numerical.VelocityWeights",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoVelocityWeightTest::RunTest(const FString& Parameters)
{
	Eigen::VectorXd Weights(4);
	Weights << 2.0, 3.0, 5.0, 7.0;
	Eigen::SparseMatrix<double> Velocity;
	Eigen::SparseMatrix<double> Acceleration;
	UE::Kimodo::FTrajectoryCorrector::ComputeDiffMats(Velocity, Acceleration, 4, Weights);
	if (!TestEqual(TEXT("Three velocity intervals"), static_cast<int32>(Velocity.rows()), 3) ||
		!TestEqual(TEXT("Four velocity columns"), static_cast<int32>(Velocity.cols()), 4) ||
		!TestEqual(TEXT("Two acceleration intervals"), static_cast<int32>(Acceleration.rows()), 2) ||
		!TestEqual(TEXT("Four acceleration columns"), static_cast<int32>(Acceleration.cols()), 4))
	{
		return false;
	}
	for (int32 RowIndex = 0; RowIndex < 3; ++RowIndex)
	{
		for (int32 ColumnIndex = 0; ColumnIndex < 4; ++ColumnIndex)
		{
			const double Expected = ColumnIndex == RowIndex ? -Weights[RowIndex] :
				(ColumnIndex == RowIndex + 1 ? Weights[RowIndex] : 0.0);
			TestEqual(TEXT("Weighted velocity coefficient"), Velocity.coeff(RowIndex, ColumnIndex), Expected);
		}
	}
	for (int32 RowIndex = 0; RowIndex < 2; ++RowIndex)
	{
		for (int32 ColumnIndex = 0; ColumnIndex < 4; ++ColumnIndex)
		{
			const double Expected = ColumnIndex == RowIndex + 1 ? 2.0 :
				((ColumnIndex == RowIndex || ColumnIndex == RowIndex + 2) ? -1.0 : 0.0);
			TestEqual(TEXT("Acceleration stays unweighted"), Acceleration.coeff(RowIndex, ColumnIndex), Expected);
		}
	}

	const Eigen::SparseMatrix<double> WeightedVelocity = Velocity;
	const Eigen::VectorXd IntervalWeights = Weights.head(3);
	UE::Kimodo::FTrajectoryCorrector::ComputeDiffMats(Velocity, Acceleration, 4, IntervalWeights);
	TestTrue(TEXT("One weight per interval matches one weight per frame"), Velocity.isApprox(WeightedVelocity));

	Eigen::SparseMatrix<double> UnweightedVelocity;
	Eigen::SparseMatrix<double> UnweightedAcceleration;
	UE::Kimodo::FTrajectoryCorrector::ComputeDiffMats(UnweightedVelocity, UnweightedAcceleration, 4);
	TestTrue(TEXT("Interval weights leave acceleration unchanged"), Acceleration.isApprox(UnweightedAcceleration));
	UE::Kimodo::FTrajectoryCorrector::ComputeDiffMats(Velocity, Acceleration, 4, Eigen::VectorXd());
	TestTrue(TEXT("Empty weights produce unweighted velocity"), Velocity.isApprox(UnweightedVelocity));
	TestTrue(TEXT("Empty weights leave acceleration unchanged"), Acceleration.isApprox(UnweightedAcceleration));

	const Eigen::VectorXd InsufficientWeights = Weights.head(2);
	UE::Kimodo::FTrajectoryCorrector::ComputeDiffMats(Velocity, Acceleration, 4, InsufficientWeights);
	TestTrue(TEXT("Insufficient weights leave all velocity rows unweighted"), Velocity.isApprox(UnweightedVelocity));
	TestTrue(TEXT("Insufficient weights leave acceleration unchanged"), Acceleration.isApprox(UnweightedAcceleration));

	Eigen::VectorXd Margins(3);
	Margins << 0.0, -1.0, 0.0;
	Eigen::VectorXd StationaryWeights(3);
	StationaryWeights << 10.0, 1.0, 1.0;
	Eigen::MatrixXd Reference = Eigen::MatrixXd::Zero(3, 1);
	Eigen::MatrixXd Targets = Reference;
	Targets(2, 0) = 1.0;
	Eigen::MatrixXd Corrected = Reference;
	UE::Kimodo::FTrajectoryCorrector Corrector(Margins, 0.0f, 1.0f, 0.0f, StationaryWeights);
	Corrector.Interpolate(Corrected, Targets, Reference);
	TestTrue(TEXT("Stationary interval follows the weighted analytical solution"),
		FMath::IsNearlyEqual(Corrected(1, 0), 1.0 / 101.0, 1.e-9));
	TestEqual(TEXT("Start pin remains exact"), Corrected(0, 0), 0.0);
	TestEqual(TEXT("End pin remains exact"), Corrected(2, 0), 1.0);

	const Eigen::VectorXd SingleWeight = Eigen::VectorXd::Constant(1, 7.0);
	UE::Kimodo::FTrajectoryCorrector FallbackCorrector(Margins, 0.0f, 1.0f, 0.0f, SingleWeight);
	Corrected = Reference;
	FallbackCorrector.Interpolate(Corrected, Targets, Reference);
	TestTrue(TEXT("Insufficient weights use the unweighted analytical solution"),
		FMath::IsNearlyEqual(Corrected(1, 0), 0.5, 1.e-9));
	TestEqual(TEXT("Fallback start pin remains exact"), Corrected(0, 0), 0.0);
	TestEqual(TEXT("Fallback end pin remains exact"), Corrected(2, 0), 1.0);
	return true;
}

// 1. Build velocity and acceleration difference matrices for zero, one, two, and four frames and check every dimension and coefficient.
// 2. Seed a frame zero full pose pin with changed root X, root height, and one joint rotation and run native correction.
// 3. Verify empty clips stay empty, single frame clips stay unchanged, and multiple frame clips satisfy those frame zero values.
// 4. Verify all corrected positions and rotations are finite.
// 5. Reject mismatched joint reference dimensions and an invalid hierarchy without modifying the original motion arrays.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoShortMotionTest, "Animation.AnimGenOffline.Kimodo.Numerical.ShortMotion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoShortMotionTest::RunTest(const FString& Parameters)
{
	Eigen::SparseMatrix<double> Velocity(2, 3);
	Eigen::SparseMatrix<double> Acceleration(3, 2);
	for (const int32 NumFrames : { 0, 1, 2, 4 })
	{
		UE::Kimodo::FTrajectoryCorrector::ComputeDiffMats(Velocity, Acceleration, NumFrames);
		const int32 NumVelocityRows = FMath::Max(0, NumFrames - 1);
		const int32 NumAccelerationRows = FMath::Max(0, NumFrames - 2);
		if (!TestEqual(TEXT("Velocity row count"), static_cast<int32>(Velocity.rows()), NumVelocityRows) ||
			!TestEqual(TEXT("Velocity column count"), static_cast<int32>(Velocity.cols()), NumFrames) ||
			!TestEqual(TEXT("Acceleration row count"), static_cast<int32>(Acceleration.rows()), NumAccelerationRows) ||
			!TestEqual(TEXT("Acceleration column count"), static_cast<int32>(Acceleration.cols()), NumFrames))
		{
			return false;
		}
		for (int32 RowIndex = 0; RowIndex < NumVelocityRows; ++RowIndex)
		{
			for (int32 ColumnIndex = 0; ColumnIndex < NumFrames; ++ColumnIndex)
			{
				const double Expected = ColumnIndex == RowIndex ? -1.0 : (ColumnIndex == RowIndex + 1 ? 1.0 : 0.0);
				TestEqual(TEXT("Velocity coefficient"), Velocity.coeff(RowIndex, ColumnIndex), Expected);
			}
		}
		for (int32 RowIndex = 0; RowIndex < NumAccelerationRows; ++RowIndex)
		{
			for (int32 ColumnIndex = 0; ColumnIndex < NumFrames; ++ColumnIndex)
			{
				const double Expected = ColumnIndex == RowIndex + 1 ? 2.0 :
					((ColumnIndex == RowIndex || ColumnIndex == RowIndex + 2) ? -1.0 : 0.0);
				TestEqual(TEXT("Acceleration coefficient"), Acceleration.coeff(RowIndex, ColumnIndex), Expected);
			}
		}
		UE::Kimodo::Tests::FCorrectionTestData Data(NumFrames);
		const TArray<float> OriginalPositions = Data.Arrays[0];
		const TArray<float> OriginalRotations = Data.Arrays[1];
		// Frame zero carries a full pose pin and a target that differs from the source on the root height,
		// the root x, and one joint rotation, so each correction has a distinct value it has to reach.
		constexpr int32 PinnedJointIndex = 1;
		const FQuat4f TargetRotation = FRotator3f(0.0f, 90.0f, 0.0f).Quaternion();
		if (NumFrames > 0)
		{
			Data.Arrays[4][0] = 1.0f;
			Data.Arrays[2][0] = 0.25f;
			Data.Arrays[2][1] = 0.75f;
			// Target rotations are stored wxyz.
			const int32 TargetRotationBase = 4 * PinnedJointIndex;
			Data.Arrays[3][TargetRotationBase + 0] = TargetRotation.W;
			Data.Arrays[3][TargetRotationBase + 1] = TargetRotation.X;
			Data.Arrays[3][TargetRotationBase + 2] = TargetRotation.Y;
			Data.Arrays[3][TargetRotationBase + 3] = TargetRotation.Z;
		}
		TestTrue(TEXT("Valid motion correction succeeds"), Data.Correct());
		if (NumFrames == 0)
		{
			TestTrue(TEXT("Empty clips produce no positions"), Data.Arrays[0].IsEmpty());
			TestTrue(TEXT("Empty clips produce no rotations"), Data.Arrays[1].IsEmpty());
		}
		else if (NumFrames == 1)
		{
			TestTrue(TEXT("Single frame clips preserve positions"), Data.Arrays[0] == OriginalPositions);
			TestTrue(TEXT("Single frame clips preserve rotations"), Data.Arrays[1] == OriginalRotations);
		}
		else
		{
			// A zero margin frame is solved by substitution, so a pinned frame lands on its target exactly.
			TestTrue(TEXT("Multiple frames apply the root pin"), FMath::IsNearlyEqual(Data.Arrays[0][0], 0.25f, 1.e-5f));
			TestTrue(TEXT("Multiple frames apply the root height pin"), FMath::IsNearlyEqual(Data.Arrays[0][1], 0.75f, 1.e-5f));

			const int32 CorrectedRotationBase = 4 * PinnedJointIndex;
			const FQuat4f CorrectedRotation(
				Data.Arrays[1][CorrectedRotationBase + 1], Data.Arrays[1][CorrectedRotationBase + 2],
				Data.Arrays[1][CorrectedRotationBase + 3], Data.Arrays[1][CorrectedRotationBase + 0]);
			// Opposite quaternions describe the same rotation, so compare the absolute dot product.
			TestTrue(TEXT("Multiple frames apply the joint rotation pin"),
				FMath::IsNearlyEqual(FMath::Abs(CorrectedRotation | TargetRotation), 1.0f, 1.e-4f));
			TestFalse(TEXT("The pinned joint leaves the source rotation"), CorrectedRotation.Equals(FQuat4f::Identity, 1.e-3f));
			for (const float Value : Data.Arrays[0])
			{
				TestTrue(TEXT("Corrected positions are finite"), FMath::IsFinite(Value));
			}
			for (const float Value : Data.Arrays[1])
			{
				TestTrue(TEXT("Corrected rotations are finite"), FMath::IsFinite(Value));
			}
		}
	}
	UE::Kimodo::Tests::FCorrectionTestData InvalidData(2);
	const TArray<float> OriginalPositions = InvalidData.Arrays[0];
	const TArray<float> OriginalRotations = InvalidData.Arrays[1];
	InvalidData.Arrays[11].Pop();
	AddExpectedError(TEXT("Joint ref arrays must match joint count"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Invalid reference dimensions are rejected"), InvalidData.Correct());
	TestTrue(TEXT("Invalid reference dimensions preserve positions"), InvalidData.Arrays[0] == OriginalPositions);
	TestTrue(TEXT("Invalid reference dimensions preserve rotations"), InvalidData.Arrays[1] == OriginalRotations);
	InvalidData.Arrays[11].Add(0.0f);
	InvalidData.Parents[1] = InvalidData.Parents.Num();
	AddExpectedError(TEXT("Joint parent index is invalid or cyclic"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Invalid hierarchy is rejected"), InvalidData.Correct());
	TestTrue(TEXT("Invalid hierarchy preserves positions"), InvalidData.Arrays[0] == OriginalPositions);
	TestTrue(TEXT("Invalid hierarchy preserves rotations"), InvalidData.Arrays[1] == OriginalRotations);
	return true;
}

// 1. Convert a rigid transform from Kimodo's Y up meters to Unreal's Z up centimeters.
// 2. Verify the axis swap and normalized rotation, then convert back and compare the original transform.
// 3. Evaluate a three bone hierarchy under a rotated root and compare the descendant's world position.
// 4. Convert world matrices back to local matrices and verify every original bone transform is restored.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoCoordinateMathTest, "Animation.AnimGenOffline.Kimodo.Numerical.CoordinatesAndForwardKinematics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoCoordinateMathTest::RunTest(const FString& Parameters)
{
	const UE::AnimGenOffline::FAnimGenOfflineCoordinatePolicy Policy = UE::AnimGenOffline::MakeBasisSwapMetersPolicy();
	const FTransform ModelTransform(FQuat(FVector::UpVector, 0.7), FVector(1.0, 2.0, 3.0));
	const FMatrix UnrealMatrix = Policy.ModelToUnreal(ModelTransform.ToMatrixNoScale());
	TestTrue(TEXT("Y up meters become Z up centimeters"),
		(UnrealMatrix.GetOrigin() * Policy.ModelToUnrealScale).Equals(FVector(100.0, 300.0, 200.0), 1.e-6));
	TestTrue(TEXT("Basis conversion preserves the full rigid transform on return"),
		Policy.UnrealToModel(UnrealMatrix).Equals(ModelTransform.ToMatrixNoScale(), 1.e-6));
	TestTrue(TEXT("Rotation remains normalized"), UnrealMatrix.ToQuat().IsNormalized());

	const TArray<int32> Parents = { INDEX_NONE, 0, 1 };
	TArray<FMatrix> LocalMatrices;
	LocalMatrices.Add(FTransform(FRotator(0.0, 90.0, 0.0), FVector(10.0, 20.0, 30.0)).ToMatrixNoScale());
	LocalMatrices.Add(FTransform(FVector(5.0, 0.0, 0.0)).ToMatrixNoScale());
	LocalMatrices.Add(FTransform(FVector(0.0, 0.0, 7.0)).ToMatrixNoScale());
	TArray<FMatrix> WorldMatrices;
	UE::AnimGenOffline::FAnimGenOfflineBoneMath::BuildWorldMatrices(1, LocalMatrices, Parents, WorldMatrices);
	if (!TestEqual(TEXT("Every bone has a world matrix"), WorldMatrices.Num(), 3))
	{
		return false;
	}
	TestTrue(TEXT("Child translation follows the rotated parent"), WorldMatrices[2].GetOrigin().Equals(FVector(10.0, 25.0, 37.0), 1.e-6));
	TArray<FMatrix> Recovered;
	Recovered.SetNumUninitialized(LocalMatrices.Num());
	UE::AnimGenOffline::FAnimGenOfflineBoneMath::CalculateLocalFromWorld(1, 3, Parents, WorldMatrices, Recovered);
	for (int32 BoneIndex = 0; BoneIndex < LocalMatrices.Num(); ++BoneIndex)
	{
		TestTrue(TEXT("Forward and inverse kinematics preserve local transforms"), Recovered[BoneIndex].Equals(LocalMatrices[BoneIndex], 1.e-6));
	}
	return true;
}

// 1. Build an eight-frame moving leg with ankle and toe contacts, corrected with and without double ankles.
// 2. Verify frames carrying a full-body pin come back holding the authored pose.
// 3. Remove the pins and verify active contacts change the leg while keeping every transform finite.
// 4. Verify double ankle correction redistributes the leg only where a two bone contact was applied.
// 5. Raise the contact threshold to suppress all contacts and verify the unconstrained motion is preserved.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoContactConstraintTest, "Animation.AnimGenOffline.Kimodo.Numerical.ContactConstraints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoContactConstraintTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Animation;
	constexpr int32 NumFrames = 8;
	const TArray<int32> JointParents = { INDEX_NONE, 0, 1, 2, 3, 4 };
	const TArray<FTransform3f> ReferencePose =
	{
		FTransform3f(FVector3f(0.0f, 1.0f, 0.0f)),
		FTransform3f::Identity,
		FTransform3f(FVector3f(0.0f, -0.4f, 0.2f)),
		FTransform3f(FVector3f(0.0f, -0.35f, -0.2f)),
		FTransform3f(FVector3f(0.0f, -0.1f, 0.0f)),
		FTransform3f(FVector3f(0.0f, -0.1f, 0.2f))
	};
	TArray<TArray<FTransform3f>> OriginalPoses;
	OriginalPoses.Reserve(NumFrames);
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		TArray<FTransform3f>& Pose = OriginalPoses.Add_GetRef(ReferencePose);
		Pose[0].AddToTranslation(FVector3f(0.02f * FrameIndex, 0.0f, 0.0f));
	}
	TArray<float> RootMask;
	RootMask.Init(0.0f, NumFrames);
	TArray<FContactInfo> Contacts;
	Contacts.SetNum(2);
	Contacts[0].JointIndex = 4;
	Contacts[0].ContactType = EIKType::TwoBone;
	Contacts[0].ContactMask.Init(1.0f, NumFrames);
	Contacts[1].JointIndex = 5;
	Contacts[1].ContactType = EIKType::OneBone;
	Contacts[1].ContactMask.Init(1.0f, NumFrames);
	Contacts[1].MinHeight = 0.05f;

	for (const bool bPinnedBoundaries : { false, true })
	{
		TArray<float> FullBodyMask;
		FullBodyMask.Init(0.0f, NumFrames);
		if (bPinnedBoundaries)
		{
			FullBodyMask[0] = 1.0f;
			FullBodyMask[4] = 1.0f;
			FullBodyMask[7] = 1.0f;
		}
		// Double ankle correction only runs off recorded contacts, so a contact free run covers both settings.
		TArray<TArray<FTransform3f>> WithoutContacts = OriginalPoses;
		CorrectMotion(WithoutContacts, OriginalPoses, FullBodyMask, RootMask, {}, {}, JointParents,
			ReferencePose, 0.5f, 0.02f, false);
		for (const float ContactThreshold : { 0.5f, 1.0f })
		{
			TArray<TArray<FTransform3f>> SingleAnklePoses = OriginalPoses;
			CorrectMotion(SingleAnklePoses, OriginalPoses, FullBodyMask, RootMask, Contacts, {}, JointParents,
				ReferencePose, ContactThreshold, 0.02f, false);
			TArray<TArray<FTransform3f>> DoubleAnklePoses = OriginalPoses;
			CorrectMotion(DoubleAnklePoses, OriginalPoses, FullBodyMask, RootMask, Contacts, {}, JointParents,
				ReferencePose, ContactThreshold, 0.02f, true);

			bool bAnyContactChange = false;
			bool bDoubleAnkleDiffers = false;
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				for (int32 BoneIndex = 0; BoneIndex < JointParents.Num(); ++BoneIndex)
				{
					const FTransform3f& SingleAnkle = SingleAnklePoses[FrameIndex][BoneIndex];
					const FTransform3f& DoubleAnkle = DoubleAnklePoses[FrameIndex][BoneIndex];
					const FTransform3f& Authored = OriginalPoses[FrameIndex][BoneIndex];
					TestFalse(TEXT("Contact correction keeps transforms finite"), SingleAnkle.ContainsNaN());
					TestFalse(TEXT("Double ankle correction keeps transforms finite"), DoubleAnkle.ContainsNaN());
					bAnyContactChange |= !SingleAnkle.Equals(WithoutContacts[FrameIndex][BoneIndex], 1.e-4f);
					bDoubleAnkleDiffers |= !DoubleAnkle.Equals(SingleAnkle, 1.e-4f);
					if (FullBodyMask[FrameIndex] > 0.0f)
					{
						TestTrue(TEXT("Full-body pins preserve the authored pose"), SingleAnkle.Equals(Authored, 1.e-4f));
						TestTrue(TEXT("Double ankle correction also preserves the authored pose under a full-body pin"),
							DoubleAnkle.Equals(Authored, 1.e-4f));
					}
				}
			}
			// Both boundaries pinned filters every two bone interval out, and a threshold of one admits none.
			const bool bContactsActive = !bPinnedBoundaries && ContactThreshold < 1.0f;
			TestEqual(TEXT("Only unbounded contacts above the threshold alter the motion"), bAnyContactChange, bContactsActive);
			TestEqual(TEXT("Double ankle correction only changes the leg where a two bone contact was applied"),
				bDoubleAnkleDiffers, bContactsActive);
		}
	}
	return true;
}

// 1. Build shortest arc rotations between parallel, perpendicular, antiparallel, and scaled direction vectors.
// 2. Verify antiparallel rotations are normalized, scaled inputs give the same mapping, and perpendicular directions map correctly.
// 3. Verify the antiparallel fallback axis is perpendicular to the source direction.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoRotationBetweenTest, "Animation.AnimGenOffline.Kimodo.Numerical.RotationBetween",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoRotationBetweenTest::RunTest(const FString& Parameters)
{
	const TArray<FVector3f> Directions =
	{
		FVector3f(0.0f, 1.0f, 0.0f),
		FVector3f(0.0f, -1.0f, 0.0f),
		FVector3f(1.0f, 0.0f, 0.0f),
		FVector3f(0.0f, 0.0f, 1.0f),
		FVector3f(1.0f, 2.0f, -3.0f).GetSafeNormal()
	};
	for (const FVector3f& From : Directions)
	{
		const FVector3f To = -From;
		const FQuat4f Antiparallel = FQuat4f::FindBetweenNormals(From, To);
		TestTrue(TEXT("Antiparallel rotation stays normalized"), Antiparallel.IsNormalized());
		TestTrue(TEXT("Antiparallel rotation maps the source onto the target"), Antiparallel.RotateVector(From).Equals(To, 1.e-4f));
		// A half turn about an axis with any component along the source cannot land on the opposite direction.
		TestTrue(TEXT("Antiparallel fallback axis is perpendicular to the source"),
			FMath::IsNearlyZero(FVector3f::DotProduct(Antiparallel.GetRotationAxis(), From), 1.e-4f));

		// The solver feeds unnormalized bone vectors, so the same guarantee has to hold with a magnitude.
		const FQuat4f Scaled = FQuat4f::FindBetweenVectors(From * 3.0f, To * 7.0f);
		TestTrue(TEXT("Antiparallel rotation ignores input magnitude"), Scaled.RotateVector(From).Equals(To, 1.e-4f));

		TestTrue(TEXT("Identical directions produce no rotation"),
			FQuat4f::FindBetweenNormals(From, From).Rotator().IsNearlyZero(1.e-3f));

		const FVector3f Perpendicular = FVector3f::CrossProduct(From, FVector3f(0.37f, -0.51f, 0.78f)).GetSafeNormal();
		TestTrue(TEXT("Perpendicular directions map onto each other"),
			FQuat4f::FindBetweenNormals(From, Perpendicular).RotateVector(From).Equals(Perpendicular, 1.e-4f));
	}
	return true;
}

// 1. Pin the first and last frame of a six frame clip to targets with changed root height, root XZ, and one joint rotation.
// 2. Verify those zero margin frames reach the targets through exact substitution.
// 3. Verify interior frames move away from the source while the joint whose target equals its source stays unchanged.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoTargetCorrectionTest, "Animation.AnimGenOffline.Kimodo.Numerical.TargetCorrection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoTargetCorrectionTest::RunTest(const FString& Parameters)
{
	using namespace UE::Kimodo::Animation;
	constexpr int32 NumFrames = 6;
	constexpr int32 RotatedJointIndex = 2;
	constexpr int32 UntargetedJointIndex = 1;
	const TArray<int32> JointParents = { INDEX_NONE, 0, 1, 2 };
	const TArray<FTransform3f> ReferencePose =
	{
		FTransform3f(FVector3f(0.0f, 1.0f, 0.0f)),
		FTransform3f(FVector3f(0.0f, 0.3f, 0.0f)),
		FTransform3f(FVector3f(0.0f, 0.3f, 0.0f)),
		FTransform3f(FVector3f(0.0f, 0.3f, 0.0f))
	};
	const FVector3f TargetRootTranslation(0.5f, 1.4f, -0.25f);
	const FQuat4f TargetRotation = FRotator3f(0.0f, 90.0f, 0.0f).Quaternion();

	TArray<TArray<FTransform3f>> SourcePoses;
	SourcePoses.Init(ReferencePose, NumFrames);
	TArray<TArray<FTransform3f>> TargetPoses = SourcePoses;
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		TargetPoses[FrameIndex][0].SetTranslation(TargetRootTranslation);
		TargetPoses[FrameIndex][RotatedJointIndex].SetRotation(TargetRotation);
	}

	TArray<float> RootMask;
	RootMask.Init(0.0f, NumFrames);
	TArray<float> FullBodyMask;
	FullBodyMask.Init(0.0f, NumFrames);
	FullBodyMask[0] = 1.0f;
	FullBodyMask[NumFrames - 1] = 1.0f;

	TArray<TArray<FTransform3f>> CorrectedPoses = SourcePoses;
	CorrectMotion(CorrectedPoses, TargetPoses, FullBodyMask, RootMask, {}, {}, JointParents, ReferencePose, 0.5f, 0.02f, false);

	for (const int32 PinnedFrame : { 0, NumFrames - 1 })
	{
		TestTrue(TEXT("Pinned frames reach the target root translation"),
			CorrectedPoses[PinnedFrame][0].GetTranslation().Equals(TargetRootTranslation, 1.e-4f));
		// Opposite quaternions describe the same rotation, so compare the absolute dot product.
		TestTrue(TEXT("Pinned frames reach the target joint rotation"),
			FMath::IsNearlyEqual(FMath::Abs(CorrectedPoses[PinnedFrame][RotatedJointIndex].GetRotation() | TargetRotation), 1.0f, 1.e-4f));
	}
	for (int32 FrameIndex = 1; FrameIndex < NumFrames - 1; ++FrameIndex)
	{
		TestFalse(TEXT("Interior frames leave the source root translation"),
			CorrectedPoses[FrameIndex][0].GetTranslation().Equals(ReferencePose[0].GetTranslation(), 1.e-3f));
		TestFalse(TEXT("Interior frames leave the source joint rotation"),
			CorrectedPoses[FrameIndex][RotatedJointIndex].GetRotation().Equals(FQuat4f::Identity, 1.e-3f));
	}
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		TestTrue(TEXT("A joint whose target matches the source keeps the source rotation"),
			CorrectedPoses[FrameIndex][UntargetedJointIndex].GetRotation().Equals(FQuat4f::Identity, 1.e-3f));
	}
	return true;
}

// 1. Hold the root still across eight frames so only the contact solver has anything to correct.
// 2. Flag both toes as in contact on every frame, which is only reachable because each foot has a child joint.
// 3. Verify each toe is held at its own reference height, which differs between the two sides.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoToeContactTest, "Animation.AnimGenOffline.Kimodo.Numerical.ToeContacts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoToeContactTest::RunTest(const FString& Parameters)
{
	using FTestData = UE::Kimodo::Tests::FCorrectionTestData;
	constexpr int32 NumFrames = 8;
	FTestData Data(NumFrames);
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		Data.Arrays[0][FrameIndex * 3] = 0.0f;
		Data.Arrays[2][FrameIndex * 3] = 0.0f;
		// Contacts are packed per frame as left heel, left toe, right heel, right toe.
		Data.Arrays[10][FrameIndex * 4 + 1] = 1.0f;
		Data.Arrays[10][FrameIndex * 4 + 3] = 1.0f;
	}
	if (!TestTrue(TEXT("Toe contact correction succeeds"), Data.Correct()))
	{
		return false;
	}

	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		const TArray<FTransform3f> Pose = Data.BuildPose(FrameIndex);
		const float LeftToeHeight =
			UE::Kimodo::Animation::JointLocalToGlobal(Data.Parents, FTestData::LeftToeIndex, Pose).GetTranslation().Y;
		const float RightToeHeight =
			UE::Kimodo::Animation::JointLocalToGlobal(Data.Parents, FTestData::RightToeIndex, Pose).GetTranslation().Y;
		TestTrue(TEXT("The left toe is held at the left toe reference height"),
			FMath::IsNearlyEqual(LeftToeHeight, FTestData::LeftToeReferenceHeight, 1.e-3f));
		TestTrue(TEXT("The right toe is held at the right toe reference height"),
			FMath::IsNearlyEqual(RightToeHeight, FTestData::RightToeReferenceHeight, 1.e-3f));
	}
	return true;
}

#endif
