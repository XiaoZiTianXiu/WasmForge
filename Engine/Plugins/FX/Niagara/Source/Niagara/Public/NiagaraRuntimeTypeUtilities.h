// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "NiagaraTypes.h"

namespace FNiagaraRuntimeTypeUtilities
{
	struct FTypeConverter
	{
		using FCopyFunc = void(*)(const void*, void*);

		FTypeConverter() = default;
		FTypeConverter(FNiagaraTypeDefinition InTypeDef, FCopyFunc InToNiagara, FCopyFunc InFromNiagara)
			: TypeDef(InTypeDef)
			, ToNiagara(InToNiagara)
			, FromNiagara(InFromNiagara)
		{
		}

		FNiagaraTypeDefinition	TypeDef;
		FCopyFunc				ToNiagara = nullptr;
		FCopyFunc				FromNiagara = nullptr;
	};

	void Initialize();

	NIAGARA_API void RegisterStructTypeConverter(const UScriptStruct* Struct, FTypeConverter Converter);
	NIAGARA_API void UnregisterStructTypeConverter(const UScriptStruct* Struct);

	template<typename TType>
	void RegisterStructTypeConverter(FTypeConverter Converter)
	{
		RegisterStructTypeConverter(StaticStruct<TType>(), Converter);
	}

	template<typename TType>
	void UnregisterStructTypeConverter()
	{
		UnregisterStructTypeConverter(StaticStruct<TType>());
	}

	NIAGARA_API const FTypeConverter* FindTypeConverterForProperty(const FProperty* Property);
}
