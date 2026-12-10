// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Engine/World.h"
#include "ChaosFlesh/FleshCollection.h"
#include "Templates/UniquePtr.h"


/**
* The public interface to this module
*/
class CHAOSFLESHEDITOR_API FFleshAssetConversion
{
public:

	/**
	* Supports reading .tet and .geo (compatible with version 19).
	* Currently disabled.
	*/
	static TUniquePtr<FFleshCollection> ImportTetFromFile(const FString& Filename);


	//TUniquePtr<FFleshCollection> ReadGEOFile(const FString& Filename);
	//TUniquePtr<FFleshCollection> ReadTetFile(const FString& Filename); // uncompressed tet
	//TUniquePtr<FFleshCollection> ReadTetPBDeformableGeometryCollection(const FString& Filename)


};