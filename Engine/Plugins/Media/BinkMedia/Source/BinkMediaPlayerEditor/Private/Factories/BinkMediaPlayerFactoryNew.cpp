// (C)2026 Epic Games, Inc. All rights reserved
//   Licenced under the Unreal Engine EULA 

#include "BinkMediaPlayerFactoryNew.h"


UBinkMediaPlayerFactoryNew::UBinkMediaPlayerFactoryNew( const FObjectInitializer& ObjectInitializer )
	: Super(ObjectInitializer)
{
	SupportedClass = UBinkMediaPlayer::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}
