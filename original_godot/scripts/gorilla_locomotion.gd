extends XROrigin3D
## Starter arm-swing locomotion scaffold. Tune controller grip thresholds and
## collision handling on the target headset before production use.
@export var push_strength := 2.8
@export var max_speed := 5.0
var velocity := Vector3.ZERO
var previous_left := Vector3.ZERO
var previous_right := Vector3.ZERO

func _physics_process(delta: float) -> void:
    var left := get_node_or_null("LeftHand") as XRController3D
    var right := get_node_or_null("RightHand") as XRController3D
    if left == null or right == null: return
    var lp := left.global_position
    var rp := right.global_position
    var movement := Vector3.ZERO
    if previous_left != Vector3.ZERO:
        movement += (previous_left - lp)
    if previous_right != Vector3.ZERO:
        movement += (previous_right - rp)
    movement.y = 0
    velocity += movement * push_strength / max(delta, 0.001)
    velocity = velocity.limit_length(max_speed)
    position += velocity * delta
    velocity = velocity.move_toward(Vector3.ZERO, 4.5 * delta)
    previous_left = lp
    previous_right = rp
