// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Command.h"

namespace UE::IoStore::Tool {

////////////////////////////////////////////////////////////////////////////////
FArgumentSet S3Arguments = {
	TArgument<FStringView>(TEXT("-ServiceUrl"),				TEXT("S3 service URL")),
	TArgument<FStringView>(TEXT("-Bucket"),					TEXT("S3 bucket name")),
	TArgument<FStringView>(TEXT("-Region"),					TEXT("S3 region code")),
	TArgument<FStringView>(TEXT("-AccessKey"),				TEXT("S3 access key")),
	TArgument<FStringView>(TEXT("-SecretKey"),				TEXT("S3 secret key")),
	TArgument<FStringView>(TEXT("-SessionToken"),			TEXT("S3 session token")),
	TArgument<FStringView>(TEXT("-CredentialsFile"),		TEXT("S3 credentials file")),
	TArgument<FStringView>(TEXT("-CredentialsFileKeyName"),	TEXT("S3 credentials to use from file")),
};

////////////////////////////////////////////////////////////////////////////////
int32 Main(int32 ArgC, TCHAR* ArgV[])
{
	return FCommand::Main(ArgC, ArgV);
}

} // namespace UE::IoStore::Tool
