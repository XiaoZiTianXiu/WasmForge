# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import sys
import argparse
import json
import math
import numbers
from pxr import Usd, UsdGeom

# global token values
class Tokens:
	DynamicWindSkeletonAPI = 'DynamicWindSkeletonAPI'
	DynamicWindSkeletonAPI_1 = 'DynamicWindSkeletonAPI_1'
	DynamicWindSimulationGroupAPI = 'DynamicWindSimulationGroupAPI'
	SimulationGroupNamespace = 'unreal:dynamicWind:simulationGroup'

	class Attributes:
		# Shared by DynamicWindSkeletonAPI and DynamicWindSkeletonAPI_1
		JointNames = 'unreal:dynamicWind:jointNames'
		IsGroundCover = 'unreal:dynamicWind:isGroundCover'
		GustAttenuation = 'unreal:dynamicWind:gustAttenuation'

		# DynamicWindSkeletonAPI
		JointSimulationGroups = 'unreal:dynamicWind:jointSimulationGroups'
		SimulationGroupInfluences = 'unreal:dynamicWind:simulationGroupInfluences'
		SimulationGroupNumInfluences = 'unreal:dynamicWind:simulationGroupNumInfluences'
		SimulationGroupShiftTops = 'unreal:dynamicWind:simulationGroupShiftTops'
		TrunkSimulationGroups = 'unreal:dynamicWind:trunkSimulationGroups'

		# DynamicWindSkeletonAPI_1
		JointSimulationGroupNames = 'unreal:dynamicWind:jointSimulationGroupNames'
		JointSegmentLengths = 'unreal:dynamicWind:jointSegmentLengths'
		JointSampleCounts = 'unreal:dynamicWind:jointSampleCounts'
		JointRadiusSamples = 'unreal:dynamicWind:jointRadiusSamples'
		JointSampleDistances = 'unreal:dynamicWind:jointSampleDistances'

# Maps each optional DynamicWindSimulationGroupAPI override attribute to its JSON value field. The JSON override toggle
# is the same field name with a 'bOverride' prefix.
SimulationGroupOverrides = {
	'baseFrequencyScale': 'BaseFrequencyScale',
	'tipFrequencyScale': 'TipFrequencyScale',
	'modalFrequencyScale': 'ModalFrequencyScale',
	'flutterFrequencyScale': 'FlutterFrequencyScale',
	'tipFalloffPower': 'TipFalloffPower',
	'baseSettlingTimeScale': 'BaseSettlingTimeScale',
	'tipSettlingTimeScale': 'TipSettlingTimeScale',
	'baseMaxBendAngle': 'BaseMaxBendAngle',
	'tipMaxBendAngle': 'TipMaxBendAngle',
	'lengthFrequencyVariation': 'LengthFrequencyVariation',
	'stiffnessCompensationScale': 'StiffnessCompensationScale',
}

def createJointData(jointName, simulationGroupIndex=0):
	return {
		'JointName': jointName,
		'SimulationGroupIndex': simulationGroupIndex
	}

def createSingleInfluenceGroupData(influence, shiftTop=0.0, isTrunkGroup=False):
	return {
		'bUseDualInfluence': False,
		'Influence': influence,
		'MinInfluence': 0.0,
		'MaxInfluence': 0.0,
		'ShiftTop': shiftTop,
		'bIsTrunkGroup': isTrunkGroup
	}

def createDualInfluenceGroupData(minInfluence, maxInfluence, shiftTop=0.0, isTrunkGroup=False):
	return {
		'bUseDualInfluence': True,
		'Influence': 0.0,
		'MinInfluence': minInfluence,
		'MaxInfluence': maxInfluence,
		'ShiftTop': shiftTop,
		'bIsTrunkGroup': isTrunkGroup
	}

def createSkeletalImportData(joints, groups, isGroundCover=False, gustAttenuation=0.0):
	return {
		'Joints': joints,
		'SimulationGroups': groups,
		'bIsGroundCover': isGroundCover,
		'GustAttenuation': gustAttenuation
	}

def getAttributeValue(prim, attributeName, default):
	# The DynamicWind schemas may not be registered with the USD install running this script, so we can't rely on
	# schema fallback values
	attribute = prim.GetAttribute(attributeName)
	if attribute:
		value = attribute.Get()
		if value is not None:
			return value
	return default

def warnUnexpectedType(prim, attributeName, value, expectedType):
	print(f'Warning: "{prim.GetPath()}.{attributeName}" holds a {type(value).__name__} value, but DynamicWind expects {expectedType}. '
		'Its value will be ignored.')

def warnNonFinite(prim, attributeName):
	print(f'Warning: "{prim.GetPath()}.{attributeName}" holds a NaN or infinite value. Its value will be ignored.')

def getFloatValue(prim, attributeName, default):
	# Any numeric type is accepted (doubles are common), but malformed data falls back to the default instead of raising
	value = getAttributeValue(prim, attributeName, None)
	if value is None:
		return default
	if isinstance(value, bool) or not isinstance(value, numbers.Real):
		warnUnexpectedType(prim, attributeName, value, 'a float')
		return default
	if not math.isfinite(value):
		# NaN and infinity aren't valid JSON numbers, and aren't meaningful wind settings
		warnNonFinite(prim, attributeName)
		return default
	return float(value)

def getBoolValue(prim, attributeName, default):
	value = getAttributeValue(prim, attributeName, None)
	if value is None:
		return default
	if not isinstance(value, bool):
		warnUnexpectedType(prim, attributeName, value, 'a bool')
		return default
	return value

def isNumber(value):
	return isinstance(value, numbers.Real) and not isinstance(value, bool) and math.isfinite(value)

def isInteger(value):
	return isinstance(value, numbers.Integral) and not isinstance(value, bool)

def isString(value):
	return isinstance(value, str)

def getListValue(prim, attributeName, isValidElement, expectedType):
	# Malformed data (a scalar, a string, or elements of the wrong type) warns and reads as empty instead of raising
	value = getAttributeValue(prim, attributeName, None)
	if value is None:
		return []
	if isinstance(value, (str, bytes)) or not hasattr(value, '__iter__'):
		warnUnexpectedType(prim, attributeName, value, expectedType)
		return []
	values = list(value)
	if not all(isValidElement(element) for element in values):
		if any(isinstance(element, numbers.Real) and not math.isfinite(element) for element in values):
			warnNonFinite(prim, attributeName)
		else:
			warnUnexpectedType(prim, attributeName, value, expectedType)
		return []
	return values

def getAppliedSchemaNames(prim):
	# Prim.GetAppliedSchemas() omits schemas that aren't registered with the running USD install, so read the composed
	# apiSchemas list op instead
	apiSchemas = prim.GetMetadata('apiSchemas')
	return list(apiSchemas.ApplyOperations([])) if apiSchemas else []

def getSimulationGroupInstanceNames(prim):
	prefix = Tokens.DynamicWindSimulationGroupAPI + ':'
	return [schema[len(prefix):] for schema in getAppliedSchemaNames(prim) if schema.startswith(prefix) and len(schema) > len(prefix)]

def loadSimulationGroup_1(prim, instanceName):
	attributeName = lambda baseName: f'{Tokens.SimulationGroupNamespace}:{instanceName}:{baseName}'

	group = {
		'bUseDualInfluence': getBoolValue(prim, attributeName('useDualInfluence'), False),
		'Influence': getFloatValue(prim, attributeName('influence'), 1.0),
		'MinInfluence': getFloatValue(prim, attributeName('minInfluence'), 1.0),
		'MaxInfluence': getFloatValue(prim, attributeName('maxInfluence'), 1.0),
		'ShiftTop': getFloatValue(prim, attributeName('shiftTop'), 0.0),
		'bIsTrunkGroup': getBoolValue(prim, attributeName('isTrunk'), False),
		'WindResponseScale': getFloatValue(prim, attributeName('windResponseScale'), 1.0),
	}

	# Only valid authored overrides are written, so the importer uses the engine defaults for everything else
	for usdName, jsonName in SimulationGroupOverrides.items():
		attribute = prim.GetAttribute(attributeName(usdName))
		if attribute and attribute.HasAuthoredValue():
			value = getFloatValue(prim, attributeName(usdName), None)
			if value is not None:
				group['bOverride' + jsonName] = True
				group[jsonName] = value

	return group

def loadImportData_1(stage, skelPrim):
	jointNames = getListValue(skelPrim, Tokens.Attributes.JointNames, isString, 'a token array')
	jointGroupNames = getListValue(skelPrim, Tokens.Attributes.JointSimulationGroupNames, isString, 'a token array')
	isGroundCover = getBoolValue(skelPrim, Tokens.Attributes.IsGroundCover, False)
	gustAttenuation = getFloatValue(skelPrim, Tokens.Attributes.GustAttenuation, 0.0)

	groupNames = getSimulationGroupInstanceNames(skelPrim)
	groups = [loadSimulationGroup_1(skelPrim, name) for name in groupNames]

	if len(jointGroupNames) != len(jointNames):
		print(f'Warning: "{skelPrim.GetPath()}" has {len(jointNames)} joint names but {len(jointGroupNames)} joint simulation group names. '
			'Joints without a group name will be assigned to the first simulation group.')

	joints = []
	numEmptyGroupNames = 0
	for jointIndex, jointName in enumerate(jointNames):
		groupIndex = 0
		if jointIndex < len(jointGroupNames):
			groupName = jointGroupNames[jointIndex]
			if not groupName:
				numEmptyGroupNames += 1
			else:
				if groupName not in groupNames:
					# Referenced but never applied: unless it authored attributes anyway, this yields the same defaults
					# as an applied instance with nothing authored
					groupNames.append(groupName)
					groups.append(loadSimulationGroup_1(skelPrim, groupName))
				groupIndex = groupNames.index(groupName)
		joints.append(createJointData(jointName, groupIndex))

	if numEmptyGroupNames:
		print(f'Warning: "{skelPrim.GetPath()}" has {numEmptyGroupNames} joints with an empty simulation group name. '
			'They will be assigned to the first simulation group.')

	# Joint structure is optional and all-or-nothing: partial data is more likely to be misaligned than useful
	segmentLengths = getListValue(skelPrim, Tokens.Attributes.JointSegmentLengths, isNumber, 'a float array')
	sampleCounts = getListValue(skelPrim, Tokens.Attributes.JointSampleCounts, isInteger, 'an int array')
	radiusSamples = getListValue(skelPrim, Tokens.Attributes.JointRadiusSamples, isNumber, 'a float array')
	sampleDistances = getListValue(skelPrim, Tokens.Attributes.JointSampleDistances, isNumber, 'a float array')

	if segmentLengths or sampleCounts or radiusSamples or sampleDistances:
		totalSampleCount = sum(sampleCounts)
		isStructureValid = all(count >= 0 for count in sampleCounts) \
			and (not segmentLengths or len(segmentLengths) == len(jointNames)) \
			and (not sampleCounts or len(sampleCounts) == len(jointNames)) \
			and len(radiusSamples) == totalSampleCount \
			and len(sampleDistances) == totalSampleCount

		if isStructureValid:
			# Joint structure is authored in stage units, but stored in meters
			metersPerUnit = UsdGeom.GetStageMetersPerUnit(stage)
			sampleOffset = 0
			for jointIndex, joint in enumerate(joints):
				if jointIndex < len(segmentLengths):
					joint['AuthoredSegmentLengthM'] = segmentLengths[jointIndex] * metersPerUnit
				sampleCount = max(sampleCounts[jointIndex], 0) if jointIndex < len(sampleCounts) else 0
				joint['AuthoredRadiusSamplesM'] = [value * metersPerUnit for value in radiusSamples[sampleOffset:sampleOffset + sampleCount]]
				joint['AuthoredSampleDistancesM'] = [value * metersPerUnit for value in sampleDistances[sampleOffset:sampleOffset + sampleCount]]
				sampleOffset += sampleCount
		else:
			print(f'Warning: "{skelPrim.GetPath()}" has joint structure data whose array sizes don\'t match its {len(jointNames)} joints '
				f'and {totalSampleCount} total samples. The joint structure will be ignored.')

	return createSkeletalImportData(joints, groups, isGroundCover, gustAttenuation)

def loadImportData_0(skelPrim):
	jointNamesAttr = skelPrim.GetAttribute(Tokens.Attributes.JointNames)
	simulationGroupsAttr = skelPrim.GetAttribute(Tokens.Attributes.JointSimulationGroups)
	simulationGroupInfluencesAttr = skelPrim.GetAttribute(Tokens.Attributes.SimulationGroupInfluences)
	simulationGroupNumInfluencesAttr = skelPrim.GetAttribute(Tokens.Attributes.SimulationGroupNumInfluences)
	simulationGroupShiftTopsAttr = skelPrim.GetAttribute(Tokens.Attributes.SimulationGroupShiftTops)
	trunkSimulationGroupsAttr = skelPrim.GetAttribute(Tokens.Attributes.TrunkSimulationGroups)

	jointNames = jointNamesAttr.Get() or [] if jointNamesAttr else []
	simulationGroups = simulationGroupsAttr.Get() or [] if simulationGroupsAttr else []
	simulationGroupInfluences = simulationGroupInfluencesAttr.Get() or [] if simulationGroupInfluencesAttr else []
	simulationGroupNumInfluences = simulationGroupNumInfluencesAttr.Get() or [] if simulationGroupNumInfluencesAttr else []
	simulationGroupShiftTops = simulationGroupShiftTopsAttr.Get() or [] if simulationGroupShiftTopsAttr else []
	trunkSimulationGroups = trunkSimulationGroupsAttr.Get() or [] if trunkSimulationGroupsAttr else []
	isGroundCover = getBoolValue(skelPrim, Tokens.Attributes.IsGroundCover, False)
	gustAttenuation = getFloatValue(skelPrim, Tokens.Attributes.GustAttenuation, 0.0)

	joints = [createJointData(j, s) for j, s in zip(jointNames, simulationGroups)]
	groups = []

	getInfluence = lambda i: simulationGroupInfluences[i] if i < len(simulationGroupInfluences) else 1.0
	getShiftTop = lambda i: simulationGroupShiftTops[i] if i < len(simulationGroupShiftTops) else 0.0

	if not simulationGroupNumInfluences:
		# all single influence simulation groups, num groups = len(simulationGroupInfluences)
		groups = [createSingleInfluenceGroupData(inf, getShiftTop(i)) for i, inf in enumerate(simulationGroupInfluences)]
	else:
		# num groups = len(simulationGroupNumInfluences)
		infIdx = 0
		for i, numInfluences in enumerate(simulationGroupNumInfluences):
			if numInfluences == 2:
				# dual influence group
				groups.append(createDualInfluenceGroupData(getInfluence(infIdx), getInfluence(infIdx + 1), getShiftTop(i)))
				infIdx += 2
			else:
				# single influence group
				groups.append(createSingleInfluenceGroupData(getInfluence(infIdx), getShiftTop(i)))
				infIdx += 1

	# mark trunk groups
	for i in trunkSimulationGroups:
		if i >= 0 and i < len(groups):
			groups[i]['bIsTrunkGroup'] = True

	return createSkeletalImportData(joints, groups, isGroundCover, gustAttenuation)

def loadImportDataFromUsdFile(stage, primPath):
	skelPrim = stage.GetPrimAtPath(primPath)
	if not skelPrim:
		print(f'Prim "{primPath}" doesn\'t exist')
		return None

	appliedSchemas = getAppliedSchemaNames(skelPrim)
	hasVersion1 = Tokens.DynamicWindSkeletonAPI_1 in appliedSchemas
	hasVersion0 = Tokens.DynamicWindSkeletonAPI in appliedSchemas

	if hasVersion1:
		if hasVersion0:
			print(f'Warning: Prim "{primPath}" has both {Tokens.DynamicWindSkeletonAPI} and {Tokens.DynamicWindSkeletonAPI_1} applied. Only {Tokens.DynamicWindSkeletonAPI_1} will be exported.')
		return loadImportData_1(stage, skelPrim)

	if hasVersion0:
		return loadImportData_0(skelPrim)

	print(f'Prim "{primPath}" doesn\'t have any version of the DynamicWindSkeletonAPI schema applied to it. Schemas: {appliedSchemas}')
	return None

if __name__ == '__main__':
	parser = argparse.ArgumentParser(
		prog='ExportDynamicWindJson',
		description='Generates an Unreal Dynamic Wind JSON file from USD'
	)
	parser.add_argument('usdFile', help="Input USD File")
	parser.add_argument('jsonFile', help="Output JSON File")
	parser.add_argument('-p', '--primPath', help='USD Prim path of the relevant skeleton')

	args = parser.parse_args()

	stage = Usd.Stage.Open(args.usdFile)
	importData = loadImportDataFromUsdFile(stage, args.primPath)
	if importData:
		with open(args.jsonFile, 'w') as file:
			jsonString = json.dumps(importData, indent=4)
			file.write(jsonString)
