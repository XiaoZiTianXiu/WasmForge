// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Transform.h"
#include "UAF/Math/QuatMath.h"

#define UE_API UAF_API

namespace UE::UAF
{
	template<typename T> class TVQVTransform;

	using FVQVTransformf = TVQVTransform<float>;
	using FVQVTransformd = TVQVTransform<double>;

	/**
	 * Transform composed of non-uniform Scale, Rotation (as a quaternion), and Translation.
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
	 * 
	 * CRITICAL NOTE!!!!!
	 * This transform type does not correctly handle non-uniform scale for two reasons:
	 *   - It has no well defined inverse, hence why we hide the base implementation, it is incorrect.
	 *     The reason for this is that scale does not commute with rotation when non-uniform and so when we inverse the transform,
	 *     we have to apply the inverse rotation first then the inverse non-uniform scale. This order is opposite form the normal one.
	 *   - When non-uniform scale is rotated (e.g. by a parent transform), it induces shear and we have no place to store it.
	 *     As a result of this, this induced shear is discarded which is incorrect. To mitigate this, FTransform attempts to use
	 *     matrix multiplication and decomposition of the result to find an approximate rotation but the result remains incorrect.
	 */
	template<typename T>
	class TVQVTransform : public UE::Math::TTransform<T>
	{
	public:
		// Can't have a UE_REQUIRES in the declaration because of the forward declarations, so check for allowed types here.
		static_assert(std::is_floating_point_v<T>, "TVQVTransform only supports float and double types.");

		// Whether or not this transform has uniform scale
		static constexpr bool bIsScaleUniform = false;

		using QuatType = UE::Math::TQuat<T>;
		using Vector3Type = UE::Math::TVector<T>;
		using Vector4Type = UE::Math::TVector4<T>;
		using ScalarType = T;

		using RegisterType = TVectorRegisterType<T>;

		/**
		 * The additive identity transformation (Rotation = TQuat<T>::Identity, Translation = TVector<T>::ZeroVector, Scale = TVector<T>::ZeroVector)
		 */
		UE_API static const TVQVTransform<T> AdditiveIdentity;

		/**
		 * Constructor with initialization to the identity transform.
		 */
		[[nodiscard]] TVQVTransform();

		/**
		 * Constructor with an initial translation
		 *
		 * @param InTranslation The value to use for the translation component
		 */
		[[nodiscard]] explicit TVQVTransform(const Vector3Type& InTranslation);

		/**
		 * Constructor with an initial rotation
		 *
		 * @param InRotation The value to use for rotation component
		 */
		[[nodiscard]] explicit TVQVTransform(const QuatType& InRotation);

		/**
		 * Constructor with an initial rotation
		 *
		 * @param InRotation The value to use for rotation component (after being converted to a quaternion)
		 */
		[[nodiscard]] explicit TVQVTransform(const UE::Math::TRotator<T>& InRotation);

		/**
		 * Constructor with all components initialized
		 *
		 * @param InRotation The value to use for rotation component
		 * @param InTranslation The value to use for the translation component
		 * @param InScale The value to use for the scale component
		 */
		[[nodiscard]] TVQVTransform(const QuatType& InRotation, const Vector3Type& InTranslation, const Vector3Type& InScale = Vector3Type::One());

		/**
		 * Constructor with all components initialized as VectorRegisters
		 *
		 * @param InRotation The value to use for rotation component
		 * @param InTranslation The value to use for the translation component
		 * @param InScale The value to use for the scale component
		 */
		[[nodiscard]] TVQVTransform(RegisterType InRotation, RegisterType InTranslation, RegisterType InScale);

		/**
		 * Constructor with all components initialized, taking a FRotator as the rotation component
		 *
		 * @param InRotation The value to use for rotation component (after being converted to a quaternion)
		 * @param InTranslation The value to use for the translation component
		 * @param InScale The value to use for the scale component
		 */
		[[nodiscard]] TVQVTransform(const UE::Math::TRotator<T>& InRotation, const Vector3Type& InTranslation, const Vector3Type& InScale = Vector3Type::One());

		/**
		 * Constructor with leaving uninitialized memory
		 */
		[[nodiscard]] explicit TVQVTransform(ENoInit);

		/**
		 * Constructor for converting a Matrix (including scale) into a TVQVTransform.
		 */
		[[nodiscard]] explicit TVQVTransform(const UE::Math::TMatrix<T>& InMatrix);

		/** Constructor that takes basis axes and translation */
		[[nodiscard]] TVQVTransform(const Vector3Type& InX, const Vector3Type& InY, const Vector3Type& InZ, const Vector3Type& InTranslation);

		// Conversion to other type.
		template<typename FArg UE_REQUIRES(!std::is_same_v<T, FArg> && std::is_same_v<T, float>)>
		[[nodiscard]] explicit TVQVTransform(const TVQVTransform<FArg>& From);

		template<typename FArg UE_REQUIRES(!std::is_same_v<T, FArg> && std::is_same_v<T, double>)>
		[[nodiscard]] explicit TVQVTransform(const TVQVTransform<FArg>& From);

		/** Coerces from an FTransform */
		[[nodiscard]] explicit TVQVTransform(const FTransform3f& From);

		[[nodiscard]] explicit TVQVTransform(const FTransform3d& From);

		Vector3Type GetScale() const;

		RegisterType GetScaleRegister() const;

		void SetScale(const Vector3Type& InScale);

		void SetScaleRegister(RegisterType InScale);

		// Performs a fast interpolation between Input A and Input B akin to: lerp(A, B, WeightB)
		void InterpolateFast(const TVQVTransform<T>& InputA, const TVQVTransform<T>& InputB, T WeightB);

		// Overwrites the content of this transform with the weighted Input
		// This is the first step in an N-way blend
		// @see BlendAccumulate
		void BlendOverwrite(const TVQVTransform<T>& Input, T Weight);

		// Accumulates the content of InputA with the weighted InputB using the shortest path
		// This is the repeating step in an N-way blend
		// @see BlendOverwrite
		void BlendAccumulate(const TVQVTransform<T>& InputA, const TVQVTransform<T>& InputB, T WeightB);

		// Creates an additive transform from a base and an input (Result = Input - Base)
		void MakeAdditive(const TVQVTransform<T>& Base, const TVQVTransform<T>& Input);

		// Applies the weighted additive input onto the base input (Result = Base + (Additive * Weight))
		// A weight above 1.0 extrapolates
		void ApplyAdditive(const TVQVTransform<T>& Base, const TVQVTransform<T>& Additive, T AdditiveWeight);

	private:
		// Hiding Inverse() because there is no well defined inverse for FTransform
		// When non-uniform scale is present, the inverse returned is incorrect
		// @see FTransform::GetRelativeTransform and FTransform::GetRelativeTransformReverse
		using UE::Math::TTransform<T>::Inverse;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	template<typename T>
	inline TVQVTransform<T>::TVQVTransform()
		: UE::Math::TTransform<T>()
	{
	}

	template<typename T>
	inline TVQVTransform<T>::TVQVTransform(const Vector3Type& InTranslation)
		: UE::Math::TTransform<T>(InTranslation)
	{
	}

	template<typename T>
	inline TVQVTransform<T>::TVQVTransform(const QuatType& InRotation)
		: UE::Math::TTransform<T>(InRotation)
	{
	}

	template<typename T>
	inline TVQVTransform<T>::TVQVTransform(const UE::Math::TRotator<T>& InRotation)
		: UE::Math::TTransform<T>(InRotation)
	{
	}

	template<typename T>
	inline TVQVTransform<T>::TVQVTransform(const QuatType& InRotation, const Vector3Type& InTranslation, const Vector3Type& InScale)
		: UE::Math::TTransform<T>(InRotation, InTranslation, InScale)
	{
	}

	template<typename T>
	inline TVQVTransform<T>::TVQVTransform(RegisterType InRotation, RegisterType InTranslation, RegisterType InScale)
		: UE::Math::TTransform<T>(InRotation, InTranslation, InScale)
	{
	}

	template<typename T>
	inline TVQVTransform<T>::TVQVTransform(const UE::Math::TRotator<T>& InRotation, const Vector3Type& InTranslation, const Vector3Type& InScale)
		: UE::Math::TTransform<T>(InRotation, InTranslation, InScale)
	{
	}

	template<typename T>
	inline TVQVTransform<T>::TVQVTransform(ENoInit Input)
		: UE::Math::TTransform<T>(Input)
	{
	}

	template<typename T>
	inline TVQVTransform<T>::TVQVTransform(const UE::Math::TMatrix<T>& InMatrix)
		: UE::Math::TTransform<T>(InMatrix)
	{
	}

	template<typename T>
	inline TVQVTransform<T>::TVQVTransform(const Vector3Type& InX, const Vector3Type& InY, const Vector3Type& InZ, const Vector3Type& InTranslation)
		: UE::Math::TTransform<T>(InX, InY, InZ, InTranslation)
	{
	}

	template<typename T>
	template<typename FArg UE_REQUIRES(!std::is_same_v<T, FArg> && std::is_same_v<T, float>)>
	inline TVQVTransform<T>::TVQVTransform(const TVQVTransform<FArg>& From)
		: UE::Math::TTransform<T>(From)
	{
	}

	template<typename T>
	template<typename FArg UE_REQUIRES(!std::is_same_v<T, FArg> && std::is_same_v<T, double>)>
	inline TVQVTransform<T>::TVQVTransform(const TVQVTransform<FArg>& From)
		: UE::Math::TTransform<T>(From)
	{
	}

	template<typename T>
	inline TVQVTransform<T>::TVQVTransform(const FTransform3f& From)
		: UE::Math::TTransform<T>(From)
	{
	}

	template<typename T>
	inline TVQVTransform<T>::TVQVTransform(const FTransform3d& From)
		: UE::Math::TTransform<T>(From)
	{
	}

	template<typename T>
	inline typename TVQVTransform<T>::Vector3Type TVQVTransform<T>::GetScale() const
	{
		return this->GetScale3D();
	}

	template<typename T>
	inline typename TVQVTransform<T>::RegisterType TVQVTransform<T>::GetScaleRegister() const
	{
		return this->Scale3D;
	}

	template<typename T>
	inline void TVQVTransform<T>::SetScale(const Vector3Type& InScale)
	{
		this->SetScale3D(InScale);
	}

	template<typename T>
	inline void TVQVTransform<T>::SetScaleRegister(RegisterType InScale)
	{
		this->Scale3D = InScale;
	}

	template<typename T>
	inline void TVQVTransform<T>::InterpolateFast(const TVQVTransform<T>& InputA, const TVQVTransform<T>& InputB, T WeightB)
	{
		this->Blend(InputA, InputB, WeightB);
	}

	template<typename T>
	inline void TVQVTransform<T>::BlendOverwrite(const TVQVTransform<T>& Input, T Weight)
	{
		const RegisterType WeightV = VectorSetFloat1(Weight);

		this->Rotation = VectorMultiply(Input.Rotation, WeightV);
		this->Translation = VectorMultiply(Input.Translation, WeightV);
		this->Scale3D = VectorMultiply(Input.Scale3D, WeightV);

		this->DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline void TVQVTransform<T>::BlendAccumulate(const TVQVTransform<T>& InputA, const TVQVTransform<T>& InputB, T WeightB)
	{
		const RegisterType WeightBV = VectorSetFloat1(WeightB);

		const RegisterType WeightedRotation = VectorMultiply(InputB.Rotation, WeightBV);

		this->Rotation = VectorAccumulateQuaternionShortestPath(InputA.Rotation, WeightedRotation);
		this->Translation = VectorMultiplyAdd(InputB.Translation, WeightBV, InputA.Translation);
		this->Scale3D = VectorMultiplyAdd(InputB.Scale3D, WeightBV, InputA.Scale3D);

		this->DiagnosticCheckNaN_All();
	}

	template<typename T>
	inline void TVQVTransform<T>::MakeAdditive(const TVQVTransform<T>& Base, const TVQVTransform<T>& Input)
	{
		this->Rotation = VectorNormalizeQuaternion(VectorQuaternionMultiply2(Input.Rotation, VectorQuaternionInverse(Base.Rotation)));
		this->Translation = VectorSubtract(Input.Translation, Base.Translation);

		// additive scale considers how much it grow or lower
		// in order to support blending between different additive scale, we save [(target scale)/(source scale) - 1.f], and this can blend with 
		// other delta scale value
		// when we apply to the another scale, we apply scale * (1 + [additive scale])
		const RegisterType IsScaleZeroMask = VectorCompareGE(VectorZero(), VectorAbs(Base.Scale3D));
		const RegisterType InvBaseScale = VectorSelect(IsScaleZeroMask, VectorZero(), VectorReciprocalAccurate(Base.Scale3D));

		RegisterType MinusOne;
		if constexpr (std::is_same_v<T, float>)
		{
			MinusOne = GlobalVectorConstants::FloatMinusOne;
			
		}
		else
		{
			MinusOne = GlobalVectorConstants::DoubleMinusOne;
		}

		this->Scale3D = VectorMultiplyAdd(Input.Scale3D, InvBaseScale, MinusOne);
	}

	template<typename T>
	inline void TVQVTransform<T>::ApplyAdditive(const TVQVTransform<T>& Base, const TVQVTransform<T>& Additive, T AdditiveWeight)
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
			WeightedAdditiveRotation = VectorLerpQuat(UE::Math::TTransform<T>::Identity.GetRotationRegister(), Additive.Rotation, AdditiveWeightV);
		}

		this->Rotation = VectorNormalizeQuaternion(VectorQuaternionMultiply2(WeightedAdditiveRotation, Base.Rotation));
		this->Translation = VectorAdd(FMath::Lerp<RegisterType>(VectorZero(), Additive.Translation, AdditiveWeightV), Base.Translation);

		RegisterType One;
		if constexpr (std::is_same_v<T, float>)
		{
			One = GlobalVectorConstants::FloatOne;

		}
		else
		{
			One = GlobalVectorConstants::DoubleOne;
		}

		this->Scale3D = VectorMultiply(VectorAdd(One, FMath::Lerp<RegisterType>(VectorZero(), Additive.Scale3D, AdditiveWeightV)), Base.Scale3D);
	}
}

#undef UE_API
