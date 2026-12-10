// Copyright Epic Games, Inc. All Rights Reserved.
 
// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.

#include "RootVM.h"
 
URootVM::URootVM()
{
	SetLocalizedRegistryFromStringDeferred("4705,28974,68TZ982PX466SYOA67O7PO8IW=124|D1HUJ9O7VUI1A14RQ7CVI9E0P=27,Base64:eNrVXEtvHMcRnl09LOthSbYlU2/r/SBNWpItyxs7Nt9mJD5MUhKQQ4jhbpMcazhDz85KZAADhg8JEAQIEgRIkCCAk9x8iHXIIYcguSTIHwgQA7k5F0MIcsolt3R190x39XTPzC4fkgUQpKarqr+urq6uqu4Zx3GcVfrjHKI/I9Pe4t3x4VVSb8VkMAxisho7VecMbeqbqUfeStzHKHpNdM4JSjbbH0Xu2lsmQd90qpVzjvi3g/7Mh6FPf+2TbPDkmwKLeKS2QNNO+rPghy7tz3lOkrFH0H44w8qboO0Z+tMIW/M+oX/sl4T8GVC8lOEWbUnXXhBfv4a7Zo/MXfOmpOtWwqx03Uq5s123JPtOwX4Td80embvmTQnvyIS7TDAve2Tm5U3Qtgt4Z+LICxbpXwcUbv4QaLqy/KIRWp9PzepOcD8IHwazayuE2tQps02pRM5R3aCUVrCm1aqwpjNZCBl6xHA8RTUSRg/dqEEa42Q5jNbec4OGD/gum/GZyZ1zOlIjHUDo2iYg9FgwmzkR6x5APxu5QXMhjJYp2JMK2MEwIncm5z8g9bhX0jgvKAjTxyD1r4nUY1lAkhBRMot6v+WCbzhi6Zo1I3uDJyDm3e1CjMHwGA0iYhZ4l0oMI9rbMUtvggBZKH8Gwn6XCDOYqqBCZMxmB936EmnQKRn2yTIJYKznUO9BHIU+be/NUCLD1Vuhp54ddsPN0COG/cJwReMtskZxnTbjwmSqg8ESoIO/JB2cMpqlQoyoQd/Dsl2s7bNmPDqhOh1aG3Qyu1N08nIGkk6NyBNXe/VG1tVevWF3tbQt2XuG2UpMrX9mxa3r4+I+wUioboQmAjahzwi0542Dy7AgHvBNw3eaJBoiC15AGsNBa3lueG7mPvFJHAZDbuzOvblw47p77cYNChu2HGUe+sbDRssnzT7M0Yv/6zhXlVGU7AxQ/itB+WZ2ZGXFIDmHxYSMk9gFMtickhm5bLe0LDlzk4qSMxTQ7Z92iW4vGCcmy4OYTqf7yljQjKNWPfbCYIbEIhKaid0YYPeaN5ccHjZStE/YiQFR61mB6Kplm8lhR/xHMg5nMPR9whjpSLpLuB6FgSnI6FckEXT/zm7F1PPckcKG+CCoHLlNDc2NKAnbO1627B0qlRp5quwg+3Ei+0QWk0qKaMFRjgyEq7T/Lkv/0KoGwUAOMj7YI2Rko2FGgmiOiUVyJ/DiITLfWkz9B13t5ngmh5x5OsXqzWQA4KsEQLdxuVgYEWdXumYY5VDkPqQWGdMAsklxnzcvlSypuk1YxEG3n+4V3V6yLIwsF2KD9TA8UycBGSIr8dJU5IWRF6+NRmFrhcK9pMAdDhapWfRaqdXFYCOCvif3WReDlQ3x9QkNw2zMveeRyI3qS2v9jYZYsenkzCmK77eu7DbEOG/gSSnPCgM48pwYwDvGuWpDGJL2IkzhMN0Co+mQOjzqOyZpvA0u4ooy5v7AW2aNsFZ7TfQsi0gmItsOfe7bL/o8l506Awdiea30rN32lr1YmbqRdUwdluW81e78IX4Yz9+T8Qx1OIlYIhKZuA7BwyiHA5cm7A1tNrEaTPS6/zDQQN//PJDrP0xciA1+j7CpVxO483bDw6RqzKyJgW6+d9AaM+vUiPxZpkiwRbZVHrdsVQmFc1DVFX8I8g49r3hJXTmCDNF1F9j43MySu0IU0367bdPWRDjXy1k0ZgPQnyegv9GWIWuCkKTC4U9F4era+oaPRZQePmJj2fELnQ0fC0KSkshekN71mt6859M9LD+yz5LrkX2GArr9+Yu5kX2WBzEdx1jTdTS45AYB8SnivkLEGSZ1W8ihAyDfOmStG+VxItaTeAy33TUSETpRy/M0ThFx4tXCURjYVJXmUgKcA4cFnN68kRh4EfNRVqNJAWZq1j2WWo2NQy3FWOUCgi8SBAf1gvmUF2i1uGyxHGhU76gLgB7ef0l2UGWqNQXAXnPFjetLc0zOuHsfJk9UP+66fos0mYwK/Pyn4iiVO8bAG1Aj1pm1q1ES98djQYOsOtsY/0tO+q+KBFYeizKRUjACAJw5RdedooMsOqmhVRJxX6biPs+Is6QHKeCRKFwW1etUOWk1W3R/MqkJs9Zp0mz5sdTOl1I7V62+N+2PujleXIEyQQOqKNuTJFAU4HWxzm7RJkoUCcFvdiVjTWsLO5OZTcEaNFJ5lAiufLo9aUwKm4YJqTxM6f+xO2lMslcFJoCYadXrpNmUynko5/1SSdOZaC0LK1HMpmIxFoANDJWMqVSdiwUdQtgy/GHL9ZvMTFmn/Yx3G5Kk2NcjZMcDJYkre44oo9DUcrGMWgb9MCAWrXziqEuXU1YyjTjWtXY0FtPtGeK3nXpf2yzW8dW25FFS/FeW9w+7JNBtFnP8fVaA1GHYpWmuGzmqwbAVxLbGaQiRZaOcOygrDPhh/f5sON0KmA3pK7nUrFBPQETviaaqiaz/ScV3l/MKiT/YmfgDOhfLcvAGzTWOaKYg9fax3mTxFuwoQWrgxbST5Dih8pkiaacFyONSs/rHFJBcLdK3XDxqXyPny8wGDSjxdpOdi9Qe047+7RRbmvV0O+1/iu4XMZsz5nSnIrLgrRr2D6RMbWthO1uSaGZ0wE4pKAJCgqFW5PJKaday96ZUoliZkGQ9d7FDAP84EcaKi6x8dVTDb9hBDh0rpslziKcKYI0t8C1zN1v/QcPDypAqg/mYjcRmuN1iugZw0iYfIcsfoWrYCGFo9OsTVSrkGM2EHDs2wHvA7yGy4EIslK623GjjM2XYhdRc49S9N4xGUioOHfIWFmiGENCoaVvZgAK6nYyXSJRHlbXfx4bAs7vc1CSTwsK1+IQGccPdfuWLEzJ0sjn9w2eKYXym68BA8+CMbZ3foz+3wITGZqb6Zwffm7OkLLUaT1Vq6OJJD/tPTbunUq38WnH9SppjutOiZjrm9rsF8GSaU6sZ8PTwJnZDp0fkLDVxy6Za2dslw6oiIDIjUu8X4WRIvcLjOEsdQ8cn+eYxaLcGbIPJuU1QdlSGuwzw721teIZsrlYTv8VNox6etskJ+HMXNhWR9OHrTCjjwypu2TBkMrxaDZh4zz1pIlcznhX3MIvVVNwj0qoavw5XrVw5IpdwmjlieDhptB+Q47TRom81tVOu5TmOv5lKYLfytm7s6rXBnCEHmzrv/K7R1g1avTuVO+yPNnPYFuezZVoo8FRWpdzfTKVAL1unAjQu64Cbm2r8yhWJrRt45hrIk3N4nHZLHZ6UYR3yreJYYqK1XBBHAIXY4quV0aNy6y0dLiSVPhwsvGMHJ8t7FJsIYQbEbxEMJCr+w1EZv/AqIO6FF/vwMyUwQOoqjYjP9oD4XQqRnC2JSD5bNyK+4Q6I36UQyQ1TIpLPbIjGCkyKFTE1i2LX+3t4C34XoFr5zjGTQRneGlBrpMbmHxUgS+qjBeZuDpVRNM1Kl4k5QkEnUX9amJSx6t+OyeS09IIpEUfbQnBZWs0+51VVPM9aQRWb5fc7VKm8hyDVmT7bYFVarr7ratRu1W+ZCj/qUIU8D0W55wYrzpyw2hPTLVHXzQJ1sbq9pqv0BZ9q5b/HZdFCjtT4MpDj/DIvIEhDASjl686gjfCAVelrmXv/5ZLFd0/IiUuPFSwOYYPiC36qYH5HYn0J52+fvLpLJitPtdo7TXh+9hRYu9wDvlYqN+wdVjX/4qmxcv5m5NdL06Z3PnOU/ZMnr2y+A3+tlJyt2RqV++Mnr1xjHeWp1m25Wsz7BVFOf6NhjnHSgJD/X40IQTWfnDQV8y3hjxrpoXen7aHeAztudo5eq/Hz87RyL/y++J84IxfTik7Ek4qxPACv4cpOtVI9Jc+GlaN6veqvFUiVFvWYHk2H4YAeh6z62byx8DSSn6unx/GsgCCKxQPpX1rK/sUpPWXXy708adef2tJ2zw5ubKFWSw/j+dzA0bu+qNkRuv4wOZnJHCuFL8vKFz7tR7DSc/6cLJef3VsIlPFaKGY7GLmYEzFkPEOpttsfpD5ZcnQ506g33Wp/POwvPhj2p2Zr7Q4DPZVjQI9tdjjRPnruGTh8VN4S67P9AeDFLUdgrYDhhh/YNsbRdRWSxY0MfYkZE0V2uyKdwF+dlp5xA3Y89XpIzrrMzQLlFRA0BaubqzpuHuoR5JYpKmtTpqNJi1o+LogH5G2YguIlu/5iaxTLxpY8Vis/PdPhXQB+66aAUFlPBZSP8qxksyPPzpfhzbPypvlTEphu4lLuVd9umopCeIUszZFnwwnycMqNIFStifcfaMTyRv4LTjlSuGrYkJc8v2HDCvnjPKMYowI918eYQcak3xAiLTJAm/MplVWOhJYnJ6WyypF1BUOZYW8yxw0+bPtMH0gp5QDLUMth2KlPqVNNs78Uozq3l/LnVmUrt0Rgsrm1Wz/akbzcOG/Ubm4BBxDcI97iku66obN5aokr7qIbk9mQKZ4qCMuWE8PzJLvy5EcjRloB+5YB1cWHLe7Mpfos96QzPPIjBemMgBKHV71m3FQFXsifD8nE/X3RbIC+BH2HijiXVcS4Gy8NUEn91ItaTMmkC4VNzZAQLp4elYpJc4DRpK0TYJRNnmgaCgM2JFeySMTUjfjhwwFqwPUlFU9vAZ4MM0eVEyPnHs70qFYnv83BtiUCb4by2EQB+Hq+EVpl8GkF26LOCVa2Ya9kh8BrK3SJckbj54rSagY17WZR3GH+kgINOriHbIKQzBBvlnxp1yCGG0K5TW0sqPutBuGEaMqYA5wmD0ikJ2Egb15s/8LJZ+pTAlORaspvRM+llIno3I/MqGav2UTieTMqv17WqpAEruln0jHb1L1fUbdJa3u4vuutqOk90DR+UNG4eePYeKu9aHZfY0E8GhG6hUWq6rpLeDDJuTHXas7a/eskAnexpHudjDbC7Z9VrY4ShP4DeBM4YKUWFVZPvrnprKgOIR5ZTA1Maea+tzJDHS6JrbAt3PuYoTZFL3pR83y+M7NtI6VcGA8XCh1Xkf8pXovl3c4+ze2UDWdHOwtnR1E4u2Mrwtk2koWiUOySTQPGHe5qeVUoW9uOdnzYupWzR1VOM+9SkK6l/K85qt/x0DwRr8kO0ZDY1WL5vhJ+DHOvq9CP85ez1u2AnSq15205V8fbAG6w6HGInTuxGZhpLberR8yt3yO0HH1tZwdzy/qxV18ewLHmBN2w/bVvkyi0BSP5IFUJssjG0wMNCVvroU8iZhxao21Dy4UvdnR2BNUZfFWCahEaOm4SJSH35EG+TZrNDN5XS+NN2TcK7JUS+m0nO8swbxTQV81AU0fIFgQNQKdnVbivlYBrEMFXU3n/uy+h9NlJa9P4Vd9kDSQfUGsavjWcfvKj7vrELuayLfpchTfOMpvdK6ViUMmr36q0wQAlwbcg009GJgnYuBd4y9QXmV7nGXdXjW0w7EG6P1GT0ZtA/oz33eyR4utZPWjfbmzFcDY+EfKquaKTNwt0kieHD6QwdgHY7GNDBZ+6lBdOrefwrK8lr34/gHsX2fMXZi+GA/57YeQ3JhcW4MMQBoQs9jBeH3ieFdn1L1bmffjSUnWC0sY0WfE19RdVnRS23FdNtvPqt+HpBHlofyEBN5w1w6ZxYd2N2wkvJFfHr0qYkWW+VTbR8v028jmdleuz0IJLhrDFOY9l9oryi7NakR7lXW0MX2eVIVVurlc8rmsFuxK8Mj5NYFd4gMz/Rjv7kiqE2xUAG/XDeRoHWI4BBGzLnN4O62bW0t9d7aRaaBDDwe5jV7NYBmQ92wBXlfqaDj4Pm5wQcWdYmHNysidp+6c1208OiWfdRVX5VwotX2GUrjSvZ6AB4s6Pcdd1kgSjcL2g2c5JUsIjz30MGmeBFS9QlntT7bzNzHhtq5NyU8rMe90oD1wQPuxlu3mTwYMCtemrAptixBfyygxa7n6ldIVBS9/bLi7oTefNKEcglBpvoX32cgmQCV/HLyfihss56AwZ2itlEVrq4Z29QnlG81ZiDfBbr5ZavdldqZwc2y5edoanhte3csz+BVlp5exF3uhCjqoh9W7XXFPGjVFybw48WynnWlmYeZUcDA8XcspBP6dVZ9knho3RxCuFlVnMW2QjhS52o6yEOxTNX5R3aprDWLdTO6etyI41PvPkNX6xqKTW7nGg5Nyo+hT6MPaIFzTYGcE9L16yBG6v5WvdJoLjXX+IVvoYA8WhA2TRC/gY4EJz+TgUMzpoHYl7cmSFRiAjYWQU31d0yy7D7eStVT7/HazVlHEddqO1oCR3LGB3How6KEhydVaugP8DfcqWtw==");

	LiteralMemoryStorage.InitializeFromNativeStruct(FRootVM_LiteralMemory::StaticStruct());
	{
		FRootVM_LiteralMemory* Literal = static_cast<FRootVM_LiteralMemory*>(LiteralMemoryStorage.GetContainerPtr());
		Literal->Parent_Set_Transform_bInitial = false;
		Literal->Parent_Set_Transform_Space = ERigVMTransformSpace::GlobalSpace;
		Literal->Parent_Set_Transform_Weight = 1.000000f;
		Literal->LocalVariableDefault__Generate_Biped_Skeleton_Data_SkeletonFound = false;
		Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_1_Value = false;
		Literal->Generate_Biped_Skeleton_Data_Make_Array_Values_0 = TEXT("spine");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_Values_1 = TEXT("Spine1");
		Literal->Generate_Biped_Skeleton_Data_At_1_Index = 1;
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_1_1_2_Values_0 = TEXT("spine3");
		Literal->Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_1_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)2;
		Literal->Generate_Biped_Skeleton_Data_From_String_2_1_1_String = TEXT("Hips");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_Name = TEXT("Pelvis Bone");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_NameSpace = ERigMetaDataNameSpace::Root;
		Literal->Generate_Biped_Skeleton_Data_From_String_1_1_1_String = TEXT("Spine");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_Name = TEXT("Spine Start Bone");
		Literal->Generate_Biped_Skeleton_Data_From_String_4_1_String = TEXT("Spine2");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_Name = TEXT("Spine End Bone");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_2_1_String = TEXT("LeftArm");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_Name = TEXT("shoulder_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_4_1_String = TEXT("RightArm");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_Name = TEXT("shoulder_r");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_String = TEXT("LeftUpLeg");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_Name = TEXT("thigh_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_String = TEXT("RightUpLeg");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_Name = TEXT("thigh_r");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_String = TEXT("LeftLeg");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_Name = TEXT("knee_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_String = TEXT("RightLeg");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_Name = TEXT("knee_r");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_String = TEXT("Neck");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_Name = TEXT("neck");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_Name = TEXT("Arm PV Position");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_Value = 10.000000f;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_Name = TEXT("Leg PV Position");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_Value = 15.000000f;
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_String = TEXT("Head");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_Name = TEXT("head");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_String = TEXT("LeftFoot");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_Name = TEXT("foot_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_String = TEXT("RightFoot");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_Name = TEXT("foot_r");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_String = TEXT("LeftHand");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_Name = TEXT("hand_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_String = TEXT("RightHand");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_Name = TEXT("hand_r");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_String = TEXT("LeftForeArm");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_Name = TEXT("elbow_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_String = TEXT("RightForeARm");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_Name = TEXT("elbow_r");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_Name = TEXT("elbow_bone_offset");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace = ERigMetaDataNameSpace::Self;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_Value = FVector(0.000000,1.000000,-1.000000);
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_String = TEXT("LeftToeBase");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_Name = TEXT("toe_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_String = TEXT("RightToeBase");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_Name = TEXT("toe_r");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_2_Name = TEXT("Mirror Axis");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_2_Value = FVector(1.000000,0.000000,0.000000);
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_Values_0 = TEXT("Root_M");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_Values_1 = TEXT("Hip_L_50");
		Literal->Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)3;
		Literal->Generate_Biped_Skeleton_Data_From_String_2_1_String = TEXT("Hip_L_00");
		Literal->Generate_Biped_Skeleton_Data_From_String_1_1_String = TEXT("RootPart1_M");
		Literal->Generate_Biped_Skeleton_Data_From_String_4_String = TEXT("Spine1Part1_M");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_2_String = TEXT("Shoulder_L");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_4_String = TEXT("Shoulder_R");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_String = TEXT("Hip_L");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_String = TEXT("Hip_R");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_String = TEXT("Knee_L");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_String = TEXT("Knee_R");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_String = TEXT("NeckPart1_M");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_String = TEXT("Head_M");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_String = TEXT("Ankle_L");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_String = TEXT("Ankle_R");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_String = TEXT("Wrist_L");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_String = TEXT("Wrist_R");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_String = TEXT("Elbow_L");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_String = TEXT("Elbow_R");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_2_String = TEXT("ThumbFinger4_L");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value.SetNum(10);
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value[0].Type = ERigElementType::Bone;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value[1].Type = ERigElementType::Bone;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value[2].Type = ERigElementType::Bone;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value[3].Type = ERigElementType::Bone;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value[4].Type = ERigElementType::Bone;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value[5].Type = ERigElementType::Bone;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value[6].Type = ERigElementType::Bone;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value[7].Type = ERigElementType::Bone;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value[8].Type = ERigElementType::Bone;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value[9].Type = ERigElementType::Bone;
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_2_2_String = TEXT("ThumbFinger4_R");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_4_String = TEXT("IndexFinger4_L");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_4_2_String = TEXT("IndexFinger4_R");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_1_String = TEXT("MiddleFinger4_L");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_1_2_String = TEXT("MiddleFinger4_R");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_String = TEXT("RingFinger4_L");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_3_String = TEXT("RingFinger4_R");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_1_String = TEXT("PinkyFinger4_L");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_1_2_String = TEXT("PinkyFinger4_R");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Name = TEXT("Finger Sockets");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_Name = TEXT("Primary Axis");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_Value = FVector(-1.000000,0.000000,0.000000);
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_1_Name = TEXT("Secondary Axis");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_1_Value = FVector(0.000000,-1.000000,0.000000);
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_5_Name = TEXT("Enable Softness");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_String = TEXT("Toes_L");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_String = TEXT("Toes_R");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_Name = TEXT("Control Size");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_Value = 0.100000f;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_1_Name = TEXT("Root Control Size");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_Values_0 = TEXT("Dummy");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_Values_1 = TEXT("s_genrig_RightFoot");
		Literal->Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)4;
		Literal->Generate_Biped_Skeleton_Data_From_String_5_String = TEXT("Spine3");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_Value = 50.000000f;
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_2_String = TEXT("s_genrig_RightFoot");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_1_String = TEXT("LeftToeBase1");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_1_String = TEXT("RightToeBase1");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_1_Values_0 = TEXT("root_C0_0_jnt");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_1_Values_1 = TEXT("spine_C0_01_jnt");
		Literal->Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)5;
		Literal->Generate_Biped_Skeleton_Data_From_String_2_String = TEXT("spine_C0_pelvis_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_1_String = TEXT("spine_C0_01_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_String = TEXT("spine_C0_04_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_String = TEXT("arm_L0_upperarm_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_String = TEXT("arm_R0_upperarm_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_String = TEXT("leg_L0_thigh_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_String = TEXT("leg_R0_thigh_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_String = TEXT("neck_C0_01_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_String = TEXT("leg_L0_foot_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_String = TEXT("leg_R0_foot_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_2_String = TEXT("arm_L0_hand_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_2_String = TEXT("arm_R0_hand_jnt");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_1_Value = 100.000000f;
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_1_1_String = TEXT("foot_L0_ball_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_1_1_String = TEXT("foot_R0_ball_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_3_String = TEXT("arm_L0_lowerarm_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_3_String = TEXT("arm_R0_lowerarm_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_3_String = TEXT("leg_L0_calf_jnt");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_3_String = TEXT("leg_R0_calf_jnt");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_Values_0 = TEXT("root");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_Values_1 = TEXT("pelvis");
		Literal->Generate_Biped_Skeleton_Data_CollectionNameSearchArray_PartialName = TEXT("spine_");
		Literal->Generate_Biped_Skeleton_Data_CollectionNameSearchArray_TypeToSearch = ERigElementType::All;
		Literal->Generate_Biped_Skeleton_Data_Equals_B = 2;
		Literal->Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)6;
		Literal->Generate_Biped_Skeleton_Data_From_String_2_1_1_1_String = TEXT("pelvis");
		Literal->Generate_Biped_Skeleton_Data_From_String_1_1_1_1_String = TEXT("spine_01");
		Literal->Generate_Biped_Skeleton_Data_From_String_4_1_1_String = TEXT("spine_02");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_2_1_1_String = TEXT("upperarm_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_String = TEXT("upperarm_r");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_String = TEXT("thigh_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_String = TEXT("thigh_r");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_String = TEXT("calf_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_String = TEXT("calf_r");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_String = TEXT("neck_01");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_String = TEXT("foot_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_String = TEXT("foot_r");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_String = TEXT("hand_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_String = TEXT("hand_r");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_String = TEXT("lowerarm_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_String = TEXT("lowerarm_r");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_Value = FVector(0.000000,-0.500000,0.000000);
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_Name = TEXT("knee_bone_offset");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_Value = FVector(0.000000,0.500000,0.000000);
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_1_Name = TEXT("knee_bone_offset_globalSpace");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_String = TEXT("ball_l");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_String = TEXT("ball_r");
		Literal->Generate_Biped_Skeleton_Data_At_3_1_Index = -1;
		Literal->Generate_Biped_Skeleton_Data_Equals_2_1_B = TEXT("Hips");
		Literal->Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)7;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_3_Value = FVector(0.000000,0.000000,-1.000000);
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_2_Value = FVector(0.000000,1.000000,0.000000);
		Literal->Generate_Biped_Skeleton_Data_Equals_2_B = TEXT("Reference");
		Literal->Generate_Biped_Skeleton_Data_VariableNode_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)8;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_3_Value = 250.000000f;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_2_Value = FVector(0.000000,1.000000,1.000000);
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_3_Value = FVector(0.000000,-0.100000,0.000000);
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_1_1_Name = TEXT("elbow_bone_offset_globalSpace");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_2_Values_0 = TEXT("spine_01");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_2_Values_1 = TEXT("spine_03");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_1_1_Values_0 = TEXT("spine_04");
		Literal->Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_TypeToSearch = ERigElementType::Bone;
		Literal->Generate_Biped_Skeleton_Data_Equals_1_B = 3;
		Literal->Generate_Biped_Skeleton_Data_VariableNode_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)1;
		Literal->Generate_Biped_Skeleton_Data_VariableNode_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)9;
		Literal->Generate_Biped_Skeleton_Data_VariableNode_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)0;
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_4_Value = 3.000000f;
		Literal->Generate_Biped_Skeleton_Data_From_String_4_1_1_3_String = TEXT("spine_05");
		Literal->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_1_3_String = TEXT("root");
		Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_3_Name = TEXT("Root Bone");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_Values_0 = TEXT("RightToeBase");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_Values_0 = TEXT("LeftForeArm");
		Literal->Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_Values_1 = TEXT("RightForeArm");
		Literal->LocalVariableDefault__Map_Skeleton_Tree_Current_Pelvis.Type = ERigElementType::None;
		Literal->LocalVariableDefault__Map_Skeleton_Tree_Current_Pelvis.Name = TEXT("");
		Literal->Map_Skeleton_Tree_ResolveConnector_Connector.Type = ERigElementType::Connector;
		Literal->Map_Skeleton_Tree_ResolveConnector_Connector.Name = TEXT("Root");
		Literal->Map_Skeleton_Tree_Set_Metadata_Name = TEXT("Parent Bone");
		Literal->Map_Skeleton_Tree_Set_Metadata_1_Name = TEXT("Child Bones");
		Literal->Map_Skeleton_Tree_Set_Metadata_2_Name = TEXT("World Position");
		Literal->Map_Skeleton_Tree_Set_Metadata_3_Name = TEXT("Lengths");
		Literal->Map_Skeleton_Tree_Set_Metadata_4_Name = TEXT("Depth");
		Literal->Map_Skeleton_Tree_Set_Metadata_5_Name = TEXT("isTip");
		Literal->Map_Skeleton_Tree_Print_Value = TEXT("biped!!");
		Literal->Map_Skeleton_Tree_Print_ScreenDuration = 0.050000f;
		Literal->Map_Skeleton_Tree_Print_ScreenColor = FLinearColor(1.000000f,1.000000f,1.000000f,1.000000f);
		Literal->Debug_Item_DebugTransformMutableItemSpace_Mode = ERigUnitDebugTransformMode::Axes;
		Literal->Debug_Item_DebugTransformMutableItemSpace_Color = FLinearColor(1.000000f,0.000000f,0.000000f,1.000000f);
		Literal->Debug_Item_DebugTransformMutableItemSpace_DebugDrawSettings.DepthPriority = SDPG_Foreground;
		Literal->Debug_Item_DebugTransformMutableItemSpace_DebugDrawSettings.Lifetime = -1.000000f;
		Literal->Detect_Scale_ResolveConnector_Connector.Type = ERigElementType::Connector;
		Literal->Detect_Scale_ResolveConnector_Connector.Name = TEXT("");
		Literal->Detect_Scale_Not_Equals_B = FVector(1.000000,1.000000,1.000000);
		Literal->Detect_Scale_Print_Value = TEXT("Live scale values detected in skeleton. Please double check. Modules might fail.");
		Literal->Detect_Scale_Print_ScreenDuration = 2.000000f;
		Literal->Add_Null_Above_Replace_New = NAME_None;
		Literal->LocalVariableDefault__Control_Stack_at_Position_the_control.Type = ERigElementType::None;
		Literal->LocalVariableDefault__Control_Stack_at_Position_the_control.Name = TEXT("");
		Literal->LocalVariableDefault__Control_Stack_at_Position_the_null.Type = ERigElementType::None;
		Literal->LocalVariableDefault__Control_Stack_at_Position_the_null.Name = TEXT("");
		Literal->Control_Stack_at_Position_SpawnControl_OffsetSpace = ERigVMTransformSpace::LocalSpace;
		Literal->Control_Stack_at_Position_SpawnControl_Parent.Type = ERigElementType::Bone;
		Literal->Control_Stack_at_Position_SpawnControl_Parent.Name = TEXT("");
		Literal->Control_Stack_at_Position_Concat_2_B = TEXT("_sec");
		Literal->Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_Name = TEXT("Null");
		Literal->Control_Stack_at_Position_Concat_1_1_B = TEXT("_ctrl_null");
		Literal->Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_2_Name = TEXT("Bottom Null");
		Literal->Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_1_Name = TEXT("Secondary");
		Literal->Control_Stack_at_Position_SetMetadataTag_Tag = TEXT("Controls");
		Literal->LocalVariable__FunctionLibrary___ColorizeControls_VariableNode_1_Value = -1.000000f;
		Literal->ColorizeControls_MathFloatIsNearlyZero_Tolerance = 0.001000f;
		Literal->INV_Root_DISPATCH_RigDispatch_GetMetadata_Name = TEXT("Item");
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Parent.Type = ERigElementType::None;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Parent.Name = TEXT("");
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.InitialSpace = ERigVMTransformSpace::LocalSpace;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.bUsePreferredRotationOrder = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.PreferredRotationOrder = EEulerRotationOrder::YZX;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitTranslationX.bMinimum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitTranslationX.bMaximum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitTranslationY.bMinimum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitTranslationY.bMaximum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitTranslationZ.bMinimum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitTranslationZ.bMaximum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitPitch.bMinimum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitPitch.bMaximum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitYaw.bMinimum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitYaw.bMaximum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitRoll.bMinimum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitRoll.bMaximum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitScaleX.bMinimum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitScaleX.bMaximum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitScaleY.bMinimum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitScaleY.bMaximum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitScaleZ.bMinimum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.LimitScaleZ.bMaximum = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.MinValue.Location = FVector(-100.000000,-100.000000,-100.000000);
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.MinValue.Rotation = FRotator(-180.000000,-180.000000,-180.000000);
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.MinValue.Scale = FVector(0.000000,0.000000,0.000000);
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.MaxValue.Location = FVector(100.000000,100.000000,100.000000);
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.MaxValue.Rotation = FRotator(180.000000,180.000000,180.000000);
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.MaxValue.Scale = FVector(10.000000,10.000000,10.000000);
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Limits.bDrawLimits = true;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Shape.bVisible = true;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Shape.Name = TEXT("Default");
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Shape.Color = FLinearColor(1.000000f,0.000000f,0.000000f,1.000000f);
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Shape.Transform = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(0.000000,0.000000,0.000000), FVector(1.000000,1.000000,1.000000));
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Proxy.bIsProxy = false;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Proxy.DrivenControls.Reset();
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.Proxy.ShapeVisibility = ERigControlVisibility::BasedOnSelection;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.FilteredChannels.Reset();
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.DisplayName = TEXT("");
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.bSelectable = true;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings.LayeredCombineMode = ERigControlLayeredCombineMode::Default;
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control_Suffix = TEXT("_ctrl");
		Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Null_Suffix = TEXT("_null");
		Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_5_Name = TEXT("Color Center");
		Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_Name = TEXT("Color Left");
		Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_1_2_Name = TEXT("Color Right");
		Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_4_Name = TEXT("Prefix");
		Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_7_Name = TEXT("Suffix");
		Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_3_Name = TEXT("Left Side Suffix");
		Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_1_2_Name = TEXT("Right Side Suffix");
		Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_5_Name = TEXT("Debug");
		Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_4_Name = TEXT("Settings Control");
		Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_1_2_Name = TEXT("Parent Control");
		Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Set_Module_Metadata_3_Name = TEXT("Root Control");
		Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_B = TEXT("_socket");
		Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Description = TEXT("Drag and drop the Spine module here . . .");
		Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Search_for.SetNum(1);
		Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Search_for[0] = TEXT("");
		Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Name = TEXT("spine_01_socket");
		Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Description = TEXT("Drag and drop module here . . . ");
		Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Name = TEXT("biped_physics_socket");
		Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Color = FLinearColor(0.086000f,0.694000f,0.702000f,1.000000f);
		Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Description = TEXT("Drag and drop the BipedPhysics module here . . .");
		Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_BBox_of_Skeleton_Offset = FVector(0.000000,0.000000,50.000000);

	}
	DefaultWorkMemoryStorage.InitializeFromNativeStruct(FRootVM_WorkMemory::StaticStruct());
	{
		FRootVM_WorkMemory* Work = static_cast<FRootVM_WorkMemory*>(DefaultWorkMemoryStorage.GetContainerPtr());
		Work->Parent_Entry_Child.Type = ERigElementType::Bone;
		Work->Parent_Entry_Child.Name = TEXT("");
		Work->Parent_Entry_New_Parent.Type = ERigElementType::Bone;
		Work->Parent_Entry_New_Parent.Name = TEXT("");
		Work->Parent_ProjectTransformToNewParent_CachedChild.SetNum(1);
		Work->Parent_ProjectTransformToNewParent_CachedOldParent.SetNum(1);
		Work->Parent_ProjectTransformToNewParent_CachedNewParent.SetNum(1);
		Work->Parent_Set_Transform_CachedIndex.SetNum(1);
		Work->LocalVariable__Generate_Biped_Skeleton_Data_SkeletonFound = false;
		Work->Generate_Biped_Skeleton_Data_At_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_At_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_RigVMFunction_MathBoolAnd_Result = false;
		Work->Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_1_1_2_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_2_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_RigVMFunction_MathBoolAnd_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_RigVMFunction_MathBoolAnd_2_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_BlockToRun = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_4_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_4_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_At_2_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_At_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_BlockToRun = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_4_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_4_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value__IO.SetNum(10);
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value__IO[0].Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value__IO[1].Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value__IO[2].Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value__IO[3].Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value__IO[4].Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value__IO[5].Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value__IO[6].Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value__IO[7].Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value__IO[8].Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value__IO[9].Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_2_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_4_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_4_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_5_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_At_2_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_At_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_RigVMFunction_MathBoolAnd_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_RigVMFunction_MathBoolAnd_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_BlockToRun = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_2_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_4_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_4_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_4_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_5_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_5_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_At_2_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_At_1_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_1_BlockToRun = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_At_2_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_At_1_1_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_Equals_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_2_RigVMFunction_MathBoolAnd_2_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_2_RigVMFunction_MathBoolAnd_2_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_1_1_BlockToRun = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_2_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_1_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_4_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_At_1_1_1_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
		Work->Generate_Biped_Skeleton_Data_At_2_1_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_1_Child__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_1_Child__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_1_CachedChild.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_1_CachedParents.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_At_3_1_Element.Type = ERigElementType::None;
		Work->Generate_Biped_Skeleton_Data_At_3_1_Element.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Equals_2_1_A = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Equals_2_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_2_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_1_1_1_BlockToRun = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_2_1_1_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_1_1_1_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_4_1_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_2_1_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_2_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_2_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_2_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_At_1_1_1_1_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_2_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_2_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_2_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_2_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
		Work->Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_Child__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_Child__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_CachedChild.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_CachedParents.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_At_3_Element.Type = ERigElementType::None;
		Work->Generate_Biped_Skeleton_Data_At_3_Element.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Equals_2_A = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Equals_2_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_1_1_2_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_3_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_1_1_1_1_BlockToRun = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_2_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_1_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_4_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_4_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_2_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_2_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_2_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_2_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_2_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_2_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_At_1_1_1_1_1_1_1_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_2_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_Parent__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_Parent__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Equals_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_2_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_1_1_2_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_3_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_1_1_1_1_1_BlockToRun = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_2_1_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_1_1_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_4_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_2_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_At_1_1_1_1_1_1_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_Item__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_Item__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_Exists = false;
		Work->Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_CachedIndex.SetNum(1);
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_2_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_1_1_1_1_Element = NAME_None;
		Work->Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_1_Parent__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_1_Parent__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Greater_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_2_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_1_1_2_2_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_3_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_1_1_1_1_1_1_BlockToRun = NAME_None;
		Work->Generate_Biped_Skeleton_Data_From_String_2_1_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_1_1_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_4_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_2_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_5_BlockToRun = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_4_Success = false;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_1_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_1_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_1_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_1_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_2_1_1_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_1_1_1_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_4_1_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_2_1_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_1_2_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_2_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_2_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_2_Success = false;
		Work->Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_1_3_Result = NAME_None;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_3_Value__IO.Type = ERigElementType::Bone;
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_3_Value__IO.Name = TEXT("");
		Work->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_3_Success = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolOr_Result = false;
		Work->Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_2_BlockToRun = NAME_None;
		Work->Map_Skeleton_Tree_Return_Pelvis.Type = ERigElementType::None;
		Work->Map_Skeleton_Tree_Return_Pelvis.Name = TEXT("");
		Work->Map_Skeleton_Tree_Return_isBiped = false;
		Work->Map_Skeleton_Tree_ResolveConnector_Result.Type = ERigElementType::Connector;
		Work->Map_Skeleton_Tree_ResolveConnector_Result.Name = TEXT("");
		Work->Map_Skeleton_Tree_ResolveConnector_bIsConnected = false;
		Work->Map_Skeleton_Tree_For_Each_BlockToRun = NAME_None;
		Work->Map_Skeleton_Tree_For_Each_Element.Type = ERigElementType::None;
		Work->Map_Skeleton_Tree_For_Each_Element.Name = TEXT("");
		Work->Map_Skeleton_Tree_HierarchyGetParent_Parent.Type = ERigElementType::Bone;
		Work->Map_Skeleton_Tree_HierarchyGetParent_Parent.Name = TEXT("");
		Work->Map_Skeleton_Tree_HierarchyGetParent_CachedChild.SetNum(1);
		Work->Map_Skeleton_Tree_HierarchyGetParent_CachedParent.SetNum(1);
		Work->Map_Skeleton_Tree_Set_Metadata_Success = false;
		Work->Map_Skeleton_Tree_Set_Metadata_1_Success = false;
		Work->Map_Skeleton_Tree_GetTransform_CachedIndex.SetNum(1);
		Work->Map_Skeleton_Tree_Set_Metadata_2_Success = false;
		Work->Map_Skeleton_Tree_For_Each_1_BlockToRun = NAME_None;
		Work->Map_Skeleton_Tree_GetTransform_1_CachedIndex.SetNum(1);
		Work->Map_Skeleton_Tree_Set_Metadata_3_Success = false;
		Work->Map_Skeleton_Tree_Set_Metadata_4_Success = false;
		Work->Map_Skeleton_Tree_Set_Metadata_5_Success = false;
		Work->Map_Skeleton_Tree_For_Each_2_BlockToRun = NAME_None;
		Work->Map_Skeleton_Tree_For_Each_2_Element.Type = ERigElementType::None;
		Work->Map_Skeleton_Tree_For_Each_2_Element.Name = TEXT("");
		Work->Map_Skeleton_Tree_RigVMFunction_MathBoolAnd_Result = false;
		Work->Map_Skeleton_Tree_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
		Work->Map_Skeleton_Tree_Greater_Result = false;
		Work->Map_Skeleton_Tree_Greater_1_Result = false;
		Work->Map_Skeleton_Tree_RigVMFunction_MathBoolAnd_1_Result = false;
		Work->Map_Skeleton_Tree_GetTransform_2_CachedIndex.SetNum(1);
		Work->Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Box.Min = FVector(0.000000,0.000000,0.000000);
		Work->Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Box.Max = FVector(0.000000,0.000000,0.000000);
		Work->Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Box.IsValid = false;
		Work->Debug_Item_Entry_Item.Type = ERigElementType::None;
		Work->Debug_Item_Entry_Item.Name = TEXT("");
		Work->Debug_Item_Entry_Scale = 15.000000f;
		Work->Debug_Item_Entry_Thickness = 2.000000f;
		Work->Debug_Item_Branch_BlockToRun = NAME_None;
		Work->Debug_Item_GetTransform_CachedIndex.SetNum(1);
		Work->Detect_Scale_Return_Result = false;
		Work->Detect_Scale_ResolveConnector_Result.Type = ERigElementType::Connector;
		Work->Detect_Scale_ResolveConnector_Result.Name = TEXT("");
		Work->Detect_Scale_ResolveConnector_bIsConnected = false;
		Work->Detect_Scale_HierarchyGetParentsItemArray_CachedChild.SetNum(1);
		Work->Detect_Scale_HierarchyGetParentsItemArray_CachedParents.SetNum(1);
		Work->Detect_Scale_For_Each_BlockToRun = NAME_None;
		Work->Detect_Scale_For_Each_Element.Type = ERigElementType::None;
		Work->Detect_Scale_For_Each_Element.Name = TEXT("");
		Work->Detect_Scale_GetTransform_CachedIndex.SetNum(1);
		Work->Detect_Scale_Not_Equals_Result = false;
		Work->Detect_Scale_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
		Work->Add_Null_Above_Entry_Item.Type = ERigElementType::None;
		Work->Add_Null_Above_Entry_Item.Name = TEXT("");
		Work->Add_Null_Above_Return_Null.Type = ERigElementType::None;
		Work->Add_Null_Above_Return_Null.Name = TEXT("");
		Work->Add_Null_Above_Entry_New_Suffix = NAME_None;
		Work->Add_Null_Above_Entry_Replace_Suffix = NAME_None;
		Work->Add_Null_Above_HierarchyGetParent_Parent.Type = ERigElementType::Bone;
		Work->Add_Null_Above_HierarchyGetParent_Parent.Name = TEXT("");
		Work->Add_Null_Above_HierarchyGetParent_CachedChild.SetNum(1);
		Work->Add_Null_Above_HierarchyGetParent_CachedParent.SetNum(1);
		Work->Add_Null_Above_Replace_Name = NAME_None;
		Work->Add_Null_Above_Replace_Result = NAME_None;
		Work->Add_Null_Above_Concat_Result = NAME_None;
		Work->Add_Null_Above_GetTransform_1_CachedIndex.SetNum(1);
		Work->Control_Stack_at_Position_Entry_Parent.Type = ERigElementType::None;
		Work->Control_Stack_at_Position_Entry_Parent.Name = TEXT("");
		Work->Control_Stack_at_Position_Entry_Name = NAME_None;
		Work->Control_Stack_at_Position_Entry_Settings.InitialSpace = ERigVMTransformSpace::LocalSpace;
		Work->Control_Stack_at_Position_Entry_Settings.bUsePreferredRotationOrder = false;
		Work->Control_Stack_at_Position_Entry_Settings.PreferredRotationOrder = EEulerRotationOrder::YZX;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitTranslationX.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitTranslationX.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitTranslationY.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitTranslationY.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitTranslationZ.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitTranslationZ.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitPitch.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitPitch.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitYaw.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitYaw.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitRoll.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitRoll.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitScaleX.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitScaleX.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitScaleY.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitScaleY.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitScaleZ.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.LimitScaleZ.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Settings.Limits.MinValue.Location = FVector(-100.000000,-100.000000,-100.000000);
		Work->Control_Stack_at_Position_Entry_Settings.Limits.MinValue.Rotation = FRotator(-180.000000,-180.000000,-180.000000);
		Work->Control_Stack_at_Position_Entry_Settings.Limits.MinValue.Scale = FVector(0.000000,0.000000,0.000000);
		Work->Control_Stack_at_Position_Entry_Settings.Limits.MaxValue.Location = FVector(100.000000,100.000000,100.000000);
		Work->Control_Stack_at_Position_Entry_Settings.Limits.MaxValue.Rotation = FRotator(180.000000,180.000000,180.000000);
		Work->Control_Stack_at_Position_Entry_Settings.Limits.MaxValue.Scale = FVector(10.000000,10.000000,10.000000);
		Work->Control_Stack_at_Position_Entry_Settings.Limits.bDrawLimits = true;
		Work->Control_Stack_at_Position_Entry_Settings.Shape.bVisible = true;
		Work->Control_Stack_at_Position_Entry_Settings.Shape.Name = TEXT("Default");
		Work->Control_Stack_at_Position_Entry_Settings.Shape.Color = FLinearColor(1.000000f,0.000000f,0.000000f,1.000000f);
		Work->Control_Stack_at_Position_Entry_Settings.Shape.Transform = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(0.000000,0.000000,0.000000), FVector(1.000000,1.000000,1.000000));
		Work->Control_Stack_at_Position_Entry_Settings.Proxy.bIsProxy = false;
		Work->Control_Stack_at_Position_Entry_Settings.Proxy.DrivenControls.Reset();
		Work->Control_Stack_at_Position_Entry_Settings.Proxy.ShapeVisibility = ERigControlVisibility::BasedOnSelection;
		Work->Control_Stack_at_Position_Entry_Settings.FilteredChannels.Reset();
		Work->Control_Stack_at_Position_Entry_Settings.DisplayName = TEXT("");
		Work->Control_Stack_at_Position_Entry_Settings.bSelectable = true;
		Work->Control_Stack_at_Position_Entry_Settings.LayeredCombineMode = ERigControlLayeredCombineMode::Default;
		Work->Control_Stack_at_Position_Entry_Add_Null = false;
		Work->Control_Stack_at_Position_Entry_Add_Bottom_Null = false;
		Work->Control_Stack_at_Position_Entry_Add_Secondary_Control = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.InitialSpace = ERigVMTransformSpace::LocalSpace;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.bUsePreferredRotationOrder = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.PreferredRotationOrder = EEulerRotationOrder::YZX;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitTranslationX.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitTranslationX.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitTranslationY.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitTranslationY.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitTranslationZ.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitTranslationZ.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitPitch.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitPitch.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitYaw.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitYaw.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitRoll.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitRoll.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitScaleX.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitScaleX.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitScaleY.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitScaleY.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitScaleZ.bMinimum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.LimitScaleZ.bMaximum = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.MinValue.Location = FVector(-100.000000,-100.000000,-100.000000);
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.MinValue.Rotation = FRotator(-180.000000,-180.000000,-180.000000);
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.MinValue.Scale = FVector(0.000000,0.000000,0.000000);
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.MaxValue.Location = FVector(100.000000,100.000000,100.000000);
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.MaxValue.Rotation = FRotator(180.000000,180.000000,180.000000);
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.MaxValue.Scale = FVector(10.000000,10.000000,10.000000);
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Limits.bDrawLimits = true;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Shape.bVisible = true;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Shape.Name = TEXT("Default");
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Shape.Color = FLinearColor(1.000000f,0.000000f,0.000000f,1.000000f);
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Shape.Transform = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(0.000000,0.000000,0.000000), FVector(1.000000,1.000000,1.000000));
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Proxy.bIsProxy = false;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Proxy.DrivenControls.Reset();
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.Proxy.ShapeVisibility = ERigControlVisibility::BasedOnSelection;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.FilteredChannels.Reset();
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.DisplayName = TEXT("");
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.bSelectable = true;
		Work->Control_Stack_at_Position_Entry_Secondary_Settings.LayeredCombineMode = ERigControlLayeredCombineMode::Default;
		Work->Control_Stack_at_Position_Return_Control.Type = ERigElementType::None;
		Work->Control_Stack_at_Position_Return_Control.Name = TEXT("");
		Work->Control_Stack_at_Position_Return_Null.Type = ERigElementType::None;
		Work->Control_Stack_at_Position_Return_Null.Name = TEXT("");
		Work->Control_Stack_at_Position_Return_Secondary.Type = ERigElementType::None;
		Work->Control_Stack_at_Position_Return_Secondary.Name = TEXT("");
		Work->Control_Stack_at_Position_Return_Bottom_Null.Type = ERigElementType::None;
		Work->Control_Stack_at_Position_Return_Bottom_Null.Name = TEXT("");
		Work->Control_Stack_at_Position_Entry_Control_Suffix = TEXT("_ctrl");
		Work->Control_Stack_at_Position_Entry_Null_Suffix = TEXT("_null");
		Work->Control_Stack_at_Position_Entry_Zero_Controls = false;
		Work->Control_Stack_at_Position_Entry_Orient_to_World = false;
		Work->Control_Stack_at_Position_Entry_Tag_Controls = false;
		Work->Control_Stack_at_Position_Concat_Result = NAME_None;
		Work->Control_Stack_at_Position_SpawnControl_Item.Type = ERigElementType::Bone;
		Work->Control_Stack_at_Position_SpawnControl_Item.Name = TEXT("");
		Work->Control_Stack_at_Position_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
		Work->Control_Stack_at_Position_GetTransform_1_CachedIndex.SetNum(1);
		Work->Control_Stack_at_Position_Set_Transform_1_CachedIndex.SetNum(1);
		Work->Control_Stack_at_Position_RigVMFunction_ControlFlowBranch_1_1_BlockToRun = NAME_None;
		Work->Control_Stack_at_Position_GetTransform_2_CachedIndex.SetNum(1);
		Work->Control_Stack_at_Position_Set_Transform_1_1_CachedIndex.SetNum(1);
		Work->Control_Stack_at_Position_BranchNode_2_BlockToRun = NAME_None;
		Work->Control_Stack_at_Position_Concat_2_Result = NAME_None;
		Work->Control_Stack_at_Position_Concat_2_1_Result = NAME_None;
		Work->Control_Stack_at_Position_SpawnControl_1_Item.Type = ERigElementType::Bone;
		Work->Control_Stack_at_Position_SpawnControl_1_Item.Name = TEXT("");
		Work->Control_Stack_at_Position_Branch_BlockToRun = NAME_None;
		Work->Control_Stack_at_Position_Add_Null_Above_Null.Type = ERigElementType::None;
		Work->Control_Stack_at_Position_Add_Null_Above_Null.Name = TEXT("");
		Work->Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_Success = false;
		Work->Control_Stack_at_Position_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
		Work->Control_Stack_at_Position_GetTransform_CachedIndex.SetNum(1);
		Work->Control_Stack_at_Position_Set_Transform_CachedIndex.SetNum(1);
		Work->Control_Stack_at_Position_BranchNode_1_BlockToRun = NAME_None;
		Work->Control_Stack_at_Position_If_1_Condition = false;
		Work->Control_Stack_at_Position_If_1_Result.Type = ERigElementType::None;
		Work->Control_Stack_at_Position_If_1_Result.Name = TEXT("");
		Work->Control_Stack_at_Position_Concat_1_1_Result = NAME_None;
		Work->Control_Stack_at_Position_HierarchyAddNull_1_Item.Type = ERigElementType::Bone;
		Work->Control_Stack_at_Position_HierarchyAddNull_1_Item.Name = TEXT("");
		Work->Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_2_Success = false;
		Work->Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_1_Success = false;
		Work->Control_Stack_at_Position_RigVMFunction_ControlFlowBranch_2_BlockToRun = NAME_None;
		Work->Control_Stack_at_Position_SetMetadataTag_CachedIndex.SetNum(1);
		Work->Find_first_in_Hierarchy_Entry_Item.Type = ERigElementType::Bone;
		Work->Find_first_in_Hierarchy_Entry_Item.Name = TEXT("");
		Work->Find_first_in_Hierarchy_Entry_Type_to_Search = ERigElementType::All;
		Work->Find_first_in_Hierarchy_Entry_Children = false;
		Work->Find_first_in_Hierarchy_Return_Item_Found.Type = ERigElementType::None;
		Work->Find_first_in_Hierarchy_Return_Item_Found.Name = TEXT("");
		Work->LocalVariable__Find_first_in_Hierarchy_found = false;
		Work->LocalVariable__Find_first_in_Hierarchy_bad_name = false;
		Work->Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
		Work->Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun = NAME_None;
		Work->Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Element.Type = ERigElementType::None;
		Work->Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Element.Name = TEXT("");
		Work->Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_BlockToRun = NAME_None;
		Work->Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Element = NAME_None;
		Work->Find_first_in_Hierarchy_Contains_2_Name = NAME_None;
		Work->Find_first_in_Hierarchy_Contains_2_Result = false;
		Work->Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_2_BlockToRun = NAME_None;
		Work->Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_BlockToRun = NAME_None;
		Work->Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Element = NAME_None;
		Work->Find_first_in_Hierarchy_Contains_1_Result = false;
		Work->Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_Result = false;
		Work->Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_Result = false;
		Work->Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_1_Result = false;
		Work->Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_1_Result = false;
		Work->Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_1_BlockToRun = NAME_None;
		Work->Find_first_in_Hierarchy_HierarchyGetParentsItemArray_CachedChild.SetNum(1);
		Work->Find_first_in_Hierarchy_HierarchyGetParentsItemArray_CachedParents.SetNum(1);
		Work->Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
		Work->Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Element.Type = ERigElementType::None;
		Work->Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Element.Name = TEXT("");
		Work->Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun = NAME_None;
		Work->Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Element = NAME_None;
		Work->Find_first_in_Hierarchy_Contains_Name = NAME_None;
		Work->Find_first_in_Hierarchy_Contains_Result = false;
		Work->Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_Result = false;
		Work->Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_Result = false;
		Work->Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
		Work->Create_Socket_at_Metadata_Entry_Name = TEXT("shoulder_l");
		Work->Create_Socket_at_Metadata_Entry_Color = FLinearColor(1.000000f,1.000000f,1.000000f,1.000000f);
		Work->Create_Socket_at_Metadata_Entry_Description = TEXT("Place the shoulder module here");
		Work->Create_Socket_at_Metadata_Entry_Metadata_Name = NAME_None;
		Work->Create_Socket_at_Metadata_Return_New_Socket.Type = ERigElementType::Bone;
		Work->Create_Socket_at_Metadata_Return_New_Socket.Name = TEXT("");
		Work->Create_Socket_at_Metadata_Return_Found = false;
		Work->Create_Socket_at_Metadata_Return_Bone.Type = ERigElementType::Bone;
		Work->Create_Socket_at_Metadata_Return_Bone.Name = TEXT("");
		Work->Create_Socket_at_Metadata_Entry_Space = ERigVMTransformSpace::LocalSpace;
		Work->Create_Socket_at_Metadata_Get_Module_Metadata_Found = false;
		Work->Create_Socket_at_Metadata_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
		Work->Create_Socket_at_Metadata_HierarchyAddSocket_1_Item.Type = ERigElementType::Bone;
		Work->Create_Socket_at_Metadata_HierarchyAddSocket_1_Item.Name = TEXT("");
		Work->Get_BBox_of_Skeleton_Entry_Offset = FVector(0.000000,0.000000,50.000000);
		Work->Get_BBox_of_Skeleton_Return_Box.Min = FVector(0.000000,0.000000,0.000000);
		Work->Get_BBox_of_Skeleton_Return_Box.Max = FVector(0.000000,0.000000,0.000000);
		Work->Get_BBox_of_Skeleton_Return_Box.IsValid = false;
		Work->Get_BBox_of_Skeleton_Entry_Use_Max_Box_Size = false;
		Work->Get_BBox_of_Skeleton_If_Condition = false;
		Work->ColorizeControls_Entry_Y_Plane = false;
		Work->ColorizeControls_Entry_Z_Plane = false;
		Work->ColorizeControls_Entry_Negative = false;
		Work->LocalVariable__ColorizeControls_position = 1.000000f;
		Work->LocalVariable__ColorizeControls_isNegative = -1.000000f;
		Work->ColorizeControls_Branch_2_BlockToRun = NAME_None;
		Work->ColorizeControls_ArrayIterator_BlockToRun = NAME_None;
		Work->ColorizeControls_ArrayIterator_Element.Type = ERigElementType::None;
		Work->ColorizeControls_ArrayIterator_Element.Name = TEXT("");
		Work->ColorizeControls_BranchNode_BlockToRun = NAME_None;
		Work->ColorizeControls_GetTransform_2_Item__IO.Type = ERigElementType::Control;
		Work->ColorizeControls_GetTransform_2_Item__IO.Name = TEXT("");
		Work->ColorizeControls_GetTransform_2_CachedIndex.SetNum(1);
		Work->ColorizeControls_BranchNode_1_BlockToRun = NAME_None;
		Work->ColorizeControls_GetTransform_2_1_Item__IO.Type = ERigElementType::Control;
		Work->ColorizeControls_GetTransform_2_1_Item__IO.Name = TEXT("");
		Work->ColorizeControls_GetTransform_2_1_CachedIndex.SetNum(1);
		Work->ColorizeControls_BranchNode_2_BlockToRun = NAME_None;
		Work->ColorizeControls_GetTransform_2_1_1_Item__IO.Type = ERigElementType::Control;
		Work->ColorizeControls_GetTransform_2_1_1_Item__IO.Name = TEXT("");
		Work->ColorizeControls_GetTransform_2_1_1_CachedIndex.SetNum(1);
		Work->ColorizeControls_MathFloatGreater_Result = false;
		Work->ColorizeControls_Branch_BlockToRun = NAME_None;
		Work->ColorizeControls_SetControlColor_1_Control = NAME_None;
		Work->ColorizeControls_SetControlColor_1_CachedControlIndex.SetNum(1);
		Work->ColorizeControls_MathFloatLess_Result = false;
		Work->ColorizeControls_Branch_1_BlockToRun = NAME_None;
		Work->ColorizeControls_SetControlColor_1_1_CachedControlIndex.SetNum(1);
		Work->ColorizeControls_MathBoolOr_Result = false;
		Work->ColorizeControls_Branch_1_1_BlockToRun = NAME_None;
		Work->ColorizeControls_SetControlColor_1_1_1_CachedControlIndex.SetNum(1);
		Work->Scale_Module_Controls_Entry_Global_Scale = 1.000000;
		Work->Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
		Work->Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_Element.Type = ERigElementType::None;
		Work->Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_Element.Name = TEXT("");
		Work->Scale_Module_Controls_SetShapeTransform_Control = TEXT("clavicle_l_ctrl");
		Work->Scale_Module_Controls_GetShapeTransform_CachedControlIndex.SetNum(1);
		Work->Scale_Module_Controls_Multiply_1_Multiply_1_A = FVector(1.000000,1.000000,1.000000);
		Work->Scale_Module_Controls_Multiply_1_Multiply_1_B = FVector(1.000000,1.000000,1.000000);
		Work->Scale_Module_Controls_SetShapeTransform_CachedControlIndex.SetNum(1);
		Work->Axis_to_Bool_Return_X = false;
		Work->Axis_to_Bool_Return_Y = false;
		Work->Axis_to_Bool_Return_Z = false;
		Work->Axis_to_Bool_Return_Is_Negative = false;
		Work->Axis_to_Bool_Greater_Result = false;
		Work->Axis_to_Bool_Less_Result = false;
		Work->Axis_to_Bool_Greater_1_Result = false;
		Work->Axis_to_Bool_Less_1_Result = false;
		Work->Axis_to_Bool_Greater_2_Result = false;
		Work->Axis_to_Bool_Less_2_Result = false;
		Work->Axis_to_Bool_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_Result = false;
		Work->Axis_to_Bool_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_1_Result = false;
		Work->INV_Root_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun = NAME_None;
		Work->INV_Root_DISPATCH_RigVMDispatch_ArrayIterator_Element.Type = ERigElementType::None;
		Work->INV_Root_DISPATCH_RigVMDispatch_ArrayIterator_Element.Name = TEXT("");
		Work->INV_Root_RigVMFunction_ControlFlowBranch_BlockToRun = NAME_None;
		Work->INV_Root_DISPATCH_RigDispatch_GetMetadata_Found = false;
		Work->INV_Root_DISPATCH_RigDispatch_GetMetadata_Value.Type = ERigElementType::Bone;
		Work->INV_Root_DISPATCH_RigDispatch_GetMetadata_Value.Name = TEXT("");
		Work->INV_Root_ProjectTransformToNewParent_CachedChild.SetNum(1);
		Work->INV_Root_ProjectTransformToNewParent_CachedOldParent.SetNum(1);
		Work->INV_Root_ProjectTransformToNewParent_CachedNewParent.SetNum(1);
		Work->INV_Root_Set_Transform_CachedIndex.SetNum(1);
		Work->Connect_Bone_to_Root_Controls_ResolveConnector_1_Result.Type = ERigElementType::Connector;
		Work->Connect_Bone_to_Root_Controls_ResolveConnector_1_Result.Name = TEXT("");
		Work->Connect_Bone_to_Root_Controls_ResolveConnector_1_bIsConnected = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Concat_Result = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Null.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Null.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Bottom_Null.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Bottom_Null.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Concat_1_Result = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Control.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Control.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Null.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Null.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Secondary.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Secondary.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Bottom_Null.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Bottom_Null.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Concat_2_Result = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Control.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Control.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Null.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Null.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Secondary.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Secondary.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Bottom_Null.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Bottom_Null.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_5_Value = FLinearColor(1.000000f,1.000000f,1.000000f,1.000000f);
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_5_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_Value = FLinearColor(1.000000f,1.000000f,1.000000f,1.000000f);
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_1_2_Value = FLinearColor(1.000000f,1.000000f,1.000000f,1.000000f);
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_1_2_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Get_Module_Metadata_6_Found = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_If_3_Condition = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_6_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_4_Value = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_4_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_7_Value = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_7_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_3_Value = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_3_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_1_2_Value = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_1_2_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_6_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_5_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_4_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_1_2_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_ResolveConnector_2_Result.Type = ERigElementType::Connector;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_ResolveConnector_2_Result.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_ResolveConnector_2_bIsConnected = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Set_Module_Metadata_2_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Set_Module_Metadata_3_Success = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_Result = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_Module_Metadata_1_Value.Type = ERigElementType::Bone;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_Module_Metadata_1_Value.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_Module_Metadata_1_Found = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_A = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_New_Socket.Type = ERigElementType::Bone;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_New_Socket.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Found = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Bone.Type = ERigElementType::Bone;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Bone.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_MathBoolNot_4_Result = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_2_Result.Type = ERigElementType::Connector;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_2_Result.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_2_bIsConnected = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Item_Found.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Item_Found.Name = TEXT("False");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Search_for__IO.SetNum(1);
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Search_for__IO[0] = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_Element = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ItemExists_1_Exists = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ItemExists_1_CachedIndex.SetNum(1);
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_2_Result = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_2_A = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_2_Item.Type = ERigElementType::Bone;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_2_Item.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_5_BlockToRun = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_MathBoolNot_3_Result = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Element.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Element.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Item.Type = ERigElementType::Bone;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Item.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_3_Result.Type = ERigElementType::Connector;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_3_Result.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_3_bIsConnected = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_BlockToRun = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_6_BlockToRun = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_MathBoolNot_5_Result = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Element.Type = ERigElementType::None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Element.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_Result = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_A = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_4_Item.Type = ERigElementType::Bone;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_4_Item.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_4_Result.Type = ERigElementType::Connector;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_4_Result.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_4_bIsConnected = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_BlockToRun = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_9_BlockToRun = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_7_BlockToRun = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_New_Socket.Type = ERigElementType::Bone;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_New_Socket.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_BBox_of_Skeleton_Box.Min = FVector(0.000000,0.000000,0.000000);
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_BBox_of_Skeleton_Box.Max = FVector(0.000000,0.000000,0.000000);
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_BBox_of_Skeleton_Box.IsValid = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Extra_Transform__IO = FTransform(FQuat(0.000000,0.000000,0.000000,1.000000), FVector(0.000000,0.000000,250.000000), FVector(1.000000,1.000000,1.000000));
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Found = false;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Bone.Type = ERigElementType::Bone;
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Bone.Name = TEXT("");
		Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_8_BlockToRun = NAME_None;
		Work->RigVMModel_Construction_Event_Graph___Detect_Scale_Result = false;
		Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_A = 1.000000;
		Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_2_Found = false;
		Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_1_B = 1.000000;
		Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Found = false;
		Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Scale_Module_Controls_1_Global_Scale = 1.000000;
		Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_ColorizeControls_1_CenterColor = FLinearColor(1.000000f,1.000000f,0.000000f,1.000000f);
		Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_ColorizeControls_1_LeftColor = FLinearColor(0.000000f,1.000000f,0.000000f,1.000000f);
		Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_ColorizeControls_1_RightColor = FLinearColor(1.000000f,0.000000f,0.000000f,1.000000f);
		Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_X = false;
		Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Y = false;
		Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Z = false;
		Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Is_Negative = false;

	}
	(void)FVariableInfo::Root_Module_Settings_Name.Resolve();
	(void)FVariableInfo::Root_Module_Settings_Type.Resolve();
	(void)FVariableInfo::Generate_Sockets_Name.Resolve();
	(void)FVariableInfo::Generate_Sockets_Type.Resolve();
	(void)FVariableInfo::Global_Control_Name_Name.Resolve();
	(void)FVariableInfo::Global_Control_Name_Type.Resolve();
	(void)FVariableInfo::Root_Control_Name_Name.Resolve();
	(void)FVariableInfo::Root_Control_Name_Type.Resolve();
	(void)FVariableInfo::Body_Offset_Control_Name_Name.Resolve();
	(void)FVariableInfo::Body_Offset_Control_Name_Type.Resolve();
	(void)FVariableInfo::Control_Name_Prefix_Name.Resolve();
	(void)FVariableInfo::Control_Name_Prefix_Type.Resolve();
	(void)FVariableInfo::Root_Ctrl_Settings_Name.Resolve();
	(void)FVariableInfo::Root_Ctrl_Settings_Type.Resolve();
	(void)FVariableInfo::Global_Control_Settings_Name.Resolve();
	(void)FVariableInfo::Global_Control_Settings_Type.Resolve();
	(void)FVariableInfo::Body_Offset_Control_Settings_Name.Resolve();
	(void)FVariableInfo::Body_Offset_Control_Settings_Type.Resolve();
	(void)FVariableInfo::Spine_Names_Name.Resolve();
	(void)FVariableInfo::Spine_Names_Type.Resolve();
	(void)FVariableInfo::Orient_to_World_Name.Resolve();
	(void)FVariableInfo::Orient_to_World_Type.Resolve();
	(void)FVariableInfo::Debug_Name.Resolve();
	(void)FVariableInfo::Debug_Type.Resolve();
	(void)FVariableInfo::body_offset_control_Name.Resolve();
	(void)FVariableInfo::body_offset_control_Type.Resolve();
	(void)FVariableInfo::global_control_Name.Resolve();
	(void)FVariableInfo::global_control_Type.Resolve();
	(void)FVariableInfo::Root_Control_Scale_Name.Resolve();
	(void)FVariableInfo::Root_Control_Scale_Type.Resolve();
	(void)FVariableInfo::Auto_Find_Skeleton_Name.Resolve();
	(void)FVariableInfo::Auto_Find_Skeleton_Type.Resolve();
	(void)FVariableInfo::Override_Skeleton_Name.Resolve();
	(void)FVariableInfo::Override_Skeleton_Type.Resolve();
	(void)FVariableInfo::Use_Override_Skeleton_Name.Resolve();
	(void)FVariableInfo::Use_Override_Skeleton_Type.Resolve();
	(void)FVariableInfo::Skeleton_Name.Resolve();
	(void)FVariableInfo::Skeleton_Type.Resolve();
	(void)FVariableInfo::Root_Control_Name.Resolve();
	(void)FVariableInfo::Root_Control_Type.Resolve();
	(void)FVariableInfo::Socket_Built_Name.Resolve();
	(void)FVariableInfo::Socket_Built_Type.Resolve();
	(void)FEntryName::Forwards_Solve.Resolve();
	(void)FEntryName::Construction.Resolve();
	(void)FEntryName::Backwards_Solve.Resolve();
	(void)FBlockName::True.Resolve();
	(void)FBlockName::False.Resolve();
	(void)FBlockName::Completed.Resolve();
	(void)FBlockName::ExecuteContext.Resolve();
	(void)FBlockName::RunInstructions.Resolve();

	RegisterClassForHash(2315285390, StaticClass());
}
 
URootVM::~URootVM()
{
	Reset_Internal();
}

void FRootVM_LiteralMemory::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings);
	URigVMNativized::CollectObjectReference(OutDependencies, Debug_Item_DebugTransformMutableItemSpace_WorldOffset);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_Not_Equals_B);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Get_BBox_of_Skeleton_Offset);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_2_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_3_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_3_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_2_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_3_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_2_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_4_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_4_1_1_3_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_1_3_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_4_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariableDefault__Map_Skeleton_Tree_Lengths);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Debug_Item_DebugTransformMutableItemSpace_Color);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_3_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Print_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Print_Prefix);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_3_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_4_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Color);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Ignore);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_ResolveConnector_Connector);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_3_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_3_String);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Description);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Print_ScreenColor);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_2_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_4_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Description);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_2_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_4_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_4_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_3_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_String);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariableDefault__Map_Skeleton_Tree_Bone_Tree);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariableDefault__Map_Skeleton_Tree_Current_Pelvis);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Parent);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Search_for);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_SpawnControl_Parent);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Description);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariableDefault__Control_Stack_at_Position_the_null);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_5_String);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariableDefault__Control_Stack_at_Position_the_control);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_4_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_Print_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_2_String);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_ResolveConnector_Connector);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_1_1_2_Values_0);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_5_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_Values_0);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_Values_1);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_Values_0);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_Values_1);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_Values_0);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_Values_1);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_Values_0);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_Values_1);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Equals_2_1_B);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Equals_2_B);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_CollectionNameSearchArray_PartialName);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_Values_1);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_Values_0);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_5_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_1_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_2_Values_0);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_2_Values_1);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_1_1_Values_0);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_3_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_B);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Set_Module_Metadata_3_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_1_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_Replace_New);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Concat_1_1_B);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_3_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_Values_0);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_1_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_Values_0);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_SetMetadataTag_Tag);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_Values_1);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_5_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_4_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_3_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Concat_2_B);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control_Suffix);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_1_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_DISPATCH_RigDispatch_GetMetadata_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Null_Suffix);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_5_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_7_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_4_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_1_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_4_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_IsNearlyZero_Tolerance);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariableDefault__Map_Skeleton_Tree_Current_Dist);
	URigVMNativized::CollectObjectReference(OutDependencies, Debug_Item_DebugTransformMutableItemSpace_DebugDrawSettings);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_Print_ScreenDuration);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariableDefault__Map_Skeleton_Tree_Depth);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_3_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_4_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_3_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Equals_B);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariableDefault__ColorizeControls_position);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__FunctionLibrary___ColorizeControls_VariableNode_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_MathFloatGreater_B);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_MathFloatIsNearlyZero_Tolerance);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Equals_1_B);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Print_ScreenDuration);
	URigVMNativized::CollectObjectReference(OutDependencies, Parent_Set_Transform_Weight);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_SpawnControl_OffsetSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_1_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariableDefault__Generate_Biped_Skeleton_Data_SkeletonFound);
	URigVMNativized::CollectObjectReference(OutDependencies, Parent_ProjectTransformToNewParent_bChildInitial);
	URigVMNativized::CollectObjectReference(OutDependencies, Debug_Item_DebugTransformMutableItemSpace_Mode);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_1_1_1_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Parent_Set_Transform_Space);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_VariableNode_1_1_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_VariableNode_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_VariableNode_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_VariableNode_1_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_1_1_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_NameSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_TypeToSearch);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_CollectionNameSearchArray_TypeToSearch);
	URigVMNativized::CollectObjectReference(OutDependencies, Parent_Set_Transform_bInitial);
}

void FRootVM_WorkMemory::GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const
{
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Secondary_Settings);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Settings);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_GetTransform_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_GetTransform_2_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Parent_ProjectTransformToNewParent_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Debug_Item_GetTransform_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_GetTransform_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_GetTransform_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Global_Position);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Extra_Transform__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Make_Relative_Local);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_GetTransform_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_SetShapeTransform_Transform__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_GetTransform_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_GetTransform_2_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Set_Transform_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_ProjectTransformToNewParent_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Socket_at_Metadata_Entry_Extra_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_GetTransform_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_GetTransform_2_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_GetTransform_2_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_GetTransform_2_1_1_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_GetShapeTransform_Transform);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Get_BBox_of_Skeleton_Box);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_Return_Box);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Box);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_Multiply_1_Multiply_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_Multiply_1_Multiply_1_B);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Get_BBox_of_Skeleton_Final_Position);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_Multiply_1_Multiply_1_1_B);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_Multiply_1_Multiply_1_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_B);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_Multiply_1_Multiply_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_RigVMFunction_MathBoxFromArray_1_Size);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_RigVMFunction_MathBoxFromArray_1_Center);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_If_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_2_A__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_RigVMFunction_MathBoxFromArray_1_Minimum);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_RigVMFunction_MathBoxFromArray_1_Maximum);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_Return_Final_Position);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Center);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Size);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_6_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Maximum);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Minimum);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_Not_Equals_A);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_Entry_Offset);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_1_B__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Entry_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_1_A__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_2_B__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_1_1_2_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Parent_Set_Transform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Parent_ProjectTransformToNewParent_CachedNewParent);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Parent_ProjectTransformToNewParent_CachedOldParent);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Parent_ProjectTransformToNewParent_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Parent_Entry_New_Parent);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_ColorizeControls_1_RightColor);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_ColorizeControls_1_LeftColor);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Return_Bottom_Null);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_ColorizeControls_1_CenterColor);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_FindItemsWithMetadataTag_3_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_FindItemsWithMetadataTag_2_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Bone);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_New_Socket);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Return_Null);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_4_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_CollectionChildrenArray_3_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_4_Item);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__Map_Skeleton_Tree_Bone_Tree);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__Map_Skeleton_Tree_Lengths);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_CollectionChildrenArray_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_1_1_1_1_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Socket_at_Metadata_Entry_Color);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_HierarchyGetParentsItemArray_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_1_1_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_GetTransform_2_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_Child__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_1_1_1_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_1_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_SpawnControl_Item);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Return_Pelvis);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_2_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_Parents);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Item);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_CollectionNameSearchArray_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_HierarchyAddNull_1_Item);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_2_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_SpawnControl_1_Item);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_1_Parent__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_SetControlColor_1_CachedControlIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_GetTransform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_ProjectTransformToNewParent_CachedOldParent);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_2_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Control);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_CachedParents);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_HierarchyGetParentsItemArray_Parents);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_2_Item);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_DISPATCH_RigDispatch_GetMetadata_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Entry_Ignore);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_1_2_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_ItemExists_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_SetMetadataTag_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_ProjectTransformToNewParent_CachedNewParent);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_1_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Item_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_GetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_2_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_Parent__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Null);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Set_Transform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_GetTransform_2_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Bottom_Null);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_New_Socket);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Secondary);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_GetTransform_2_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_HierarchyGetParentsItemArray_CachedParents);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Null);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_GetTransform_2_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_3_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_ArrayDifference_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Bottom_Null);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Entry_RightColor);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Entry_LeftColor);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Null);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_CollectionChildrenArray_2_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Connect_Bone_to_Root_Controls_ResolveConnector_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_4_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_GetTransformItemArray_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_DISPATCH_RigDispatch_GetMetadata_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_CollectionNameSearchArray_1_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Socket_at_Metadata_HierarchyAddSocket_1_Item);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Socket_at_Metadata_Return_Bone);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Socket_at_Metadata_Return_New_Socket);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Socket_at_Metadata_Entry_Description);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Search_for__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_ProjectTransformToNewParent_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_2_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_DISPATCH_RigVMDispatch_ArrayIterator_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Entry_Search_for);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_FindItemsWithMetadataTag_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Entry_Item);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_SetShapeTransform_CachedControlIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_GetShapeTransform_CachedControlIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_2_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_1_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_If_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_SetControlColor_1_1_CachedControlIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Set_Transform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_5_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_Entry_Controls);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Bottom_Null);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Add_Null_Above_Null);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_SetControlColor_1_1_1_CachedControlIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Secondary);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Set_Transform_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Bone);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Parent_Entry_Child);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Control);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_GetTransform_2_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Return_Secondary);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_3_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Return_Control);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_GetTransform_2_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Parent);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_GetTransform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_HierarchyGetParent_CachedParent);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_HierarchyGetParent_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_HierarchyGetParent_Parent);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_Return_Null);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_Entry_Item);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_GetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_For_Each_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_HierarchyGetParentsItemArray_CachedParents);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_HierarchyGetParentsItemArray_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_GetTransform_2_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_HierarchyGetParentsItemArray_Parents);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_ArrayIterator_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_ResolveConnector_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Get_Module_Metadata_1_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Debug_Item_GetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_Array);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Entry_ignore_ctrls);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Debug_Item_Entry_Item);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_Item__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathTransformArrayToSRT_Scales);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathTransformArrayToSRT_Rotations);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathTransformArrayToSRT_Translations);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_GetTransformItemArray_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_1_Child__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_1_Parents);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_1_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_HierarchyGetParentsItemArray_1_CachedParents);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_3_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_GetTransformItemArray_1_Transforms);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_GetTransform_2_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_ResolveConnector_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Entry_CenterColor);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_5_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Entry_controls);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_4_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_3_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_RigVMFunction_MathTransformArrayToSRT_1_Scales);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_3_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_GetTransform_1_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_RigVMFunction_MathTransformArrayToSRT_1_Rotations);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_GetTransformItemArray_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_GetTransformItemArray_Transforms);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_RigVMFunction_MathTransformArrayToSRT_1_Translations);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_CollectionChildrenArray_2_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_GetTransformItemArray_1_Transforms);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_2_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_GetTransform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_1_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_CollectionChildrenArray_1_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Return_Item_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_Cache);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_HierarchyGetParent_CachedParent);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_Set_Transform_CachedIndex);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_HierarchyGetParent_CachedChild);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_HierarchyGetParent_Parent);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_2_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_2_1_Value__IO);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_CollectionChildrenArray_Items);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_ResolveConnector_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_4_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_2_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_1_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_2_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_1_1_1_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_2_1_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Equals_2_1_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_1_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_1_1_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_1_1_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_4_1_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_2_1_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_4_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_5_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_1_1_1_1_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_5_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Equals_2_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_1_1_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_4_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_4_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_4_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_4_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_2_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_1_1_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_4_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_1_1_1_1_1_1_1_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_1_1_1_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_4_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_2_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_RigVMFunction_ControlFlowBranch_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Concat_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_ControlFlowBranch_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_8_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_6_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_7_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_1_1_1_1_1_1_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Socket_at_Metadata_Entry_Metadata_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_A);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_3_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_7_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_1_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Concat_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Concat_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Controls_Concat_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_RigVMFunction_ControlFlowBranch_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_5_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_2_A);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_9_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_1_1_2_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_4_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_2_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_SetShapeTransform_Control);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_At_2_1_1_1_1_1_1_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_1_2_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Branch_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Branch_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_SetControlColor_1_Control);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_BranchNode_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_BranchNode_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_BranchNode_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_ArrayIterator_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Branch_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_4_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Socket_at_Metadata_RigVMFunction_ControlFlowBranch_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_4_1_1_1_1_1_1_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Socket_at_Metadata_Entry_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Contains_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Contains_2_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_ControlFlowBranch_5_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_ControlFlowBranch_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_RigVMFunction_ControlFlowBranch_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Concat_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_BranchNode_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_RigVMFunction_ControlFlowBranch_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Branch_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_2_1_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Concat_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Concat_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_1_1_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_BranchNode_2_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_4_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_RigVMFunction_ControlFlowBranch_1_1_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_2_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_4_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Branch_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Null_Suffix);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Control_Suffix);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_Concat_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_Replace_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_Replace_Name);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_Entry_Replace_Suffix);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Add_Null_Above_Entry_New_Suffix);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_RigVMFunction_ControlFlowBranch_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_For_Each_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Debug_Item_Branch_BlockToRun);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_4_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Greater_1_B);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Greater_B);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Greater_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Greater_2_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_LessEqual_B);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_GreaterEqual_1_A);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_ArraySum_Sum);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Add_Element);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Greater_1_A);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Greater_A);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__Map_Skeleton_Tree_Current_Dist);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_A);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_Entry_Global_Scale);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_Entry_Local_Scale);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Scale_Module_Controls_1_Global_Scale);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_1_B);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Num_1_1_Num);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Num_1_Num);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_For_Each_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_2_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__Map_Skeleton_Tree_Depth);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_For_Each_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Debug_Item_Entry_Scale);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_For_Each_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_2_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Num_2_Num);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_2_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_MathFloatMul_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Debug_Item_Entry_Thickness);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Add_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_DISPATCH_RigVMDispatch_ArrayIterator_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_DISPATCH_RigVMDispatch_ArrayIterator_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_ArrayIterator_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Add_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_2_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_ArrayIterator_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__ColorizeControls_isNegative);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Get_Module_Metadata_6_Value);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_2_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_ArrayIterator_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_1_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__ColorizeControls_position);
	URigVMNativized::CollectObjectReference(OutDependencies, Scale_Module_Controls_DISPATCH_RigVMDispatch_ArrayIterator_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_If_3_False);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_For_Each_1_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_DISPATCH_RigVMDispatch_ArrayIterator_Index);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_If_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_DISPATCH_RigVMDispatch_ArrayIterator_3_Count);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_Ratio);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_LessEqual_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Orient_to_World);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathBoolAnd_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Greater_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Greater_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_RigVMFunction_MathBoolAnd_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Return_isBiped);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Equals_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Equals_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_ResolveConnector_bIsConnected);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__Find_first_in_Hierarchy_bad_name);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Debug_Item_Entry_Active);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_5_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Add_Null);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Add_Bottom_Null);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Add_Secondary_Control);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Zero_Controls);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_Entry_Tag_Controls);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_MathFloatGreater_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_MathFloatEquals_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_If_1_Condition);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_2_RigVMFunction_MathBoolAnd_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_2_RigVMFunction_MathBoolAnd_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Entry_Type_to_Search);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Entry_Children);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__Find_first_in_Hierarchy_found);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_4_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_Return_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_ResolveConnector_2_bIsConnected);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_4_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Contains_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_ResolveConnector_bIsConnected);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_2_bIsConnected);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_ItemExists_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_2_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Contains_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_IsNearlyZero_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_3_bIsConnected);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_5_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_4_bIsConnected);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Detect_Scale_Not_Equals_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_Contains_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_MathBoolNot_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Find_first_in_Hierarchy_RigVMFunction_MathBoolAnd_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolOr_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Entry_X_Plane);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Entry_Y_Plane);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Entry_Z_Plane);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_Entry_Negative);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_Set_Metadata_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_2_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Socket_at_Metadata_Return_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_MathFloatLess_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_MathFloatIsNearlyZero_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, ColorizeControls_MathBoolOr_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Socket_at_Metadata_Entry_Space);
	URigVMNativized::CollectObjectReference(OutDependencies, Create_Socket_at_Metadata_Get_Module_Metadata_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_RigVMFunction_MathBoolAnd_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_RigVMFunction_MathBoolAnd_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_2_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Equals_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Return_X);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Return_Y);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Return_Z);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Return_Is_Negative);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Greater_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Less_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Greater_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Less_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Greater_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_Less_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Axis_to_Bool_RigVMFunction_MathBoolOr_3_RigVMFunction_MathBoolOr_3_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_1_1_2_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, INV_Root_DISPATCH_RigDispatch_GetMetadata_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_RigVMFunction_MathBoolAnd_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_4_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_RigVMFunction_MathBoolAnd_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Connect_Bone_to_Root_Controls_ResolveConnector_1_bIsConnected);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Greater_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_RigVMFunction_MathBoolAnd_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_1_1_1_2_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_5_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_5_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_Entry_Use_Max_Box_Size);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Get_Module_Metadata_6_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_If_3_Condition);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Equals_2_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_6_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Get_BBox_of_Skeleton_If_Condition);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_4_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_7_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_6_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_4_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Set_Module_Metadata_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Set_Module_Metadata_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_1_1_1_1_1_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Get_Module_Metadata_1_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Map_Skeleton_Tree_GreaterEqual_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_MathBoolNot_4_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_RigVMFunction_MathBoolAnd_1_1_1_1_1_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_1_1_1_1_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_MathBoolNot_3_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_1_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_MathBoolNot_5_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolNot_1_1_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Detect_Scale_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_RigVMFunction_MathBoolAnd_1_RigVMFunction_MathBoolAnd_1_Result);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_2_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Found);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_1_2_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_1_1_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_ItemExists_1_2_Exists);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_1_1_Success);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_X);
	URigVMNativized::CollectObjectReference(OutDependencies, LocalVariable__Generate_Biped_Skeleton_Data_SkeletonFound);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Y);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Z);
	URigVMNativized::CollectObjectReference(OutDependencies, RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Is_Negative);
}

bool URootVM::AreUserDefinedTypeLayoutsValid() const
{
	if (!ControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized::ValidateLayout())
	{
		return false;
	}
	if (!EControlRig_E_SkeletonData_9f63a266_Nativized_Layout::ValidateLayout())
	{
		return false;
	}
	return true;
}

const TArray<FName>& URootVM::GetEntryNames() const
{
	static const TArray<FName> StaticEntryNames = {
		FEntryName::Forwards_Solve, 
		FEntryName::Construction, 
		FEntryName::Backwards_Solve 
	};
	return StaticEntryNames;
}

void URootVM::SetExternalVariablesInstanceData(FRigVMExtendedExecuteContext& InExecuteContext, const TArray<FRigVMExternalVariable>& InExternalVariables, bool bAllowNullMemory)
{
	TMap<FName,int32> ExternalVariableLookup;
	FVariables* Variables = SetupNativizedVariables<FVariables>(InExecuteContext);
	Variables->Root_Module_Settings = &GetExternalVariableRef<FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized>(FVariableInfo::Root_Module_Settings_Name, FVariableInfo::Root_Module_Settings_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Generate_Sockets = &GetExternalVariableRef<bool>(FVariableInfo::Generate_Sockets_Name, FVariableInfo::Generate_Sockets_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Global_Control_Name = &GetExternalVariableRef<FName>(FVariableInfo::Global_Control_Name_Name, FVariableInfo::Global_Control_Name_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Root_Control_Name = &GetExternalVariableRef<FName>(FVariableInfo::Root_Control_Name_Name, FVariableInfo::Root_Control_Name_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Body_Offset_Control_Name = &GetExternalVariableRef<FName>(FVariableInfo::Body_Offset_Control_Name_Name, FVariableInfo::Body_Offset_Control_Name_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Control_Name_Prefix = &GetExternalVariableRef<FName>(FVariableInfo::Control_Name_Prefix_Name, FVariableInfo::Control_Name_Prefix_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Root_Ctrl_Settings = &GetExternalVariableRef<FRigUnit_HierarchyAddControlTransform_Settings>(FVariableInfo::Root_Ctrl_Settings_Name, FVariableInfo::Root_Ctrl_Settings_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Global_Control_Settings = &GetExternalVariableRef<FRigUnit_HierarchyAddControlTransform_Settings>(FVariableInfo::Global_Control_Settings_Name, FVariableInfo::Global_Control_Settings_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Body_Offset_Control_Settings = &GetExternalVariableRef<FRigUnit_HierarchyAddControlTransform_Settings>(FVariableInfo::Body_Offset_Control_Settings_Name, FVariableInfo::Body_Offset_Control_Settings_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Spine_Names = &GetExternalVariableRef<TArray<FName>>(FVariableInfo::Spine_Names_Name, FVariableInfo::Spine_Names_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Orient_to_World = &GetExternalVariableRef<bool>(FVariableInfo::Orient_to_World_Name, FVariableInfo::Orient_to_World_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Debug = &GetExternalVariableRef<bool>(FVariableInfo::Debug_Name, FVariableInfo::Debug_Type, InExternalVariables, ExternalVariableLookup);
	Variables->body_offset_control = &GetExternalVariableRef<FRigElementKey>(FVariableInfo::body_offset_control_Name, FVariableInfo::body_offset_control_Type, InExternalVariables, ExternalVariableLookup);
	Variables->global_control = &GetExternalVariableRef<FRigElementKey>(FVariableInfo::global_control_Name, FVariableInfo::global_control_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Root_Control_Scale = &GetExternalVariableRef<double>(FVariableInfo::Root_Control_Scale_Name, FVariableInfo::Root_Control_Scale_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Auto_Find_Skeleton = &GetExternalVariableRef<bool>(FVariableInfo::Auto_Find_Skeleton_Name, FVariableInfo::Auto_Find_Skeleton_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Override_Skeleton = &GetExternalVariableRef<EControlRig_E_SkeletonData_9f63a266_Nativized>(FVariableInfo::Override_Skeleton_Name, FVariableInfo::Override_Skeleton_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Use_Override_Skeleton = &GetExternalVariableRef<bool>(FVariableInfo::Use_Override_Skeleton_Name, FVariableInfo::Use_Override_Skeleton_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Skeleton = &GetExternalVariableRef<EControlRig_E_SkeletonData_9f63a266_Nativized>(FVariableInfo::Skeleton_Name, FVariableInfo::Skeleton_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Root_Control = &GetExternalVariableRef<FRigElementKey>(FVariableInfo::Root_Control_Name, FVariableInfo::Root_Control_Type, InExternalVariables, ExternalVariableLookup);
	Variables->Socket_Built = &GetExternalVariableRef<bool>(FVariableInfo::Socket_Built_Name, FVariableInfo::Socket_Built_Type, InExternalVariables, ExternalVariableLookup);
}

bool URootVM::InitializeInstance(FRigVMExtendedExecuteContext& InExecuteContext, bool bCopyMemory)
{
	ApplyPendingLocalizedRegistry();
	InExecuteContext.WorkMemoryStorage.InitializeFromNativeStruct(FRootVM_WorkMemory::StaticStruct());
	if (bCopyMemory)
	{
		FRootVM_WorkMemory::StaticStruct()->CopyScriptStruct(InExecuteContext.WorkMemoryStorage.GetContainerPtr(), DefaultWorkMemoryStorage.GetContainerPtr());
	}
	InExecuteContext.UpdateInstanceMemory(GetLiteralMemory());
	InExecuteContext.VMHash = GetVMHash();
	InExecuteContext.Frame->LazyBranchExecuteState.Reset();
	InExecuteContext.Frame->LazyBranchExecuteState.SetNumZeroed(168);
	// Initialize extracted callable work memory for Add_Null_Above_04af4da2_bbcd5bb5 (callsite at instruction 1052).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Add_Null_Above_04af4da2_bbcd5bb5_Work_1052.Initialize();
	// Initialize extracted callable work memory for Parent_ab59ad2c_487d523a (callsite at instruction 1329).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Parent_ab59ad2c_487d523a_Work_1329.Initialize();
	// Initialize extracted callable work memory for Generate_Biped_Skeleton_Data_c52b75c0_c7adb6a6 (callsite at instruction 1332).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Generate_Biped_Skeleton_Data_c52b75c0_c7adb6a6_Work_1332.Initialize();
	// Initialize extracted callable work memory for Control_Stack_at_Position_c073e5b5_d7bcefe2 (callsite at instruction 1334).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Control_Stack_at_Position_c073e5b5_d7bcefe2_Work_1334.Initialize();
	// Initialize extracted callable work memory for Control_Stack_at_Position_c073e5b5_d7bcefe2 (callsite at instruction 1337).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Control_Stack_at_Position_c073e5b5_d7bcefe2_Work_1337.Initialize();
	// Initialize extracted callable work memory for Control_Stack_at_Position_c073e5b5_d7bcefe2 (callsite at instruction 1340).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Control_Stack_at_Position_c073e5b5_d7bcefe2_Work_1340.Initialize();
	// Initialize extracted callable work memory for Create_Socket_at_Metadata_4a26867b_b3ac7d4d (callsite at instruction 1379).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Create_Socket_at_Metadata_4a26867b_b3ac7d4d_Work_1379.Initialize();
	// Initialize extracted callable work memory for Find_first_in_Hierarchy_4591d800_441c2cab (callsite at instruction 1392).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Find_first_in_Hierarchy_4591d800_441c2cab_Work_1392.Initialize();
	// Initialize extracted callable work memory for Get_BBox_of_Skeleton_eb935d50_eec544b7 (callsite at instruction 1445).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Get_BBox_of_Skeleton_eb935d50_eec544b7_Work_1445.Initialize();
	// Initialize extracted callable work memory for Create_Socket_at_Metadata_4a26867b_b3ac7d4d (callsite at instruction 1447).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Create_Socket_at_Metadata_4a26867b_b3ac7d4d_Work_1447.Initialize();
	// Initialize extracted callable work memory for Detect_Scale_5e4a6822_68920daf (callsite at instruction 1448).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Detect_Scale_5e4a6822_68920daf_Work_1448.Initialize();
	// Initialize extracted callable work memory for Scale_Module_Controls_08834c22_8d4cb142 (callsite at instruction 1457).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Scale_Module_Controls_08834c22_8d4cb142_Work_1457.Initialize();
	// Initialize extracted callable work memory for Axis_to_Bool_3e10aafe_0b07158e (callsite at instruction 1463).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->Axis_to_Bool_3e10aafe_0b07158e_Work_1463.Initialize();
	// Initialize extracted callable work memory for ColorizeControls_72aa1e0e_9479917d (callsite at instruction 1464).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->ColorizeControls_72aa1e0e_9479917d_Work_1464.Initialize();
	// Initialize extracted callable work memory for INV_Root_e58f43cb_92931af5 (callsite at instruction 1467).
	static_cast<FRootVM_WorkMemory*>(InExecuteContext.WorkMemoryStorage.GetContainerPtr())->INV_Root_e58f43cb_92931af5_Work_1467.Initialize();
	return true;
}
 
ERigVMExecuteResult URootVM::ExecuteVM(FRigVMExtendedExecuteContext& InExecuteContext, const FName& InEntryName)
{
	const FRigVMMemoryStorageStruct* CurrentLiteralMemoryStorage = GetMemoryByType(InExecuteContext, ERigVMMemoryType::Literal);
	const FRigVMMemoryStorageStruct* CurrentWorkMemoryStorage = GetMemoryByType(InExecuteContext, ERigVMMemoryType::Work);
	check(CurrentLiteralMemoryStorage && CurrentLiteralMemoryStorage->IsValid());
	check(CurrentWorkMemoryStorage && CurrentWorkMemoryStorage->IsValid());
	check(CurrentLiteralMemoryStorage->GetStruct() == FRootVM_LiteralMemory::StaticStruct());
	check(CurrentWorkMemoryStorage->GetStruct() == FRootVM_WorkMemory::StaticStruct());
 
 	FContext Context(InExecuteContext, GetPublicContext<FControlRigExecuteContext>(InExecuteContext, 1472, 14, InEntryName));
	Context.Literal = static_cast<const FLiteral*>(CurrentLiteralMemoryStorage->GetContainerPtr());
	Context.Work = static_cast<FWork*>(CurrentWorkMemoryStorage->GetContainerPtr());
	Context.Variables = GetNativizedVariables<FVariables>(InExecuteContext);

#if WITH_EDITOR
	TSharedPtr<TGuardValue<FRigVMDebugInfo*>> GuardStrongDebugInfo;
	const TWeakPtr<FRigVMDebugInfo>& WeakDebugInfo = Context.ExecuteContext.GetRigVMDebugInfoWeak();
	if (WeakDebugInfo.IsValid())
	{
		if (FRigVMDebugInfo* CurrentDebugInfo = WeakDebugInfo.Pin().Get())
		{
			GuardStrongDebugInfo = MakeShared<TGuardValue<FRigVMDebugInfo*>>(Context.ExecuteContext.DebugInfoStrong, CurrentDebugInfo);
			CurrentDebugInfo->BeginExecution();
		}
	}
#endif

	SetupInstructionTracking(Context.ExecuteContext, 1472, 14, InEntryName);
	StartProfiling(Context.ExecuteContext);
	(void)SetInstructionIndex(Context, INDEX_NONE);
	ERigVMExecuteResult EntryResult = InvokeEntryByName(Context, InEntryName);
	StopProfiling(Context.ExecuteContext);
	Context.PublicContext.MarkExecutionCompleted();
	return EntryResult;
}

const FName& URootVM::Resolve_PropertyPath_FRigElementKey_Name(const FRigElementKey& Value_0)
{ 
	return Resolve_PropertyPath_FRigElementKey_Name(*const_cast<FRigElementKey*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_FRigElementKey_Name(FRigElementKey& Value_0)
{ 
	FName& Value_1 = Value_0.Name;
	return Value_1;
}

const FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__0_Name(const TArray<FRigElementKey>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FRigElementKey__0_Name(*const_cast<TArray<FRigElementKey>*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__0_Name(TArray<FRigElementKey>& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0[0];
	FName& Value_2 = Value_1.Name;
	return Value_2;
}

const FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__1_Name(const TArray<FRigElementKey>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FRigElementKey__1_Name(*const_cast<TArray<FRigElementKey>*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__1_Name(TArray<FRigElementKey>& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0[1];
	FName& Value_2 = Value_1.Name;
	return Value_2;
}

const FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__2_Name(const TArray<FRigElementKey>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FRigElementKey__2_Name(*const_cast<TArray<FRigElementKey>*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__2_Name(TArray<FRigElementKey>& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0[2];
	FName& Value_2 = Value_1.Name;
	return Value_2;
}

const FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__3_Name(const TArray<FRigElementKey>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FRigElementKey__3_Name(*const_cast<TArray<FRigElementKey>*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__3_Name(TArray<FRigElementKey>& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0[3];
	FName& Value_2 = Value_1.Name;
	return Value_2;
}

const FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__4_Name(const TArray<FRigElementKey>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FRigElementKey__4_Name(*const_cast<TArray<FRigElementKey>*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__4_Name(TArray<FRigElementKey>& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0[4];
	FName& Value_2 = Value_1.Name;
	return Value_2;
}

const FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__5_Name(const TArray<FRigElementKey>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FRigElementKey__5_Name(*const_cast<TArray<FRigElementKey>*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__5_Name(TArray<FRigElementKey>& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0[5];
	FName& Value_2 = Value_1.Name;
	return Value_2;
}

const FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__6_Name(const TArray<FRigElementKey>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FRigElementKey__6_Name(*const_cast<TArray<FRigElementKey>*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__6_Name(TArray<FRigElementKey>& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0[6];
	FName& Value_2 = Value_1.Name;
	return Value_2;
}

const FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__7_Name(const TArray<FRigElementKey>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FRigElementKey__7_Name(*const_cast<TArray<FRigElementKey>*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__7_Name(TArray<FRigElementKey>& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0[7];
	FName& Value_2 = Value_1.Name;
	return Value_2;
}

const FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__8_Name(const TArray<FRigElementKey>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FRigElementKey__8_Name(*const_cast<TArray<FRigElementKey>*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__8_Name(TArray<FRigElementKey>& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0[8];
	FName& Value_2 = Value_1.Name;
	return Value_2;
}

const FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__9_Name(const TArray<FRigElementKey>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FRigElementKey__9_Name(*const_cast<TArray<FRigElementKey>*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_TArray_FRigElementKey__9_Name(TArray<FRigElementKey>& Value_0)
{ 
	FRigElementKey& Value_1 = Value_0[9];
	FName& Value_2 = Value_1.Name;
	return Value_2;
}

const FVector& URootVM::Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation(*const_cast<FTransform*>(&Value_0));
}

FVector& URootVM::Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const double& URootVM::Resolve_PropertyPath_FVector_Z(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Z(*const_cast<FVector*>(&Value_0));
}

double& URootVM::Resolve_PropertyPath_FVector_Z(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Z;
	return Value_1;
}

const double& URootVM::Resolve_PropertyPath_FTransform_Translation_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Z(*const_cast<FTransform*>(&Value_0));
}

double& URootVM::Resolve_PropertyPath_FTransform_Translation_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const double& URootVM::Resolve_PropertyPath_FVector_X(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_X(*const_cast<FVector*>(&Value_0));
}

double& URootVM::Resolve_PropertyPath_FVector_X(FVector& Value_0)
{ 
	double& Value_1 = Value_0.X;
	return Value_1;
}

const double& URootVM::Resolve_PropertyPath_FVector_Y(const FVector& Value_0)
{ 
	return Resolve_PropertyPath_FVector_Y(*const_cast<FVector*>(&Value_0));
}

double& URootVM::Resolve_PropertyPath_FVector_Y(FVector& Value_0)
{ 
	double& Value_1 = Value_0.Y;
	return Value_1;
}

const FVector& URootVM::Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D(*const_cast<FTransform*>(&Value_0));
}

FVector& URootVM::Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	return Value_1;
}

const double& URootVM::Resolve_PropertyPath_FTransform_Translation_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_X(*const_cast<FTransform*>(&Value_0));
}

double& URootVM::Resolve_PropertyPath_FTransform_Translation_X(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& URootVM::Resolve_PropertyPath_FTransform_Translation_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Translation_Y(*const_cast<FTransform*>(&Value_0));
}

double& URootVM::Resolve_PropertyPath_FTransform_Translation_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformTranslationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Translation"));
	check(TransformTranslationProperty);
	FVector& Value_1 = *TransformTranslationProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const FQuat& URootVM::Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Rotation(*const_cast<FTransform*>(&Value_0));
}

FQuat& URootVM::Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0)
{ 
	static const FProperty* TransformRotationProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Rotation"));
	check(TransformRotationProperty);
	FQuat& Value_1 = *TransformRotationProperty->ContainerPtrToValuePtr<FQuat>(&Value_0);
	return Value_1;
}

const double& URootVM::Resolve_PropertyPath_FTransform_Scale3D_X(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_X(*const_cast<FTransform*>(&Value_0));
}

double& URootVM::Resolve_PropertyPath_FTransform_Scale3D_X(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.X;
	return Value_2;
}

const double& URootVM::Resolve_PropertyPath_FTransform_Scale3D_Y(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Y(*const_cast<FTransform*>(&Value_0));
}

double& URootVM::Resolve_PropertyPath_FTransform_Scale3D_Y(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Y;
	return Value_2;
}

const double& URootVM::Resolve_PropertyPath_FTransform_Scale3D_Z(const FTransform& Value_0)
{ 
	return Resolve_PropertyPath_FTransform_Scale3D_Z(*const_cast<FTransform*>(&Value_0));
}

double& URootVM::Resolve_PropertyPath_FTransform_Scale3D_Z(FTransform& Value_0)
{ 
	static const FProperty* TransformScaleProperty = TBaseStructure<FTransform>::Get()->FindPropertyByName(TEXT("Scale3D"));
	check(TransformScaleProperty);
	FVector& Value_1 = *TransformScaleProperty->ContainerPtrToValuePtr<FVector>(&Value_0);
	double& Value_2 = Value_1.Z;
	return Value_2;
}

const FName& URootVM::Resolve_PropertyPath_TArray_FName__0(const TArray<FName>& Value_0)
{ 
	return Resolve_PropertyPath_TArray_FName__0(*const_cast<TArray<FName>*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_TArray_FName__0(TArray<FName>& Value_0)
{ 
	FName& Value_1 = Value_0[0];
	return Value_1;
}

const FLinearColor& URootVM::Resolve_PropertyPath_FRootModuleSettings_CenterColor_9_451815E74D067531F58F1481A1F1093A(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	return Resolve_PropertyPath_FRootModuleSettings_CenterColor_9_451815E74D067531F58F1481A1F1093A(*const_cast<FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized*>(&Value_0));
}

FLinearColor& URootVM::Resolve_PropertyPath_FRootModuleSettings_CenterColor_9_451815E74D067531F58F1481A1F1093A(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	FLinearColor& Value_1 = Value_0.CenterColor_9_451815E74D067531F58F1481A1F1093A;
	return Value_1;
}

const FLinearColor& URootVM::Resolve_PropertyPath_FRootModuleSettings_LeftColor_3_60E0FC7C4964D6B4715715982DE2A283(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	return Resolve_PropertyPath_FRootModuleSettings_LeftColor_3_60E0FC7C4964D6B4715715982DE2A283(*const_cast<FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized*>(&Value_0));
}

FLinearColor& URootVM::Resolve_PropertyPath_FRootModuleSettings_LeftColor_3_60E0FC7C4964D6B4715715982DE2A283(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	FLinearColor& Value_1 = Value_0.LeftColor_3_60E0FC7C4964D6B4715715982DE2A283;
	return Value_1;
}

const FLinearColor& URootVM::Resolve_PropertyPath_FRootModuleSettings_RightColor_5_67D706DE4B2A6BE69062AC809AB67FC7(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	return Resolve_PropertyPath_FRootModuleSettings_RightColor_5_67D706DE4B2A6BE69062AC809AB67FC7(*const_cast<FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized*>(&Value_0));
}

FLinearColor& URootVM::Resolve_PropertyPath_FRootModuleSettings_RightColor_5_67D706DE4B2A6BE69062AC809AB67FC7(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	FLinearColor& Value_1 = Value_0.RightColor_5_67D706DE4B2A6BE69062AC809AB67FC7;
	return Value_1;
}

const double& URootVM::Resolve_PropertyPath_FRootModuleSettings_ControlSize_12_1266EFC440EAC0A0D120DC82EC6819EA(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	return Resolve_PropertyPath_FRootModuleSettings_ControlSize_12_1266EFC440EAC0A0D120DC82EC6819EA(*const_cast<FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized*>(&Value_0));
}

double& URootVM::Resolve_PropertyPath_FRootModuleSettings_ControlSize_12_1266EFC440EAC0A0D120DC82EC6819EA(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	double& Value_1 = Value_0.ControlSize_12_1266EFC440EAC0A0D120DC82EC6819EA;
	return Value_1;
}

const FName& URootVM::Resolve_PropertyPath_FRootModuleSettings_Prefix_20_9FB234E04294BF8728C826BB7A5A144F(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	return Resolve_PropertyPath_FRootModuleSettings_Prefix_20_9FB234E04294BF8728C826BB7A5A144F(*const_cast<FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_FRootModuleSettings_Prefix_20_9FB234E04294BF8728C826BB7A5A144F(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	FName& Value_1 = Value_0.Prefix_20_9FB234E04294BF8728C826BB7A5A144F;
	return Value_1;
}

const FName& URootVM::Resolve_PropertyPath_FRootModuleSettings_ControlSuffix_38_22656303422ECA15BCBD2B9A8541606C(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	return Resolve_PropertyPath_FRootModuleSettings_ControlSuffix_38_22656303422ECA15BCBD2B9A8541606C(*const_cast<FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_FRootModuleSettings_ControlSuffix_38_22656303422ECA15BCBD2B9A8541606C(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	FName& Value_1 = Value_0.ControlSuffix_38_22656303422ECA15BCBD2B9A8541606C;
	return Value_1;
}

const FName& URootVM::Resolve_PropertyPath_FRootModuleSettings_LeftSideSuffix_23_F8BB44E641ACB29C10E9F987EFD35CD4(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	return Resolve_PropertyPath_FRootModuleSettings_LeftSideSuffix_23_F8BB44E641ACB29C10E9F987EFD35CD4(*const_cast<FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_FRootModuleSettings_LeftSideSuffix_23_F8BB44E641ACB29C10E9F987EFD35CD4(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	FName& Value_1 = Value_0.LeftSideSuffix_23_F8BB44E641ACB29C10E9F987EFD35CD4;
	return Value_1;
}

const FName& URootVM::Resolve_PropertyPath_FRootModuleSettings_RightSideSuffix_24_BE663DAD44EDF30D2B2A25A7CA2C2175(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	return Resolve_PropertyPath_FRootModuleSettings_RightSideSuffix_24_BE663DAD44EDF30D2B2A25A7CA2C2175(*const_cast<FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized*>(&Value_0));
}

FName& URootVM::Resolve_PropertyPath_FRootModuleSettings_RightSideSuffix_24_BE663DAD44EDF30D2B2A25A7CA2C2175(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	FName& Value_1 = Value_0.RightSideSuffix_24_BE663DAD44EDF30D2B2A25A7CA2C2175;
	return Value_1;
}

const FVector& URootVM::Resolve_PropertyPath_FRootModuleSettings_LeftAxis_52_E98ECC694A393A4B61254D90307E93E4(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	return Resolve_PropertyPath_FRootModuleSettings_LeftAxis_52_E98ECC694A393A4B61254D90307E93E4(*const_cast<FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized*>(&Value_0));
}

FVector& URootVM::Resolve_PropertyPath_FRootModuleSettings_LeftAxis_52_E98ECC694A393A4B61254D90307E93E4(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0)
{ 
	FVector& Value_1 = Value_0.LeftAxis_52_E98ECC694A393A4B61254D90307E93E4;
	return Value_1;
}

ERigVMExecuteResult URootVM::RunBlock_0136_True(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1352); // Run Instructions
	if (const ERigVMExecuteResult Result = RunBlock_0166_RunInstructions(Context); Result != ERigVMExecuteResult::Succeeded) return Result;

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0137_False(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1353); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_ControlSize_12_1266EFC440EAC0A0D120DC82EC6819EA(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_If_3_False);

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0138_True(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1376); // Execute
	if (!Invoke_RigDispatch_GetModuleMetadata_033(Context,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		Context.Literal->Control_Stack_at_Position_SpawnControl_Parent,
		Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_Module_Metadata_1_Value,
		Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_Module_Metadata_1_Found
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1377); // Copy
	Copy(Resolve_PropertyPath_FRigElementKey_Name(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_Module_Metadata_1_Value), Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_A);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1378); // Execute
	FRigVMFunction_NameConcat::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_A, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_B, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_Result);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1379); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1379(Context);
		FRigUnit_Create_Socket_at_Metadata_4a26867b_b3ac7d4d::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_Result, Context.Literal->Map_Skeleton_Tree_Print_ScreenColor, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Description, Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_Name, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_New_Socket, Context.Literal->Debug_Item_DebugTransformMutableItemSpace_WorldOffset, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Found, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Bone, Context.Literal->Control_Stack_at_Position_SpawnControl_OffsetSpace, Context.Work->Create_Socket_at_Metadata_4a26867b_b3ac7d4d_Work_1379);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1380); // Copy
	Copy(Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, *Context.Variables->Socket_Built);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1381); // Execute
	FRigVMFunction_MathBoolNot::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Found, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_MathBoolNot_4_Result);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1382); // Zero
	Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_7_BlockToRun = NAME_None;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1383); // Execute
	while(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_7_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
		FRigVMFunction_ControlFlowBranch::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_MathBoolNot_4_Result, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_7_BlockToRun);

		RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1384); // Jump to Branch
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_7_BlockToRun == FBlockName::True)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0141_True(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_7_BlockToRun == FBlockName::False)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0142_False(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1426); // Execute
	FRigVMFunction_MathBoolNot::StaticExecute(Context.PublicContext, *Context.Variables->Socket_Built, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_MathBoolNot_5_Result);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1427); // Zero
	Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_9_BlockToRun = NAME_None;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1428); // Execute
	while(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_9_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
		FRigVMFunction_ControlFlowBranch::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_MathBoolNot_5_Result, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_9_BlockToRun);

		RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1429); // Jump to Branch
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_9_BlockToRun == FBlockName::True)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0154_True(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_9_BlockToRun == FBlockName::False)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0155_False(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1443); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0139_False(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1444); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0141_True(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1385); // Zero
	Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun = NAME_None;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1386); // Execute
	while(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
		if (!Invoke_RigVMDispatch_ArrayIterator_018(Context,
			*Context.Variables->Spine_Names,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_Element,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_Index,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_Count,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_Ratio,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun
		)) return ERigVMExecuteResult::Failed;

		RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1387); // Jump to Branch
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_BlockToRun == FBlockName::ExecuteContext)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0144_ExecuteContext(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1408); // Execute
	FRigVMFunction_MathBoolNot::StaticExecute(Context.PublicContext, *Context.Variables->Socket_Built, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_MathBoolNot_3_Result);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1409); // Zero
	Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_6_BlockToRun = NAME_None;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1410); // Execute
	while(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_6_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
		FRigVMFunction_ControlFlowBranch::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_MathBoolNot_3_Result, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_6_BlockToRun);

		RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1411); // Jump to Branch
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_6_BlockToRun == FBlockName::True)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0149_True(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_6_BlockToRun == FBlockName::False)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0150_False(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1424); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0142_False(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1425); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0144_ExecuteContext(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1388); // Begin Block
	BeginLoopSlice(Context, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_Count, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_Index);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1389); // Run Instructions
	if (const ERigVMExecuteResult Result = RunBlock_0167_RunInstructions(Context); Result != ERigVMExecuteResult::Succeeded) return Result;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1390); // Copy
	Copy(Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Search_for, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Search_for__IO);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1391); // Copy
	Copy(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_DISPATCH_RigVMDispatch_ArrayIterator_2_Element, Resolve_PropertyPath_TArray_FName__0(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Search_for__IO));

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1392); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1392(Context);
		FRigUnit_Find_first_in_Hierarchy_4591d800_441c2cab::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_2_Result, Context.Literal->Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_TypeToSearch, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Item_Found, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Search_for__IO, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Ignore, Context.Work->Find_first_in_Hierarchy_4591d800_441c2cab_Work_1392);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1393); // Run Instructions
	if (const ERigVMExecuteResult Result = RunBlock_0167_RunInstructions(Context); Result != ERigVMExecuteResult::Succeeded) return Result;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1394); // Execute
	FRigUnit_ItemExists::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Item_Found, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ItemExists_1_Exists, GetOperandSlice(Context, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ItemExists_1_CachedIndex));

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1395); // Zero
	Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_5_BlockToRun = NAME_None;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1396); // Execute
	while(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_5_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
		FRigVMFunction_ControlFlowBranch::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ItemExists_1_Exists, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_5_BlockToRun);

		RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1397); // Jump to Branch
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_5_BlockToRun == FBlockName::True)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0146_True(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_5_BlockToRun == FBlockName::False)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0147_False(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1406); // End Block
	EndLoopSlice(Context);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1407); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0146_True(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1398); // Run Instructions
	if (const ERigVMExecuteResult Result = RunBlock_0167_RunInstructions(Context); Result != ERigVMExecuteResult::Succeeded) return Result;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1399); // Run Instructions
	if (const ERigVMExecuteResult Result = RunBlock_0167_RunInstructions(Context); Result != ERigVMExecuteResult::Succeeded) return Result;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1400); // Copy
	Copy(Resolve_PropertyPath_FRigElementKey_Name(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Item_Found), Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_2_A);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1401); // Execute
	FRigVMFunction_NameConcat::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_2_A, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_B, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_2_Result);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1402); // Execute
	FRigUnit_HierarchyAddSocket::StaticExecute(Context.PublicContext, Context.Literal->Debug_Item_DebugTransformMutableItemSpace_WorldOffset, Context.Literal->Control_Stack_at_Position_SpawnControl_OffsetSpace, Context.Literal->Map_Skeleton_Tree_Print_ScreenColor, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Description, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Item_Found, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_2_Result, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_2_Item);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1403); // Copy
	Copy(Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, *Context.Variables->Socket_Built);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1404); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0147_False(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1405); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0149_True(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1412); // Execute
	FRigUnit_ResolveConnector::StaticExecute(Context.PublicContext, Context.Literal->Map_Skeleton_Tree_ResolveConnector_Connector, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_3_Result, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_3_bIsConnected);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1413); // Execute
	FRigUnit_CollectionChildrenArray::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_3_Result, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Literal->Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_TypeToSearch, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_CollectionChildrenArray_2_Items);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1414); // Zero
	Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_BlockToRun = NAME_None;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1415); // Execute
	while(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
		if (!Invoke_RigVMDispatch_ArrayIterator_016(Context,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_CollectionChildrenArray_2_Items,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Element,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Index,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Count,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Ratio,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_BlockToRun
		)) return ERigVMExecuteResult::Failed;

		RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1416); // Jump to Branch
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_BlockToRun == FBlockName::ExecuteContext)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0152_ExecuteContext(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1422); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0150_False(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1423); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0152_ExecuteContext(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1417); // Begin Block
	BeginLoopSlice(Context, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Count, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Index);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1418); // Execute
	FRigUnit_HierarchyAddSocket::StaticExecute(Context.PublicContext, Context.Literal->Debug_Item_DebugTransformMutableItemSpace_WorldOffset, Context.Literal->Control_Stack_at_Position_SpawnControl_OffsetSpace, Context.Literal->Map_Skeleton_Tree_Print_ScreenColor, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Description, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_1_Element, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Name, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Item);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1419); // Copy
	Copy(Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, *Context.Variables->Socket_Built);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1420); // End Block
	EndLoopSlice(Context);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1421); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0154_True(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1430); // Execute
	FRigUnit_ResolveConnector::StaticExecute(Context.PublicContext, Context.Literal->Map_Skeleton_Tree_ResolveConnector_Connector, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_4_Result, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_4_bIsConnected);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1431); // Execute
	FRigUnit_CollectionChildrenArray::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_1_4_Result, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Literal->Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_TypeToSearch, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_CollectionChildrenArray_3_Items);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1432); // Zero
	Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_BlockToRun = NAME_None;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1433); // Execute
	while(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
		if (!Invoke_RigVMDispatch_ArrayIterator_016(Context,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_CollectionChildrenArray_3_Items,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Element,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Index,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Count,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Ratio,
			Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_BlockToRun
		)) return ERigVMExecuteResult::Failed;

		RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1434); // Jump to Branch
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_BlockToRun == FBlockName::ExecuteContext)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0157_ExecuteContext(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1441); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0155_False(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1442); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0157_ExecuteContext(
	FContext& Context
) { 
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1435); // Begin Block
	BeginLoopSlice(Context, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Count, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Index);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1436); // Copy
	Copy(Resolve_PropertyPath_FRigElementKey_Name(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Element), Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_A);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1437); // Execute
	FRigVMFunction_NameConcat::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_A, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_B, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_Result);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1438); // Execute
	FRigUnit_HierarchyAddSocket::StaticExecute(Context.PublicContext, Context.Literal->Debug_Item_DebugTransformMutableItemSpace_WorldOffset, Context.Literal->Control_Stack_at_Position_SpawnControl_OffsetSpace, Context.Literal->Map_Skeleton_Tree_Print_ScreenColor, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Description, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_For_Each_Element, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_Result, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_4_Item);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1439); // End Block
	EndLoopSlice(Context);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1440); // Jump Backward
	// Jump Backward: Nothing to do here

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0166_RunInstructions(
	FContext& Context
) { 
	if (!Context.ExecuteContext.Frame->LazyBranchExecuteState[166].RequiresExecute(Context.ExecuteContext.GetSliceHash(), Context.ExecuteContext.GetHashForLazyBranch()))
	{ 
		return ERigVMExecuteResult::Succeeded;
	}
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1470); // Execute
	if (!Invoke_RigDispatch_GetModuleMetadata_034(Context,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		Context.Literal->Parent_Set_Transform_Weight,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Get_Module_Metadata_6_Value,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Get_Module_Metadata_6_Found
	)) return ERigVMExecuteResult::Failed;

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::RunBlock_0167_RunInstructions(
	FContext& Context
) { 
	if (!Context.ExecuteContext.Frame->LazyBranchExecuteState[167].RequiresExecute(Context.ExecuteContext.GetSliceHash(), Context.ExecuteContext.GetHashForLazyBranch()))
	{ 
		return ERigVMExecuteResult::Succeeded;
	}
	FRigVMNativizedCallstackGuard CallstackGuard(Context);
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1471); // Execute
	FRigUnit_ResolveConnector::StaticExecute(Context.PublicContext, Context.Literal->Map_Skeleton_Tree_ResolveConnector_Connector, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_2_Result, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_ResolveConnector_2_bIsConnected);

	return ERigVMExecuteResult::Succeeded;
}

ERigVMExecuteResult URootVM::ExecuteEntry_Forwards_Solve(FContext& Context)
{ 
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1327); // Execute
	FRigUnit_BeginExecution::StaticExecute(Context.PublicContext);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1328); // Execute
	FRigUnit_ResolveConnector::StaticExecute(Context.PublicContext, Context.Literal->Map_Skeleton_Tree_ResolveConnector_Connector, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Work->Connect_Bone_to_Root_Controls_ResolveConnector_1_Result, Context.Work->Connect_Bone_to_Root_Controls_ResolveConnector_1_bIsConnected);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1329); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1329(Context);
		FRigUnit_Parent_ab59ad2c_487d523a::StaticExecute(Context.PublicContext, Context.Work->Connect_Bone_to_Root_Controls_ResolveConnector_1_Result, *Context.Variables->body_offset_control, Context.Work->Parent_ab59ad2c_487d523a_Work_1329);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1330); // Exit
	return ERigVMExecuteResult::Succeeded;

}

ERigVMExecuteResult URootVM::ExecuteEntry_Construction(FContext& Context)
{ 
	// {"BlockIndex":136,"LazyValueName":"True_1354_1","NativeType":"float","Operand":{"Direction":"Input","NativeType":"float","Property":1178,"Type":"Work"}}
	static const FProperty* Lazy_True_1354_1_Property = FLazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FLazyProperties, True_1354_1));
	TRigVMNativizedLazyValue<float> Lazy_True_1354_1(Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Get_Module_Metadata_6_Value, Lazy_True_1354_1_Property, 136, [&]()
	{ 
		return RunBlock_0136_True(Context);
	});

	// {"BlockIndex":137,"LazyValueName":"False_1354_2","NativeType":"float","Operand":{"Direction":"Input","NativeType":"float","Property":1180,"Type":"Work"}}
	static const FProperty* Lazy_False_1354_2_Property = FLazyProperties::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FLazyProperties, False_1354_2));
	TRigVMNativizedLazyValue<float> Lazy_False_1354_2(Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_If_3_False, Lazy_False_1354_2_Property, 137, [&]()
	{ 
		return RunBlock_0137_False(Context);
	});

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1331); // Execute
	FRigUnit_PrepareForExecution::StaticExecute(Context.PublicContext);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1332); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1332(Context);
		FRigUnit_Generate_Biped_Skeleton_Data_c52b75c0_c7adb6a6::StaticExecute(Context.PublicContext, *Context.Variables->Override_Skeleton, *Context.Variables->Use_Override_Skeleton, *Context.Variables->Skeleton, Context.Work->Generate_Biped_Skeleton_Data_c52b75c0_c7adb6a6_Work_1332);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1333); // Execute
	FRigVMFunction_NameConcat::StaticExecute(Context.PublicContext, *Context.Variables->Control_Name_Prefix, *Context.Variables->Global_Control_Name, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Concat_Result);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1334); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1334(Context);
		FRigUnit_Control_Stack_at_Position_c073e5b5_d7bcefe2::StaticExecute(Context.PublicContext, Context.Literal->Debug_Item_DebugTransformMutableItemSpace_WorldOffset, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Parent, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Concat_Result, *Context.Variables->Global_Control_Settings, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Null, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Bottom_Null, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control_Suffix, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Null_Suffix, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Work->Control_Stack_at_Position_c073e5b5_d7bcefe2_Work_1334);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1335); // Copy
	Copy(Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control, *Context.Variables->global_control);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1336); // Execute
	FRigVMFunction_NameConcat::StaticExecute(Context.PublicContext, *Context.Variables->Control_Name_Prefix, *Context.Variables->Root_Control_Name, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Concat_1_Result);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1337); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1337(Context);
		FRigUnit_Control_Stack_at_Position_c073e5b5_d7bcefe2::StaticExecute(Context.PublicContext, Context.Literal->Debug_Item_DebugTransformMutableItemSpace_WorldOffset, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Concat_1_Result, *Context.Variables->Root_Ctrl_Settings, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Control, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Null, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Secondary, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Bottom_Null, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control_Suffix, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Null_Suffix, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Work->Control_Stack_at_Position_c073e5b5_d7bcefe2_Work_1337);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1338); // Copy
	Copy(Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_3_Control, *Context.Variables->Root_Control);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1339); // Execute
	FRigVMFunction_NameConcat::StaticExecute(Context.PublicContext, *Context.Variables->Control_Name_Prefix, *Context.Variables->Body_Offset_Control_Name, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Concat_2_Result);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1340); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1340(Context);
		FRigUnit_Control_Stack_at_Position_c073e5b5_d7bcefe2::StaticExecute(Context.PublicContext, Context.Literal->Debug_Item_DebugTransformMutableItemSpace_WorldOffset, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Concat_2_Result, *Context.Variables->Body_Offset_Control_Settings, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->Parent_Set_Transform_bInitial, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Control, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Null, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Secondary, Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Bottom_Null, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control_Suffix, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Null_Suffix, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Work->Control_Stack_at_Position_c073e5b5_d7bcefe2_Work_1340);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1341); // Copy
	Copy(Context.Work->RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_1_2_Control, *Context.Variables->body_offset_control);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1342); // Execute
	FRigVMFunction_Sequence::StaticExecute(Context.PublicContext);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1343); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_CenterColor_9_451815E74D067531F58F1481A1F1093A(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_5_Value);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1344); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_009(Context,
		Context.Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_5_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_5_Value,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_5_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1345); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_LeftColor_3_60E0FC7C4964D6B4715715982DE2A283(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_Value);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1346); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_009(Context,
		Context.Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_Value,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1347); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_RightColor_5_67D706DE4B2A6BE69062AC809AB67FC7(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_1_2_Value);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1348); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_009(Context,
		Context.Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_1_2_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_1_2_Value,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_1_2_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1349); // Run Instructions
	if (const ERigVMExecuteResult Result = RunBlock_0166_RunInstructions(Context); Result != ERigVMExecuteResult::Succeeded) return Result;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1350); // Copy
	Copy(Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Get_Module_Metadata_6_Found, Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_If_3_Condition);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1351); // Jump Forward
	// Jump Forward: Nothing to do here

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1354); // Execute
	if (!Invoke_RigVMDispatch_If_032(Context,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_If_3_Condition,
		Lazy_True_1354_1,
		Lazy_False_1354_2,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_If_3_Result
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1355); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_005(Context,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_If_3_Result,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_6_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1356); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_Prefix_20_9FB234E04294BF8728C826BB7A5A144F(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_4_Value);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1357); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_010(Context,
		Context.Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_4_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_4_Value,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_4_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1358); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_ControlSuffix_38_22656303422ECA15BCBD2B9A8541606C(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_7_Value);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1359); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_010(Context,
		Context.Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_7_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_7_Value,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_7_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1360); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_LeftSideSuffix_23_F8BB44E641ACB29C10E9F987EFD35CD4(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_3_Value);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1361); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_010(Context,
		Context.Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_3_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_3_Value,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_3_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1362); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_RightSideSuffix_24_BE663DAD44EDF30D2B2A25A7CA2C2175(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_1_2_Value);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1363); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_010(Context,
		Context.Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_1_2_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_1_2_Value,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_1_2_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1364); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_LeftAxis_52_E98ECC694A393A4B61254D90307E93E4(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_6_Value);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1365); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_006(Context,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_2_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_6_Value,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_6_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1366); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_008(Context,
		Context.Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_5_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		*Context.Variables->Debug,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_5_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1367); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_004(Context,
		Context.Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_4_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		*Context.Variables->global_control,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_4_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1368); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_004(Context,
		Context.Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_1_2_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		*Context.Variables->body_offset_control,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_1_2_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1369); // Execute
	FRigUnit_ResolveConnector::StaticExecute(Context.PublicContext, Context.Literal->Map_Skeleton_Tree_ResolveConnector_Connector, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_ResolveConnector_2_Result, Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_ResolveConnector_2_bIsConnected);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1370); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_004(Context,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_3_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_ResolveConnector_2_Result,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Set_Module_Metadata_2_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1371); // Execute
	if (!Invoke_RigDispatch_SetModuleMetadata_004(Context,
		Context.Literal->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Set_Module_Metadata_3_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace,
		*Context.Variables->Root_Control,
		Context.Work->RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Set_Module_Metadata_3_Success
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1372); // Execute
	FRigVMFunction_Sequence::StaticExecute(Context.PublicContext);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1373); // Zero
	Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_8_BlockToRun = NAME_None;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1374); // Execute
	while(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_8_BlockToRun != FRigVMStruct::ControlFlowCompletedName)
	{
		FRigVMFunction_ControlFlowBranch::StaticExecute(Context.PublicContext, *Context.Variables->Generate_Sockets, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_8_BlockToRun);

		RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1375); // Jump to Branch
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_8_BlockToRun == FBlockName::True)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0138_True(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
		if(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_RigVMFunction_ControlFlowBranch_8_BlockToRun == FBlockName::False)
		{ 
			if (const ERigVMExecuteResult Result = RunBlock_0139_False(Context); Result != ERigVMExecuteResult::Succeeded) return Result;
		}
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1445); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1445(Context);
		FRigUnit_Get_BBox_of_Skeleton_eb935d50_eec544b7::StaticExecute(Context.PublicContext, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_BBox_of_Skeleton_Offset, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_BBox_of_Skeleton_Final_Position, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_BBox_of_Skeleton_Box, Context.Literal->LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value, Context.Work->Get_BBox_of_Skeleton_eb935d50_eec544b7_Work_1445);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1446); // Copy
	Copy(Resolve_PropertyPath_FVector_Z(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Get_BBox_of_Skeleton_Final_Position), Resolve_PropertyPath_FTransform_Translation_Z(Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Extra_Transform__IO));

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1447); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1447(Context);
		FRigUnit_Create_Socket_at_Metadata_4a26867b_b3ac7d4d::StaticExecute(Context.PublicContext, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Name, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Color, Context.Literal->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Description, Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_3_Name, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_New_Socket, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Extra_Transform__IO, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Found, Context.Work->RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Bone, Context.Literal->Parent_Set_Transform_Space, Context.Work->Create_Socket_at_Metadata_4a26867b_b3ac7d4d_Work_1447);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1448); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1448(Context);
		FRigUnit_Detect_Scale_5e4a6822_68920daf::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Detect_Scale_Result, Context.Work->Detect_Scale_5e4a6822_68920daf_Work_1448);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1449); // Execute
	FRigUnit_FindItemsWithMetadataTag::StaticExecute(Context.PublicContext, Context.Literal->Control_Stack_at_Position_SetMetadataTag_Tag, Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_FindItemsWithMetadataTag_2_Items);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1450); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_ControlSize_12_1266EFC440EAC0A0D120DC82EC6819EA(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_A);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1451); // Execute
	FRigVMFunction_MathDoubleMul::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_A, *Context.Variables->Root_Control_Scale, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_Result);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1452); // Execute
	if (!Invoke_RigDispatch_GetModuleMetadata_034(Context,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_1_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_NameSpace,
		Context.Literal->Parent_Set_Transform_Weight,
		Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_2_Value,
		Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_2_Found
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1453); // Copy
	Copy(Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_DISPATCH_RigDispatch_GetModuleMetadata_1_2_Value, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_1_B);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1454); // Execute
	FRigVMFunction_MathDoubleMul::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_Result, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_1_B, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_1_Result);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1455); // Execute
	if (!Invoke_RigDispatch_GetModuleMetadata_034(Context,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_Name,
		Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_NameSpace,
		Context.Literal->Parent_Set_Transform_Weight,
		Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Value,
		Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Found
	)) return ERigVMExecuteResult::Failed;

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1456); // Copy
	Copy(Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_DISPATCH_RigDispatch_GetModuleMetadata_2_Value, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Scale_Module_Controls_1_Global_Scale);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1457); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1457(Context);
		FRigUnit_Scale_Module_Controls_08834c22_8d4cb142::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_FindItemsWithMetadataTag_2_Items, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Multiply_1_Multiply_2_1_Result, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Scale_Module_Controls_1_Global_Scale, Context.Work->Scale_Module_Controls_08834c22_8d4cb142_Work_1457);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1458); // Execute
	FRigUnit_FindItemsWithMetadataTag::StaticExecute(Context.PublicContext, Context.Literal->Control_Stack_at_Position_SetMetadataTag_Tag, Context.Literal->Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_FindItemsWithMetadataTag_3_Items);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1459); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_CenterColor_9_451815E74D067531F58F1481A1F1093A(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_ColorizeControls_1_CenterColor);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1460); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_LeftColor_3_60E0FC7C4964D6B4715715982DE2A283(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_ColorizeControls_1_LeftColor);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1461); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_RightColor_5_67D706DE4B2A6BE69062AC809AB67FC7(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_ColorizeControls_1_RightColor);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1462); // Copy
	Copy(Resolve_PropertyPath_FRootModuleSettings_LeftAxis_52_E98ECC694A393A4B61254D90307E93E4(*Context.Variables->Root_Module_Settings), Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Value);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1463); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1463(Context);
		FRigUnit_Axis_to_Bool_3e10aafe_0b07158e::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Value, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_X, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Y, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Z, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Is_Negative, Context.Work->Axis_to_Bool_3e10aafe_0b07158e_Work_1463);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1464); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1464(Context);
		FRigUnit_ColorizeControls_72aa1e0e_9479917d::StaticExecute(Context.PublicContext, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_FindItemsWithMetadataTag_3_Items, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_ColorizeControls_1_CenterColor, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_ColorizeControls_1_LeftColor, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_ColorizeControls_1_RightColor, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_X, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Y, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Z, Context.Work->RigVMModel_Construction_Event_Graph___Scale_and_Colorize_Controls_Axis_to_Bool_1_Is_Negative, Context.Literal->LocalVariableDefault__Map_Skeleton_Tree_Bone_Tree, Context.Work->ColorizeControls_72aa1e0e_9479917d_Work_1464);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1465); // Exit
	return ERigVMExecuteResult::Succeeded;

}

ERigVMExecuteResult URootVM::ExecuteEntry_Backwards_Solve(FContext& Context)
{ 
	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1466); // Execute
	FRigUnit_InverseExecution::StaticExecute(Context.PublicContext);

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1467); // Invoke Callable
	{
		FRigVMNativizedCallstackGuard CallstackGuard_1467(Context);
		FRigUnit_INV_Root_e58f43cb_92931af5::StaticExecute(Context.PublicContext, Context.Work->INV_Root_e58f43cb_92931af5_Work_1467);
	}

	RIGVMNATIVIZED_SET_INSTRUCTION_INDEX(Context, 1468); // Exit
	return ERigVMExecuteResult::Succeeded;

}

ERigVMExecuteResult URootVM::InvokeEntryByName(FContext& Context, const FName& InEntryName)
{
	if(!CanExecuteEntry(Context.ExecuteContext, InEntryName, false)) { return ERigVMExecuteResult::Failed; }
 
	FEntryExecuteGuard EntryExecuteGuard(Context.ExecuteContext.EntriesBeingExecuted, FindEntry(InEntryName));
	if (InEntryName == FEntryName::Forwards_Solve) return ExecuteEntry_Forwards_Solve(Context);
	if (InEntryName == FEntryName::Construction) return ExecuteEntry_Construction(Context);
	if (InEntryName == FEntryName::Backwards_Solve) return ExecuteEntry_Backwards_Solve(Context);
 
	return ERigVMExecuteResult::Failed;
}