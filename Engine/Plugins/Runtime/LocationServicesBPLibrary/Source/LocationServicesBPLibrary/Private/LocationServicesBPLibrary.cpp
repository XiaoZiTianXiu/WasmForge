// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LocationServicesBPLibrary.h"
#include "LocationServicesImpl.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LocationServicesBPLibrary)

ULocationServicesImpl* ULocationServices::ImplInstance = NULL;

ULocationServices::ULocationServices(const class FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void ULocationServices::SetLocationServicesImpl(ULocationServicesImpl* Impl)
{
	checkf(ImplInstance == NULL, TEXT("Location services already set."));
	
	ImplInstance = Impl;
}

void ULocationServices::ClearLocationServicesImpl()
{
	ImplInstance = NULL;
}

bool ULocationServices::InitLocationServices(ELocationAccuracy Accuracy, float UpdateFrequency, float MinDistanceFilter)
{
	if(ImplInstance != NULL)
	{
		return ImplInstance->InitLocationServices(Accuracy, UpdateFrequency, MinDistanceFilter);
	}
	
	return false;
}

bool ULocationServices::StartLocationServices()
{
	if(ImplInstance != NULL)
	{
		return ImplInstance->StartLocationService();
	}
	
	return false;
}


bool ULocationServices::StopLocationServices()
{
	if(ImplInstance != NULL)
	{
		return ImplInstance->StopLocationService();
	}
	
	return false;
}

FLocationServicesData ULocationServices::GetLastKnownLocation()
{
	if(ImplInstance != NULL)
	{
		return ImplInstance->GetLastKnownLocation();
	}
	
	return FLocationServicesData();
}

bool ULocationServices::IsLocationAccuracyAvailable(ELocationAccuracy Accuracy)
{
	if (ImplInstance != NULL)
	{
		return ImplInstance->IsLocationAccuracyAvailable(Accuracy);
	}

	return false;
}
	
bool ULocationServices::AreLocationServicesEnabled()
{
	if(ImplInstance != NULL)
	{
		return ImplInstance->IsLocationServiceEnabled();
	}
	
	return false;
}
