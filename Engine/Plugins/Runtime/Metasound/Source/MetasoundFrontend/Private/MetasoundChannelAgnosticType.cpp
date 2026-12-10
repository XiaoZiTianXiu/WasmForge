// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetasoundChannelAgnosticType.h"
#include "MetasoundChannelAgnosticDataSchemas.h"
#include "TypeFamily/TypeFamily.h"
#include "TypeFamily/ChannelTypeFamily.h"
#include "MetasoundPolymorphic.h"
#include "Interfaces/IPluginManager.h"

namespace Metasound
{
	namespace ChannelAgnosticTypePrivate
	{
		static void EnsureDefaultTypesRegistered();

		static const FName NAME_Mono(TEXT("Cat:Mono"));
		static const FName NAME_Mono1Dot0(TEXT("Cat:Mono1Dot0"));
		static const FName NAME_Discrete(TEXT("Cat:Discrete"));
	}
	
	FName FChannelAgnosticType::GetCatDefaultCatFormat()
	{
		return FDiscreteChannelAgnosticType::GetDefaultCatFormat();
	}

	// Abstract factories.
	TSharedRef<FChannelAgnosticType, ESPMode::NotThreadSafe> FChannelAgnosticType::CreateNew(const FOperatorSettings& InSettings, const FName InDerivedType)
	{
		// Clunky, but for now keep it simple.
		using namespace Audio;
		auto& Type = GetChannelRegistry().FindConcreteChannelChecked(InDerivedType);
		if (Type.Cast<FCompositeChannelTypeFamily>())
		{
			return FCompositeChannelAgnosticType::CreateNew(InSettings, InDerivedType);
		}
		if (Type.Cast<FSoundfieldChannelTypeFamily>())
		{
			return FSoundfieldChannelAgnosticType::CreateNew(InSettings, InDerivedType);
		}
		check(Type.Cast<FDiscreteChannelTypeFamily>());
		return FDiscreteChannelAgnosticType::CreateNew(InSettings, InDerivedType);
	}
	TSharedRef<FDiscreteChannelAgnosticType, ESPMode::NotThreadSafe> FDiscreteChannelAgnosticType::CreateNew(const FOperatorSettings& InSettings, const FName InDerivedType)
	{
		return MakeShared<FDiscreteChannelAgnosticType, ESPMode::NotThreadSafe>(InSettings, InDerivedType);
	}
	TSharedRef<FCompositeChannelAgnosticType, ESPMode::NotThreadSafe> FCompositeChannelAgnosticType::CreateNew(const FOperatorSettings& InSettings, const FName InDerivedType)
	{
		return MakeShared<FCompositeChannelAgnosticType, ESPMode::NotThreadSafe>(InSettings, InDerivedType); 	
	}
	TSharedRef<FSoundfieldChannelAgnosticType, ESPMode::NotThreadSafe> FSoundfieldChannelAgnosticType::CreateNew(const FOperatorSettings& InSettings, const FName InDerivedType)
	{
		return MakeShared<FSoundfieldChannelAgnosticType, ESPMode::NotThreadSafe>(InSettings, InDerivedType); 	
	}		

	FName FSoundfieldChannelAgnosticType::GetDefaultCatFormat()
	{
		static const FName DefaultFormat(TEXT("Cat:AmbisonicsOrder2"));
		return DefaultFormat;
	}

	FName FCompositeChannelAgnosticType::GetDefaultCatFormat()
	{
		static const FName DefaultFormat(TEXT("Cat:CompositePlaceholder"));	
		return DefaultFormat;
	}
	
	FName FDiscreteChannelAgnosticType::GetDefaultCatFormat()
	{
		static const FName DefaultFormat(TEXT("Cat:Mono1Dot0"));
		if (Audio::GetChannelRegistry().FindConcreteChannel(DefaultFormat) == nullptr)
		{
			// Normal lazy-load trigger (the default format is queried before the schemas have been
			// loaded). Verbose, not Warning — this is expected and not actionable; a genuinely
			// notable degraded state (schemas didn't deploy) is reported once from the failsafe
			// branch of EnsureDefaultTypesRegistered() instead.
			UE_LOGF(LogMetaSound, Verbose, "The default channel type '%ls' is not registered yet. Calling EnsureDefaultTypesRegistered().", *DefaultFormat.ToString());
			ChannelAgnosticTypePrivate::EnsureDefaultTypesRegistered();
		}
		return DefaultFormat;
	}

	// Factory helper.	
	TOptional<TDataWriteReference<FChannelAgnosticType>> FChannelAgnosticType::TryCreateWriteReference(const FName InDerivedType, const FOperatorSettings& InOpSettings)
	{
		using namespace Frontend;
		const FLiteral Literal(InDerivedType.ToString());
		if (FDataTypeRegistryInfo Info; IDataTypeRegistry::Get().GetDataTypeInfo(InDerivedType, Info) && Info.bIsAbstract && Info.bIsPolymorphic)
		{
			// Error: Trying to create an abstract type!
			return {};
		}
		const TOptional<FAnyDataReference> Ref = IDataTypeRegistry::Get().CreateDataReference(InDerivedType, EDataReferenceAccessType::Write, Literal, InOpSettings);
		if (Ref.IsSet())
		{
			return Ref->GetAs<TDataWriteReference<FChannelAgnosticType>>();
		}
		return {};
	}

	


	FChannelAgnosticType::FChannelAgnosticType(const FOperatorSettings& InSettings, const FName& InChannelTypeName)
		: FChannelAgnosticType(InSettings.GetNumFramesPerBlock(), InChannelTypeName)
	{}

	TOptional<TDataWriteReference<FDiscreteChannelAgnosticType>> FDiscreteChannelAgnosticType::TryCreateWriteReference(const FName InDerivedType, const FOperatorSettings& InOpSettings)
	{
		using namespace Frontend;
		const FLiteral Literal(InDerivedType.ToString());
		if (FDataTypeRegistryInfo Info; IDataTypeRegistry::Get().GetDataTypeInfo(InDerivedType, Info) && Info.bIsAbstract && Info.bIsPolymorphic)
		{
			// Error: Trying to create an abstract type!
			return {};
		}
		const TOptional<FAnyDataReference> Ref = IDataTypeRegistry::Get().CreateDataReference(InDerivedType, EDataReferenceAccessType::Write, Literal, InOpSettings);
		if (Ref.IsSet())
		{
			return Ref->GetAs<TDataWriteReference<FDiscreteChannelAgnosticType>>();
		}
		return {};
	}

	FChannelAgnosticType::FChannelAgnosticType(const int32 InNumFramesPerBlock, const FName& InChannelTypeName)
		: Super(Audio::GetChannelRegistry().FindConcreteChannelChecked(InChannelTypeName), InNumFramesPerBlock)
	{}
	
	static_assert(CHasPolymorphicTypeGetter<FChannelAgnosticType> && TPolymorphicTraits<FChannelAgnosticType>::bIsPolymorphic);
	static_assert(CHasFactoryFunction<FChannelAgnosticType, const FOperatorSettings&, const FName>);
	static_assert(CHasFactoryFunction<FDiscreteChannelAgnosticType, const FOperatorSettings&, const FName>);
	static_assert(CHasFactoryFunction<FCompositeChannelAgnosticType, const FOperatorSettings&, const FName>);
	static_assert(CHasFactoryFunction<FSoundfieldChannelAgnosticType, const FOperatorSettings&, const FName>);

	// Register.
	static_assert(CHasFactoryFunctionWithSettingsAndArgs<FChannelAgnosticType, const FName&>);

	static_assert(TEnableConstructorVertex<FChannelAgnosticType>::Value);
	static_assert(TLiteralTraits<FChannelAgnosticType>::bIsParsableFromAnyLiteralType);
	
	static_assert(::Metasound::TInputNode<FChannelAgnosticType, EVertexAccessType::Reference>::bCanRegister);
	static_assert(::Metasound::TInputNode<FChannelAgnosticType, EVertexAccessType::Reference>::bCanRegister);
	static_assert(::Metasound::Frontend::TMetasoundDataTypeRegistration<FChannelAgnosticType>::bCanRegister);
	
	// Registering of data type is performed in module startup because it should
	// only be registered if the MetaSoundExperimental plugin is enabled. 
	DEFINE_METASOUND_DATA_TYPE(FChannelAgnosticType, "Cat"); 
	REGISTER_METASOUND_POLY_TYPE(FChannelAgnosticType);

	static_assert(TEnableConstructorVertex<FSoundfieldChannelAgnosticType>::Value);
	static_assert(CHasFactoryFunctionWithSettings<FSoundfieldChannelAgnosticType>);
	static_assert(TLiteralTraits<FSoundfieldChannelAgnosticType>::bIsParsableFromAnyLiteralType);

	// Registering of data type is performed in module startup because it should
	// only be registered if the MetaSoundExperimental plugin is enabled. 
	DEFINE_METASOUND_DATA_TYPE(FCompositeChannelAgnosticType, "Cat:Composite");
	REGISTER_METASOUND_POLY_TYPE(FCompositeChannelAgnosticType);

	// Registering of data type is performed in module startup because it should
	// only be registered if the MetaSoundExperimental plugin is enabled. 
	DEFINE_METASOUND_DATA_TYPE(FDiscreteChannelAgnosticType, "Cat:Discrete");
	REGISTER_METASOUND_POLY_TYPE(FDiscreteChannelAgnosticType);

	// Registering of data type is performed in module startup because it should
	// only be registered if the MetaSoundExperimental plugin is enabled. 
	DEFINE_METASOUND_DATA_TYPE(FSoundfieldChannelAgnosticType, "Cat:Soundfield");
	REGISTER_METASOUND_POLY_TYPE(FSoundfieldChannelAgnosticType);
	
	namespace ChannelAgnosticTypePrivate 
	{
		void EnsureDefaultTypesRegistered()
		{
			using namespace Audio;

			IChannelTypeRegistry& Registry = GetChannelRegistry();

			if (!Registry.FindChannel(NAME_Discrete))
			{
				RegisterCatBaseClassesWithChannelRegistry();
			}

			// Prefer the data-driven JSON schemas — the single source of truth for the concrete
			// CAT formats (Cat:Mono, Cat:Mono1Dot0, ...). Load them idempotently rather than
			// hand-registering duplicates, so it doesn't matter whether the default format is
			// first queried before or after the experimental module's StartupModule. (The
			// localization gather force-loads plugins and queries the default format early;
			// hand-registering here AND loading the JSON later double-registered the same types
			// and tripped the channel-type DefaultChild / bitmask asserts.)
			EnsureChannelAgnosticDataSchemasLoaded();

			// Stop-gap: the schemas are read as loose .json from the plugin content dir, which
			// isn't deployed in every cooked/test configuration (e.g. AudioUnitTests on some
			// platforms). If the data-driven load didn't provide the default discrete format,
			// register a minimal hardcoded fallback so GetDefaultCatFormat() stays valid. Each
			// registration is guarded by FindChannel, so it never double-registers when the JSON
			// already provided the type (which is what previously tripped the DefaultChild assert).
			//
			// Report the degraded state once, at Display (not Warning, which CI flags as a
			// regression) — the hardcoded failsafe is only needed when the schema content didn't
			// load, which on a deployed build means the data didn't ship for this platform/config.
			if (!Registry.FindChannel(NAME_Mono1Dot0))
			{
				UE_LOGF(LogMetaSound, Display, "Channel Agnostic Type schema content was not loaded; registering the hardcoded default-format failsafe '%ls'. (Schema data may not be deployed for this platform/configuration.)", *NAME_Mono1Dot0.ToString());
			}

			if (!Registry.FindChannel(NAME_Mono))
			{
				// Mono abstract.
				Registry.RegisterType(
					NAME_Mono,
					MakeUnique<FDiscreteChannelTypeFamily>(
						NAME_Mono,
						Registry.FindChannel(NAME_Discrete),
						TEXT("Mono"),
						TArray<FDiscreteChannelTypeFamily::FSpeaker>(),
						true,		// Parents default
						true));		// Abstract
			}

			if (!Registry.FindChannel(NAME_Mono1Dot0))
			{
				// Mono (1.0)
				Registry.RegisterType(
					NAME_Mono1Dot0,
					MakeUnique<FDiscreteChannelTypeFamily>(
						NAME_Mono1Dot0,
						Registry.FindChannel(NAME_Mono),
						TEXT("Mono (1.0)"),
						TArray
							{
								FDiscreteChannelTypeFamily::FSpeaker
								{
									.ID =TEXT("FL"),		// Note use of FL (but azimuth of center).
									.AzimuthDegrees = 0,
									.ElevationDegrees = 0,
									.bIsSpatialized = true
								}
							},
						true,			// Parents default.
						false));		// Abstract
			}
		}
	}
	
	bool IsExperimentalPluginEnabled()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindEnabledPlugin(TEXT("MetasoundExperimental"));
		return Plugin.IsValid();
	}
}






