// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigGizmoLibrary.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

// A control shape is placed under the control it represents, so a non-uniform scale on the control
// has to stretch the shape along the control's axes. FTransform multiplication cannot do that - it
// combines the two scales component wise, which stretches the shape along its own rotated axes
// instead.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigShapeComposeShapeTransform, "Animation.ControlRig.Shape.ComposeShapeTransform", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControlRigShapeComposeShapeTransform::RunTest(const FString& Parameters)
{
	// this rotation puts the shape's local Z along the parent's X and its local X along the parent's -Z
	const FTransform ShapeTransform(FQuat(FVector::YAxisVector, UE_HALF_PI));

	{
		FTransform ParentTransform = FTransform::Identity;
		ParentTransform.SetScale3D(FVector(3.f, 1.f, 1.f));

		const FTransform Composed = UControlRigShapeLibrary::ComposeShapeTransform(ShapeTransform, ParentTransform);

		const FVector ShapeZ = Composed.TransformPosition(FVector(0.f, 0.f, 1.f));
		TestTrue(TEXT("the shape axis along the stretched parent axis is stretched"), ShapeZ.Equals(FVector(3.f, 0.f, 0.f)));

		const FVector ShapeX = Composed.TransformPosition(FVector(1.f, 0.f, 0.f));
		TestTrue(TEXT("the shape axis across the stretched parent axis is left alone"), ShapeX.Equals(FVector(0.f, 0.f, -1.f)));
	}

	// a uniform parent scale has no space to get wrong, so it has to keep matching the plain multiplication
	{
		FTransform ParentTransform(FQuat(FVector::ZAxisVector, UE_HALF_PI), FVector(10.f, 20.f, 30.f));
		ParentTransform.SetScale3D(FVector(2.f, 2.f, 2.f));

		const FTransform Composed = UControlRigShapeLibrary::ComposeShapeTransform(ShapeTransform, ParentTransform);

		TestTrue(TEXT("a uniformly scaled parent composes like a transform multiplication"), Composed.Equals(ShapeTransform * ParentTransform));
	}

	// the shape edit gizmo is placed from the hierarchy's shape transform, which is still composed with
	// a plain multiply. For an axis aligned shape rotation the two routes have to agree on everything
	// but the scale, or the gizmo would no longer sit on the shape it edits.
	{
		FTransform ParentTransform(FQuat(FVector::ZAxisVector, UE_HALF_PI), FVector(10.f, 20.f, 30.f));
		ParentTransform.SetScale3D(FVector(3.f, 1.f, 1.f));

		const FTransform Composed = UControlRigShapeLibrary::ComposeShapeTransform(ShapeTransform, ParentTransform);
		const FTransform Multiplied = ShapeTransform * ParentTransform;

		TestTrue(TEXT("the gizmo and the drawn shape share a pivot"), Composed.GetTranslation().Equals(Multiplied.GetTranslation()));
		TestTrue(TEXT("the gizmo and the drawn shape share an orientation"), Composed.GetRotation().Equals(Multiplied.GetRotation()));
	}

	// scaling a control towards zero sweeps through very small values before reaching it. At zero a row
	// of the matrix product vanishes and FQuat returns the identity for it. All the way down, mirrored or
	// not, the shape has to keep collapsing along the axis the control flattened rather than snap
	// upright or fall back to flattening along its own rotated axis.
	{
		const FVector TinyScales[] = {
			FVector(0.f, 1.f, 1.f),
			FVector(1.e-6f, 1.f, 1.f),
			FVector(1.e-5f, 1.f, 1.f),
			FVector(5.e-5f, 1.f, 1.f),
			FVector(1.e-3f, 1.f, 1.f),
			FVector(1.e-3f, 1.e-2f, 1.f),
			FVector(-1.e-5f, 1.f, 1.f),
			FVector(1.e-5f, -1.f, 1.f)
		};

		for (const FVector& TinyScale : TinyScales)
		{
			FTransform ParentTransform = FTransform::Identity;
			ParentTransform.SetScale3D(TinyScale);

			const FTransform Composed = UControlRigShapeLibrary::ComposeShapeTransform(ShapeTransform, ParentTransform);
			const FMatrix Expected = ShapeTransform.ToMatrixWithScale() * ParentTransform.ToMatrixWithScale();

			TestFalse(
				*FString::Printf(TEXT("a parent scale of %s keeps the shape's rotation"), *TinyScale.ToString()),
				Composed.GetRotation().IsIdentity());

			const EAxis::Type ShapeAxes[] = { EAxis::X, EAxis::Y, EAxis::Z };
			for (const EAxis::Type ShapeAxis : ShapeAxes)
			{
				const FVector Direction = FMatrix::Identity.GetScaledAxis(ShapeAxis);
				TestEqual(
					*FString::Printf(TEXT("a parent scale of %s moves the shape's %s axis where the matrix product does"), *TinyScale.ToString(), *Direction.ToString()),
					Composed.TransformVector(Direction), Expected.GetScaledAxis(ShapeAxis), 1.e-6f);
			}
		}
	}

	// under a shape rotation that is not axis aligned, a flattened control needs a shear to flatten the
	// shape, which a transform cannot hold - the rows of the matrix product end up long but parallel.
	// The shape is not flattened then, it keeps the length of each of its axes in the parent's space,
	// and it has to do so continuously all the way down to zero rather than jump at some threshold.
	// The same holds when the shape itself is scaled towards zero on one axis under a stretched parent -
	// the rows that did not collapse keep the directions the stretch gave them rather than snapping back
	// to the shape's own axes on the way to zero
	for (const bool bCollapseTheShape : { false, true })
	{
		const double TinyScales[] = { 1.e-2, 1.e-3, 1.e-4, 5.e-5, 1.e-5, 1.e-9, 0.0 };
		TOptional<FQuat> PreviousRotation;
		for (const double TinyScale : TinyScales)
		{
			FTransform SkewedShapeTransform(FQuat(FVector::ZAxisVector, UE_PI / 4.0));
			FTransform ParentTransform = FTransform::Identity;
			if (bCollapseTheShape)
			{
				SkewedShapeTransform.SetScale3D(FVector(TinyScale, 1.0, 1.0));
				ParentTransform.SetScale3D(FVector(3.0, 1.0, 1.0));
			}
			else
			{
				ParentTransform.SetScale3D(FVector(TinyScale, 1.0, 1.0));
			}

			const FTransform Composed = UControlRigShapeLibrary::ComposeShapeTransform(SkewedShapeTransform, ParentTransform);
			const FMatrix Expected = SkewedShapeTransform.ToMatrixWithScale() * ParentTransform.ToMatrixWithScale();
			const TCHAR* Collapsed = bCollapseTheShape ? TEXT("a shape") : TEXT("a parent");

			TestTrue(*FString::Printf(TEXT("%s scale of %g under a skewed shape gives a valid transform"), Collapsed, TinyScale), Composed.IsValid());

			const EAxis::Type ShapeAxes[] = { EAxis::X, EAxis::Y, EAxis::Z };
			for (const EAxis::Type ShapeAxis : ShapeAxes)
			{
				const FVector Direction = FMatrix::Identity.GetScaledAxis(ShapeAxis);
				TestTrue(
					*FString::Printf(TEXT("%s scale of %g under a skewed shape keeps the length of the shape's %s axis"), Collapsed, TinyScale, *Direction.ToString()),
					FMath::IsNearlyEqual(Composed.TransformVector(Direction).Size(), Expected.GetScaledAxis(ShapeAxis).Size(), 1.e-4));
			}

			if (PreviousRotation.IsSet())
			{
				TestTrue(
					*FString::Printf(TEXT("%s scale of %g under a skewed shape orients the shape like the scale before it"), Collapsed, TinyScale),
					Composed.GetRotation().Equals(PreviousRotation.GetValue(), 1.e-2));
			}
			PreviousRotation = Composed.GetRotation();
		}
	}

	// a mirrored control stretches the shape just like a scaled one, and mirrored controls are usually set
	// up by negating scale axes - one, two or all three, on the control or on the shape. Negating two is a
	// half turn rather than a mirror, which the fit must not mistake for the unmirrored placement.
	{
		const FVector ShapeScales[] = {
			FVector(1.f, 1.f, 1.f),
			FVector(-1.f, 1.f, 1.f),
			FVector(-1.f, -2.f, 1.f)
		};

		const FVector ParentScales[] = {
			FVector(3.f, 1.f, 1.f),
			FVector(-3.f, 1.f, 1.f),
			FVector(3.f, -1.f, 1.f),
			FVector(-1.f, -1.f, 1.f),
			FVector(-2.f, -1.f, 1.f),
			FVector(1.f, -3.f, -1.f),
			FVector(-2.f, -1.f, -1.f),
			FVector(-3.f, -1.f, -2.f)
		};

		for (const FVector& ShapeScale : ShapeScales)
		{
			for (const FVector& ParentScale : ParentScales)
			{
				FTransform ScaledShapeTransform = ShapeTransform;
				ScaledShapeTransform.SetScale3D(ShapeScale);

				FTransform ParentTransform(FQuat(FVector::ZAxisVector, UE_HALF_PI), FVector(10.f, 20.f, 30.f));
				ParentTransform.SetScale3D(ParentScale);

				const FTransform Composed = UControlRigShapeLibrary::ComposeShapeTransform(ScaledShapeTransform, ParentTransform);
				const FMatrix Expected = ScaledShapeTransform.ToMatrixWithScale() * ParentTransform.ToMatrixWithScale();

				const FVector Points[] = { FVector::XAxisVector, FVector::YAxisVector, FVector::ZAxisVector, FVector(1.f, 2.f, 3.f) };
				for (const FVector& Point : Points)
				{
					TestEqual(
						*FString::Printf(TEXT("a shape scale of %s under a parent scale of %s moves %s where the matrix product does"), *ShapeScale.ToString(), *ParentScale.ToString(), *Point.ToString()),
						Composed.TransformPosition(Point), Expected.TransformPosition(Point), 1.e-3f);
				}
			}
		}
	}

	// a mirror flips the shape in the control's space whatever the shape's rotation - a shape rotated
	// off the control's axes must not be flipped along its own axes instead. With the same amount of scale
	// on every axis no shear is involved, so the result has to match the matrix product exactly.
	{
		FTransform SkewedShapeTransform(FQuat(FVector::ZAxisVector, UE_PI / 6.0));
		SkewedShapeTransform.SetScale3D(FVector(1.0, 2.0, 1.0));

		const FVector ParentScales[] = {
			FVector(-1.0, 1.0, 1.0),
			FVector(1.0, -1.0, -1.0),
			FVector(-2.0, -2.0, 2.0),
			FVector(-1.0, -1.0, -1.0)
		};

		for (const FVector& ParentScale : ParentScales)
		{
			FTransform ParentTransform(FQuat(FVector::ZAxisVector, UE_HALF_PI), FVector(10.0, 20.0, 30.0));
			ParentTransform.SetScale3D(ParentScale);

			const FTransform Composed = UControlRigShapeLibrary::ComposeShapeTransform(SkewedShapeTransform, ParentTransform);
			const FMatrix Expected = SkewedShapeTransform.ToMatrixWithScale() * ParentTransform.ToMatrixWithScale();

			const FVector Points[] = { FVector::XAxisVector, FVector::YAxisVector, FVector::ZAxisVector, FVector(1.0, 2.0, 3.0) };
			for (const FVector& Point : Points)
			{
				TestEqual(
					*FString::Printf(TEXT("a parent scale of %s under a skewed shape moves %s where the matrix product does"), *ParentScale.ToString(), *Point.ToString()),
					Composed.TransformPosition(Point), Expected.TransformPosition(Point), 1.e-3f);
			}
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
