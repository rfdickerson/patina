extends Camera3D

# The overview is an orthographic model study. The detail views use
# perspective, so their eye positions can sit in front of or inside the garage.
var pivot := Vector3.ZERO
var heading := 0.0
var elevation := 0.0
var radius := 48.0
var lens := 38.0
var zoom := 1.0

func _ready() -> void:
    get_viewport().size_changed.connect(frame)
    show_view(1)

func show_view(number: int) -> void:
    match number:
        1:
            projection = PROJECTION_ORTHOGONAL
            pivot = Vector3(0, 2.6, 0)
            heading = deg_to_rad(30.0)
            elevation = deg_to_rad(20.0)
            radius = 48.0
        2: # Open service bay, just above eye level
            detail(Vector3(6.44, 1.91, 4.68), Vector3(5.45, 1.948, -3.70), 39.5)
        3: # At the lift, looking diagonally across to the workbench
            detail(Vector3(7.17, 2.12, -1.37), Vector3(4.84, 1.61, -4.77), 64.0)
        4: # Through the glass of the closed door
            detail(Vector3(1.05, 1.875, 2.96), Vector3(2.07, 1.61, -3.74), 42.4)
        5: # Tool board and vise
            detail(Vector3(5.58, 2.04, -3.48), Vector3(5.944, 1.96, -6.88), 53.0)
        6: # Oil marks between the tire paths at the two service doors
            detail(Vector3(10.9, 6.7, 10.3), Vector3(4.05, 1.65, 0.85), 46.2)
        7: # Surface grain and oil at the open bay
            detail(Vector3(6.6, 1.9, 2.65), Vector3(5.92, 0.21, 1.41), 43.0)
        _:
            return
    zoom = 1.0
    frame()

func detail(eye: Vector3, target: Vector3, angle: float) -> void:
    projection = PROJECTION_PERSPECTIVE
    pivot = target
    var offset := eye - pivot
    radius = offset.length()
    heading = atan2(offset.x, offset.z)
    elevation = asin(offset.y / radius)
    lens = angle

func frame() -> void:
    var view := get_viewport().get_visible_rect().size
    if view.x <= 0 or view.y <= 0:
        return
    if projection == PROJECTION_ORTHOGONAL:
        size = maxf(18.5, 30.4 * view.y / view.x) * zoom
    else:
        # Zoom the lens in tight spaces without moving through the walls.
        var half_height := tan(deg_to_rad(lens * 0.5)) * maxf(1.0, 1.36 * view.y / view.x)
        fov = clampf(rad_to_deg(2.0 * atan(half_height * zoom)), 5.0, 115.0)
    var eye := Vector3(sin(heading) * cos(elevation), sin(elevation), cos(heading) * cos(elevation))
    look_at_from_position(pivot + eye * radius, pivot)

func _unhandled_input(event: InputEvent) -> void:
    if event is InputEventKey and event.pressed and not event.echo:
        match event.keycode:
            KEY_1, KEY_KP_1, KEY_R: show_view(1)
            KEY_2, KEY_KP_2: show_view(2)
            KEY_3, KEY_KP_3: show_view(3)
            KEY_4, KEY_KP_4: show_view(4)
            KEY_5, KEY_KP_5: show_view(5)
            KEY_6, KEY_KP_6: show_view(6)
            KEY_7, KEY_KP_7: show_view(7)
        return
    if event is InputEventMouseMotion:
        if event.button_mask & MOUSE_BUTTON_MASK_LEFT:
            heading -= event.relative.x * 0.007
            var minimum := 0.06 if projection == PROJECTION_ORTHOGONAL else -1.49
            elevation = clampf(elevation + event.relative.y * 0.007, minimum, 1.49)
        elif event.button_mask & (MOUSE_BUTTON_MASK_RIGHT | MOUSE_BUTTON_MASK_MIDDLE):
            var span := size if projection == PROJECTION_ORTHOGONAL else 2.0 * radius * tan(deg_to_rad(fov * 0.5))
            var units := span / maxf(1.0, get_viewport().get_visible_rect().size.y)
            pivot += (-basis.x * event.relative.x + basis.y * event.relative.y) * units
        else:
            return
    elif event is InputEventMouseButton and event.pressed:
        match event.button_index:
            MOUSE_BUTTON_WHEEL_UP: zoom = maxf(zoom * 0.86, 0.10)
            MOUSE_BUTTON_WHEEL_DOWN: zoom = minf(zoom / 0.86, 2.0)
            MOUSE_BUTTON_LEFT:
                if event.double_click:
                    show_view(1)
                return
            _: return
    else:
        return
    frame()
