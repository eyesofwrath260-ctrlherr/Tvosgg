extends Node3D

const CHIMP = preload("res://assets/pink_baby_chimp.glb")
const MANOR = preload("res://assets/pink-manor.glb")
const MIRROR_ILLUSION = preload("res://illusion_kit/godot/mirror_room_illusion.gd")
const HALL_TRAP = preload("res://illusion_kit/godot/mansion_hallway_trap.gd")
const ENDLESS_HALL = preload("res://illusion_kit/godot/endless_under_mansion_hallway.gd")

func _ready() -> void:
    var openxr := XRServer.find_interface("OpenXR")
    if openxr and openxr.initialize():
        get_viewport().use_xr = true
    else:
        push_warning("OpenXR runtime not detected; scene will remain in desktop preview.")
    _make_environment()
    _make_forest()
    _make_manor()
    _make_player_rig()
    _make_ambience()
    _make_title_marker()

func _make_environment() -> void:
    var env := Environment.new()
    env.background_mode = Environment.BG_SKY
    var sky := Sky.new()
    var mat := ProceduralSkyMaterial.new()
    mat.sky_top_color = Color("#392444")
    mat.sky_horizon_color = Color("#d89ab7")
    mat.ground_bottom_color = Color("#17121d")
    mat.ground_horizon_color = Color("#65445e")
    mat.sun_angle_max = 18.0
    mat.energy_multiplier = 0.75
    sky.sky_material = mat
    env.sky = sky
    env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
    env.ambient_light_color = Color("#b88aa8")
    env.ambient_light_energy = 0.55
    env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
    env.fog_enabled = true
    env.fog_light_color = Color("#b88aa8")
    env.fog_density = 0.012
    env.volumetric_fog_enabled = true
    env.volumetric_fog_density = 0.025
    env.glow_enabled = true
    env.glow_intensity = 0.35
    var world := WorldEnvironment.new()
    world.environment = env
    add_child(world)
    var moon := DirectionalLight3D.new()
    moon.rotation_degrees = Vector3(-42, -28, 0)
    moon.light_color = Color("#d8b7ff")
    moon.light_energy = 0.7
    moon.shadow_enabled = true
    add_child(moon)

func _make_forest() -> void:
    var ground := MeshInstance3D.new()
    var plane := PlaneMesh.new()
    plane.size = Vector2(240, 240)
    ground.mesh = plane
    ground.position.y = -0.15
    var gm := StandardMaterial3D.new()
    gm.albedo_color = Color("#28202b")
    gm.roughness = 1.0
    ground.material_override = gm
    add_child(ground)
    var rng := RandomNumberGenerator.new()
    rng.randomize()
    for i in range(95):
        var x := rng.randf_range(-95, 95)
        var z := rng.randf_range(-95, 95)
        if abs(x) < 23 and abs(z) < 25:
            continue
        _make_dead_tree(Vector3(x, 0, z), rng.randf_range(0.7, 1.7), rng)
    for i in range(90):
        var x := rng.randf_range(-75, 75)
        var z := rng.randf_range(-75, 75)
        if abs(x) < 18 and abs(z) < 20: continue
        _make_mushroom(Vector3(x, 0, z), rng.randf_range(0.45, 1.2))
    _make_fireflies()

func _make_dead_tree(pos: Vector3, scale: float, rng: RandomNumberGenerator) -> void:
    var trunk := _blob(Vector3(0, 2.0, 0), Vector3(0.42, 2.5, 0.42), Color("#55404b"))
    trunk.position = pos
    trunk.scale = Vector3.ONE * scale
    add_child(trunk)
    for b in range(4):
        var branch := _blob(Vector3(0, 0, 0), Vector3(0.16, rng.randf_range(1.2, 2.3), 0.18), Color("#70505d"))
        branch.position = pos + Vector3(rng.randf_range(-0.5,0.5), rng.randf_range(2.0,3.5), rng.randf_range(-0.5,0.5))*scale
        branch.rotation_degrees = Vector3(rng.randf_range(-25,25), rng.randf_range(0,360), rng.randf_range(-65,65))
        branch.scale = Vector3.ONE * scale
        add_child(branch)
        var pod := _blob(Vector3.ZERO, Vector3(0.32,0.24,0.3), Color("#92717a"))
        pod.position = branch.position + Vector3(0, rng.randf_range(0.5,1.3), 0)
        pod.scale = Vector3.ONE * scale
        add_child(pod)

func _make_mushroom(pos: Vector3, s: float) -> void:
    var stem := _blob(Vector3(0,0.35,0), Vector3(0.16,0.4,0.16), Color("#e6c4d3"))
    stem.position = pos; stem.scale = Vector3.ONE*s; add_child(stem)
    var cap := _blob(Vector3(0,0.65,0), Vector3(0.5,0.22,0.5), Color("#c76e9e"))
    cap.position = pos; cap.scale = Vector3.ONE*s; add_child(cap)

func _make_manor() -> void:
    # The supplied model is a single-storey manor shell. Three aligned storeys
    # are created by stacking matching copies; add interior props per floor later.
    for floor in range(3):
        var level := MANOR.instantiate()
        level.name = "Manor_Floor_%d" % (floor + 1)
        level.scale = Vector3(0.42, 1.0, 0.42)
        level.position = Vector3(0, floor * 4.25, 0)
        add_child(level)
    var balcony := _box(Vector3(15,0.35,1.2), Color("#9c4e78"))
    balcony.position = Vector3(0, 4.2, 8.1)
    add_child(balcony)
    var top_light := OmniLight3D.new()
    top_light.position = Vector3(0, 12.0, 0)
    top_light.light_color = Color("#ff9acb")
    top_light.light_energy = 3.2
    top_light.omni_range = 20
    add_child(top_light)

func _make_player_rig() -> void:
    var origin := XROrigin3D.new()
    origin.name = "XROrigin3D"
    origin.set_script(load("res://scripts/gorilla_locomotion.gd"))
    origin.position = Vector3(0, 0.1, 25)
    add_child(origin)
    var camera := XRCamera3D.new()
    camera.name = "XRCamera3D"
    camera.position.y = 1.65
    origin.add_child(camera)
    var left := XRController3D.new()
    left.name = "LeftHand"
    left.tracker = "left_hand"
    origin.add_child(left)
    var right := XRController3D.new()
    right.name = "RightHand"
    right.tracker = "right_hand"
    origin.add_child(right)
    var avatar := CHIMP.instantiate()
    avatar.name = "PuffyChimpAvatar"
    avatar.scale = Vector3(0.34,0.34,0.34)
    avatar.position = Vector3(0,-1.05,-0.45)
    origin.add_child(avatar)
    var floor := StaticBody3D.new()
    floor.position = Vector3(0,-0.3,25)
    var cs := CollisionShape3D.new()
    var shape := BoxShape3D.new()
    shape.size = Vector3(3,0.5,3)
    cs.shape = shape
    floor.add_child(cs)
    add_child(floor)

func _make_ambience() -> void:
    var particles := GPUParticles3D.new()
    particles.name = "DreamDust"
    particles.amount = 140
    particles.lifetime = 12.0
    particles.position = Vector3(0,5,0)
    particles.visibility_aabb = AABB(Vector3(-100,-5,-100),Vector3(200,30,200))
    var pm := ParticleProcessMaterial.new()
    pm.direction = Vector3(0,0.2,0)
    pm.spread = 180
    pm.initial_velocity_min = 0.05
    pm.initial_velocity_max = 0.35
    pm.gravity = Vector3(0,-0.02,0)
    pm.scale_min = 0.025
    pm.scale_max = 0.08
    pm.color = Color("#ffd0e8")
    particles.process_material = pm
    var mesh := SphereMesh.new()
    mesh.radius = 0.035
    mesh.height = 0.07
    particles.draw_pass_1 = mesh
    add_child(particles)

func _make_fireflies() -> void:
    var rng := RandomNumberGenerator.new()
    rng.randomize()
    for i in range(28):
        var light := OmniLight3D.new()
        light.position = Vector3(rng.randf_range(-65,65), rng.randf_range(0.5,4), rng.randf_range(-65,65))
        light.light_color = Color("#ffc0e4")
        light.light_energy = 0.25
        light.omni_range = 2.4
        add_child(light)

func _make_title_marker() -> void:
    var light := OmniLight3D.new()
    light.position = Vector3(0,3,19)
    light.light_color = Color("#ff78bd")
    light.light_energy = 2.5
    light.omni_range = 8
    add_child(light)

func _blob(pos: Vector3, size: Vector3, color: Color) -> MeshInstance3D:
    var node := MeshInstance3D.new()
    var mesh := SphereMesh.new()
    mesh.radius = 1.0
    mesh.height = 2.0
    node.mesh = mesh
    node.position = pos
    node.scale = size
    var mat := StandardMaterial3D.new()
    mat.albedo_color = color
    mat.roughness = 0.95
    node.material_override = mat
    return node

func _box(size: Vector3, color: Color) -> MeshInstance3D:
    var node := MeshInstance3D.new()
    var mesh := BoxMesh.new()
    mesh.size = size
    node.mesh = mesh
    var mat := StandardMaterial3D.new()
    mat.albedo_color = color
    node.material_override = mat
    return node
