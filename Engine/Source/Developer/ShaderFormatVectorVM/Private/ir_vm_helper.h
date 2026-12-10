// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class ir_dereference_array;
class ir_rvalue;
class ir_variable;

namespace ir_vm_helper
{

unsigned get_component_from_matrix_array_deref(ir_dereference_array* array_deref);
ir_variable* get_rvalue_variable(ir_rvalue* rvalue, unsigned int& search_comp);

};

