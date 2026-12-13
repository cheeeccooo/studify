# La statua del drago (la statua del branch 2d, rifatta): da eseguire in Blender. Costruisce i pezzi (basamento, corpo,
# zampe, collo, testa, corna, denti, cresta, coda, ali), li fonde in una pelle sola chiusa (remesh a voxel) con i colori
# dei pezzi, la alleggerisce e la rompe in frammenti (tools/models/fracture.py) in assets/models/statua.frac.
# Il mucchio d'oro non c'è: sono monete vere, nel gioco.
import math
import os

import bmesh
import bpy
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__)) if "__file__" in globals() else r"c:/Users/FC/Table/Cpp/Studify/studify/tools/models"
ROOT = os.path.dirname(os.path.dirname(HERE))

COLORS = {
    'pietra': (92, 88, 92), 'pietra_scura': (72, 68, 72), 'scaglie': (86, 104, 82), 'ventre': (112, 120, 98), 'ala': (66, 80, 64),
    'corno': (214, 202, 176), 'occhio': (255, 200, 60), 'nero': (24, 20, 20),
}


def build():
    for o in list(bpy.data.objects):
        bpy.data.objects.remove(o)
    for c in (bpy.data.meshes, bpy.data.materials):
        for x in list(c):
            c.remove(x)
    for c in list(bpy.data.collections):
        bpy.data.collections.remove(c)
    col = bpy.data.collections.new("Statua")
    bpy.context.scene.collection.children.link(col)

    def finish(o, m):
        me = o.data
        ca = me.color_attributes.new("Col", 'BYTE_COLOR', 'CORNER')
        c = COLORS[m]
        for dd in ca.data:
            dd.color_srgb = (c[0] / 255, c[1] / 255, c[2] / 255, 1)
        for p in me.polygons:
            p.use_smooth = True
        return o

    def from_bm(name, bm, m):
        me = bpy.data.meshes.new(name)
        bm.to_mesh(me)
        bm.free()
        o = bpy.data.objects.new(name, me)
        col.objects.link(o)
        return finish(o, m)

    def apply_mods(o):
        dg = bpy.context.evaluated_depsgraph_get()
        me = bpy.data.meshes.new_from_object(o.evaluated_get(dg))
        o.modifiers.clear()
        old = o.data
        o.data = me
        bpy.data.meshes.remove(old)

    def cyl(name, r, z0, h, m, seg=48):
        bm = bmesh.new()
        bmesh.ops.create_cone(bm, cap_ends=True, segments=seg, radius1=r, radius2=r, depth=h)
        bmesh.ops.translate(bm, verts=bm.verts, vec=(0, 0, z0 + h / 2))
        return from_bm(name, bm, m)

    def ellipsoid(name, c, r, m, rot=(0, 0, 0)):
        bm = bmesh.new()
        bmesh.ops.create_uvsphere(bm, u_segments=32, v_segments=16, radius=1)
        bmesh.ops.transform(bm, verts=bm.verts, matrix=Matrix.Diagonal((r[0], r[1], r[2], 1)))
        bmesh.ops.rotate(bm, verts=bm.verts, cent=(0, 0, 0), matrix=(Matrix.Rotation(rot[2], 4, 'Z') @ Matrix.Rotation(rot[1], 4, 'Y') @ Matrix.Rotation(rot[0], 4, 'X')))
        bmesh.ops.translate(bm, verts=bm.verts, vec=c)
        return from_bm(name, bm, m)

    def tube(name, pts, m, subd=2):
        me = bpy.data.meshes.new(name)
        me.from_pydata([p[:3] for p in pts], [(i, i + 1) for i in range(len(pts) - 1)], [])
        o = bpy.data.objects.new(name, me)
        col.objects.link(o)
        o.modifiers.new("skin", 'SKIN')
        me.skin_vertices[0].data[0].use_root = True
        for i, p in enumerate(pts):
            me.skin_vertices[0].data[i].radius = (p[3], p[3])
        sd = o.modifiers.new("sub", 'SUBSURF')
        sd.levels = sd.render_levels = subd
        apply_mods(o)
        return finish(o, m)

    def cone(name, base, tip, r, m, seg=10):
        bm = bmesh.new()
        bmesh.ops.create_cone(bm, cap_ends=True, segments=seg, radius1=r, radius2=0.002, depth=1)
        bmesh.ops.translate(bm, verts=bm.verts, vec=(0, 0, 0.5))
        d = Vector(tip) - Vector(base)
        rot = d.normalized().to_track_quat('Z', 'Y').to_matrix().to_4x4()
        bmesh.ops.transform(bm, verts=bm.verts, matrix=Matrix.Translation(base) @ rot @ Matrix.Diagonal((1, 1, d.length, 1)))
        return from_bm(name, bm, m)

    def solid_sheet(name, bm, m, thickness):
        me = bpy.data.meshes.new(name)
        bm.to_mesh(me)
        bm.free()
        o = bpy.data.objects.new(name, me)
        col.objects.link(o)
        so = o.modifiers.new("s", 'SOLIDIFY')
        so.thickness = thickness
        so.offset = 0
        apply_mods(o)
        return finish(o, m)

    # il basamento a due gradini con il bordo
    cyl("base_giu", 1.25, 0.0, 0.3, 'pietra_scura')
    cyl("base_su", 1.05, 0.3, 0.35, 'pietra')
    cyl("base_bordo", 1.1, 0.6, 0.06, 'pietra_scura')
    # il corpo accovacciato
    ellipsoid("busto", (0, 0.22, 1.05), (0.42, 0.5, 0.5), 'scaglie', rot=(0.25, 0, 0))
    ellipsoid("ventre", (0, -0.06, 1.02), (0.31, 0.22, 0.4), 'ventre', rot=(0.15, 0, 0))
    for sx in (-1, 1):
        ellipsoid(f"anca{sx}", (sx * 0.38, 0.38, 0.86), (0.25, 0.4, 0.27), 'scaglie')
        ellipsoid(f"piede_dietro{sx}", (sx * 0.44, 0.02, 0.71), (0.14, 0.24, 0.08), 'scaglie')
        tube(f"zampa{sx}", [(sx * 0.27, -0.02, 1.2, 0.12), (sx * 0.31, -0.22, 0.9, 0.09), (sx * 0.33, -0.36, 0.74, 0.075)], 'scaglie')
        ellipsoid(f"zampa_piede{sx}", (sx * 0.34, -0.44, 0.7), (0.1, 0.15, 0.06), 'scaglie')
        for k in (-1, 0, 1):  # gli artigli
            cone(f"artiglio{sx}{k}", (sx * 0.34 + k * 0.05, -0.55, 0.7), (sx * 0.34 + k * 0.06, -0.66, 0.66), 0.02, 'corno', 8)
            cone(f"artiglio_d{sx}{k}", (sx * 0.44 + k * 0.05, -0.2, 0.71), (sx * 0.44 + k * 0.06, -0.31, 0.67), 0.02, 'corno', 8)
    # il collo: dritto, sale dal petto
    neck = [(0, 0.12, 1.2, 0.3), (0, 0.08, 1.5, 0.24), (0, 0.04, 1.8, 0.21), (0, 0.0, 2.05, 0.19), (0, -0.05, 2.27, 0.18)]
    tube("collo", neck, 'scaglie')
    # la testa, innestata sulla cima del collo
    hx, hy, hz = 0.0, -0.24, 2.4
    ellipsoid("cranio", (hx, hy, hz), (0.23, 0.3, 0.21), 'scaglie', rot=(-0.15, 0, 0))
    ellipsoid("muso", (hx, hy - 0.3, hz - 0.08), (0.15, 0.24, 0.12), 'scaglie', rot=(-0.12, 0, 0))
    ellipsoid("mascella", (hx, hy - 0.24, hz - 0.22), (0.13, 0.24, 0.065), 'ventre', rot=(0.12, 0, 0))
    for sx in (-1, 1):
        ellipsoid(f"arcata{sx}", (hx + sx * 0.12, hy - 0.16, hz + 0.12), (0.09, 0.12, 0.05), 'scaglie', rot=(0, sx * 0.3, 0))
        ellipsoid(f"occhio{sx}", (hx + sx * 0.15, hy - 0.2, hz + 0.05), (0.05, 0.04, 0.035), 'occhio')
        ellipsoid(f"narice{sx}", (hx + sx * 0.06, hy - 0.52, hz - 0.03), (0.025, 0.02, 0.018), 'nero')
        tube(f"corno{sx}", [(hx + sx * 0.15, hy + 0.08, hz + 0.15, 0.06), (hx + sx * 0.27, hy + 0.27, hz + 0.47, 0.045),
                            (hx + sx * 0.34, hy + 0.5, hz + 0.6, 0.025), (hx + sx * 0.36, hy + 0.66, hz + 0.6, 0.008)], 'corno')
    for k in range(5):  # i denti
        x = hx - 0.09 + k * 0.045
        cone(f"dente{k}", (x, hy - 0.42 + abs(k - 2) * 0.03, hz - 0.15), (x, hy - 0.43 + abs(k - 2) * 0.03, hz - 0.23), 0.016, 'corno', 6)
    # la cresta: gli spuntoni nascono dentro la pelle (dietro il collo, e sulla nuca dentro il cranio) e ne escono
    for i, p in enumerate(neck[1:]):
        base = Vector(p[:3]) + Vector((0, p[3] * 0.7, 0))
        cone(f"cresta{i}", base, base + Vector((0, 0.17, 0.12)), 0.05, 'pietra_scura', 8)
    nuca = Vector((hx, hy + 0.2, hz + 0.1))  # dentro il cranio
    cone("cresta_nuca", nuca, nuca + Vector((0, 0.2, 0.2)), 0.055, 'pietra_scura', 8)
    # la coda intorno al basamento
    pts = [(0.1, 0.62, 0.95, 0.2), (0.25, 0.82, 0.82, 0.18)]
    for i in range(18):
        a = 7.75 - i * 0.24
        pts.append((math.cos(a) * 0.93, 0.05 + math.sin(a) * 0.93, 0.76 + math.sin(i * 0.7) * 0.03, 0.16 - i * 0.0075))
    tube("coda", pts, 'scaglie')
    tip = Vector(pts[-1][:3])
    dd = (tip - Vector(pts[-2][:3])).normalized()
    side = dd.cross(Vector((0, 0, 1))).normalized()
    bm = bmesh.new()
    vs = [bm.verts.new(tip), bm.verts.new(tip + dd * 0.1 + side * 0.09), bm.verts.new(tip + dd * 0.24), bm.verts.new(tip + dd * 0.1 - side * 0.09)]
    bm.faces.new(vs)
    solid_sheet("coda_punta", bm, 'pietra_scura', 0.05)
    # le ali: braccio, dita, membrana sottile centrata sulle ossa (le ossa sporgono da tutte e due le parti), le venature
    # tra le dita in rilievo dentro e fuori, l'artiglio sul gomito
    for sx in (-1, 1):
        root = Vector((sx * 0.3, 0.42, 1.38))
        elbow = Vector((sx * 0.62, 0.62, 2.05))
        tipw = Vector((sx * 0.98, 0.66, 2.55))
        fingers = [Vector((sx * 1.02, 0.58, 1.75)), Vector((sx * 0.98, 0.54, 1.25)), Vector((sx * 0.78, 0.5, 0.95))]
        tube(f"ala_osso{sx}", [(*root, 0.075), (*elbow, 0.06), (*tipw, 0.022)], 'scaglie', 1)
        for k, f in enumerate(fingers):
            tube(f"ala_dito{sx}{k}", [(*elbow, 0.042), (*((elbow + f) / 2), 0.032), (*f, 0.016)], 'scaglie', 1)
        ring = [tipw] + fingers + [root]
        # le venature: dal gomito verso il bordo, a metà tra un dito e l'altro
        for i in range(len(ring) - 1):
            mid_edge = ring[i].lerp(ring[i + 1], 0.5)
            tube(f"ala_vena{sx}{i}", [(*elbow.lerp(mid_edge, 0.18), 0.024), (*elbow.lerp(mid_edge, 0.6), 0.02), (*elbow.lerp(mid_edge, 0.92), 0.012)], 'scaglie', 1)
        cone(f"ala_artiglio{sx}", elbow + Vector((0, -0.02, 0.03)), elbow + Vector((sx * 0.05, -0.1, 0.17)), 0.035, 'corno', 8)
        bm = bmesh.new()
        ce = bm.verts.new(elbow)
        pts2 = []
        for i in range(len(ring) - 1):
            a, b = ring[i], ring[i + 1]
            for t in (0.0, 0.5):
                q = a.lerp(b, t)
                pts2.append(q.lerp((q + elbow) / 2, 0.12 * math.sin(t * math.pi)))  # il bordo a festoni
        pts2.append(ring[-1])
        vv = [bm.verts.new(q) for q in pts2]
        for i in range(len(vv) - 1):
            bm.faces.new((ce, vv[i], vv[i + 1]))
        bmesh.ops.subdivide_edges(bm, edges=bm.edges[:], cuts=2, use_grid_fill=True)
        solid_sheet(f"ala_membrana{sx}", bm, 'ala', 0.035)

    # tutto insieme (la sorgente dei colori), poi una pelle sola
    objs = list(col.objects)
    src_me = bpy.data.meshes.new("statua_src")
    bm = bmesh.new()
    for o in objs:
        bm.from_mesh(o.data)
    bm.to_mesh(src_me)
    bm.free()
    for o in objs:
        bpy.data.objects.remove(o)
    src = bpy.data.objects.new("statua_src", src_me)
    col.objects.link(src)
    dst = bpy.data.objects.new("statua", src_me.copy())
    col.objects.link(dst)
    rm = dst.modifiers.new("remesh", 'REMESH')
    rm.mode = 'VOXEL'
    rm.voxel_size = 0.018
    apply_mods(dst)
    dst.data.color_attributes.new("Col", 'BYTE_COLOR', 'CORNER')
    dt = dst.modifiers.new("colori", 'DATA_TRANSFER')
    dt.object = src
    dt.use_loop_data = True
    dt.data_types_loops = {'COLOR_CORNER'}
    dt.loop_mapping = 'POLYINTERP_NEAREST'
    dt.layers_vcol_loop_select_src = 'ALL'
    dt.layers_vcol_loop_select_dst = 'NAME'
    apply_mods(dst)
    de = dst.modifiers.new("dec", 'DECIMATE')
    de.ratio = 0.15
    apply_mods(dst)
    bm = bmesh.new()
    bm.from_mesh(dst.data)
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0005)
    bv = list({v for e in bm.edges if not e.is_manifold for v in e.verts})
    groups = []
    for v in bv:
        for g in groups:
            if (g[0].co - v.co).length < 0.05:
                g.append(v)
                break
        else:
            groups.append([v])
    for g in groups:
        bmesh.ops.pointmerge(bm, verts=g, merge_co=sum((v.co for v in g), Vector()) / len(g))
    bmesh.ops.dissolve_degenerate(bm, edges=bm.edges, dist=0.0005)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    open_edges = sum(1 for e in bm.edges if not e.is_manifold)
    bm.to_mesh(dst.data)
    bm.free()
    for p in dst.data.polygons:
        p.use_smooth = True
    m = bpy.data.materials.new("statua_colori")
    m.use_nodes = True
    nt = m.node_tree
    bsdf = next(n for n in nt.nodes if n.type == 'BSDF_PRINCIPLED')
    vc = nt.nodes.new('ShaderNodeVertexColor')
    vc.layer_name = "Col"
    nt.links.new(vc.outputs['Color'], bsdf.inputs['Base Color'])
    bsdf.inputs['Roughness'].default_value = 0.85
    dst.data.materials.append(m)
    src.hide_viewport = src.hide_render = True
    return dst, open_edges


def seeds():
    extra = []
    for i in range(0, 18, 2):  # la coda, a tratti
        a = 7.75 - i * 0.24
        extra.append((math.cos(a) * 0.93, 0.05 + math.sin(a) * 0.93, 0.76))
    extra += [(0, 0.08, 1.5), (0, 0.04, 1.8), (0, 0.0, 2.05), (0, -0.24, 2.42), (0, -0.54, 2.32), (0, -0.48, 2.18)]
    for sx in (-1, 1):
        extra += [(sx * 0.27, 0.03, 2.87), (sx * 0.62, 0.6, 2.05), (sx * 0.85, 0.6, 1.6), (sx * 0.75, 0.55, 1.2), (sx * 0.31, -0.22, 0.9),
                  (sx * 0.38, 0.38, 0.86), (sx * 0.2, 0.25, 1.1)]
    return extra


if __name__ == "__main__" or True:
    statua, open_edges = build()
    ns = {}
    exec(open(os.path.join(HERE, "fracture.py"), encoding="utf-8").read(), ns)
    n, nb, na = ns["fracture"]("statua", os.path.join(ROOT, "assets", "models", "statua.frac"), seeds(), count=80)
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(HERE, "statua.blend"), copy=True)
    print("statua: lati aperti", open_edges, "| frammenti", n, "legami", nb, "ancorati", na)
