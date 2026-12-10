// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "GPUReshape/LLVM/LLVMHeader.h"
#include "GPUReshape/LLVM/LLVMRecord.h"

enum class EMaterializationResult : uint8
{
	None = 0x0,
	Skip = 1u << 0u,
	Value = 1u << 1u,
	Inline = 1u << 2u
};

/** Standardized table record handling */
namespace Table
{
	static constexpr auto NoHandler = [](uint32) {};
	
	static EMaterializationResult TypeRecord(LLVMTypeRecord Type, uint32 OpCount, auto&& TypeHandler, auto&& LiteralHandler)
	{
		switch (Type)
		{
			default:
			{
				checkNoEntry();
				break;
			}
			case LLVMTypeRecord::NumEntry:
			{
				break;
			}
			case LLVMTypeRecord::Void:
			case LLVMTypeRecord::Half:
			case LLVMTypeRecord::Float:
			case LLVMTypeRecord::Double:
			case LLVMTypeRecord::Label:
			case LLVMTypeRecord::MetaData:
			{
				check(OpCount == 0);
				break;
			}
			case LLVMTypeRecord::Integer:
			{
				LiteralHandler(0);
				break;
			}
			case LLVMTypeRecord::Pointer:
			{
				TypeHandler(0);
				LiteralHandler(1);
				break;
			}
			case LLVMTypeRecord::Array:
			{
				LiteralHandler(0);
				TypeHandler(1);
				break;
			}
			case LLVMTypeRecord::Vector:
			{
				LiteralHandler(0);
				TypeHandler(1);
				break;
			}
			case LLVMTypeRecord::StructNamed:
			{
				[[fallthrough]];
			}
			case LLVMTypeRecord::Opaque:
			case LLVMTypeRecord::StructAnon:
			{
				LiteralHandler(0);
				
				// Elements
				for (uint32 opIndex = 1; opIndex < OpCount; opIndex++)
				{
					TypeHandler(opIndex);
				}
				break;
			}
			case LLVMTypeRecord::StructName:
			{
				// Do not emit canonical type
				return EMaterializationResult::Skip;
			}
			case LLVMTypeRecord::Function:
			{
				LiteralHandler(0);
				
				// Return type
				TypeHandler(1);

				// Arguments
				for (uint32 opIndex = 2; opIndex < OpCount; opIndex++)
				{
					TypeHandler(opIndex);
				}
				break;
			}
		}
		
		if (Type != LLVMTypeRecord::NumEntry &&
			Type != LLVMTypeRecord::StructName)
		{
			return EMaterializationResult::Value;
		}
			
		return EMaterializationResult::None;
	}


	static EMaterializationResult ConstantRecord(LLVMConstantRecord Type, uint32 OpCount, auto&& ValueHandler, auto&& TypeHandler, auto&& LiteralHandler)
	{
		switch (Type)
		{
			default:
			{
				checkNoEntry();
				break;
			}
			case LLVMConstantRecord::Null:
			case LLVMConstantRecord::Undef:
			case LLVMConstantRecord::Integer:
			case LLVMConstantRecord::WideInteger:
			case LLVMConstantRecord::Float:
			case LLVMConstantRecord::String:
			case LLVMConstantRecord::CString:
			case LLVMConstantRecord::Data:
			{
				// No relevant stitching
				for (uint32 opIndex = 0; opIndex < OpCount; opIndex++)
				{
					LiteralHandler(opIndex);
				}
				break;
			}
			case LLVMConstantRecord::SetType:
			{
				TypeHandler(0);
				break;
			}
			case LLVMConstantRecord::Aggregate:
			{
				// Elements
				for (uint32 opIndex = 0; opIndex < OpCount; opIndex++)
				{
					ValueHandler(opIndex);
				}
				break;
			}
			case LLVMConstantRecord::Cast:
			{
				LiteralHandler(0);
				TypeHandler(1);
				ValueHandler(2);
				break;
			}
			case LLVMConstantRecord::BinOp:
			{
				LiteralHandler(0);
				ValueHandler(1);
				ValueHandler(2);
				if (OpCount > 3)
				{
					LiteralHandler(3);
				}
				break;
			}
			case LLVMConstantRecord::GEP:
			{
				TypeHandler(0);
				for (uint32 opIndex = 1; opIndex < OpCount; opIndex += 2)
				{
					TypeHandler(opIndex + 0);
					ValueHandler(opIndex + 1);
				}
				break;
			}
			case LLVMConstantRecord::Select:
			{
				ValueHandler(0);
				ValueHandler(1);
				ValueHandler(2);
				break;
			}
			case LLVMConstantRecord::ExtractELT:
			{
				TypeHandler(0);
				ValueHandler(1);
				TypeHandler(2);
				ValueHandler(3);
				break;
			}
			case LLVMConstantRecord::InsertELT:
			{
				ValueHandler(0);
				ValueHandler(1);
				TypeHandler(2);
				ValueHandler(3);
				break;
			}
			case LLVMConstantRecord::ShuffleVec:
			{
				ValueHandler(0);
				ValueHandler(1);
				ValueHandler(2);
				break;
			}
			case LLVMConstantRecord::Cmp:
			{
				TypeHandler(0);
				ValueHandler(1);
				ValueHandler(2);
				break;
			}
			case LLVMConstantRecord::BlockAddress:
			{
				TypeHandler(0);
				ValueHandler(1);
				LiteralHandler(2);
				break;
			}
			case LLVMConstantRecord::InBoundsGEP:
			{
				TypeHandler(0);
				for (uint32 opIndex = 1; opIndex < OpCount; opIndex += 2)
				{
					TypeHandler(opIndex + 0);
					ValueHandler(opIndex + 1);
				}
				break;
			}
		}
			
		if (Type != LLVMConstantRecord::SetType)
		{
			return EMaterializationResult::Value;
		}
		
		return EMaterializationResult::None;
	}


	static EMaterializationResult MetadataRecord(LLVMMetadataRecord Type, uint32 OpCount, auto&& MetadataHandler, auto&& TypeHandler, auto&& ValueHandler, auto&& LiteralHandler)
	{
		switch (Type)
		{
			default:
			{
				checkNoEntry();
				break;
			}
			case LLVMMetadataRecord::Name:
			case LLVMMetadataRecord::Kind:
			case LLVMMetadataRecord::StringOld:
			case LLVMMetadataRecord::SubRange:
			{
				// No relevant stitching
				for (uint32 opIndex = 0; opIndex < OpCount; opIndex++)
				{
					LiteralHandler(opIndex);
				}
				break;
			}
			case LLVMMetadataRecord::Value:
			{
				TypeHandler(0);
				ValueHandler(1);
				break;
			}
			case LLVMMetadataRecord::NamedNode:
			{
				// Elements
				for (uint32 opIndex = 0; opIndex < OpCount; opIndex++)
				{
					MetadataHandler(opIndex, false);
				}
				break;
			}
			case LLVMMetadataRecord::Node:
			case LLVMMetadataRecord::DistinctNode:
			{
				// Elements
				for (uint32 opIndex = 0; opIndex < OpCount; opIndex++)
				{
					MetadataHandler(opIndex);
				}
				break;
			}
			case LLVMMetadataRecord::Location:
			{
				LiteralHandler(0);
				LiteralHandler(1);
				LiteralHandler(2);
				MetadataHandler(3, false);
				MetadataHandler(4);
				break;
			}
			case LLVMMetadataRecord::GenericDebug:
			{
				LiteralHandler(0);
				LiteralHandler(1);
				LiteralHandler(2);
					
				// Operands
				for (uint32 opIndex = 3; opIndex < OpCount; opIndex++)
				{
					MetadataHandler(opIndex);
				}
				break;
			}
			case LLVMMetadataRecord::Enumerator:
			{
				LiteralHandler(0);
				LiteralHandler(1);
				MetadataHandler(2);
				break;
			}
			case LLVMMetadataRecord::BasicType:
			{
				LiteralHandler(0);
				LiteralHandler(1);
				MetadataHandler(2);
				LiteralHandler(3);
				LiteralHandler(4);
				LiteralHandler(5);
				break;
			}
			case LLVMMetadataRecord::DerivedType:
			{
				LiteralHandler(0);
				LiteralHandler(1);
				MetadataHandler(2);
				MetadataHandler(3);
				LiteralHandler(4);
				MetadataHandler(5);
				MetadataHandler(6);
				LiteralHandler(7);
				LiteralHandler(8);
				LiteralHandler(9);
				LiteralHandler(10);
				MetadataHandler(11);
				break;
			}
			case LLVMMetadataRecord::CompositeType:
			{
				LiteralHandler(0);
				LiteralHandler(1);
				MetadataHandler(2);
				MetadataHandler(3);
				LiteralHandler(4);
				MetadataHandler(5);
				MetadataHandler(6);
				LiteralHandler(7);
				LiteralHandler(8);
				LiteralHandler(9);
				LiteralHandler(10);
				MetadataHandler(11);
				LiteralHandler(12);
				MetadataHandler(13);
				MetadataHandler(14);
				MetadataHandler(15);
				break;
			}
			case LLVMMetadataRecord::SubroutineType:
			{
				LiteralHandler(0);
				LiteralHandler(1);
				MetadataHandler(2);
				break;
			}
			case LLVMMetadataRecord::File:
			{
				LiteralHandler(0);
				MetadataHandler(1);
				MetadataHandler(2);
				break;
			}
			case LLVMMetadataRecord::CompileUnit:
			{
				LiteralHandler(0);
				LiteralHandler(1);
				MetadataHandler(2);
				MetadataHandler(3);
				LiteralHandler(4);
				MetadataHandler(5);
				LiteralHandler(6);
				MetadataHandler(7);
				LiteralHandler(8);
				MetadataHandler(9);
				MetadataHandler(10);
				MetadataHandler(11);
				MetadataHandler(12);
				MetadataHandler(13);
				break;
			}
			case LLVMMetadataRecord::SubProgram:
			{
				LiteralHandler(0);
				MetadataHandler(1);
				MetadataHandler(2);
				MetadataHandler(3);
				MetadataHandler(4);
				LiteralHandler(5);
				MetadataHandler(6);
				LiteralHandler(7);
				LiteralHandler(8);
				LiteralHandler(9);
				MetadataHandler(10);
				LiteralHandler(11);
				LiteralHandler(12);
				LiteralHandler(13);
				LiteralHandler(14);
				MetadataHandler(15);
				MetadataHandler(16);
				MetadataHandler(17);
				MetadataHandler(18);
				break;
			}
			case LLVMMetadataRecord::LexicalBlock:
			{
				LiteralHandler(0);
				MetadataHandler(1);
				MetadataHandler(2);
				LiteralHandler(3);
				LiteralHandler(4);
				break;
			}
			case LLVMMetadataRecord::LexicalBlockFile:
			{
				LiteralHandler(0);
				MetadataHandler(1);
				MetadataHandler(2);
				LiteralHandler(3);
				break;
			}
			case LLVMMetadataRecord::Namespace:
			{
				LiteralHandler(0);
				MetadataHandler(1);
				MetadataHandler(2);
				MetadataHandler(3);
				LiteralHandler(4);
				break;
			}
			case LLVMMetadataRecord::Module:
			{
				LiteralHandler(0);
				for (uint32 opIndex = 1; opIndex < OpCount; opIndex++)
				{
					MetadataHandler(opIndex);
				}
				break;
			}
			case LLVMMetadataRecord::TemplateType:
			{
				LiteralHandler(0);
				MetadataHandler(1);
				MetadataHandler(2);
				break;
			}
			case LLVMMetadataRecord::TemplateValue:
			{
				LiteralHandler(0);
				LiteralHandler(1);
				MetadataHandler(2);
				MetadataHandler(3);
				MetadataHandler(4);
				break;
			}
			case LLVMMetadataRecord::GlobalVar:
			{
				LiteralHandler(0);
				MetadataHandler(1);
				MetadataHandler(2);
				MetadataHandler(3);
				MetadataHandler(4);
				LiteralHandler(5);
				MetadataHandler(6);
				LiteralHandler(7);
				LiteralHandler(8);
				MetadataHandler(9);
				MetadataHandler(10);
				break;
			}
			case LLVMMetadataRecord::LocalVar:
			{
				LiteralHandler(0);
				LiteralHandler(1);
				MetadataHandler(2);
				MetadataHandler(3);
				MetadataHandler(4);
				LiteralHandler(5);
				MetadataHandler(6);
				LiteralHandler(7);
				LiteralHandler(8);
				break;
			}
			case LLVMMetadataRecord::Expression:
			{
				for (uint32 opIndex = 0; opIndex < OpCount; opIndex++)
				{
					LiteralHandler(opIndex);
				}
				break;
			}
			case LLVMMetadataRecord::ObjProperty:
			{
				LiteralHandler(0);
				MetadataHandler(1);
				MetadataHandler(2);
				LiteralHandler(3);
				MetadataHandler(4);
				MetadataHandler(5);
				LiteralHandler(6);
				MetadataHandler(7);
				break;
			}
			case LLVMMetadataRecord::ImportedEntity:
			{
				LiteralHandler(0);
				LiteralHandler(1);
				MetadataHandler(2);
				MetadataHandler(3);
				LiteralHandler(4);
				MetadataHandler(5);
				break;
			}
		}
			
		if (Type != LLVMMetadataRecord::Kind &&
			Type != LLVMMetadataRecord::Name &&
			Type != LLVMMetadataRecord::NamedNode)
		{
			return EMaterializationResult::Value;
		}
		
		return EMaterializationResult::None;
	}
	
	static EMaterializationResult FunctionRecord(LLVMFunctionRecord Type, LLVMRecord& Record, auto&& TypeHandler, auto&& RelativeValueHandler, auto&& AbsoluteValueHandler)
	{
		uint32 RecordOffset = 0;
		
		switch (Type)
		{
			default:
			{
				checkNoEntry();
				break;
			}
			
			case LLVMFunctionRecord::DeclareBlocks: {
				break;
			}
			
	        case LLVMFunctionRecord::InstUnreachable: {
	            break;
	        }

	        case LLVMFunctionRecord::InstExtractVal: {
				RelativeValueHandler(RecordOffset, true);
	            break;
	        }

	        case LLVMFunctionRecord::InstExtractELT: {
				RelativeValueHandler(RecordOffset, true);
				RelativeValueHandler(RecordOffset, true);
	            break;
	        }

	        case LLVMFunctionRecord::InstInsertELT: {
				RelativeValueHandler(RecordOffset, true);
	            RelativeValueHandler(RecordOffset, false);
				RelativeValueHandler(RecordOffset, true);
	            break;
	        }

	        case LLVMFunctionRecord::InstInsertVal: {
	            RelativeValueHandler(RecordOffset, true);
	            RelativeValueHandler(RecordOffset, true);
	            break;
	        }

	        case LLVMFunctionRecord::InstAtomicRW: {
	            RelativeValueHandler(RecordOffset, true);
	            RelativeValueHandler(RecordOffset, false);;
	            break;
	        }

	        case LLVMFunctionRecord::InstGEP: {
				RecordOffset++;
				TypeHandler(RecordOffset);

	            while (RecordOffset < Record.opCount) {
	                RelativeValueHandler(RecordOffset, true);
	            }
	            break;
	        }

	        case LLVMFunctionRecord::InstInBoundsGEP: {
	            while (RecordOffset < Record.opCount) {
	                RelativeValueHandler(RecordOffset, true);
	            }
	            break;
	        }

	        case LLVMFunctionRecord::InstBinOp: {
	            RelativeValueHandler(RecordOffset, true);
	            RelativeValueHandler(RecordOffset, false);;
	            break;
	        }

	        case LLVMFunctionRecord::InstCast: {
	            RelativeValueHandler(RecordOffset, true);
				TypeHandler(RecordOffset);
	            break;
	        }

	        case LLVMFunctionRecord::InstVSelect: {
	            RelativeValueHandler(RecordOffset, true);
	            RelativeValueHandler(RecordOffset, false);
	            RelativeValueHandler(RecordOffset, true);
	            break;
	        }

	        case LLVMFunctionRecord::InstCmp:
	        case LLVMFunctionRecord::InstCmp2: {
	            RelativeValueHandler(RecordOffset, true);
	            RelativeValueHandler(RecordOffset, false);;
	            break;
	        }

	        case LLVMFunctionRecord::InstCmpXchg: {
	            RelativeValueHandler(RecordOffset, true);
	            RelativeValueHandler(RecordOffset, false);;
	            RelativeValueHandler(RecordOffset, false);;
	            break;
	        }

	        case LLVMFunctionRecord::InstRet: {
	            if (Record.opCount) {
	                RelativeValueHandler(RecordOffset, true);
	            }
	            break;
	        }
	        case LLVMFunctionRecord::InstBr: {
	            if (Record.opCount > 1) {
					RecordOffset += 2;
	                RelativeValueHandler(RecordOffset, false);;
	            }
	            break;
	        }
	        case LLVMFunctionRecord::InstSwitch: {
				TypeHandler(RecordOffset);
	            RelativeValueHandler(RecordOffset, false);
				RecordOffset++;

				for (; RecordOffset < Record.opCount;) {
					AbsoluteValueHandler(RecordOffset);
					RecordOffset++;
				}
	            break;
	        }

	        case LLVMFunctionRecord::InstPhi: {
				TypeHandler(RecordOffset);
					
	            for (uint32_t i = 1; i < Record.opCount; i += 2) {
            		uint32 Offset = i;
		            RelativeValueHandler(Offset, false);;
	            }
	            break;
	        }

	        case LLVMFunctionRecord::InstAlloca: {
				TypeHandler(RecordOffset);
				TypeHandler(RecordOffset);
				AbsoluteValueHandler(RecordOffset);
	            break;
	        }

	        case LLVMFunctionRecord::InstLoad: {
	            RelativeValueHandler(RecordOffset, true);
					
				if (RecordOffset + 3 == Record.opCount) {
					TypeHandler(RecordOffset);
				}
	            break;
	        }

	        case LLVMFunctionRecord::InstStore: {
	            RelativeValueHandler(RecordOffset, true);
	            RelativeValueHandler(RecordOffset, true);
	            break;
	        }

	        case LLVMFunctionRecord::InstStore2: {
	            RelativeValueHandler(RecordOffset, true);
				RecordOffset++;
	            RelativeValueHandler(RecordOffset, false);;
	            break;
	        }

	        case LLVMFunctionRecord::InstCall:
	        case LLVMFunctionRecord::InstCall2: {
				RecordOffset += 2;
				TypeHandler(RecordOffset);
	            RelativeValueHandler(RecordOffset, false);;
					
	            for (uint32_t i = 4; i < Record.opCount; i++) {
	                RelativeValueHandler(RecordOffset, false);;
	            }
	            break;
	        }
		}
		
		return HasValueAllocation(Type, Record.opCount) ? EMaterializationResult::Value : EMaterializationResult::None;
	}
}
