// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/PrimitiveExpr.h"
#include "MuR/Serialisation.h"
#include "MuR/ManagedPointer.h"
#include "MuR/RefCounted.h"
#include "MuR/Types.h"
#include "MuR/TVariant.h"
#include "HAL/Platform.h"
#include "Templates/SharedPointer.h"
#include "VectorTypes.h"
#include "Misc/TVariant.h"
#include "UObject/SoftObjectPtr.h"
#include "Engine/Texture.h"
#include "Engine/SkeletalMesh.h"
#include "Materials/MaterialInterface.h"
#include "Animation/AnimInstance.h"

struct FInstancedStruct;


#define UE_API MUTABLERUNTIME_API


namespace UE::Mutable::Private
{
	class FInputArchive;
	class FOutputArchive;
	class FParameters;
	class FModel;

    /** Model parameter types. */
    enum class EParameterType : uint32
    {
        /** Undefined parameter type. */
        None,

        /** Boolean parameter type (true or false) */
        Bool,

        /** Integer parameter type. It usually has a limited range of possible values that can be queried in the FParameters object. */
        Int,

        /** Floating point value in the range of 0.0 to 1.0 */
        Float,

        /** Floating point RGBA color, with each channel ranging from 0.0 to 1.0 */
        Color,

        /** 3D Projector type, defining a position, scale and orientation.Basically used for projected decals. */
        Projector,

		/** An externally provided image. */
		Texture,

		/** An externally provided mesh. */
		SkeletalMesh,
		
		/** An externally provided material*/
    	Material,

        /** A text string. */
        String,

    	/** A 4x4 matrix. */
    	Matrix,

    	InstancedStruct,

		Primitive,

		/** An externally provided Anim Class (a UAnimInstance subclass), carried as a passthrough object. */
		AnimClass,

        /** Utility enumeration value, not really a parameter type. */
        Count
    };
	
	
	inline uint32 GetTypeHash(const EParameterType& Type)
	{
		return static_cast<uint32>(Type);
	}


	/** Parameter types whose value is an externally provided object, referenced softly and shared by the
	  * SO_PARAMETER operation and the FParameters soft object accessors. */
	inline bool IsSoftObjectParameterType(EParameterType Type)
	{
		return Type == EParameterType::Texture
			|| Type == EParameterType::SkeletalMesh
			|| Type == EParameterType::Material
			|| Type == EParameterType::AnimClass;
	}


    /** Types of 3D projectors. */
    enum class EProjectorType : uint32
    {
        /** Standard projector that uses an affine transform. */
        Planar,

        /** Projector that wraps the projected image around a cylinder*/
        Cylindrical,

		/** Smart projector that tries to follow the projected surface geometry to minimize streching. */
        Wrapping,

        /** Utility enumeration value, not really a projector type. */
        Count
    };


	template<class T>
    class TIndirectObject
    {
        TUniquePtr<T> StoragePtr;

    public:
        template<typename... TArgs>
        TIndirectObject(TArgs&&... Args) : StoragePtr(MakeUnique<T>(Forward<TArgs>(Args)...)) 
        {
        }
        
        TIndirectObject(const TIndirectObject<T>& Other) : StoragePtr(MakeUnique<T>()) 
        { 
            Get() = Other; 
        }

		TIndirectObject(TIndirectObject<T>&& Other) : StoragePtr(MoveTemp(Other.StoragePtr)) 
        {
        }

        TIndirectObject(const T& Object) : StoragePtr(MakeUnique<T>()) 
        { 
            Get() = Object; 
        }
        
        TIndirectObject(T&& Object) : StoragePtr(MakeUnique<T>()) 
        { 
            Get() = MoveTemp(Object); 
        }

        TIndirectObject& operator=(TIndirectObject<T>&&) = default;

        TIndirectObject& operator=(const TIndirectObject<T>& Other) 
        { 
            Get() = Other; 
			return *this;
        }

        TIndirectObject& operator=(const T& Object) 
        { 
            Get() = Object; 
            return *this;
        }

        TIndirectObject& operator=(const T&& Object) 
        { 
            Get() = MoveTemp(Object); 
            return *this;
        }

        const T& Get() const 
        { 
            check(StoragePtr); 
            return *StoragePtr; 
        }

        T& Get() 
        { 
            check(StoragePtr); 
            return *StoragePtr; 
        }

        operator T&() 
        { 
            return Get(); 
        }

        operator const T&() const 
        { 
            return Get(); 
        }

        T* operator &() 
        { 
            return StoragePtr.Get(); 
        }

        const T* operator &() const 
        { 
            return StoragePtr.Get(); 
        }

        T& operator *() 
        { 
            return Get(); 
        }

        const T& operator *() const 
        { 
            return Get(); 
        }

        bool operator==(const TIndirectObject<T>& Other) const 
        { 
            return *StoragePtr == Other; 
        }

        bool operator==(const T& Object) const 
        { 
            return *StoragePtr == Object; 
        }

		//!
		void Serialise(FOutputArchive& Arch) const
		{
			Arch << Get();
		}

		//!
		void Unserialise(FInputArchive& Arch)
		{
			Arch >> Get();
		} 
    };


    MUTABLE_DEFINE_ENUM_SERIALISABLE(EParameterType)
    MUTABLE_DEFINE_ENUM_SERIALISABLE(EProjectorType)


    /** Description of a projector to project an image on a mesh. */
    struct FProjector
    {
        EProjectorType type = EProjectorType::Planar;
        FVector3f position = {0,0,0};
		FVector3f direction = {0,0,0};
		FVector3f up = {0,0,0};
		FVector3f scale = {0,0,0};
        float projectionAngle = 0.0f;

        //!
        inline void GetDirectionSideUp(FVector3f& OutDirection, FVector3f& OutSide, FVector3f& OutUp) const
        {
			OutDirection = direction;
            OutUp = up;
            OutSide = FVector3f::CrossProduct( up, direction );
			OutSide.Normalize();
        }


        //!
        void Serialise( FOutputArchive& arch ) const
        {
            arch << type;
            arch << position;
            arch << direction;
            arch << up;
            arch << scale;
            arch << projectionAngle;
        }

        //!
        void Unserialise( FInputArchive& arch )
        {
            arch >> type;
            arch >> position;
            arch >> direction;
            arch >> up;
            arch >> scale;
            arch >> projectionAngle;
        }

        bool operator==( const FProjector& o ) const
        {
            return     type==o.type
                    && position==o.position
                    && up==o.up
                    && direction==o.direction
                    && scale==o.scale
                    && projectionAngle==o.projectionAngle;
        }

    };

	//---------------------------------------------------------------------------------------------
	//! Information about a generic shape in space.
	//---------------------------------------------------------------------------------------------
	struct FShape
	{
		// Transform
		FVector3f position = FVector3f(0,0,0);
		FVector3f up = FVector3f(0, 0, 0);
		FVector3f side = FVector3f(0, 0, 0);
		
		FVector3f size = FVector3f(0, 0, 0);

		// 
		enum class Type : uint8
		{
			None = 0,
			Ellipse,
			AABox
		};
        uint8 type = 0;

		//!
		void Serialise(FOutputArchive& arch) const
		{
			arch << position;
			arch << up;
			arch << side;
			arch << size;
			arch << type;
		}

		//!
		void Unserialise(FInputArchive& arch)
		{
			arch >> position;
			arch >> up;
			arch >> side;
			arch >> size;
			arch >> type;
		}

        bool operator==( const FShape& o ) const
        {
            return type==o.type
                    && position==o.position
                    && up==o.up
                    && side==o.side
                    && size==o.size;
        }
	};


	using FParamBoolType = bool;
	using FParamIntType = int32;
	using FParamFloatType = float;
	using FParamColorType = FVector4f;
	using FParamProjectorType = TIndirectObject<FProjector>;
	using FParamStringType = TIndirectObject<FString>;
	using FParamMatrixType = TIndirectObject<FMatrix44f>;
	using FParamInstancedStructType = TManagedPtr<const FInstancedStruct>; // TSharedPtr always valid and FInstancedStruct always initialized to its type.
	using FParamPrimitiveType = TIndirectObject<FPrimitiveExpr>;

	/** Value of every soft object parameter type (\see IsSoftObjectParameterType). The concrete type is
	  * not part of the value: EParameterType tells the consumers what the referenced object is. */
	using FParamSoftObjectType = TSoftObjectPtr<UObject>;

	using FParameterValue = TVariant<
		FParamBoolType,
		FParamIntType,
		FParamFloatType,
		FParamColorType,
		FParamProjectorType,
		FParamStringType,
		FParamMatrixType,
		FParamInstancedStructType,
		FParamPrimitiveType,
		FParamSoftObjectType>;

    // static_assert to track ParameterValue size changes. It is ok to change if needed.
    static_assert(sizeof(FParameterValue) == 64 || sizeof(FParameterValue) == 48, "ParameterValue size has changed.");

    struct FParameterDesc
    {
		// Name, Type and Ranges are read every time a parameter value is read, so they are kept together.

        FString Name;

        EParameterType Type = EParameterType::None;

        //! Unique id (provided externally, so no actual guarantee that it is unique.)
		FGuid UID;

        FParameterValue DefaultValue;

        //! Possible values of the parameter in case of being an integer, and its names
        struct FIntValueDesc
        {
            int16 Value;
			FString Name;

            //!
            bool operator==( const FIntValueDesc& Other ) const
            {
                return Value== Other.Value &&
						Name== Other.Name;
            }

            //!
            void Serialise( FOutputArchive& Arch ) const
            {
				Arch << Value;
				Arch << Name;
            }

            //!
            void Unserialise( FInputArchive& Arch)
            {
				Arch >> Value;
				Arch >> Name;
            }
        };

        //! For integer parameters, this contains the description of the possible values.
        //! If empty, the integer may have any value.
		TArray<FIntValueDesc> PossibleValues;

        //!
        bool operator==( const FParameterDesc& other ) const
        {
            return Name == other.Name && UID == other.UID && Type == other.Type &&
                   DefaultValue == other.DefaultValue &&
                   PossibleValues == other.PossibleValues;
        }

        //!
        void Serialise( FOutputArchive& arch ) const
        {
			arch << Name;
			arch << UID;
            arch << Type;
            arch << DefaultValue;
            arch << PossibleValues;
        }

        //!
        void Unserialise( FInputArchive& arch )
        {
			arch >> Name;
			arch >> UID;
            arch >> Type;
			arch >> DefaultValue;
			arch >> PossibleValues;
        }
    };


    /** Read-only access to the parameter values used by an update. The values are owned by the implementation, which
    * lives outside the Mutable runtime. The description of the parameters (names, types, possible values...) comes from
    * the model.
    *
    * \warning Every object of this class holds a reference to the model that it was created from.
    * This implies that while any instance of a FParameters object is alive, its model will not
    * be freed.
    */
	class FParameters : public TSharedFromThis<FParameters>
	{
	public:

		UE_API explicit FParameters(const TSharedPtr<const FModel>& InModel);

		virtual ~FParameters() = default;

		//-----------------------------------------------------------------------------------------
		// Description of the parameters
		//-----------------------------------------------------------------------------------------

		//! Return the number of parameters
		UE_API int32 GetCount() const;

		//! Return the name of the parameter.
		//! \param index Index of the parameter from 0 to GetCount()-1
		UE_API const FString& GetName( int32 Index ) const;

		//! Return the Guid of the parameter, resistant to parameter name changes.
		//! \param index Index of the parameter from 0 to GetCount()-1
		UE_API const FGuid& GetUid( int32 Index) const;

		//! Return the type of the parameter.
		//! \param index Index of the parameter from 0 to GetCount()-1
		UE_API EParameterType GetType( int32 Index) const;

		//! Get the number of possible values for this integer parameter.
		//! If the number is zero, it means any integer value is accepted.
		UE_API int32 GetIntPossibleValueCount( int32 ParamIndex) const;

		//! Get the value of one of the possible values for this integer.
		//! The paramIndex is in the range of 0 to GetIntPossibleValueCount()-1
		UE_API int32 GetIntPossibleValue( int32 ParamIndex, int32 ValueIndex) const;

        //! Get the name of one of the possible values for this integer.
        //! The paramIndex is in the range of 0 to GetIntPossibleValueCount()-1
        UE_API const FString& GetIntPossibleValueName( int32 ParamIndex, int32 ValueIndex ) const;

        //! Get the index of the value of one of the possible values for this integer.
        //! The paramIndex is in the range of 0 to GetIntPossibleValueCount()-1
		UE_API int32 GetIntValueIndex(int32 ParamIndex, const FString& ValueIndex) const;

		//! Get the index of the value of one of the possible values for this integer.
		//! The paramIndex is in the range of 0 to GetIntPossibleValueCount()-1
		UE_API int32 GetIntValueIndex(int32 ParamIndex, int32 Value) const;

		//-----------------------------------------------------------------------------------------
		// Values. Parameters without a value return the default value of the model.
		//-----------------------------------------------------------------------------------------

		//! Return the value of a boolean parameter.
		//! \pre The parameter specified by index is a T_BOOL.
		//! \param index Index of the parameter from 0 to GetCount()-1
        virtual bool GetBoolValue( int32 Index ) const = 0;

		//! Return the value of a integer parameter.
		//! \pre The parameter specified by index is a T_INT.
		//! \param index Index of the parameter from 0 to GetCount()-1
        virtual int32 GetIntValue( int32 Index ) const = 0;

		//! Return the value of a float parameter.
		//! \pre The parameter specified by index is a T_FLOAT.
		//! \param index Index of the parameter from 0 to GetCount()-1
        virtual float GetFloatValue( int32 Index ) const = 0;

		//! Return the value of a color parameter.
		//! \pre The parameter specified by index is a T_FLOAT.
        //! \param index Index of the parameter from 0 to GetCount()-1
        //! \param OutColor Values where every resulting color channel will be stored
        virtual void GetColorValue( int32 Index, FVector4f& OutColor ) const = 0;

		//! Return the value of a projector parameter. The projector type is always the one of the model.
		//! \param index Index of the parameter from 0 to GetCount()-1
		virtual FProjector GetProjectorValue( int32 Index ) const = 0;

        //! Return the value of a soft object parameter.
        //! \pre The parameter specified by index is a soft object parameter (\see IsSoftObjectParameterType)
        //! \param Index Index of the parameter from 0 to GetCount()-1
	    //! \return The class of the referenced object is the one matching the parameter type, so callers that need
	    //! a specific class can cast the soft pointer once they know GetType(Index).
		virtual TSoftObjectPtr<UObject> GetSoftObjectValue(int32 Index) const = 0;

        //! Return the value of a string parameter.
        //! \pre The parameter specified by index is a T_STRING.
        //! \param index Index of the parameter from 0 to GetCount()-1
        virtual void GetStringValue( int32 Index, FString& OutValue ) const = 0;

		//! Return the value of a matrix parameter.
		//! \pre The parameter specified by index is a T_MATRIX.
		//! \param index Index of the parameter from 0 to GetCount()-1
		virtual void GetMatrixValue( int32 Index, FMatrix44f& OutValue ) const = 0;

		/** Return the value of a Instanced Struct parameter.
		* @pre The parameter specified by index is a T_INSTANCEDSTRUCT.
		* @param Index Index of the parameter from 0 to GetCount()-1 */
		virtual TManagedPtr<const FInstancedStruct> GetInstancedStructValue(int32 Index) const = 0;

		//! Return the value of an Primitive parameter.
		//! \param Index Index of the parameter from 0 to GetCount()-1
		//! \param OutValue Primitive where the value will be stored.
		virtual void GetPrimitiveValue(int32 Index, FPrimitiveExpr& OutValue) const = 0;

		/** Return true if the value of the parameter is the default value of the model. */
		UE_API bool IsDefaultValue(int32 ParamIndex) const;

        //! Utility method to compare the values of a specific parameter with the values of another
        //! FParameters object. It returns false if type or values are different.
        UE_API bool HasSameValue( int32 ThisParamIndex, const TSharedPtr<const FParameters>& Other, int32 OtherParamIndex ) const;

	protected:

		TSharedPtr<const FModel> Model;
	};


}

#undef UE_API
