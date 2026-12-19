"""Launch teleop joystick, joy_to_mavros, bt_runner, dan detektor vision."""
from simple_launch import SimpleLauncher

sl = SimpleLauncher()

# dev dipertahankan hanya untuk kompatibilitas argumen lama; joy_node ROS 2
# Jazzy (SDL2) memakai device_id / device_name.
sl.declare_arg('dev', default_value='/dev/input/js0')
sl.declare_arg('device_id', default_value='0')
sl.declare_arg('device_name', default_value='')
sl.declare_arg('deadzone', default_value='0.08')
sl.declare_arg('use_sim_time', default_value='false')

# Slow mode (toggle D-pad kanan)
sl.declare_arg('slow_scale', default_value='0.3')

# Mode AUTONOMOUS (LT/RT -> reset pose Gazebo -> arm)
# Xbox 360: LT = axis 2, RT = axis 5 (+1 lepas, -1 ditekan).
sl.declare_arg('axis_lt', default_value='2')
sl.declare_arg('axis_rt', default_value='5')
sl.declare_arg('rt_threshold', default_value='-0.5')
# Tombol A selalu keluar AUTO; btn_exit hanya tombol keluar tambahan (-1 = nonaktif).
sl.declare_arg('btn_mode_manual', default_value='0')
sl.declare_arg('btn_exit', default_value='-1')
sl.declare_arg('settle_time', default_value='3.0')
sl.declare_arg('gz_world', default_value='kolam')
sl.declare_arg('gz_model', default_value='vaquita')
sl.declare_arg('initial_x', default_value='0.0')
sl.declare_arg('initial_y', default_value='0.0')
sl.declare_arg('initial_z', default_value='-0.2')
sl.declare_arg('initial_yaw', default_value='0.0')

# Behavior tree + vision
sl.declare_arg('start_bt', default_value='true')
sl.declare_arg('tree_id', default_value='MisiAuto')
sl.declare_arg('start_vision', default_value='true')
sl.declare_arg(
    'require_armed', default_value='true',
    description='BT hanya mulai setelah /mavros/state armed=true')


def launch_setup():
    sl.node(
        package='joy',
        executable='joy_node',
        name='joy_node',
        parameters=[{
            'device_id': sl.arg('device_id'),
            'device_name': sl.arg('device_name'),
            'deadzone': sl.arg('deadzone'),
            'autorepeat_rate': 20.0,
            'use_sim_time': sl.arg('use_sim_time'),
        }],
    )

    sl.node(
        package='banyu_description',
        executable='joy_to_mavros.py',
        name='joy_to_mavros',
        parameters=[{
            'deadzone': sl.arg('deadzone'),
            'use_sim_time': sl.arg('use_sim_time'),
            'slow_scale': sl.arg('slow_scale'),
            'axis_lt': sl.arg('axis_lt'),
            'axis_rt': sl.arg('axis_rt'),
            'rt_threshold': sl.arg('rt_threshold'),
            'btn_mode_manual': sl.arg('btn_mode_manual'),
            'btn_exit': sl.arg('btn_exit'),
            'settle_time': sl.arg('settle_time'),
            'gz_world': sl.arg('gz_world'),
            'gz_model': sl.arg('gz_model'),
            'initial_x': sl.arg('initial_x'),
            'initial_y': sl.arg('initial_y'),
            'initial_z': sl.arg('initial_z'),
            'initial_yaw': sl.arg('initial_yaw'),
        }],
    )

    # Parameter bersama untuk bt_runner, qr_detector, dan letter_detector.
    bt_params = sl.find('banyu_bt', 'bt_params.yaml', 'config')

    if sl.arg('start_bt'):
        sl.node(
            package='banyu_bt',
            executable='bt_runner',
            name='bt_runner',
            parameters=[bt_params, {
                'tree_id': sl.arg('tree_id'),
                'require_armed': sl.arg('require_armed'),
                'use_sim_time': sl.arg('use_sim_time'),
            }],
        )

    if sl.arg('start_vision'):
        sl.node(
            package='banyu_vision',
            executable='qr_detection',
            name='qr_detector',
            parameters=[bt_params, {
                'use_sim_time': sl.arg('use_sim_time'),
            }],
        )

        sl.node(
            package='banyu_vision',
            executable='letter_detection',
            name='letter_detector',
            parameters=[bt_params, {
                'use_sim_time': sl.arg('use_sim_time'),
            }],
        )

        sl.node(
            package='banyu_vision',
            executable='pipe_detection',
            name='pipe_detector',
            parameters=[bt_params, {
                'use_sim_time': sl.arg('use_sim_time'),
            }],
        )

    return sl.launch_description()


generate_launch_description = sl.launch_description(opaque_function=launch_setup)
