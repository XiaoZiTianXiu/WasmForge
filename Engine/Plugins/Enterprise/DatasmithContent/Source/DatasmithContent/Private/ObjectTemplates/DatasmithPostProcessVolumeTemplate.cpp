// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ObjectTemplates/DatasmithPostProcessVolumeTemplate.h"

#include "ObjectTemplates/DatasmithActorTemplate.h"

#include "Engine/PostProcessVolume.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DatasmithPostProcessVolumeTemplate)

UObject* UDatasmithPostProcessVolumeTemplate::UpdateObject( UObject* Destination, bool bForce )
{
	APostProcessVolume* PostProcessVolume = UDatasmithActorTemplate::GetActor< APostProcessVolume >( Destination );

	if ( !PostProcessVolume )
	{
		return nullptr;
	}

#if WITH_EDITORONLY_DATA
	UDatasmithPostProcessVolumeTemplate* PreviousTemplate = !bForce ? FDatasmithObjectTemplateUtils::GetObjectTemplate< UDatasmithPostProcessVolumeTemplate >( Destination ) : nullptr;

	DATASMITHOBJECTTEMPLATE_CONDITIONALSET( bEnabled, PostProcessVolume, PreviousTemplate );
	DATASMITHOBJECTTEMPLATE_CONDITIONALSET( bUnbound, PostProcessVolume, PreviousTemplate );

	Settings.Apply( &PostProcessVolume->Settings, PreviousTemplate ? &PreviousTemplate->Settings : nullptr );
#endif // #if WITH_EDITORONLY_DATA

	return PostProcessVolume->GetRootComponent();
}

void UDatasmithPostProcessVolumeTemplate::Load( const UObject* Source )
{
#if WITH_EDITORONLY_DATA
	const APostProcessVolume* PostProcessVolume = UDatasmithActorTemplate::GetActor< const APostProcessVolume >( Source );
	if ( !PostProcessVolume )
	{
		return;
	}

	bEnabled = PostProcessVolume->bEnabled;
	bUnbound = PostProcessVolume->bUnbound;

	Settings.Load( PostProcessVolume->Settings );
#endif // #if WITH_EDITORONLY_DATA
}

bool UDatasmithPostProcessVolumeTemplate::Equals( const UDatasmithObjectTemplate* Other ) const
{
	const UDatasmithPostProcessVolumeTemplate* TypedOther = Cast< UDatasmithPostProcessVolumeTemplate >( Other );

	if ( !TypedOther )
	{
		return false;
	}

	bool bEquals = ( bEnabled == TypedOther->bEnabled );
	bEquals = bEquals && ( bUnbound == TypedOther->bUnbound );
	bEquals = bEquals && Settings.Equals( TypedOther->Settings );

	return bEquals;
}
