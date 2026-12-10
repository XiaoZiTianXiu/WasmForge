// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Matrix.h"
#include "Math/Quat.h"
#include "Math/Rotator.h"
#include "Math/ScalarRegister.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Math/Vector4.h"
#include "UAF/Math/QuatMath.h"

#define UE_API UAF_API

namespace UE::UAF
{
	template<typename T> class TVQSTransform;

	using FVQSTransformf = TVQSTransform<float>;
	using FVQSTransformd = TVQSTransform<double>;

	/**
	 * Transform composed of uniform Scale, Rotation (as a quaternion), and Translation.
	 *
	 * Transforms can be used to convert from one space to another, for example by transforming
	 * positions and directions from local space to world space.
	 *
	 * Transformation of position vectors is applied in the order:  Scale -> Rotate -> Translate.
	 * Transformation of direction vectors is applied in the order: Scale -> Rotate.
	 *
	 * Order matters when composing transforms: C = A * B will yield a transform C that logically
	 * first applies A then B to any subsequent transformation. Note that this is the opposite order of quaternion (TQuat<T>) multiplication.
	 *
	 * Example: LocalToWorld = (DeltaRotation * LocalToWorld) will change rotation in local space by DeltaRotation.
	 * Example: LocalToWorld = (LocalToWorld * DeltaRotation) will change rotation in world space by DeltaRotation.
	 */
	template<typename T>
	class alignas(16) TVQSTransform
	{
	public:
		// Can't have a UE_REQUIRES in the declaration because of the forward declarations, so check for allowed types here.
		static_assert(std::is_floating_point_v<T>, "TVQSTransform only supports float and double types.");

		// Whether or not this transform has uniform scale
		static constexpr bool bIsScaleUniform = true;

		using QuatType = UE::Math::TQuat<T>;
		using Vector3Type = UE::Math::TVector<T>;
		using Vector4Type = UE::Math::TVector4<T>;
		using ScalarType = T;

		using RegisterType = TVectorRegisterType<T>;

		/**
		 * The identity transformation (Rotation = TQuat<T>::Identity, Translation = TVector<T>::ZeroVector, Scale = 1)
		 */
		UE_API static const TVQSTransform<T> Identity;

		/**
		 * The additive identity transformation (Rotation = TQuat<T>::Identity, Translation = TVector<T>::ZeroVector, Scale = 0)
		 */
		UE_API static const TVQSTransform<T> AdditiveIdentity;

		/**
		 * Constructor with initialization to the identity transform.
		 */
		[[nodiscard]] TVQSTransform();

		/**
		 * Constructor with an initial translation
		 *
		 * @param InTranslation The value to use for the translation component
		 */
		[[nodiscard]] explicit TVQSTransform(const Vector3Type& InTranslation);

		/**
		 * Constructor with an initial rotation
		 *
		 * @param InRotation The value to use for rotation component
		 */
		[[nodiscard]] explicit TVQSTransform(const QuatType& InRotation);

		/**
		 * Constructor with an initial rotation
		 *
		 * @param InRotation The value to use for rotation component (after being converted to a quaternion)
		 */
		[[nodiscard]] explicit TVQSTransform(const UE::Math::TRotator<T>& InRotation);

		/**
		 * Constructor with all components initialized
		 *
		 * @param InRotation The value to use for rotation component
		 * @param InTranslation The value to use for the translation component
		 * @param InScale The value to use for the scale component
		 */
		[[nodiscard]] TVQSTransform(const QuatType& InRotation, const Vector3Type& InTranslation, const T InScale = 1);

		/**
		 * Constructor with all components initialized as VectorRegisters
		 *
		 * @param InRotation The value to use for rotation component
		 * @param InTranslation The value to use for the translation component
		 * @param InScale.X The value to use for the scale component
		 */
		[[nodiscard]] TVQSTransform(RegisterType InRotation, RegisterType InTranslation, RegisterType InScale);

		/**
		 * Constructor with all components initialized as VectorRegisters
		 *
		 * @param InRotation The value to use for rotation component
		 * @param InTranslationScale The value to use for the translation and scale components
		 */
		[[nodiscard]] TVQSTransform(RegisterType InRotation, RegisterType InTranslationScale);

		/**
		 * Constructor with all components initialized, taking a FRotator as the rotation component
		 *
		 * @param InRotation The value to use for rotation component (after being converted to a quaternion)
		 * @param InTranslation The value to use for the translation component
		 * @param InScale The value to use for the scale component
		 */
		[[nodiscard]] TVQSTransform(const UE::Math::TRotator<T>& InRotation, const Vector3Type& InTranslation, const T InScale = 1);

		/**
		 * Constructor with leaving uninitialized memory
		 */
		[[nodiscard]] explicit TVQSTransform(ENoInit);

		/**
		 * Constructor for converting a Matrix (including scale of X axis) into a TVQSTransform.
		 */
		[[nodiscard]] explicit TVQSTransform(const UE::Math::TMatrix<T>& InMatrix);

		/** Constructor that takes basis axes and translation */
		[[nodiscard]] TVQSTransform(const Vector3Type& InX, const Vector3Type& InY, const Vector3Type& InZ, const Vector3Type& InTranslation);

		// Conversion to other type.
		template<typename FArg UE_REQUIRES(!std::is_same_v<T, FArg>&& std::is_same_v<T, float>)>
		[[nodiscard]] explicit TVQSTransform(const TVQSTransform<FArg>& From);

		template<typename FArg UE_REQUIRES(!std::is_same_v<T, FArg>&& std::is_same_v<T, double>)>
		[[nodiscard]] explicit TVQSTransform(const TVQSTransform<FArg>& From);

		// Conversion from an FTransform
		[[nodiscard]] explicit TVQSTransform(const FTransform3f& From);
		[[nodiscard]] explicit TVQSTransform(const FTransform3d& From);

		/**
		 * Does a debugf of the contents of this Transform.
		 */
		UE_API void DebugPrint() const;

		/** Debug purpose only **/
		[[nodiscard]] UE_API bool DebugEqualMatrix(const UE::Math::TMatrix<T>& Matrix) const;

		/** Convert TTransform contents to a string */
		[[nodiscard]] UE_API FString ToHumanReadableString() const;

		[[nodiscard]] UE_API FString ToString() const;

		/** Acceptable form: "%f,%f,%f|%f,%f,%f|%f" */
		UE_API bool InitFromString(const FString& InSourceString);

		[[nodiscard]] UE::Math::TMatrix<T> ToMatrix() const;

		/**
		 * Convert this Transform to matrix with scaling and compute the inverse of that.
		 */
		[[nodiscard]] UE::Math::TMatrix<T> ToInverseMatrix() const;

		/**
		 * Convert this Transform to inverse.
		 */
		[[nodiscard]] TVQSTransform Inverse() const;

		/**
		 * Quaternion addition is wrong here. This is just a special case for linear interpolation.
		 * Use only within blends!!
		 * Rotation part is NOT normalized!!
		 */
		[[nodiscard]] TVQSTransform<T> operator+(const TVQSTransform<T>& Other) const;
		void operator+=(const TVQSTransform<T>& Other);

		// Scales the transform by the supplied scalar, rotation will not be normalized
		[[nodiscard]] TVQSTransform<T> operator*(const ScalarRegister MultScalar) const;
		void operator*=(const ScalarRegister MultScalar);

		// Concatenates two transforms together
		[[nodiscard]] TVQSTransform<T> operator*(const TVQSTransform<T>& Other) const;
		void operator*=(const TVQSTransform<T>& Other);

		// Rotates the transform
		[[nodiscard]] TVQSTransform<T> operator*(const QuatType& Other) const;
		void operator*=(const QuatType& Other);

		/** Returns Multiplied Transform of 2 FTransforms **/
		static void Multiply(TVQSTransform<T>* OutTransform, const TVQSTransform<T>* A, const TVQSTransform<T>* B);

		/**
		 * Transform a vector.
		 * For example if this is a LocalToWorld transform, TransformVector(V) would transform V from local to world space without applying translation.
		 */
		[[nodiscard]] Vector3Type TransformVector(const Vector3Type& V) const;
		[[nodiscard]] Vector4Type TransformFVector4(const Vector4Type& V) const;

		/**
		 * Transform a position.
		 * For example if this is a LocalToWorld transform, TransformVector(V) would transform V from local to world space.
		 */
		[[nodiscard]] Vector3Type TransformPosition(const Vector3Type& V) const;

		/** Inverts the transform and then transforms V - correctly handles scaling in this transform. */
		[[nodiscard]] Vector3Type InverseTransformPosition(const Vector3Type& V) const;

		/**
		 * Transform a direction vector by the inverse of this matrix - will not take into account translation part.
		 * If you want to transform a surface normal (or plane) and correctly account for non-uniform scaling you should use TransformByUsingAdjointT with adjoint of matrix inverse.
		 */
		[[nodiscard]] Vector3Type InverseTransformVector(const Vector3Type& V) const;

		/**
		 * Transform a rotation.
		 * For example if this is a LocalToWorld transform, TransformRotation(Q) would transform Q from local to world space.
		 */
		[[nodiscard]] QuatType TransformRotation(const QuatType& Q) const;

		/**
		 * Inverse transform a rotation.
		 * For example if this is a LocalToWorld transform, InverseTransformRotation(Q) would transform Q from world to local space.
		 */
		[[nodiscard]] QuatType InverseTransformRotation(const QuatType& Q) const;

		/** Scale the translation part of the Transform by the supplied value. */
		void ScaleTranslation(const T Scale);

		// Removes the scale factor, setting it to its default value of 1
		void RemoveScaling();

		/**
		 * Scales the Scale3D component by a new factor
		 * @param Scale3DMultiplier The value to multiply Scale3D with
		 */
		void MultiplyScale(const T ScaleMultiplier);

		/**
		 * Apply Scale to this transform
		 */
		[[nodiscard]] TVQSTransform<T>	GetScaled(const T Scale) const;

		// Applies this transform rotation/scale to the specified axis
		[[nodiscard]] Vector3Type GetScaledAxis(EAxis::Type InAxis) const;

		// Applies this transform rotation to the specified axis
		[[nodiscard]] Vector3Type GetUnitAxis(EAxis::Type InAxis) const;

		// Mirrors along the specified axis and flips another
		void Mirror(EAxis::Type MirrorAxis, EAxis::Type FlipAxis);

		/**
		 * mathematically if you have 0 scale, it should be infinite,
		 * however, in practice if you have 0 scale, and relative transform doesn't make much sense
		 * anymore because you should be instead of showing gigantic infinite mesh
		 * also returning BIG_NUMBER causes sequential NaN issues by multiplying
		 * so we hardcode as 0
		 */
		[[nodiscard]] static T GetSafeScaleReciprocal(const T InScale);

		[[nodiscard]] UE::Math::TRotator<T> Rotator() const;

		/** Calculate the determinant */
		[[nodiscard]] T GetDeterminant() const;

		/**
		 * Checks the components for NaN's
		 * @return Returns true if any component (rotation, translation, or scale) is a NAN
		 */
		[[nodiscard]] bool ContainsNaN() const;

		[[nodiscard]] bool IsValid() const;

		// Test if A's rotation equals B's rotation, within a tolerance. Preferred over "A.GetRotation().Equals(B.GetRotation())" because it is faster on some platforms.
		[[nodiscard]] static bool AreRotationsEqual(const TVQSTransform<T>& A, const TVQSTransform<T>& B, T Tolerance = UE_KINDA_SMALL_NUMBER);

		// Test if A's translation equals B's translation, within a tolerance. Preferred over "A.GetTranslation().Equals(B.GetTranslation())" because it avoids TransformVectorRegister->TVector<T> conversion.
		[[nodiscard]] static bool AreTranslationsEqual(const TVQSTransform<T>& A, const TVQSTransform<T>& B, T Tolerance = UE_KINDA_SMALL_NUMBER);

		// Test if A's scale equals B's scale, within a tolerance. Preferred over "A.GetScale().Equals(B.GetScale())" because it avoids TransformVectorRegister->TVector<T> conversion.
		[[nodiscard]] static bool AreScalesEqual(const TVQSTransform<T>& A, const TVQSTransform<T>& B, T Tolerance = UE_KINDA_SMALL_NUMBER);

		// Test if this Transform's rotation equals another's rotation, within a tolerance. Preferred over "GetRotation().Equals(Other.GetRotation())" because it is faster on some platforms.
		[[nodiscard]] bool RotationEquals(const TVQSTransform<T>& Other, T Tolerance = UE_KINDA_SMALL_NUMBER) const;

		// Test if this Transform's translation equals another's translation, within a tolerance. Preferred over "GetTranslation().Equals(Other.GetTranslation())" because it avoids TransformVectorRegister->TVector<T> conversion.
		[[nodiscard]] bool TranslationEquals(const TVQSTransform<T>& Other, T Tolerance = UE_KINDA_SMALL_NUMBER) const;

		// Test if this Transform's scale equals another's scale, within a tolerance. Preferred over "GetScale().Equals(Other.GetScale())" because it avoids TransformVectorRegister->TVector<T> conversion.
		[[nodiscard]] bool ScaleEquals(const TVQSTransform<T>& Other, T Tolerance = UE_KINDA_SMALL_NUMBER) const;

		// Test if all components of the transforms are equal, within a tolerance.
		[[nodiscard]] bool Equals(const TVQSTransform<T>& Other, T Tolerance = UE_KINDA_SMALL_NUMBER) const;

		// Test if all components of the transform property are equal.
		[[nodiscard]] bool Identical(const TVQSTransform<T>* Other, uint32 PortFlags) const;

		/**
		 * Sets the components
		 * @param InRotation The new value for the Rotation component
		 * @param InTranslation The new value for the Translation component
		 * @param InScale The new value for the Scale component
		 */
		void SetComponents(const QuatType& InRotation, const Vector3Type& InTranslation, const T InScale);

		/**
		 * Sets the components to the identity transform:
		 *   Rotation = (0,0,0,1)
		 *   Translation = (0,0,0)
		 *   Scale = 1
		 */
		void SetIdentity();

		/**
		 * Sets the components to the 'additive' identity transform:
		 *   Rotation = (0,0,0,1)
		 *   Translation = (0,0,0)
		 *   Scale = 0
		 */
		void SetAdditiveIdentity();

		[[nodiscard]] Vector3Type GetLocation() const;

		/** Set the translation of this transformation */
		void SetLocation(const Vector3Type& Origin);

		/**
		 * Sets the translation component
		 * @param NewTranslation The new value for the translation component
		 */
		void SetTranslation(const Vector3Type& NewTranslation);

		/** Copy translation from another TVQSTransform<T>. */
		void CopyTranslation(const TVQSTransform<T>& Other);

		/**
		 * Concatenates another rotation to this transformation
		 * @param DeltaRotation The rotation to concatenate in the following fashion: Rotation = Rotation * DeltaRotation
		 */
		void ConcatenateRotation(const QuatType& DeltaRotation);

		/**
		 * Adjusts the translation component of this transformation
		 * @param DeltaTranslation The translation to add in the following fashion: Translation += DeltaTranslation
		 */
		void AddToTranslation(const Vector3Type& DeltaTranslation);

		/**
		 * Add the translations from two TVQSTransform and return the result.
		 * @return A.Translation + B.Translation
		 */
		[[nodiscard]] static Vector3Type AddTranslations(const TVQSTransform<T>& A, const TVQSTransform<T>& B);

		/**
		 * Subtract translations from two TVQSTransform and return the difference.
		 * @return A.Translation - B.Translation.
		 */
		[[nodiscard]] static Vector3Type SubtractTranslations(const TVQSTransform<T>& A, const TVQSTransform<T>& B);

		/**
		 * Sets the rotation component
		 * @param NewRotation The new value for the rotation component
		 */
		void SetRotation(const QuatType& NewRotation);

		/** Copy rotation from another TTransform<T>. */
		void CopyRotation(const TVQSTransform<T>& Other);

		/**
		 * Sets the Scale component
		 * @param NewScale The new value for the Scale component
		 */
		void SetScale(const T NewScale);

		/** Copy scale from another TTransform<T>. */
		void CopyScale(const TVQSTransform<T>& Other);

		/**
		 * Sets both the translation and Scale components at the same time
		 * @param NewTranslation The new value for the translation component
		 * @param NewScale The new value for the Scale component
		 */
		void SetTranslationAndScale(const Vector3Type& NewTranslation, const T NewScale);

		/**
		 * Sets the Rotation and Scale of this transformation from another transform
		 *
		 * @param Other The transform to copy rotation and Scale from
		 */
		void CopyRotationAndScale(const TVQSTransform<T>& Other);

		/**
		 * Sets the Translation and Scale of this transformation from another transform
		 *
		 * @param Other The transform to copy translation and Scale from
		 */
		void CopyTranslationAndScale(const TVQSTransform<T>& Other);

		/**
		 * Returns the rotation component
		 *
		 * @return The rotation component
		 */
		[[nodiscard]] QuatType GetRotation() const;

		/**
		 * Returns the translation component
		 *
		 * @return The translation component
		 */
		[[nodiscard]] Vector3Type GetTranslation() const;

		/**
		 * Returns the Scale component
		 *
		 * @return The Scale component
		 */
		[[nodiscard]] T GetScale() const;

		/**
		 * Normalize the rotation component of this transformation
		 */
		void NormalizeRotation();

		/**
		 * Checks whether the rotation component is normalized or not
		 *
		 * @return true if the rotation component is normalized, and false otherwise.
		 */
		[[nodiscard]] bool IsRotationNormalized() const;

		// For low-level VectorRegister programming
		[[nodiscard]] RegisterType GetTranslationRegister() const;
		[[nodiscard]] RegisterType GetScaleRegister() const;
		[[nodiscard]] RegisterType GetTranslationScaleRegister() const;
		[[nodiscard]] RegisterType GetRotationRegister() const;
		void SetTranslationRegister(RegisterType InTranslation);
		void SetScaleRegister(RegisterType InScale);
		void SetTranslationScaleRegister(RegisterType InTranslationScale);
		void SetRotationRegister(RegisterType InRotation);

		void SetFromMatrix(const UE::Math::TMatrix<T>& InMatrix);

		// Performs a fast interpolation between Input A and Input B akin to: lerp(A, B, WeightB)
		void InterpolateFast(const TVQSTransform<T>& InputA, const TVQSTransform<T>& InputB, T WeightB);

		// Overwrites the content of this transform with the weighted InputA
		// This is the first step in an N-way blend
		// @see BlendAccumulate
		void BlendOverwrite(const TVQSTransform<T>& Input, T Weight);

		// Accumulates the content of InputA with the weighted InputB using the shortest path
		// This is the repeating step in an N-way blend
		// @see BlendOverwrite
		void BlendAccumulate(const TVQSTransform<T>& InputA, const TVQSTransform<T>& InputB, T WeightB);

		// Creates an additive transform from a base and an input (Result = Input - Base)
		void MakeAdditive(const TVQSTransform<T>& Base, const TVQSTransform<T>& Input);

		// Applies the weighted additive input onto the base input (Result = Base + (Additive * Weight))
		// A weight above 1.0 extrapolates
		void ApplyAdditive(const TVQSTransform<T>& Base, const TVQSTransform<T>& Additive, T AdditiveWeight);

	private:
		void ToMatrixInternal(RegisterType& OutDiagonals, RegisterType& OutAdds, RegisterType& OutSubtracts) const;

		bool Private_RotationEquals(RegisterType InRotation, const T ToleranceScalar = UE_KINDA_SMALL_NUMBER) const;
		bool Private_TranslationEquals(RegisterType InTranslationScale, const T ToleranceScalar = UE_KINDA_SMALL_NUMBER) const;
		bool Private_ScaleEquals(RegisterType InTranslationScale, const T ToleranceScalar = UE_KINDA_SMALL_NUMBER) const;

		void DiagnosticCheckNaN_TranslationScale() const;
		void DiagnosticCheckNaN_Rotate() const;
		void DiagnosticCheckNaN_All() const;
		void DiagnosticCheck_IsValid() const;

	protected:
		static_assert(alignof(TPersistentVectorRegisterType<T>) <= 16, "Alignment must be smaller or equal to 16");

		// Rotation part, a quaternion
		TPersistentVectorRegisterType<T> Rotation;

		// Packed translation (XYZ) + scale (W)
		TPersistentVectorRegisterType<T> TranslationScale;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform()
	{
		// Rotation = {0,0,0,1}
		// TranslationScale = {0,0,0,1}
		if constexpr (std::is_same_v<T, float>)
		{
			Rotation = GlobalVectorConstants::Float0001;
			TranslationScale = GlobalVectorConstants::Float0001;
		}
		else
		{
			Rotation = GlobalVectorConstants::Double0001;
			TranslationScale = GlobalVectorConstants::Double0001;
		}
	}

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform(const Vector3Type& InTranslation)
	{
		// Rotation = {0,0,0,1}
		// TranslationScale = {x,y,z,1}
		if constexpr (std::is_same_v<T, float>)
		{
			Rotation = GlobalVectorConstants::Float0001;
		}
		else
		{
			Rotation = GlobalVectorConstants::Double0001;
		}

		TranslationScale = MakeVectorRegister(InTranslation.X, InTranslation.Y, InTranslation.Z, (T)1);

		DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform(const QuatType& InRotation)
	{
		// Rotation = InRotation
		// TranslationScale = {0,0,0,1}
		Rotation = VectorLoadAligned(&InRotation);

		if constexpr (std::is_same_v<T, float>)
		{
			TranslationScale = GlobalVectorConstants::Float0001;
		}
		else
		{
			TranslationScale = GlobalVectorConstants::Double0001;
		}

		DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform(const UE::Math::TRotator<T>& InRotation)
	{
		// Rotation = InRotation
		// TranslationScale = {0,0,0,1}
		const QuatType InQuatRotation = QuatType::MakeFromRotator(InRotation);
		Rotation = VectorLoadAligned(&InQuatRotation);

		if constexpr (std::is_same_v<T, float>)
		{
			TranslationScale = GlobalVectorConstants::Float0001;
		}
		else
		{
			TranslationScale = GlobalVectorConstants::Double0001;
		}

		DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform(const QuatType& InRotation, const Vector3Type& InTranslation, const T InScale)
	{
		Rotation = VectorLoadAligned(&InRotation);
		TranslationScale = MakeVectorRegister(InTranslation.X, InTranslation.Y, InTranslation.Z, InScale);

		DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform(RegisterType InRotation, RegisterType InTranslation, RegisterType InScale)
	{
		Rotation = InRotation;
		TranslationScale = MakeVectorRegister(VectorGetComponent(InTranslation, 0), VectorGetComponent(InTranslation, 1), VectorGetComponent(InTranslation, 2), VectorGetComponent(InScale, 0));

		DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform(RegisterType InRotation, RegisterType InTranslationScale)
	{
		Rotation = InRotation;
		TranslationScale = InTranslationScale;

		DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform(const UE::Math::TRotator<T>& InRotation, const Vector3Type& InTranslation, const T InScale)
	{
		const QuatType InQuatRotation = QuatType::MakeFromRotator(InRotation);
		Rotation = VectorLoadAligned(&InQuatRotation);
		TranslationScale = MakeVectorRegister(InTranslation.X, InTranslation.Y, InTranslation.Z, InScale);

		DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform(ENoInit)
	{
		// Note: This can be used to track down initialization issues with bone transform arrays; but it will
		// cause issues with transient fields such as RootMotionDelta that get initialized to 0 by default
#if ENABLE_NAN_DIAGNOSTIC
		T qnan = FMath::Log2(-5.3f);
		check(FMath::IsNaN(qnan));
		Rotation = MakeVectorRegister(qnan, qnan, qnan, qnan);
		TranslationScale = MakeVectorRegister(qnan, qnan, qnan, qnan);
#endif
	}

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform(const UE::Math::TMatrix<T>& InMatrix)
	{
		SetFromMatrix(InMatrix);
		DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform(const Vector3Type& InX, const Vector3Type& InY, const Vector3Type& InZ, const Vector3Type& InTranslation)
	{
		SetFromMatrix(UE::Math::TMatrix<T>(InX, InY, InZ, InTranslation));
		DiagnosticCheckNaN_All();
	}

	template<typename T>
	template<typename FArg UE_REQUIRES(!std::is_same_v<T, FArg>&& std::is_same_v<T, float>)>
	inline TVQSTransform<T>::TVQSTransform(const TVQSTransform<FArg>& From)
		: Rotation(MakeVectorRegisterFloatFromDouble(From.GetRotationRegister))
		, TranslationScale(MakeVectorRegisterFloatFromDouble(From.GetTranslationScaleRegister()))
	{
	}

	template<typename T>
	template<typename FArg UE_REQUIRES(!std::is_same_v<T, FArg>&& std::is_same_v<T, double>)>
	inline TVQSTransform<T>::TVQSTransform(const TVQSTransform<FArg>& From)
		: Rotation(MakeVectorRegisterDouble(From.GetRotationRegister()))
		, TranslationScale(MakeVectorRegisterDouble(From.GetTranslationScaleRegister()))
	{
	}

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform(const FTransform3f& From)
	{
		const RegisterType Translation = VectorRegisterCast<RegisterType>(From.GetTranslationRegister());

		// Truncate scale
		ensureMsgf(From.GetScale3D().IsUniform(), TEXT("Target transform type only supports uniform scale but source scale is non-uniform."));
		const T Scale = (T)From.GetScale3D().X;

		Rotation = VectorRegisterCast<RegisterType>(From.GetRotationRegister());
		TranslationScale = MakeVectorRegister(VectorGetComponent(Translation, 0), VectorGetComponent(Translation, 1), VectorGetComponent(Translation, 2), Scale);
	}

	template<typename T>
	inline TVQSTransform<T>::TVQSTransform(const FTransform3d& From)
	{
		const RegisterType Translation = VectorRegisterCast<RegisterType>(From.GetTranslationRegister());

		// Truncate scale
		ensureMsgf(From.GetScale3D().IsUniform(), TEXT("Target transform type only supports uniform scale but source scale is non-uniform."));
		const T Scale = (T)From.GetScale3D().X;

		Rotation = VectorRegisterCast<RegisterType>(From.GetRotationRegister());
		TranslationScale = MakeVectorRegister(VectorGetComponent(Translation, 0), VectorGetComponent(Translation, 1), VectorGetComponent(Translation, 2), Scale);
	}

	template<typename T>
	inline UE::Math::TMatrix<T> TVQSTransform<T>::ToMatrix() const
	{
		RegisterType DiagonalsXYZ;
		RegisterType Adds;
		RegisterType Subtracts;
		ToMatrixInternal(DiagonalsXYZ, Adds, Subtracts);

		const RegisterType DiagonalsXYZ_W0 = VectorSet_W0(DiagonalsXYZ);

		// OutMatrix.M[0][0] = (1.0f - (yy2 + zz2)) * Scale.X;    // Diagonal.X
		// OutMatrix.M[0][1] = (xy2 + wz2) * Scale.X;             // Adds.X
		// OutMatrix.M[0][2] = (xz2 - wy2) * Scale.X;             // Subtracts.Z
		// OutMatrix.M[0][3] = 0.0f;                              // DiagonalsXYZ_W0.W
		const RegisterType AddX_DC_DiagX_DC = VectorShuffle(Adds, DiagonalsXYZ_W0, 0, 0, 0, 0);
		const RegisterType SubZ_DC_DiagW_DC = VectorShuffle(Subtracts, DiagonalsXYZ_W0, 2, 0, 3, 0);
		const RegisterType Row0 = VectorShuffle(AddX_DC_DiagX_DC, SubZ_DC_DiagW_DC, 2, 0, 0, 2);

		// OutMatrix.M[1][0] = (xy2 - wz2) * Scale.Y;             // Subtracts.X
		// OutMatrix.M[1][1] = (1.0f - (xx2 + zz2)) * Scale.Y;    // Diagonal.Y
		// OutMatrix.M[1][2] = (yz2 + wx2) * Scale.Y;             // Adds.Y
		// OutMatrix.M[1][3] = 0.0f;                            // DiagonalsXYZ_W0.W
		const RegisterType SubX_DC_DiagY_DC = VectorShuffle(Subtracts, DiagonalsXYZ_W0, 0, 0, 1, 0);
		const RegisterType AddY_DC_DiagW_DC = VectorShuffle(Adds, DiagonalsXYZ_W0, 1, 0, 3, 0);
		const RegisterType Row1 = VectorShuffle(SubX_DC_DiagY_DC, AddY_DC_DiagW_DC, 0, 2, 0, 2);

		// OutMatrix.M[2][0] = (xz2 + wy2) * Scale.Z;             // Adds.Z
		// OutMatrix.M[2][1] = (yz2 - wx2) * Scale.Z;             // Subtracts.Y
		// OutMatrix.M[2][2] = (1.0f - (xx2 + yy2)) * Scale.Z;    // Diagonals.Z
		// OutMatrix.M[2][3] = 0.0f;                              // DiagonalsXYZ_W0.W
		const RegisterType AddZ_DC_SubY_DC = VectorShuffle(Adds, Subtracts, 2, 0, 1, 0);
		const RegisterType Row2 = VectorShuffle(AddZ_DC_SubY_DC, DiagonalsXYZ_W0, 0, 2, 2, 3);

		UE::Math::TMatrix<T> OutMatrix;
		VectorStoreAligned(Row0, &(OutMatrix.M[0][0]));
		VectorStoreAligned(Row1, &(OutMatrix.M[1][0]));
		VectorStoreAligned(Row2, &(OutMatrix.M[2][0]));

		// OutMatrix.M[3][0] = Translation.X;
		// OutMatrix.M[3][1] = Translation.Y;
		// OutMatrix.M[3][2] = Translation.Z;
		// OutMatrix.M[3][3] = 1.0f;
		const RegisterType Row3 = VectorSet_W1(TranslationScale);
		VectorStoreAligned(Row3, &(OutMatrix.M[3][0]));

		return OutMatrix;
	}

	template<typename T>
	inline UE::Math::TMatrix<T> TVQSTransform<T>::ToInverseMatrix() const
	{
		// todo: optimize
		return ToMatrix().Inverse();
	}

	template<typename T>
	inline TVQSTransform<T> TVQSTransform<T>::Inverse() const
	{
		// Replacement of Inverse of TMatrix<T>
		const T Scale = VectorGetComponent(TranslationScale, 3);
		if (Scale != 0)
		{
			// Inverse QST (A) = QST (~A)
			// Since A*~A = Identity, 
			// A(P) = Q(A)*S(A)*P*-Q(A) + T(A)
			// ~A(A(P)) = Q(~A)*S(~A)*(Q(A)*S(A)*P*-Q(A) + T(A))*-Q(~A) + T(~A) = Identity
			// Q(~A)*Q(A)*S(~A)*S(A)*P*-Q(A)*-Q(~A) + Q(~A)*S(~A)*T(A)*-Q(~A) + T(~A) = Identity
			// [Q(~A)*Q(A)]*[S(~A)*S(A)]*P*-[Q(~A)*Q(A)] + [Q(~A)*S(~A)*T(A)*-Q(~A) + T(~A)] = I

			// Identity Q = (0, 0, 0, 1) = Q(~A)*Q(A)
			// Identity Scale = 1 = S(~A)*S(A)
			// Identity Translation = (0, 0, 0) = [Q(~A)*S(~A)*T(A)*-Q(~A) + T(~A)]

			//	Q(~A) = Q(~A)
			//	S(~A) = 1.f/S(A)
			//	T(~A) = - (Q(~A)*S(~A)*T(A)*Q(A))	
			checkSlow(IsRotationNormalized());

			// Invert the scale
			const RegisterType InvScale = VectorSetFloat1(1 / Scale);

			// Invert the rotation
			const RegisterType InvRotation = VectorQuaternionInverse(Rotation);

			// Invert the translation
			const RegisterType ScaledTranslation = VectorMultiply(InvScale, TranslationScale);
			const RegisterType t2 = VectorQuaternionRotateVector(InvRotation, ScaledTranslation);
			const RegisterType InvTranslation = VectorNegate(t2);

			return TVQSTransform<T>(InvRotation, InvTranslation, InvScale);
		}
		else
		{
			return TVQSTransform<T>::Identity;
		}
	}

	template<typename T>
	inline TVQSTransform<T> TVQSTransform<T>::operator+(const TVQSTransform<T>& Other) const
	{
		return TVQSTransform<T>(VectorAdd(Rotation, Other.Rotation), VectorAdd(TranslationScale, Other.TranslationScale));
	}

	template<typename T>
	inline void TVQSTransform<T>::operator+=(const TVQSTransform<T>& Other)
	{
		Rotation = VectorAdd(Rotation, Other.Rotation);
		TranslationScale = VectorAdd(TranslationScale, Other.TranslationScale);
	}

	template<typename T>
	inline TVQSTransform<T> TVQSTransform<T>::operator*(const ScalarRegister MultScalar) const
	{
		const RegisterType Mult = MultScalar.Value;
		return TVQSTransform<T>(VectorMultiply(Rotation, Mult), VectorMultiply(TranslationScale, Mult));
	}

	template<typename T>
	inline void TVQSTransform<T>::operator*=(const ScalarRegister MultScalar)
	{
		const RegisterType Mult = MultScalar.Value;
		Rotation = VectorMultiply(Rotation, Mult);
		TranslationScale = VectorMultiply(TranslationScale, Mult);
	}

	template<typename T>
	inline TVQSTransform<T> TVQSTransform<T>::operator*(const TVQSTransform<T>& Other) const
	{
		TVQSTransform<T> Output;
		Multiply(&Output, this, &Other);
		return Output;
	}

	template<typename T>
	inline void TVQSTransform<T>::operator*=(const TVQSTransform<T>& Other)
	{
		Multiply(this, this, &Other);
	}

	template<typename T>
	inline TVQSTransform<T> TVQSTransform<T>::operator*(const QuatType& Other) const
	{
		const TVQSTransform<T> OtherTransform(Other);
		TVQSTransform<T> Output;
		Multiply(&Output, this, &OtherTransform);
		return Output;
	}

	template<typename T>
	inline void TVQSTransform<T>::operator*=(const QuatType& Other)
	{
		const TVQSTransform<T> OtherTransform(Other);
		Multiply(this, this, &OtherTransform);
	}

	template<typename T>
	inline void TVQSTransform<T>::Multiply(TVQSTransform<T>* OutTransform, const TVQSTransform<T>* A, const TVQSTransform<T>* B)
	{
		A->DiagnosticCheckNaN_All();
		B->DiagnosticCheckNaN_All();

		checkSlow(A->IsRotationNormalized());
		checkSlow(B->IsRotationNormalized());

		//	When Q = quaternion, S = single scalar scale, and T = translation
		//	QST(A) = Q(A), S(A), T(A), and QST(B) = Q(B), S(B), T(B)

		//	QST (AxB) 

		// QST(A) = Q(A)*S(A)*P*-Q(A) + T(A)
		// QST(AxB) = Q(B)*S(B)*QST(A)*-Q(B) + T(B)
		// QST(AxB) = Q(B)*S(B)*[Q(A)*S(A)*P*-Q(A) + T(A)]*-Q(B) + T(B)
		// QST(AxB) = Q(B)*S(B)*Q(A)*S(A)*P*-Q(A)*-Q(B) + Q(B)*S(B)*T(A)*-Q(B) + T(B)
		// QST(AxB) = [Q(B)*Q(A)]*[S(B)*S(A)]*P*-[Q(B)*Q(A)] + Q(B)*S(B)*T(A)*-Q(B) + T(B)

		//	Q(AxB) = Q(B)*Q(A)
		//	S(AxB) = S(A)*S(B)
		//	T(AxB) = Q(B)*S(B)*T(A)*-Q(B) + T(B)

		const RegisterType QuatA = A->Rotation;
		const RegisterType QuatB = B->Rotation;
		const RegisterType TranslationScaleA = A->TranslationScale;
		const RegisterType TranslationScaleB = B->TranslationScale;

		// RotationResult = B.Rotation * A.Rotation
		OutTransform->Rotation = VectorQuaternionMultiply2(QuatB, QuatA);

		// TranslateResult = B.Rotate(B.Scale * A.Translation) + B.Translate
		const RegisterType ScaledTransA = VectorMultiply(TranslationScaleA, VectorReplicate(TranslationScaleB, 3));
		const RegisterType RotatedTranslate = VectorQuaternionRotateVector(QuatB, ScaledTransA);
		const RegisterType Translation = VectorAdd(RotatedTranslate, TranslationScaleB);

		// ScaleResult = Scale.B * Scale.A
		const RegisterType Scale = VectorMultiply(TranslationScaleA, TranslationScaleB);

		OutTransform->TranslationScale = MakeVectorRegister(VectorGetComponent(Translation, 0), VectorGetComponent(Translation, 1), VectorGetComponent(Translation, 2), VectorGetComponent(Scale, 3));
	}

	template<typename T>
	inline typename TVQSTransform<T>::Vector3Type TVQSTransform<T>::TransformVector(const Vector3Type& V) const
	{
		DiagnosticCheckNaN_All();

		const RegisterType InputVectorW0 = VectorLoadFloat3_W0(&V);

		//RotatedVec = Q.Rotate(Scale*V.X, Scale*V.Y, Scale*V.Z, 0.f)
		const RegisterType ScaledVec = VectorMultiply(VectorReplicate(TranslationScale, 3), InputVectorW0);
		const RegisterType RotatedVec = VectorQuaternionRotateVector(Rotation, ScaledVec);

		Vector3Type Result;
		VectorStoreFloat3(RotatedVec, &Result);
		return Result;
	}

	template<typename T>
	inline typename TVQSTransform<T>::Vector4Type TVQSTransform<T>::TransformFVector4(const Vector4Type& V) const
	{
		DiagnosticCheckNaN_All();

		// if not, this won't work
		checkSlow(V.W == 0.f || V.W == 1.f);

		const RegisterType InputVector = VectorLoadAligned(&V);

		//Transform using QST is following
		//QST(P) = Q.Rotate(S*P) + T where Q = quaternion, S = scale, T = translation

		//RotatedVec = Q.Rotate(Scale*V.X, Scale*V.Y, Scale*V.Z, 0.f)
		const RegisterType InputVectorW0 = VectorSet_W0(InputVector);
		const RegisterType ScaledVec = VectorMultiply(VectorReplicate(TranslationScale, 3), InputVectorW0);
		const RegisterType RotatedVec = VectorQuaternionRotateVector(Rotation, ScaledVec);

		// NewVect.XYZ += Translation * W
		// NewVect.W += 1 * W
		const RegisterType WWWW = VectorReplicate(InputVector, 3);
		const RegisterType TranslatedVec = VectorMultiplyAdd(VectorSet_W1(TranslationScale), WWWW, RotatedVec);

		Vector4Type NewVectOutput;
		VectorStoreAligned(TranslatedVec, &NewVectOutput);
		return NewVectOutput;
	}

	template<typename T>
	inline typename TVQSTransform<T>::Vector3Type TVQSTransform<T>::TransformPosition(const Vector3Type& V) const
	{
		DiagnosticCheckNaN_All();

		const RegisterType InputVectorW0 = VectorLoadFloat3_W0(&V);

		//Transform using QST is following
		//QST(P) = Q.Rotate(S*P) + T where Q = quaternion, S = scale, T = translation

		//RotatedVec = Q.Rotate(Scale*V.X, Scale*V.Y, Scale*V.Z, 0.f)
		const RegisterType ScaledVec = VectorMultiply(VectorReplicate(TranslationScale, 3), InputVectorW0);
		const RegisterType RotatedVec = VectorQuaternionRotateVector(Rotation, ScaledVec);

		const RegisterType TranslatedVec = VectorAdd(RotatedVec, TranslationScale);

		Vector3Type Result;
		VectorStoreFloat3(TranslatedVec, &Result);
		return Result;
	}

	template<typename T>
	inline typename TVQSTransform<T>::Vector3Type TVQSTransform<T>::InverseTransformPosition(const Vector3Type& V) const
	{
		DiagnosticCheckNaN_All();

		const RegisterType InputVector = VectorLoadFloat3_W0(&V);

		// (V-Translation)
		const RegisterType TranslatedVec = VectorSet_W0(VectorSubtract(InputVector, TranslationScale));

		// ( Rotation.Inverse() * (V-Translation) )
		const RegisterType VR = VectorQuaternionInverseRotateVector(Rotation, TranslatedVec);

		// GetSafeScaleReciprocal(Scale);
		const RegisterType SafeReciprocal = VectorSetFloat1(GetSafeScaleReciprocal(VectorGetComponent(TranslationScale, 3)));

		// ( Rotation.Inverse() * (V-Translation) ) * GetSafeScaleReciprocal(Scale3D);
		const RegisterType VResult = VectorMultiply(VR, SafeReciprocal);

		Vector3Type Result;
		VectorStoreFloat3(VResult, &Result);
		return Result;
	}

	template<typename T>
	inline typename TVQSTransform<T>::Vector3Type TVQSTransform<T>::InverseTransformVector(const Vector3Type& V) const
	{
		DiagnosticCheckNaN_All();

		const RegisterType InputVector = VectorLoadFloat3_W0(&V);

		// ( Rotation.Inverse() * V ) aka. TVector<T> TQuat<T>::operator*( const TVector<T>& V ) const
		const RegisterType VR = VectorQuaternionInverseRotateVector(Rotation, InputVector);

		// GetSafeScaleReciprocal(Scale);
		const RegisterType SafeReciprocal = VectorSetFloat1(GetSafeScaleReciprocal(VectorGetComponent(TranslationScale, 3)));

		// ( Rotation.Inverse() * V) * GetSafeScaleReciprocal(Scale3D);
		const RegisterType VResult = VectorMultiply(VR, SafeReciprocal);

		Vector3Type Result;
		VectorStoreFloat3(VResult, &Result);
		return Result;
	}

	template<typename T>
	inline typename TVQSTransform<T>::QuatType TVQSTransform<T>::TransformRotation(const QuatType& Q) const
	{
		return GetRotation() * Q;
	}

	template<typename T>
	inline typename TVQSTransform<T>::QuatType TVQSTransform<T>::InverseTransformRotation(const QuatType& Q) const
	{
		return GetRotation().Inverse() * Q;
	}

	template<typename T>
	inline void TVQSTransform<T>::ScaleTranslation(const T InScale)
	{
		// Scale only the translation (XYZ); the scale component (W) is left intact.
		TranslationScale = VectorMultiply(TranslationScale, MakeVectorRegister(InScale, InScale, InScale, (T)1));
		DiagnosticCheckNaN_TranslationScale();
	}

	template<typename T>
	inline void TVQSTransform<T>::RemoveScaling()
	{
		TranslationScale = VectorSet_W1(TranslationScale);

		DiagnosticCheckNaN_TranslationScale();
	}

	template<typename T>
	inline void TVQSTransform<T>::MultiplyScale(const T ScaleMultiplier)
	{
		TranslationScale = VectorMultiply(TranslationScale, MakeVectorRegister((T)1, (T)1, (T)1, ScaleMultiplier));
		DiagnosticCheckNaN_TranslationScale();
	}

	template<typename T>
	inline TVQSTransform<T> TVQSTransform<T>::GetScaled(const T InScale) const
	{
		TVQSTransform<T> Result(*this);

		RegisterType VScale = MakeVectorRegister((T)1, (T)1, (T)1, InScale);
		Result.TranslationScale = VectorMultiply(TranslationScale, VScale);

		Result.DiagnosticCheckNaN_TranslationScale();

		return Result;
	}

	template<typename T>
	inline typename TVQSTransform<T>::Vector3Type TVQSTransform<T>::GetScaledAxis(EAxis::Type InAxis) const
	{
		if (InAxis == EAxis::X)
		{
			return TransformVector(Vector3Type(1, 0, 0));
		}
		else if (InAxis == EAxis::Y)
		{
			return TransformVector(Vector3Type(0, 1, 0));
		}

		return TransformVector(Vector3Type(0, 0, 1));
	}

	template<typename T>
	inline typename TVQSTransform<T>::Vector3Type TVQSTransform<T>::GetUnitAxis(EAxis::Type InAxis) const
	{
		TVQSTransform NoScale(*this);
		NoScale.RemoveScaling();

		if (InAxis == EAxis::X)
		{
			return NoScale.TransformVector(Vector3Type(1, 0, 0));
		}
		else if (InAxis == EAxis::Y)
		{
			return NoScale.TransformVector(Vector3Type(0, 1, 0));
		}

		return NoScale.TransformVector(Vector3Type(0, 0, 1));
	}

	template<typename T>
	inline void TVQSTransform<T>::Mirror(EAxis::Type MirrorAxis, EAxis::Type FlipAxis)
	{
		// We do convert to Matrix for mirroring.
		UE::Math::TMatrix<T> M = ToMatrix();
		M.Mirror(MirrorAxis, FlipAxis);
		SetFromMatrix(M);
	}

	template<typename T>
	inline T TVQSTransform<T>::GetSafeScaleReciprocal(const T InScale)
	{
		return InScale != 0 ? (1 / InScale) : 0;
	}

	template<typename T>
	UE_FORCEINLINE_HINT typename TVQSTransform<T>::Vector3Type TVQSTransform<T>::GetLocation() const
	{
		return GetTranslation();
	}

	template<typename T>
	inline UE::Math::TRotator<T> TVQSTransform<T>::Rotator() const
	{
		QuatType OutRotation;
		VectorStoreAligned(Rotation, &OutRotation);
		return OutRotation.Rotator();
	}

	template<typename T>
	inline T TVQSTransform<T>::GetDeterminant() const
	{
		const T Scale = VectorGetComponent(TranslationScale, 3);
		return Scale * Scale * Scale;
	}

	template<typename T>
	inline void TVQSTransform<T>::SetLocation(const Vector3Type& Origin)
	{
		TranslationScale = MakeVectorRegister(Origin.X, Origin.Y, Origin.Z, VectorGetComponent(TranslationScale, 3));
		DiagnosticCheckNaN_TranslationScale();
	}

	template<typename T>
	inline bool TVQSTransform<T>::ContainsNaN() const
	{
		if (VectorContainsNaNOrInfinite(Rotation))
		{
			return true;
		}

		if (VectorContainsNaNOrInfinite(TranslationScale))
		{
			return true;
		}

		return false;
	}

	template<typename T>
	inline bool TVQSTransform<T>::IsValid() const
	{
		if (ContainsNaN())
		{
			return false;
		}

		if (!IsRotationNormalized())
		{
			return false;
		}

		return true;
	}

	template<typename T>
	UE_FORCEINLINE_HINT bool TVQSTransform<T>::AreRotationsEqual(const TVQSTransform<T>& A, const TVQSTransform<T>& B, T Tolerance)
	{
		return A.Private_RotationEquals(B.Rotation, Tolerance);
	}

	template<typename T>
	UE_FORCEINLINE_HINT bool TVQSTransform<T>::AreTranslationsEqual(const TVQSTransform<T>& A, const TVQSTransform<T>& B, T Tolerance)
	{
		return A.Private_TranslationEquals(B.TranslationScale, Tolerance);
	}

	template<typename T>
	UE_FORCEINLINE_HINT bool TVQSTransform<T>::AreScalesEqual(const TVQSTransform<T>& A, const TVQSTransform<T>& B, T Tolerance)
	{
		return A.Private_ScaleEquals(B.TranslationScale, Tolerance);
	}

	template<typename T>
	UE_FORCEINLINE_HINT bool TVQSTransform<T>::RotationEquals(const TVQSTransform<T>& Other, T Tolerance) const
	{
		return AreRotationsEqual(*this, Other, Tolerance);
	}

	template<typename T>
	UE_FORCEINLINE_HINT bool TVQSTransform<T>::TranslationEquals(const TVQSTransform<T>& Other, T Tolerance) const
	{
		return AreTranslationsEqual(*this, Other, Tolerance);
	}

	template<typename T>
	UE_FORCEINLINE_HINT bool TVQSTransform<T>::ScaleEquals(const TVQSTransform<T>& Other, T Tolerance) const
	{
		return AreScalesEqual(*this, Other, Tolerance);
	}

	template<typename T>
	UE_FORCEINLINE_HINT bool TVQSTransform<T>::Equals(const TVQSTransform<T>& Other, T Tolerance) const
	{
		return Private_TranslationEquals(Other.TranslationScale, Tolerance) && Private_RotationEquals(Other.Rotation, Tolerance) && Private_ScaleEquals(Other.TranslationScale, Tolerance);
	}

	template<typename T>
	UE_FORCEINLINE_HINT bool TVQSTransform<T>::Identical(const TVQSTransform<T>* Other, uint32 PortFlags) const
	{
		return Equals(*Other, 0);
	}

	template<typename T>
	inline void TVQSTransform<T>::SetComponents(const QuatType& InRotation, const Vector3Type& InTranslation, const T InScale)
	{
		Rotation = VectorLoadAligned(&InRotation);
		TranslationScale = MakeVectorRegister(InTranslation.X, InTranslation.Y, InTranslation.Z, InScale);

		DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline void TVQSTransform<T>::SetIdentity()
	{
		// Rotation = {0,0,0,1}
		// TranslationScale = {0,0,0,1}
		if constexpr (std::is_same_v<T, float>)
		{
			Rotation = GlobalVectorConstants::Float0001;
			TranslationScale = GlobalVectorConstants::Float0001;
		}
		else
		{
			Rotation = GlobalVectorConstants::Double0001;
			TranslationScale = GlobalVectorConstants::Double0001;
		}
	}

	template<typename T>
	inline void TVQSTransform<T>::SetAdditiveIdentity()
	{
		// Rotation = {0,0,0,1}
		// TranslationScale = {0,0,0,0}
		if constexpr (std::is_same_v<T, float>)
		{
			Rotation = GlobalVectorConstants::Float0001;
		}
		else
		{
			Rotation = GlobalVectorConstants::Double0001;
		}

		TranslationScale = VectorZero();
	}

	template<typename T>
	inline void TVQSTransform<T>::SetTranslation(const Vector3Type& NewTranslation)
	{
		TranslationScale = MakeVectorRegister(NewTranslation.X, NewTranslation.Y, NewTranslation.Z, VectorGetComponent(TranslationScale, 3));
		DiagnosticCheckNaN_TranslationScale();
	}

	template<typename T>
	UE_FORCEINLINE_HINT void TVQSTransform<T>::CopyTranslation(const TVQSTransform<T>& Other)
	{
		TranslationScale = MakeVectorRegister(VectorGetComponent(Other.TranslationScale, 0), VectorGetComponent(Other.TranslationScale, 1), VectorGetComponent(Other.TranslationScale, 2), VectorGetComponent(TranslationScale, 3));
	}

	template<typename T>
	inline void TVQSTransform<T>::ConcatenateRotation(const QuatType& DeltaRotation)
	{
		Rotation = VectorQuaternionMultiply2(Rotation, VectorLoadAligned(&DeltaRotation));
		DiagnosticCheckNaN_Rotate();
	}

	template<typename T>
	inline void TVQSTransform<T>::AddToTranslation(const Vector3Type& DeltaTranslation)
	{
		TranslationScale = VectorAdd(TranslationScale, VectorLoadFloat3_W0(&DeltaTranslation));
		DiagnosticCheckNaN_TranslationScale();
	}

	template<typename T>
	inline typename TVQSTransform<T>::Vector3Type TVQSTransform<T>::AddTranslations(const TVQSTransform<T>& A, const TVQSTransform<T>& B)
	{
		Vector3Type Result;
		VectorStoreFloat3(VectorAdd(A.TranslationScale, B.TranslationScale), &Result);
		return Result;
	}

	template<typename T>
	inline typename TVQSTransform<T>::Vector3Type TVQSTransform<T>::SubtractTranslations(const TVQSTransform<T>& A, const TVQSTransform<T>& B)
	{
		Vector3Type Result;
		VectorStoreFloat3(VectorSubtract(A.TranslationScale, B.TranslationScale), &Result);
		return Result;
	}

	template<typename T>
	inline void TVQSTransform<T>::SetRotation(const QuatType& NewRotation)
	{
		Rotation = VectorLoadAligned(&NewRotation);
		DiagnosticCheckNaN_Rotate();
	}

	template<typename T>
	UE_FORCEINLINE_HINT void TVQSTransform<T>::CopyRotation(const TVQSTransform<T>& Other)
	{
		Rotation = Other.Rotation;
	}

	template<typename T>
	inline void TVQSTransform<T>::SetScale(const T NewScale)
	{
		TranslationScale = MakeVectorRegister(VectorGetComponent(TranslationScale, 0), VectorGetComponent(TranslationScale, 1), VectorGetComponent(TranslationScale, 2), NewScale);
		DiagnosticCheckNaN_TranslationScale();
	}

	template<typename T>
	UE_FORCEINLINE_HINT void TVQSTransform<T>::CopyScale(const TVQSTransform<T>& Other)
	{
		TranslationScale = MakeVectorRegister(VectorGetComponent(TranslationScale, 0), VectorGetComponent(TranslationScale, 1), VectorGetComponent(TranslationScale, 2), VectorGetComponent(Other.TranslationScale, 3));
	}

	template<typename T>
	inline void TVQSTransform<T>::SetTranslationAndScale(const Vector3Type& NewTranslation, const T NewScale)
	{
		TranslationScale = MakeVectorRegister(NewTranslation.X, NewTranslation.Y, NewTranslation.Z, NewScale);

		DiagnosticCheckNaN_TranslationScale();
	}

	template<typename T>
	inline void TVQSTransform<T>::CopyRotationAndScale(const TVQSTransform<T>& Other)
	{
		Rotation = Other.Rotation;
		TranslationScale = MakeVectorRegister(VectorGetComponent(TranslationScale, 0), VectorGetComponent(TranslationScale, 1), VectorGetComponent(TranslationScale, 2), VectorGetComponent(Other.TranslationScale, 3));

		DiagnosticCheckNaN_Rotate();
		DiagnosticCheckNaN_TranslationScale();
	}

	template<typename T>
	inline void TVQSTransform<T>::CopyTranslationAndScale(const TVQSTransform<T>& Other)
	{
		TranslationScale = Other.TranslationScale;

		DiagnosticCheckNaN_TranslationScale();
	}

	template<typename T>
	inline typename TVQSTransform<T>::QuatType TVQSTransform<T>::GetRotation() const
	{
		DiagnosticCheckNaN_Rotate();
		QuatType OutRotation;
		VectorStoreAligned(Rotation, &OutRotation);
		return OutRotation;
	}

	template<typename T>
	inline typename TVQSTransform<T>::Vector3Type TVQSTransform<T>::GetTranslation() const
	{
		DiagnosticCheckNaN_TranslationScale();
		Vector3Type OutTranslation;
		VectorStoreFloat3(TranslationScale, &OutTranslation);
		return OutTranslation;
	}

	template<typename T>
	inline T TVQSTransform<T>::GetScale() const
	{
		DiagnosticCheckNaN_TranslationScale();
		return VectorGetComponent(TranslationScale, 3);
	}

	template<typename T>
	inline void TVQSTransform<T>::NormalizeRotation()
	{
		Rotation = VectorNormalizeQuaternion(Rotation);
		DiagnosticCheckNaN_Rotate();
	}

	template<typename T>
	inline bool TVQSTransform<T>::IsRotationNormalized() const
	{
		const RegisterType TestValue = VectorAbs(VectorSubtract(VectorOne(), VectorDot4(Rotation, Rotation)));
		return !VectorAnyGreaterThan(TestValue, GlobalVectorConstants::ThreshQuatNormalized);
	}

	template<typename T>
	inline typename TVQSTransform<T>::RegisterType TVQSTransform<T>::GetTranslationRegister() const
	{
		return TranslationScale;
	}

	template<typename T>
	inline typename TVQSTransform<T>::RegisterType TVQSTransform<T>::GetScaleRegister() const
	{
		return VectorReplicate(TranslationScale, 3);
	}

	template<typename T>
	inline typename TVQSTransform<T>::RegisterType TVQSTransform<T>::GetTranslationScaleRegister() const
	{
		return TranslationScale;
	}

	template<typename T>
	inline typename TVQSTransform<T>::RegisterType TVQSTransform<T>::GetRotationRegister() const
	{
		return Rotation;
	}

	template<typename T>
	inline void TVQSTransform<T>::SetTranslationRegister(RegisterType InTranslation)
	{
		TranslationScale = MakeVectorRegister(VectorGetComponent(InTranslation, 0), VectorGetComponent(InTranslation, 1), VectorGetComponent(InTranslation, 2), VectorGetComponent(TranslationScale, 3));
	}

	template<typename T>
	inline void TVQSTransform<T>::SetScaleRegister(RegisterType InScale)
	{
		TranslationScale = MakeVectorRegister(VectorGetComponent(TranslationScale, 0), VectorGetComponent(TranslationScale, 1), VectorGetComponent(TranslationScale, 2), VectorGetComponent(InScale, 0));
	}

	template<typename T>
	inline void TVQSTransform<T>::SetTranslationScaleRegister(RegisterType InTranslationScale)
	{
		TranslationScale = InTranslationScale;
	}

	template<typename T>
	inline void TVQSTransform<T>::SetRotationRegister(RegisterType InRotation)
	{
		Rotation = InRotation;
	}

	template<typename T>
	inline void TVQSTransform<T>::SetFromMatrix(const UE::Math::TMatrix<T>& InMatrix)
	{
		UE::Math::TMatrix<T> M = InMatrix;

		// Get the 3D scale from the matrix, we'll only retain the one from the X axis
		Vector3Type InScale = M.ExtractScaling(0);
		ScalarType Scale = InScale.X;

		// If there is negative scaling going on, we handle that here
		if (InMatrix.Determinant() < 0)
		{
			// Assume it is along X and modify transform accordingly.
			// It doesn't actually matter which axis we choose, the 'appearance' will be the same
			Scale = -Scale;
			M.SetAxis(0, -M.GetScaledAxis(EAxis::X));
		}

		QuatType InRotation = QuatType(M);
		Rotation = VectorLoadAligned(&InRotation);
		Rotation = VectorNormalizeQuaternion(Rotation);

		const Vector3Type InTranslation = InMatrix.GetOrigin();

		TranslationScale = MakeVectorRegister(InTranslation.X, InTranslation.Y, InTranslation.Z, Scale);
	}

	template<typename T>
	inline void TVQSTransform<T>::InterpolateFast(const TVQSTransform<T>& InputA, const TVQSTransform<T>& InputB, T WeightB)
	{
		const RegisterType VWeightB = VectorSetFloat1(WeightB);

		Rotation = VectorNormalizeQuaternion(VectorLerpQuat(InputA.Rotation, InputB.Rotation, VWeightB));
		TranslationScale = FMath::Lerp<RegisterType>(InputA.TranslationScale, InputB.TranslationScale, VWeightB);
	}

	template<typename T>
	inline void TVQSTransform<T>::BlendOverwrite(const TVQSTransform<T>& Input, T Weight)
	{
		const RegisterType WeightV = VectorSetFloat1(Weight);

		Rotation = VectorMultiply(Input.Rotation, WeightV);
		TranslationScale = VectorMultiply(Input.TranslationScale, WeightV);

		DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline void TVQSTransform<T>::BlendAccumulate(const TVQSTransform<T>& InputA, const TVQSTransform<T>& InputB, T WeightB)
	{
		const RegisterType WeightBV = VectorSetFloat1(WeightB);

		const RegisterType WeightedRotation = VectorMultiply(InputB.Rotation, WeightBV);

		Rotation = VectorAccumulateQuaternionShortestPath(InputA.Rotation, WeightedRotation);
		TranslationScale = VectorMultiplyAdd(InputB.TranslationScale, WeightBV, InputA.TranslationScale);

		DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline void TVQSTransform<T>::MakeAdditive(const TVQSTransform<T>& Base, const TVQSTransform<T>& Input)
	{
		Rotation = VectorNormalizeQuaternion(VectorQuaternionMultiply2(Input.Rotation, VectorQuaternionInverse(Base.Rotation)));

		const RegisterType Translation = VectorSubtract(Input.TranslationScale, Base.TranslationScale);

		// additive scale considers how much it grow or lower
		// in order to support blending between different additive scale, we save [(target scale)/(source scale) - 1.f], and this can blend with 
		// other delta scale value
		// when we apply to the another scale, we apply scale * (1 + [additive scale])
		const T BaseScale = VectorGetComponent(Base.TranslationScale, 3);
		const T InvBaseScale = BaseScale != (T)0 ? ((T)1 / BaseScale) : (T)0;
		const T Scale = (VectorGetComponent(Input.TranslationScale, 3) * InvBaseScale) - (T)1;

		TranslationScale = MakeVectorRegister(VectorGetComponent(Translation, 0), VectorGetComponent(Translation, 1), VectorGetComponent(Translation, 2), Scale);
	}

	template<typename T>
	inline void TVQSTransform<T>::ApplyAdditive(const TVQSTransform<T>& Base, const TVQSTransform<T>& Additive, T AdditiveWeight)
	{
		const RegisterType AdditiveWeightV = VectorSetFloat1(AdditiveWeight);

		RegisterType WeightedAdditiveRotation;
		if (AdditiveWeight > T(1))
		{
			// The linear interpolation from identity does not scale the rotation angle exactly above 1.0
			// The rotation of a bone transform is normalized
			WeightedAdditiveRotation = VectorScaleRotationAngle(Additive.Rotation, AdditiveWeight);
		}
		else
		{
			WeightedAdditiveRotation = VectorLerpQuat(Identity.Rotation, Additive.Rotation, AdditiveWeightV);
		}

		Rotation = VectorNormalizeQuaternion(VectorQuaternionMultiply2(WeightedAdditiveRotation, Base.Rotation));

		const RegisterType WeightedAdditiveTranslationScale = FMath::Lerp<RegisterType>(VectorZero(), Additive.TranslationScale, AdditiveWeightV);

		const RegisterType Translation = VectorAdd(WeightedAdditiveTranslationScale, Base.TranslationScale);
		const RegisterType Scale = VectorMultiply(VectorAdd(Identity.TranslationScale, WeightedAdditiveTranslationScale), Base.TranslationScale);

		TranslationScale = MakeVectorRegister(VectorGetComponent(Translation, 0), VectorGetComponent(Translation, 1), VectorGetComponent(Translation, 2), VectorGetComponent(Scale, 3));
	}

	template<typename T>
	inline void TVQSTransform<T>::ToMatrixInternal(RegisterType& OutDiagonals, RegisterType& OutAdds, RegisterType& OutSubtracts) const
	{
#if !(UE_BUILD_SHIPPING || UE_BUILD_TEST) && WITH_EDITORONLY_DATA
		// Make sure Rotation is normalized when we turn it into a matrix.
		check(IsRotationNormalized());
#endif

		RegisterType One;
		if constexpr (std::is_same_v<T, double>)
		{
			One = VectorOneDouble();
		}
		else
		{
			One = VectorOne();
		}

		const RegisterType MyRotation = Rotation; // Load from persistent value, to avoid repeated loads.
		const RegisterType RotationX2Y2Z2 = VectorAdd(MyRotation, MyRotation);	// x2, y2, z2
		const RegisterType RotationXX2YY2ZZ2 = VectorMultiply(RotationX2Y2Z2, MyRotation);	// xx2, yy2, zz2		

		// The diagonal terms of the rotation matrix are:
		//   (1 - (yy2 + zz2)) * scale
		//   (1 - (xx2 + zz2)) * scale
		//   (1 - (xx2 + yy2)) * scale
		const RegisterType yy2_xx2_xx2 = VectorSwizzle(RotationXX2YY2ZZ2, 1, 0, 0, 0);
		const RegisterType zz2_zz2_yy2 = VectorSwizzle(RotationXX2YY2ZZ2, 2, 2, 1, 0);
		const RegisterType DiagonalSum = VectorAdd(yy2_xx2_xx2, zz2_zz2_yy2);
		const RegisterType Diagonals = VectorSubtract(One, DiagonalSum);
		const RegisterType Scale = VectorReplicate(TranslationScale, 3);
		OutDiagonals = VectorMultiply(Diagonals, Scale);

		// Grouping the non-diagonal elements in the rotation block by operations:
		//    ((x*y2,y*z2,x*z2) + (w*z2,w*x2,w*y2)) * scale.xyz and
		//    ((x*y2,y*z2,x*z2) - (w*z2,w*x2,w*y2)) * scale.yxz
		// Rearranging so the LHS and RHS are in the same order as for +
		//    ((x*y2,y*z2,x*z2) - (w*z2,w*x2,w*y2)) * scale.yxz

		// RotBase = x*y2, y*z2, x*z2
		// RotOffset = w*z2, w*x2, w*y2
		const RegisterType x_y_x = VectorSwizzle(MyRotation, 0, 1, 0, 0);
		const RegisterType y2_z2_z2 = VectorSwizzle(RotationX2Y2Z2, 1, 2, 2, 0);
		const RegisterType RotBase = VectorMultiply(x_y_x, y2_z2_z2);

		const RegisterType w_w_w = VectorReplicate(MyRotation, 3);
		const RegisterType z2_x2_y2 = VectorSwizzle(RotationX2Y2Z2, 2, 0, 1, 0);
		const RegisterType RotOffset = VectorMultiply(w_w_w, z2_x2_y2);

		// Adds = (RotBase + RotOffset)*Scale :  (x*y2 + w*z2) * Scale , (y*z2 + w*x2) * Scale, (x*z2 + w*y2) * Scale
		// Subtracts = (RotBase - RotOffset)*Scale :  (x*y2 - w*z2) * Scale , (y*z2 - w*x2) * Scale, (x*z2 - w*y2) * Scale
		const RegisterType Adds = VectorAdd(RotBase, RotOffset);
		OutAdds = VectorMultiply(Adds, Scale);

		const RegisterType Subtracts = VectorSubtract(RotBase, RotOffset);
		OutSubtracts = VectorMultiply(Subtracts, Scale);
	}

	template<typename T>
	inline bool TVQSTransform<T>::Private_RotationEquals(RegisterType InRotation, const T ToleranceScalar) const
	{
		const RegisterType MyRotation = Rotation; // Load from persistent value, to avoid repeated loads.
		const RegisterType Tolerance = VectorLoadFloat1(&ToleranceScalar);
		// !( (FMath::Abs(X-Q.X) > Tolerance) || (FMath::Abs(Y-Q.Y) > Tolerance) || (FMath::Abs(Z-Q.Z) > Tolerance) || (FMath::Abs(W-Q.W) > Tolerance) )
		const RegisterType RotationSub = VectorAbs(VectorSubtract(MyRotation, InRotation));
		// !( (FMath::Abs(X+Q.X) > Tolerance) || (FMath::Abs(Y+Q.Y) > Tolerance) || (FMath::Abs(Z+Q.Z) > Tolerance) || (FMath::Abs(W+Q.W) > Tolerance) )
		const RegisterType RotationAdd = VectorAbs(VectorAdd(MyRotation, InRotation));
		return !VectorAnyGreaterThan(RotationSub, Tolerance) || !VectorAnyGreaterThan(RotationAdd, Tolerance);
	}

	template<typename T>
	inline bool TVQSTransform<T>::Private_TranslationEquals(RegisterType InTranslationScale, const T ToleranceScalar) const
	{
		const RegisterType Tolerance = VectorLoadFloat1(&ToleranceScalar);
		// !( (FMath::Abs(X-V.X) > Tolerance) || (FMath::Abs(Y-V.Y) > Tolerance) || (FMath::Abs(Z-V.Z) > Tolerance) )
		const RegisterType TranslationDiff = VectorAbs(VectorSubtract(VectorSet_W0(TranslationScale), VectorSet_W0(InTranslationScale)));
		return !VectorAnyGreaterThan(TranslationDiff, Tolerance);
	}

	template<typename T>
	inline bool TVQSTransform<T>::Private_ScaleEquals(RegisterType InTranslationScale, const T ToleranceScalar) const
	{
		const RegisterType Tolerance = VectorLoadFloat1(&ToleranceScalar);
		// !( (FMath::Abs(X-V.X) > Tolerance) || (FMath::Abs(Y-V.Y) > Tolerance) || (FMath::Abs(Z-V.Z) > Tolerance) )
		const RegisterType ScaleDiff = VectorAbs(VectorSubtract(VectorReplicate(TranslationScale, 3), VectorReplicate(InTranslationScale, 3)));
		return !VectorAnyGreaterThan(ScaleDiff, Tolerance);
	}

	template<typename T>
	inline void TVQSTransform<T>::DiagnosticCheckNaN_TranslationScale() const
	{
#if ENABLE_NAN_DIAGNOSTIC
		if (VectorContainsNaNOrInfinite(TranslationScale))
		{
			logOrEnsureNanError(TEXT("TVQSTransform<T> Vectorized Translation and Scale contains NaN"));
		}
#endif
	}

	template<typename T>
	inline void TVQSTransform<T>::DiagnosticCheckNaN_Rotate() const
	{
#if ENABLE_NAN_DIAGNOSTIC
		if (VectorContainsNaNOrInfinite(Rotation))
		{
			logOrEnsureNanError(TEXT("TVQSTransform<T> Vectorized Rotation contains NaN"));
		}
#endif
	}

	template<typename T>
	inline void TVQSTransform<T>::DiagnosticCheckNaN_All() const
	{
#if ENABLE_NAN_DIAGNOSTIC
		DiagnosticCheckNaN_Rotate();
		DiagnosticCheckNaN_TranslationScale();
#endif
	}

	template<typename T>
	inline void TVQSTransform<T>::DiagnosticCheck_IsValid() const
	{
#if ENABLE_NAN_DIAGNOSTIC
		DiagnosticCheckNaN_All();

		if (!IsValid())
		{
			logOrEnsureNanError(TEXT("TTransform Vectorized transform is not valid: %s"), *ToHumanReadableString());
		}
#endif
	}
}

#undef UE_API
