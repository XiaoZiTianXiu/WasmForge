"""Run inside Unreal Python; call create_grass_clumps(level_folder) explicitly."""

import math
import random

import unreal


def create_grass_clumps(level_folder):
    """Create two centimetre-scale clumps and one material without replacing assets."""
    folder = level_folder.rstrip('/') + '/Meshes'
    paths = [folder + '/' + name for name in ('M_GrassClumps', 'SM_GrassClump_01', 'SM_GrassClump_02')]
    existing = [path for path in paths if unreal.EditorAssetLibrary.does_asset_exist(path)]
    if existing:
        raise RuntimeError('Inspect/reuse existing assets or choose fresh names before creation: ' + ', '.join(existing))

    unreal.EditorAssetLibrary.make_directory(folder)
    material = unreal.AssetToolsHelpers.get_asset_tools().create_asset('M_GrassClumps', folder, unreal.Material, unreal.MaterialFactoryNew())
    if material is None:
        raise RuntimeError('Material creation failed')

    material.set_editor_property('two_sided', True)
    library = unreal.MaterialEditingLibrary

    def node(kind, **properties):
        expression = library.create_material_expression(material, getattr(unreal, 'MaterialExpression' + kind))
        for key, value in properties.items():
            expression.set_editor_property(key, value)
        return expression

    def wire(source, target, pin, output=''):
        if not library.connect_material_expressions(source, output, target, pin):
            raise RuntimeError('Material connection failed: ' + pin)

    def output(source, prop):
        if not library.connect_material_property(source, '', prop):
            raise RuntimeError('Material output connection failed: ' + str(prop))

    colour = node('VertexColor')
    root = node('Constant3Vector', constant=unreal.LinearColor(0.018, 0.075, 0.009, 1))
    tip = node('Constant3Vector', constant=unreal.LinearColor(0.12, 0.28, 0.035, 1))
    gradient = node('LinearInterpolate')
    wire(root, gradient, 'A')
    wire(tip, gradient, 'B')
    wire(colour, gradient, 'Alpha', 'R')
    output(gradient, unreal.MaterialProperty.MP_BASE_COLOR)
    output(node('Constant', r=0.85), unreal.MaterialProperty.MP_ROUGHNESS)

    position = node('WorldPosition', world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS)
    spatial = node('Multiply', const_b=0.012)
    wire(position, spatial, 'A')
    time = node('Time')
    velocity = node('Constant3Vector', constant=unreal.LinearColor(0.22, 0.11, 0, 1))
    drift = node('Multiply')
    wire(time, drift, 'A')
    wire(velocity, drift, 'B')
    coordinates = node('Add')
    wire(spatial, coordinates, 'A')
    wire(drift, coordinates, 'B')
    noise = node('Noise', noise_function=unreal.NoiseFunction.NOISEFUNCTION_GRADIENT_ALU,
                 quality=1, levels=1, scale=1.0, output_min=-1.0, output_max=1.0, turbulence=False)
    wire(coordinates, noise, 'World Position')
    root_mask = node('Multiply')
    wire(colour, root_mask, 'A', 'R')
    wire(colour, root_mask, 'B', 'R')
    bend = node('Multiply')
    wire(noise, bend, 'A')
    wire(root_mask, bend, 'B')
    amplitude = node('ScalarParameter', parameter_name='Animation Scale', default_value=15.0)
    scaled_bend = node('Multiply')
    wire(bend, scaled_bend, 'A')
    wire(amplitude, scaled_bend, 'B')
    direction = node('Constant3Vector', constant=unreal.LinearColor(0.8574929, 0.5144958, 0, 1))
    offset = node('Multiply')
    wire(scaled_bend, offset, 'A')
    wire(direction, offset, 'B')
    output(offset, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    library.layout_material_expressions(material)
    library.recompile_material(material)

    results = []
    for variant, blade_count in enumerate((18, 22)):
        rng = random.Random(714 + variant)
        vertices, colours, uv, triangles, normals = [], [], [], [], []

        def triangle(a, b, c):
            points = [unreal.Vector(*entry[0]) for entry in (a, b, c)]
            start = len(vertices)
            vertices.extend(points)
            normals.extend(entry[3] for entry in (a, b, c))
            colours.extend(unreal.LinearColor(entry[1], 0, 0, 1) for entry in (a, b, c))
            uv.extend(unreal.Vector2D(entry[2], entry[1]) for entry in (a, b, c))
            triangles.append(unreal.IntVector(start, start + 1, start + 2))

        for blade in range(blade_count):
            if variant == 0:
                angle = rng.uniform(0, 2 * math.pi)
                radius = 12 * math.sqrt(rng.random())
                x, y = radius * math.cos(angle), radius * math.sin(angle)
                height = rng.uniform(18, 36)
                lean = rng.uniform(3, 9)
                heading = angle + rng.uniform(-1.3, 1.3)
            else:
                # Cover the whole footprint, with a modest height bias toward +X.
                angle = 2 * math.pi * (blade + rng.uniform(-0.35, 0.35)) / blade_count
                radius = 12 * math.sqrt(rng.uniform(0.15, 1.0))
                x, y = radius * math.cos(angle), radius * math.sin(angle)
                height = rng.uniform(22, 38) + 3 * math.cos(angle)
                lean = rng.uniform(3, 9)
                heading = angle + rng.uniform(-0.8, 0.8)
            dx, dy = math.cos(heading), math.sin(heading)
            width = rng.uniform(1.8, 3.0)
            rows = []
            for t in (0.0, 0.38, 0.73):
                cx, cy = x + dx * lean * t * t, y + dy * lean * t * t
                row = []
                for side in range(4):
                    phase = math.pi / 4 + side * math.pi / 2
                    u, v = math.cos(phase), math.sin(phase)
                    depth = width * 0.45
                    normal = unreal.Vector(dx * u / width - dy * v / depth,
                                           dy * u / width + dx * v / depth, 0.0).normal()
                    row.append(((cx + dx * u * width * (1 - t) / 2 - dy * v * depth * (1 - t) / 2,
                                 cy + dy * u * width * (1 - t) / 2 + dx * v * depth * (1 - t) / 2,
                                 -1.5 + (height + 1.5) * t), t, side / 4, normal))
                rows.append(row)
            for lower, upper in zip(rows, rows[1:]):
                for side in range(4):
                    next_side = (side + 1) % 4
                    triangle(lower[side], lower[next_side], upper[next_side])
                    triangle(lower[side], upper[next_side], upper[side])
            for side in range(4):
                next_side = (side + 1) % 4
                tip_normal = (rows[-1][side][3] + rows[-1][next_side][3]).normal()
                tip_vertex = ((x + dx * lean, y + dy * lean, height), 1.0, 0.5, tip_normal)
                triangle(rows[-1][side], rows[-1][next_side], tip_vertex)
            cap = [(entry[0], entry[1], entry[2], unreal.Vector(0, 0, -1)) for entry in rows[0]]
            triangle(cap[0], cap[2], cap[1])
            triangle(cap[0], cap[3], cap[2])

        # Double horizontal footprint and blade thickness, preserving height and root depth.
        vertices = [unreal.Vector(v.x * 2, v.y * 2, v.z) for v in vertices]
        normals = [unreal.Vector(n.x / 2, n.y / 2, n.z).normal() for n in normals]
        buffers = unreal.GeometryScriptSimpleMeshBuffers(vertices=vertices, triangles=triangles,
                                                        normals=normals, vertex_colors=colours, uv0=uv)
        dynamic = unreal.DynamicMesh()
        unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dynamic, buffers)
        options = unreal.GeometryScriptCreateNewStaticMeshAssetOptions(enable_collision=False, enable_nanite=False,
                                                                       enable_recompute_normals=False, enable_recompute_tangents=True)
        mesh, outcome = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dynamic, paths[variant + 1], options)
        if mesh is None:
            raise RuntimeError('Mesh creation failed: ' + str(outcome))
        mesh.set_material(0, material)
        mesh.set_editor_property('positive_bounds_extension', unreal.Vector(15, 15, 0))
        mesh.set_editor_property('negative_bounds_extension', unreal.Vector(15, 15, 0))
        if not unreal.EditorAssetLibrary.save_loaded_asset(mesh):
            raise RuntimeError('Mesh save failed: ' + mesh.get_path_name())
        results.append({'path': mesh.get_path_name(), 'triangles': len(triangles), 'bounds': str(mesh.get_bounds())})

    if not unreal.EditorAssetLibrary.save_loaded_asset(material):
        raise RuntimeError('Material save failed')
    return {'material': material.get_path_name(), 'meshes': results}
