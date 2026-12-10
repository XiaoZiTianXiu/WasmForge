// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "MuR/Parameters.h"

#include "HAL/LowLevelMemTracker.h"
#include "Misc/AssertionMacros.h"
#include "MuR/Model.h"
#include "MuR/Serialisation.h"
#include "StructUtils/InstancedStruct.h"


namespace UE::Mutable::Private
{
    MUTABLE_IMPLEMENT_ENUM_SERIALISABLE(EParameterType)
    MUTABLE_IMPLEMENT_ENUM_SERIALISABLE(EProjectorType)


	namespace
	{
		/** Whether the value of a parameter is the same in both parameter sets. */
		bool IsSameValue(const FParameters& A, int32 IndexA, const FParameters& B, int32 IndexB)
		{
			switch (A.GetType(IndexA))
			{
			case EParameterType::Bool:
				return A.GetBoolValue(IndexA) == B.GetBoolValue(IndexB);

			case EParameterType::Int:
				return A.GetIntValue(IndexA) == B.GetIntValue(IndexB);

			case EParameterType::Float:
				return A.GetFloatValue(IndexA) == B.GetFloatValue(IndexB);

			case EParameterType::Color:
			{
				FVector4f ValueA;
				FVector4f ValueB;
				A.GetColorValue(IndexA, ValueA);
				B.GetColorValue(IndexB, ValueB);
				return ValueA == ValueB;
			}

			case EParameterType::Projector:
				return A.GetProjectorValue(IndexA) == B.GetProjectorValue(IndexB);

			case EParameterType::Texture:
			case EParameterType::SkeletalMesh:
			case EParameterType::Material:
			case EParameterType::AnimClass:
				return A.GetSoftObjectValue(IndexA) == B.GetSoftObjectValue(IndexB);

			case EParameterType::String:
			{
				FString ValueA;
				FString ValueB;
				A.GetStringValue(IndexA, ValueA);
				B.GetStringValue(IndexB, ValueB);
				return ValueA == ValueB;
			}

			case EParameterType::Matrix:
			{
				FMatrix44f ValueA;
				FMatrix44f ValueB;
				A.GetMatrixValue(IndexA, ValueA);
				B.GetMatrixValue(IndexB, ValueB);
				return ValueA == ValueB;
			}

			case EParameterType::InstancedStruct:
			{
				// Compared by value since the values may be different copies.
				const TManagedPtr<const FInstancedStruct> ValueA = A.GetInstancedStructValue(IndexA);
				const TManagedPtr<const FInstancedStruct> ValueB = B.GetInstancedStructValue(IndexB);
				if (!ValueA || !ValueB)
				{
					return !ValueA && !ValueB;
				}

				return *ValueA.Get() == *ValueB.Get();
			}

			case EParameterType::Primitive:
			{
				FPrimitiveExpr ValueA;
				FPrimitiveExpr ValueB;
				A.GetPrimitiveValue(IndexA, ValueA);
				B.GetPrimitiveValue(IndexB, ValueB);
				return ValueA == ValueB;
			}

			default:
				check(false);
				return false;
			}
		}
	}


	FParameters::FParameters(const TSharedPtr<const FModel>& InModel)
		: Model(InModel)
	{
		check(Model);
	}


	int32 FParameters::GetCount() const
	{
		return Model->GetProgram().Parameters.Num();
	}


	const FString& FParameters::GetName( int32 Index ) const
	{
		const FProgram& Program = Model->GetProgram();
		check( Index>=0 && Index<(int32)Program.Parameters.Num() );

		return Program.Parameters[Index].Name;
	}


	const FGuid& FParameters::GetUid( int32 Index ) const
	{
		const FProgram& Program = Model->GetProgram();
		check( Index>=0 && Index<Program.Parameters.Num() );

		return Program.Parameters[Index].UID;
	}


	EParameterType FParameters::GetType( int32 Index ) const
	{
		const FProgram& Program = Model->GetProgram();
		check( Index>=0 && Index<Program.Parameters.Num() );

		return Program.Parameters[Index].Type;
	}


	int32 FParameters::GetIntPossibleValueCount( int32 ParamIndex ) const
	{
		const FProgram& Program = Model->GetProgram();
		check( ParamIndex>=0 && ParamIndex<(int32)Program.Parameters.Num() );
		return (int32)Program.Parameters[ParamIndex].PossibleValues.Num();
	}


	int32 FParameters::GetIntPossibleValue( int32 ParamIndex, int32 valueIndex ) const
	{
		const FProgram& Program = Model->GetProgram();
		check( ParamIndex>=0
				&& ParamIndex<(int32)Program.Parameters.Num() );
		check( valueIndex>=0
				&& valueIndex<(int32)Program.Parameters[ParamIndex].PossibleValues.Num() );

		return (int32)Program.Parameters[ParamIndex].PossibleValues[valueIndex].Value;
	}


	int32 FParameters::GetIntValueIndex(int32 ParamIndex, const FString& ValueName) const
	{
		const FProgram& Program = Model->GetProgram();
		check(ParamIndex >= 0
			&& ParamIndex < (int32)Program.Parameters.Num());

		int32 result = -1;
		for (size_t v = 0; v < Program.Parameters[ParamIndex].PossibleValues.Num(); ++v)
		{
			if (Program.Parameters[ParamIndex].PossibleValues[v].Name == ValueName)
			{
				result = (int32)v;
				break;
			}
		}
		return result;
	}


	int32 FParameters::GetIntValueIndex(int32 ParamIndex, int32 Value) const
	{
		const FProgram& Program = Model->GetProgram();
		check(ParamIndex >= 0
			&& ParamIndex < (int32)Program.Parameters.Num());

		for (size_t v = 0; v < Program.Parameters[ParamIndex].PossibleValues.Num(); ++v)
		{
			if (Program.Parameters[ParamIndex].PossibleValues[v].Value == Value)
			{
				return (int32)v;
			}
		}
		return -1;
	}


	const FString& FParameters::GetIntPossibleValueName( int32 ParamIndex, int32 valueIndex ) const
	{
		const FProgram& Program = Model->GetProgram();
		check( ParamIndex>=0
				&& ParamIndex<(int32)Program.Parameters.Num() );
		check( valueIndex>=0
				&& valueIndex<(int32)Program.Parameters[ParamIndex].PossibleValues.Num() );

		return Program.Parameters[ParamIndex].PossibleValues[valueIndex].Name;
	}


	bool FParameters::IsDefaultValue(int32 ParamIndex) const
	{
		const FParameterDesc& ParameterDesc = Model->GetProgram().Parameters[ParamIndex];
		const FParameterValue& DefaultValue = ParameterDesc.DefaultValue;

		switch (ParameterDesc.Type)
		{
		case EParameterType::Bool:
			return GetBoolValue(ParamIndex) == DefaultValue.Get<FParamBoolType>();

		case EParameterType::Int:
			return GetIntValue(ParamIndex) == DefaultValue.Get<FParamIntType>();

		case EParameterType::Float:
			return GetFloatValue(ParamIndex) == DefaultValue.Get<FParamFloatType>();

		case EParameterType::Color:
		{
			FVector4f Value;
			GetColorValue(ParamIndex, Value);
			return Value == DefaultValue.Get<FParamColorType>();
		}

		case EParameterType::Projector:
			return GetProjectorValue(ParamIndex) == DefaultValue.Get<FParamProjectorType>().Get();

		case EParameterType::Texture:
		case EParameterType::SkeletalMesh:
		case EParameterType::Material:
		case EParameterType::AnimClass:
			return GetSoftObjectValue(ParamIndex) == DefaultValue.Get<FParamSoftObjectType>();

		case EParameterType::String:
		{
			FString Value;
			GetStringValue(ParamIndex, Value);
			return Value == DefaultValue.Get<FParamStringType>().Get();
		}

		case EParameterType::Matrix:
		{
			FMatrix44f Value;
			GetMatrixValue(ParamIndex, Value);
			return Value == DefaultValue.Get<FParamMatrixType>().Get();
		}

		case EParameterType::InstancedStruct:
		{
			// Compared by value since the values may be different copies.
			const TManagedPtr<const FInstancedStruct> Value = GetInstancedStructValue(ParamIndex);
			const FParamInstancedStructType& Default = DefaultValue.Get<FParamInstancedStructType>();
			if (!Value || !Default)
			{
				return !Value && !Default;
			}

			return *Value.Get() == *Default.Get();
		}

		case EParameterType::Primitive:
		{
			FPrimitiveExpr Value;
			GetPrimitiveValue(ParamIndex, Value);
			return Value == DefaultValue.Get<FParamPrimitiveType>().Get();
		}

		default:
			check(false);
			return false;
		}
	}


    bool FParameters::HasSameValue( int32 ThisParamIndex, const TSharedPtr<const FParameters>& Other, int32 OtherParamIndex ) const
    {
        if ( GetType(ThisParamIndex) != Other->GetType(OtherParamIndex) )
        {
            return false;
        }

		return IsSameValue(*this, ThisParamIndex, *Other, OtherParamIndex);
    }

}
