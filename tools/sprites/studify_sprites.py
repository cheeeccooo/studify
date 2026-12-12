# Gli sprite delle stanze 2.5D (branch 2d): modelli procedurali in Blender, renderizzati con una camera inclinata come
# in Isaac su sfondo trasparente. Il gioco li compone in 2D: sfondi delle stanze, oggetti, porte, mappa.
#
# Da Blender (MCP o console Python): exec(open(r"<repo>/tools/sprites/studify_sprites.py").read()); build_all(r"<repo>")
# Da terminale:  blender -b -P tools/sprites/studify_sprites.py -- <repo>
import math
import os
import sys

import bpy

ROOM_W, ROOM_D, WALL_H = 13.0, 9.0, 2.6


# ---------------------------------------------------------------- scena

def reset():
    # Svuota la scena senza ricaricare Blender (dall'MCP un reset di fabbrica chiude il collegamento)
    bpy.data.batch_remove(list(bpy.data.objects))
    for coll in (bpy.data.meshes, bpy.data.materials, bpy.data.lights, bpy.data.cameras, bpy.data.worlds, bpy.data.curves):
        bpy.data.batch_remove([x for x in coll if x.users == 0])
    s = bpy.context.scene
    s.render.engine = 'BLENDER_EEVEE'
    s.render.film_transparent = True
    s.render.image_settings.file_format = 'PNG'
    s.render.image_settings.color_mode = 'RGBA'
    try:
        s.view_settings.view_transform = 'AgX'
        s.view_settings.look = 'AgX - Punchy'
    except TypeError:
        pass
    try:
        s.eevee.use_shadows = True
        s.eevee.use_raytracing = True
        s.eevee.ray_tracing_options.resolution_scale = '1'
    except AttributeError:
        pass
    s.eevee.taa_render_samples = 64
    w = bpy.data.worlds.new("W")
    s.world = w
    w.use_nodes = True
    bg = w.node_tree.nodes["Background"]
    bg.inputs[0].default_value = (0.05, 0.045, 0.06, 1)
    bg.inputs[1].default_value = 0.6
    return s


def camera(target=(0, 0, 0), tilt=40, dist=30, ortho=None, lens=50, res=(1600, 1100)):
    """tilt: gradi dalla verticale (0 = dall'alto). ortho: scala ortografica, se no prospettiva"""
    s = bpy.context.scene
    cam = bpy.data.cameras.new("Cam")
    if ortho:
        cam.type = 'ORTHO'
        cam.ortho_scale = ortho
    else:
        cam.lens = lens
    cam.clip_end = 500
    o = bpy.data.objects.new("Cam", cam)
    s.collection.objects.link(o)
    t = math.radians(tilt)
    o.location = (target[0], target[1] - dist * math.sin(t), target[2] + dist * math.cos(t))
    o.rotation_euler = (t, 0, 0)
    s.camera = o
    s.render.resolution_x, s.render.resolution_y = res
    return o


def light_sun(rot=(50, 0, 35), energy=3.0, color=(1.0, 0.93, 0.82), angle=8):
    l = bpy.data.lights.new("Sun", 'SUN')
    l.energy = energy
    l.color = color
    l.angle = math.radians(angle)
    o = bpy.data.objects.new("Sun", l)
    o.rotation_euler = tuple(math.radians(a) for a in rot)
    bpy.context.scene.collection.objects.link(o)
    return o


def light_point(loc, energy=300, color=(1.0, 0.6, 0.3), radius=0.2):
    l = bpy.data.lights.new("Pt", 'POINT')
    l.energy = energy
    l.color = color
    l.shadow_soft_size = radius
    o = bpy.data.objects.new("Pt", l)
    o.location = loc
    bpy.context.scene.collection.objects.link(o)
    return o


def render(path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.context.scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


# ---------------------------------------------------------------- materiali

def mat(name, color, rough=0.6, metal=0.0, emit=None, emit_strength=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    if emit:
        b.inputs["Emission Color"].default_value = (*emit, 1)
        b.inputs["Emission Strength"].default_value = emit_strength
    return m


def _noise_mix(m, c1, c2, scale=6.0, detail=8.0, bump=0.3):
    """Mescola due colori con un rumore, e lo stesso rumore come rilievo"""
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    tc = nt.nodes.new("ShaderNodeTexCoord")
    n = nt.nodes.new("ShaderNodeTexNoise")
    n.inputs["Scale"].default_value = scale
    n.inputs["Detail"].default_value = detail
    nt.links.new(tc.outputs["Object"], n.inputs["Vector"])
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].color = (*c1, 1)
    ramp.color_ramp.elements[1].color = (*c2, 1)
    nt.links.new(n.outputs["Fac"], ramp.inputs["Fac"])
    nt.links.new(ramp.outputs["Color"], b.inputs["Base Color"])
    bm = nt.nodes.new("ShaderNodeBump")
    bm.inputs["Strength"].default_value = bump
    nt.links.new(n.outputs["Fac"], bm.inputs["Height"])
    nt.links.new(bm.outputs["Normal"], b.inputs["Normal"])
    return m


def mat_stone(name, c1=(0.20, 0.19, 0.20), c2=(0.36, 0.34, 0.35), scale=4.0):
    return _noise_mix(mat(name, c1, rough=0.85), c1, c2, scale=scale, bump=0.35)


def mat_wood(name, c1=(0.18, 0.09, 0.04), c2=(0.36, 0.2, 0.09)):
    m = mat(name, c1, rough=0.55)
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (1, 14, 1)  # le venature allungate
    nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
    n = nt.nodes.new("ShaderNodeTexNoise")
    n.inputs["Scale"].default_value = 3
    n.inputs["Detail"].default_value = 10
    n.inputs["Distortion"].default_value = 2.5
    nt.links.new(mp.outputs["Vector"], n.inputs["Vector"])
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].color = (*c1, 1)
    ramp.color_ramp.elements[1].color = (*c2, 1)
    nt.links.new(n.outputs["Fac"], ramp.inputs["Fac"])
    nt.links.new(ramp.outputs["Color"], b.inputs["Base Color"])
    return m


def mat_gold(name="Gold"):
    return mat(name, (1.0, 0.72, 0.25), rough=0.25, metal=1.0)


def mat_metal(name="Iron", c=(0.22, 0.22, 0.25), rough=0.4):
    return mat(name, c, rough=rough, metal=1.0)


def mat_tiles(name, c1, c2, mortar=(0.05, 0.045, 0.05), scale=1.0):
    """Lastre di pietra con la malta, un po' diverse una dall'altra"""
    m = mat(name, c1, rough=0.8)
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    tc = nt.nodes.new("ShaderNodeTexCoord")
    br = nt.nodes.new("ShaderNodeTexBrick")
    br.offset = 0.0
    br.inputs["Color1"].default_value = (*c1, 1)
    br.inputs["Color2"].default_value = (*c2, 1)
    br.inputs["Mortar"].default_value = (*mortar, 1)
    br.inputs["Scale"].default_value = scale
    br.inputs["Mortar Size"].default_value = 0.025
    br.inputs["Brick Width"].default_value = 1.0
    br.inputs["Row Height"].default_value = 1.0
    nt.links.new(tc.outputs["Object"], br.inputs["Vector"])
    n = nt.nodes.new("ShaderNodeTexNoise")
    n.inputs["Scale"].default_value = 8
    n.inputs["Detail"].default_value = 6
    nt.links.new(tc.outputs["Object"], n.inputs["Vector"])
    mix = nt.nodes.new("ShaderNodeMix")
    mix.data_type = 'RGBA'
    mix.blend_type = 'MULTIPLY'
    mix.inputs["Factor"].default_value = 0.35
    nt.links.new(br.outputs["Color"], mix.inputs["A"])
    nt.links.new(n.outputs["Color"], mix.inputs["B"])
    nt.links.new(mix.outputs["Result"], b.inputs["Base Color"])
    bm = nt.nodes.new("ShaderNodeBump")
    bm.inputs["Strength"].default_value = 0.6
    bm.invert = True
    nt.links.new(br.outputs["Fac"], bm.inputs["Height"])
    nt.links.new(bm.outputs["Normal"], b.inputs["Normal"])
    return m


# ---------------------------------------------------------------- forme

def _finish(o, m=None, bevel=0.0, smooth=False, segments=3):
    if m:
        o.data.materials.append(m)
    if bevel > 0:
        md = o.modifiers.new("Bevel", 'BEVEL')
        md.width = bevel
        md.segments = segments
        md.limit_method = 'ANGLE'
    if smooth:
        for p in o.data.polygons:
            p.use_smooth = True
    return o


def box(loc, size, m=None, bevel=0.02, rot=(0, 0, 0)):
    bpy.ops.mesh.primitive_cube_add(location=loc, rotation=tuple(math.radians(a) for a in rot))
    o = bpy.context.object
    o.scale = (size[0] / 2, size[1] / 2, size[2] / 2)
    bpy.ops.object.transform_apply(scale=True)
    return _finish(o, m, bevel)


def cyl(loc, r, h, m=None, bevel=0.02, verts=48, rot=(0, 0, 0)):
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=r, depth=h, location=loc, rotation=tuple(math.radians(a) for a in rot))
    o = bpy.context.object
    return _finish(o, m, bevel, smooth=True)


def sphere(loc, r, m=None, scale=(1, 1, 1), seg=48):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=seg, ring_count=seg // 2, radius=r, location=loc)
    o = bpy.context.object
    o.scale = scale
    return _finish(o, m, smooth=True)


def torus(loc, R, r, m=None, rot=(0, 0, 0)):
    bpy.ops.mesh.primitive_torus_add(major_radius=R, minor_radius=r, location=loc, rotation=tuple(math.radians(a) for a in rot),
                                     major_segments=64, minor_segments=24)
    o = bpy.context.object
    return _finish(o, m, smooth=True)


def cone(loc, r1, r2, h, m=None, rot=(0, 0, 0), verts=32):
    bpy.ops.mesh.primitive_cone_add(vertices=verts, radius1=r1, radius2=r2, depth=h, location=loc, rotation=tuple(math.radians(a) for a in rot))
    o = bpy.context.object
    return _finish(o, m, smooth=True)


# ---------------------------------------------------------------- le stanze (sfondi)

def _rng(seed):
    import random
    return random.Random(seed)


def mat_random_color(name, c1, c2, rough=0.8, bump=0.25, scale=5.0):
    """Un colore per oggetto, a caso tra c1 e c2 (Object Info > Random), con un rumore leggero sopra e il suo rilievo"""
    m = mat(name, c1, rough=rough)
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    info = nt.nodes.new("ShaderNodeObjectInfo")
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].color = (*c1, 1)
    ramp.color_ramp.elements[1].color = (*c2, 1)
    nt.links.new(info.outputs["Random"], ramp.inputs["Fac"])
    tc = nt.nodes.new("ShaderNodeTexCoord")
    n = nt.nodes.new("ShaderNodeTexNoise")
    n.inputs["Scale"].default_value = scale
    n.inputs["Detail"].default_value = 10
    n.inputs["Roughness"].default_value = 0.65
    nt.links.new(tc.outputs["Object"], n.inputs["Vector"])
    mix = nt.nodes.new("ShaderNodeMix")
    mix.data_type = 'RGBA'
    mix.blend_type = 'MULTIPLY'
    mix.inputs["Factor"].default_value = 0.55
    nt.links.new(ramp.outputs["Color"], mix.inputs["A"])
    nt.links.new(n.outputs["Color"], mix.inputs["B"])
    nt.links.new(mix.outputs["Result"], b.inputs["Base Color"])
    bm = nt.nodes.new("ShaderNodeBump")
    bm.inputs["Strength"].default_value = bump
    nt.links.new(n.outputs["Fac"], bm.inputs["Height"])
    nt.links.new(bm.outputs["Normal"], b.inputs["Normal"])
    return m


STYLES = {
    "treasure": dict(floor=((0.10, 0.09, 0.10), (0.24, 0.22, 0.23)), wall=((0.08, 0.075, 0.09), (0.2, 0.19, 0.21)),
                     grout=(0.02, 0.018, 0.02), light=(1.0, 0.55, 0.22), ambient=(0.35, 0.38, 0.55)),
    "shop": dict(floor=((0.14, 0.07, 0.035), (0.3, 0.17, 0.08)), wall=((0.12, 0.07, 0.04), (0.24, 0.15, 0.08)),
                 grout=(0.03, 0.015, 0.01), light=(1.0, 0.62, 0.3), ambient=(0.4, 0.35, 0.45)),
    "study": dict(floor=((0.16, 0.09, 0.045), (0.3, 0.18, 0.09)), wall=((0.17, 0.15, 0.13), (0.28, 0.25, 0.22)),
                  grout=(0.03, 0.02, 0.015), light=(1.0, 0.7, 0.4), ambient=(0.4, 0.4, 0.5)),
    "garden": dict(floor=((0.14, 0.16, 0.12), (0.26, 0.29, 0.22)), wall=((0.13, 0.16, 0.14), (0.24, 0.27, 0.24)),
                   grout=(0.02, 0.03, 0.02), light=(1.0, 0.8, 0.55), ambient=(0.45, 0.5, 0.6)),
}


def room(style="treasure", seed=7):
    """Pavimento a lastre e pareti di blocchi dritte; la camera in prospettiva mostra le facce interne di quelle laterali"""
    st = STYLES[style]
    r = _rng(seed)
    W, D, H = ROOM_W, ROOM_D, WALL_H
    grout = mat("Grout", st["grout"], rough=1.0)
    box((0, 0, -0.15), (W + 2, D + 2, 0.2), grout, bevel=0)
    # Le lastre del pavimento: ognuna leggermente storta, alta e colorata a modo suo, qualcuna crepata
    tile_m = mat_random_color("Tile", *st["floor"], bump=0.35)
    n_x, n_z = 13, 9
    tw, td = W / n_x, D / n_z
    for i in range(n_x):
        for j in range(n_z):
            x = -W / 2 + tw * (i + 0.5) + r.uniform(-0.02, 0.02)
            y = -D / 2 + td * (j + 0.5) + r.uniform(-0.02, 0.02)
            h = 0.12 + r.uniform(-0.03, 0.03)
            if r.random() < 0.08:  # una lastra spezzata in due
                for k in (-1, 1):
                    box((x + k * tw * 0.24, y, h / 2 - 0.08), (tw * 0.46, td * 0.9, h), tile_m, bevel=0.035,
                        rot=(r.uniform(-2, 2), r.uniform(-2, 2), r.uniform(-4, 4)))
            else:
                box((x, y, h / 2 - 0.08), (tw * 0.93, td * 0.93, h), tile_m, bevel=0.04,
                    rot=(r.uniform(-1.2, 1.2), r.uniform(-1.2, 1.2), r.uniform(-1.5, 1.5)))
    # Le pareti: file di blocchi di pietra di larghezze diverse
    block_m = mat_random_color("Block", *st["wall"], bump=0.5, scale=3)
    def wall_row(z, length, make):
        x = -length / 2
        while x < length / 2 - 0.05:
            w = min(r.uniform(0.7, 1.4), length / 2 - x)
            make(x + w / 2, z, w)
            x += w
    rows = 6
    rh = H / rows
    for k in range(rows):
        z = rh * (k + 0.5)
        off = r.uniform(-0.3, 0.3)
        wall_row(z, W + 1.8, lambda cx, cz, w: box((cx + off * 0.1, D / 2 + 0.3 + r.uniform(-0.03, 0.03), cz),
                                                   (w - 0.05, 0.55, rh - 0.05), block_m, bevel=0.05))
        for sx in (-1, 1):
            def side(cy, cz, w, sx=sx):  # le pareti laterali, dritte: si vedono per lo scorcio della camera
                box((sx * (W / 2 + 0.3), cy, cz), (0.55, w - 0.05, rh - 0.05), block_m, bevel=0.05)
            wall_row(z, D + 1.2, side)
    # Lo zoccolo alla base delle pareti e il bordo davanti
    trim_m = mat_random_color("Trim", (0.05, 0.045, 0.05), (0.1, 0.09, 0.1), bump=0.3)
    box((0, -D / 2 - 0.4, 0.22), (W + 3.2, 0.8, 0.5), trim_m, bevel=0.05)
    box((0, D / 2 - 0.02, 0.1), (W, 0.22, 0.25), trim_m, bevel=0.04)
    for sx in (-1, 1):
        box((sx * (W / 2 - 0.06), 0, 0.1), (0.22, D, 0.25), trim_m, bevel=0.04)
    # Le colonne sulla parete di fondo
    for x in (-4.5, 4.5):
        box((x, D / 2 + 0.02, H / 2), (0.55, 0.45, H + 0.1), trim_m, bevel=0.06)
        box((x, D / 2 - 0.02, H + 0.05), (0.75, 0.6, 0.18), trim_m, bevel=0.04)
        box((x, D / 2 - 0.02, 0.1), (0.75, 0.6, 0.2), trim_m, bevel=0.04)
    # Detriti, ciottoli e qualche moneta per terra, lungo le pareti
    pebble_m = mat_random_color("Pebble", *st["wall"], bump=0.2)
    for _ in range(26):
        side = r.choice(("back", "left", "right"))
        if side == "back":
            x, y = r.uniform(-W / 2 + 0.4, W / 2 - 0.4), D / 2 - r.uniform(0.25, 0.6)
        else:
            x, y = (1 if side == "right" else -1) * (W / 2 - r.uniform(0.25, 0.6)), r.uniform(-D / 2 + 0.4, D / 2 - 0.4)
        sz = r.uniform(0.06, 0.18)
        sphere((x, y, 0.05), sz, pebble_m, scale=(1, r.uniform(0.7, 1.2), 0.6), seg=12)
    # Le torce con la luce calda, l'ambiente freddo e debole
    torch_m = mat_wood("Torch")
    iron = mat_metal()
    fire_m = mat("Fire", (1, 0.5, 0.1), emit=(1.0, 0.5, 0.12), emit_strength=40)
    for x in (-2.2, 2.2):
        box((x, D / 2 - 0.02, 1.45), (0.22, 0.12, 0.3), iron, bevel=0.02)
        cyl((x, D / 2 - 0.2, 1.65), 0.06, 0.55, torch_m, rot=(30, 0, 0))
        cone((x, D / 2 - 0.36, 1.95), 0.13, 0.17, 0.16, iron, verts=16)
        sphere((x, D / 2 - 0.36, 2.12), 0.13, fire_m, scale=(1, 1, 1.7), seg=16)
        light_point((x, D / 2 - 0.9, 2.2), energy=420, color=st["light"], radius=0.25)
    light_sun(rot=(35, 0, -30), energy=0.9, color=st["ambient"], angle=25)
    light_point((0, -2, 5.5), energy=380, color=(1, 0.85, 0.7), radius=3)
    w = bpy.context.scene.world.node_tree.nodes["Background"]
    w.inputs[0].default_value = (*st["ambient"], 1)
    w.inputs[1].default_value = 0.08


def room_camera(res=(1600, 1100)):
    return camera(target=(0, 0.5, 0), tilt=38, dist=21, lens=46, res=res)


def build_room(repo, style):
    reset()
    room(style)
    room_camera()
    render(os.path.join(repo, "assets", "sprites", f"room_{style}.png"))


# ---------------------------------------------------------------- gli oggetti

# Pixel per metro al centro dello sfondo: la camera della stanza (prospettiva, lente 46 su 36 mm, a 21 m) vede 16,4 m in
# 1600 pixel. Gli oggetti si renderizzano ortografici con la stessa inclinazione e la stessa scala
PX_PER_M = 1600 / (21 * 36 / 46)
TILT_OBJ = 38


def object_lights(warm=(1.0, 0.75, 0.5)):
    light_sun(rot=(40, 0, -35), energy=4.5, color=warm, angle=12)   # la luce principale, calda, dall'alto a sinistra
    light_sun(rot=(60, 0, 140), energy=1.6, color=(0.55, 0.65, 1.0), angle=30)  # il riempimento freddo
    light_sun(rot=(-65, 0, 10), energy=2.5, color=(1.0, 0.85, 0.7), angle=10)  # il controluce, per il bordo
    w = bpy.context.scene.world.node_tree.nodes["Background"]
    w.inputs[0].default_value = (0.35, 0.33, 0.4, 1)
    w.inputs[1].default_value = 0.35


def sprite(repo, name, build, size=(256, 256), center_z=0.5, frames=None, meta=None):
    """Renderizza un oggetto (build() lo costruisce all'origine, appoggiato a z=0) come sprite. frames: una lista di valori
    passati a build(f) per le animazioni (nome_0.png, nome_1.png, ...). In sprites.json va il punto a terra (0,0,0) in pixel"""
    import json
    from bpy_extras.object_utils import world_to_camera_view
    out = os.path.join(repo, "assets", "sprites")
    index_path = os.path.join(out, "sprites.json")
    index = json.load(open(index_path)) if os.path.exists(index_path) else {}
    for k, f in enumerate(frames if frames is not None else [None]):
        reset()
        object_lights()
        build() if f is None else build(f)
        ortho = size[0] / PX_PER_M
        cam = camera(target=(0, 0, center_z), tilt=TILT_OBJ, dist=40, ortho=ortho, res=size)
        bpy.context.view_layer.update()
        g = world_to_camera_view(bpy.context.scene, cam, __import__("mathutils").Vector((0, 0, 0)))
        fname = name if frames is None else f"{name}_{k}"
        render(os.path.join(out, fname + ".png"))
        index[fname] = {"w": size[0], "h": size[1], "foot": [round(g.x * size[0], 1), round((1 - g.y) * size[1], 1)],
                        "px_per_m": round(PX_PER_M, 2), **(meta or {})}
    os.makedirs(out, exist_ok=True)
    json.dump(index, open(index_path, "w"), indent=1, sort_keys=True)


def m_pedestal():
    st = mat_random_color("Ped", (0.34, 0.32, 0.33), (0.46, 0.44, 0.45), bump=0.4, scale=4)
    dark = mat_random_color("PedD", (0.2, 0.19, 0.2), (0.28, 0.27, 0.28), bump=0.3)
    box((0, 0, 0.07), (0.95, 0.95, 0.14), dark, bevel=0.04)
    box((0, 0, 0.42), (0.66, 0.66, 0.6), st, bevel=0.05)
    box((0, 0, 0.77), (0.88, 0.88, 0.12), dark, bevel=0.04)


def m_dragon(broken=False):
    stone = mat_random_color("Drag", (0.14, 0.17, 0.13), (0.22, 0.26, 0.2), bump=0.6, scale=6)
    base = mat_random_color("Base", (0.12, 0.115, 0.12), (0.2, 0.19, 0.2), bump=0.4)
    gold = mat_gold()
    cyl((0, 0, 0.15), 1.05, 0.3, base, bevel=0.05)
    if broken:
        cyl((0, 0, 0.42), 0.85, 0.25, base, bevel=0.06, rot=(4, -3, 0))
        r = _rng(3)
        for i in range(14):
            a = r.uniform(0, 6.28)
            d = r.uniform(0.1, 1.3)
            box((math.cos(a) * d, math.sin(a) * d, 0.55 + r.uniform(0, 0.3)), (r.uniform(0.15, 0.35),) * 3,
                stone if i % 3 else base, bevel=0.03, rot=(r.uniform(0, 90), r.uniform(0, 90), r.uniform(0, 90)))
        for i in range(10):
            a = r.uniform(0, 6.28)
            cyl((math.cos(a) * r.uniform(0.2, 1.4), math.sin(a) * r.uniform(0.2, 1.0), 0.33), 0.09, 0.025, gold, rot=(r.uniform(0, 40), 0, 0))
        return
    cyl((0, 0, 0.45), 0.85, 0.3, base, bevel=0.05)
    r = _rng(5)
    for i in range(46):  # il mucchio d'oro
        a = r.uniform(0, 6.28)
        d = r.uniform(0, 0.7)
        cyl((math.cos(a) * d, math.sin(a) * d, 0.62 + (0.7 - d) * 0.3 + r.uniform(0, 0.05)), 0.09, 0.025, gold,
            rot=(r.uniform(0, 50), r.uniform(0, 50), 0))
    # Il busto: il collo che esce dall'oro, curvo, e la testa di tre quarti con muso, mascella, corna, cresta, occhi
    neck = [(0.0, 0.15, 0.7, 0.3), (0.02, 0.1, 1.0, 0.27), (0.06, 0.0, 1.3, 0.24), (0.1, -0.12, 1.58, 0.22), (0.14, -0.22, 1.82, 0.21)]
    for x, y, z, rad in neck:
        sphere((x, y, z), rad, stone, scale=(1, 1, 1.1))
    for k, (x, y, z, rad) in enumerate(neck[1:]):  # la cresta sulla nuca
        cone((x, y + rad * 0.9, z + 0.05), 0.07, 0.0, 0.22, stone, rot=(-60, 0, 0))
    hx, hy, hz = 0.2, -0.38, 2.02
    sphere((hx, hy, hz), 0.27, stone, scale=(1.0, 1.15, 0.9))                    # il cranio
    sphere((hx + 0.08, hy - 0.34, hz - 0.08), 0.17, stone, scale=(1.0, 1.7, 0.75))  # il muso
    sphere((hx + 0.08, hy - 0.3, hz - 0.2), 0.14, stone, scale=(1.0, 1.6, 0.5))     # la mascella
    for sx in (-1, 1):
        sphere((hx + 0.08 + sx * 0.08, hy - 0.6, hz - 0.03), 0.03, mat("Nose", (0.02, 0.02, 0.02)))
        horn = mat("Horn", (0.85, 0.8, 0.68), rough=0.45)
        cone((hx + sx * 0.17, hy + 0.12, hz + 0.24), 0.07, 0.0, 0.5, horn, rot=(-55, sx * 25, 0))
        sphere((hx + sx * 0.15, hy - 0.2, hz + 0.08), 0.055, mat("Eye", (1, 0.8, 0.1), emit=(1, 0.7, 0.05), emit_strength=12))
        cone((hx + sx * 0.12, hy - 0.12, hz + 0.16), 0.05, 0.0, 0.12, stone, rot=(-30, sx * 30, 0))  # le sopracciglia
    for k in range(4):  # i denti
        cone((hx - 0.06 + k * 0.05, hy - 0.5, hz - 0.15), 0.018, 0.0, 0.07, mat("Tooth", (0.9, 0.88, 0.8)), rot=(180, 0, 0))
    # le ali chiuse dietro, e la coda attorno al mucchio
    for sx in (-1, 1):
        cone((sx * 0.38, 0.35, 1.25), 0.45, 0.02, 0.9, stone, rot=(-20, sx * 35, 0))
    torus((0, 0, 0.72), 0.78, 0.09, stone, rot=(0, 0, 0))


def m_key():
    g = mat_gold()
    torus((-0.28, 0, 0.12), 0.14, 0.045, g, rot=(0, 0, 0))
    cyl((0.08, 0, 0.12), 0.04, 0.55, g, rot=(0, 90, 0))
    box((0.3, 0, 0.06), (0.06, 0.05, 0.12), g, bevel=0.01)
    box((0.2, 0, 0.065), (0.05, 0.05, 0.1), g, bevel=0.01)


def m_bomb():
    b = mat("Bomb", (0.05, 0.05, 0.06), rough=0.25, metal=0.2)
    sphere((0, 0, 0.32), 0.3, b)
    cyl((0, 0, 0.64), 0.09, 0.08, mat_metal(), bevel=0.01)
    cyl((0.04, 0, 0.76), 0.022, 0.18, mat_wood("Fuse", (0.3, 0.2, 0.1), (0.45, 0.32, 0.2)), rot=(0, 25, 0))


def m_coins():
    g = mat_gold()
    r = _rng(2)
    for i in range(6):
        cyl((r.uniform(-0.05, 0.05), r.uniform(-0.05, 0.05), 0.025 + i * 0.05), 0.2, 0.045, g, rot=(r.uniform(-4, 4), r.uniform(-4, 4), 0))
    for i in range(3):
        cyl((0.3 + i * 0.08, -0.1 + i * 0.1, 0.03), 0.2, 0.045, g, rot=(r.uniform(-20, 20), r.uniform(0, 30), 0))


def m_padlock(open_=0.0):
    g = mat_gold()
    st = mat_metal("Shackle", (0.7, 0.7, 0.74), rough=0.25)
    box((0, 0, 0.24), (0.42, 0.18, 0.36), g, bevel=0.05)
    torus((0, 0, 0.44 + open_ * 0.12), 0.14, 0.035, st, rot=(90, 0, 0))
    cyl((0, -0.095, 0.22), 0.04, 0.02, mat("Hole", (0.01, 0.01, 0.01)), rot=(90, 0, 0))


def m_door(angle=0.0, style="wood", inset=False):
    wall = mat_random_color("DW", (0.13, 0.12, 0.14), (0.24, 0.22, 0.25), bump=0.5, scale=3)
    frame = mat_random_color("DF", (0.07, 0.065, 0.07), (0.13, 0.12, 0.13), bump=0.3)
    wood = mat_wood("Door")
    iron = mat_metal()
    # il muro con l'arco della porta (non nella versione da incastrare nella parete di fondo della stanza)
    r = _rng(11)
    for k in range(0 if inset else 6):
        z = 0.25 + k * 0.5
        x = -3.0
        while x < 3.0:
            w = r.uniform(0.6, 1.1)
            cx = x + w / 2
            if not (abs(cx) < 1.15 + w / 2 - 0.05 and z < 2.6):
                box((cx, 0.3, z), (w - 0.04, 0.6, 0.46), wall, bevel=0.04)
            x += w
    for sx in (-1, 1):
        box((sx * 1.15, 0.2, 1.3), (0.3, 0.7, 2.6), frame, bevel=0.05)
    box((0, 0.2, 2.75), (2.6, 0.7, 0.35), frame, bevel=0.05)
    # il buio, e la luce dietro la porta
    box((0, 0.55, 1.3), (2.0, 0.1, 2.6), mat("Light", (1, 0.8, 0.5), emit=(1, 0.75, 0.45), emit_strength=1.6 if angle else 0))
    # l'anta: assi, fasce di ferro, la maniglia; gira sul cardine di sinistra
    pivot = bpy.data.objects.new("Hinge", None)
    bpy.context.scene.collection.objects.link(pivot)
    pivot.location = (-1.0, 0.05, 0)
    parts = []
    for i in range(5):
        parts.append(box((-0.8 + i * 0.4, 0.05, 1.3), (0.38, 0.12, 2.56), wood, bevel=0.02))
    for z in (0.5, 1.3, 2.1):
        parts.append(box((0, -0.03, z), (1.95, 0.04, 0.14), iron, bevel=0.01))
    parts.append(sphere((0.75, -0.1, 1.25), 0.07, mat_gold()))
    for p in parts:
        p.parent = pivot
        p.location.x += 1.0
        p.location.y -= 0.05
    pivot.rotation_euler = (0, 0, math.radians(angle))
    # il pavimento davanti
    if not inset:
        box((0, -1.0, -0.05), (6, 2.4, 0.1), mat_random_color("DFl", (0.1, 0.09, 0.1), (0.18, 0.16, 0.17), bump=0.3), bevel=0.02)
    else:  # il vano scuro dietro l'anta, e la soglia
        box((0, 0.5, 1.3), (2.0, 0.2, 2.6), mat("Dark", (0.01, 0.008, 0.01), rough=1), bevel=0)
        box((0, 0.0, 0.03), (2.3, 0.7, 0.06), frame, bevel=0.02)


def build_pedestal(repo):
    sprite(repo, "pedestal", m_pedestal, size=(192, 224), center_z=0.45)


def build_dragon(repo):
    sprite(repo, "dragon", m_dragon, size=(384, 448), center_z=1.15)
    sprite(repo, "dragon_broken", lambda: m_dragon(True), size=(384, 448), center_z=1.15)


def build_props(repo):
    sprite(repo, "key", m_key, size=(160, 128), center_z=0.12)
    sprite(repo, "bomb", m_bomb, size=(128, 160), center_z=0.4)
    sprite(repo, "coins", m_coins, size=(160, 128), center_z=0.15)
    sprite(repo, "padlock", m_padlock, size=(128, 160), center_z=0.3)


def build_door(repo):
    sprite(repo, "door", m_door, size=(720, 640), center_z=1.4, frames=[0, -20, -45, -70, -95, -110])
    sprite(repo, "wdoor", lambda a: m_door(a, inset=True), size=(320, 352), center_z=1.4, frames=[0, -20, -45, -70, -95, -110])


def map_table():
    """Il tavolo con la pergamena, visto come le stanze: lo sfondo della mappa"""
    wood = mat_wood("Table", (0.12, 0.06, 0.03), (0.26, 0.14, 0.06))
    box((0, 0, -0.3), (17, 12, 0.5), wood, bevel=0.06)
    parch = _noise_mix(mat("Parch", (0.75, 0.62, 0.42), rough=0.9), (0.55, 0.42, 0.26), (0.86, 0.74, 0.54), scale=2.5, bump=0.15)
    box((0, 0.2, 0.0), (14.4, 8.6, 0.04), parch, bevel=0.01)
    roll = _noise_mix(mat("Roll", (0.7, 0.58, 0.4), rough=0.9), (0.5, 0.38, 0.24), (0.8, 0.68, 0.5), scale=3, bump=0.1)
    for sx in (-1, 1):
        cyl((sx * 7.3, 0.2, 0.18), 0.28, 8.8, roll, rot=(90, 0, 0))
    # un calamaio, una piuma, una candela: per la scala
    ink = mat("Ink", (0.02, 0.02, 0.04), rough=0.15)
    cyl((-7.6, -4.8, 0.25), 0.35, 0.5, ink, bevel=0.03)
    cone((-7.2, -4.4, 0.9), 0.05, 0.0, 1.6, mat("Quill", (0.9, 0.88, 0.85), rough=0.6), rot=(0, 40, 30))
    cyl((7.6, -4.6, 0.5), 0.22, 1.0, mat("Wax", (0.9, 0.86, 0.75), rough=0.5), bevel=0.02)
    sphere((7.6, -4.6, 1.12), 0.1, mat("Flame", (1, 0.6, 0.2), emit=(1, 0.6, 0.2), emit_strength=30), scale=(1, 1, 1.8))
    light_point((7.6, -4.6, 1.6), energy=250, color=(1, 0.6, 0.3), radius=0.3)
    light_sun(rot=(30, 0, -25), energy=3.0, color=(1, 0.9, 0.8), angle=10)
    light_sun(rot=(60, 0, 150), energy=0.8, color=(0.5, 0.6, 1.0), angle=30)


def build_map(repo):
    reset()
    map_table()
    camera(target=(0, 0.2, 0), tilt=34, dist=17.5, lens=40, res=(1600, 1100))
    render(os.path.join(repo, "assets", "sprites", "map_table.png"))

    def medal():  # la pedina: un disco di bronzo in piedi su una base, il simbolo lo disegna il gioco
        bronze = mat("Bronze", (0.55, 0.35, 0.15), rough=0.35, metal=1.0)
        base = mat_random_color("MB", (0.15, 0.14, 0.15), (0.22, 0.21, 0.22), bump=0.3)
        cyl((0, 0, 0.06), 0.42, 0.12, base, bevel=0.03)
        cyl((0, 0.0, 0.5), 0.42, 0.1, bronze, bevel=0.03, rot=(65, 0, 0))
        torus((0, 0.0, 0.5), 0.42, 0.04, bronze, rot=(65, 0, 0))
        box((0, 0.08, 0.2), (0.1, 0.08, 0.3), bronze, bevel=0.02)
    sprite(repo, "medal", medal, size=(128, 144), center_z=0.45)


def build_all(repo):
    for st in ("treasure", "shop", "study", "garden"):
        build_room(repo, st)
    build_pedestal(repo)
    build_dragon(repo)
    build_props(repo)
    build_door(repo)
    build_map(repo)


if __name__ == "__main__" and "--" in sys.argv:
    args = sys.argv[sys.argv.index("--") + 1:]
    if len(args) > 1:  # solo alcuni: blender -b -P studify_sprites.py -- <repo> room_treasure ...
        for what in args[1:]:
            globals()["build_" + what.split(":")[0]](args[0], *what.split(":")[1:])
    else:
        build_all(args[0])
