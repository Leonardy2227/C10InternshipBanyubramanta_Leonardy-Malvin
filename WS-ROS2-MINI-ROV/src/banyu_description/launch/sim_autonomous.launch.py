import os
import math
from ament_index_python.packages import get_package_share_directory
from launch.actions import ExecuteProcess
from launch.substitutions import Command
from launch_ros.parameter_descriptions import ParameterValue
from simple_launch import SimpleLauncher

# 1. Inisialisasi object SimpleLauncher
sl = SimpleLauncher()

# 2. Deklarasi argumen di luar launch_setup
sl.declare_arg('world', default_value=sl.find('banyu_description', 'world.sdf', 'worlds'))
sl.declare_arg('use_sim_time', default_value='true')
# JPEG mirrors of the camera topics, for rosbag/labelling and for parity with the pool stack.
sl.declare_arg('compressed', default_value='true')
# target_wall: Sisi dinding tempat payload tergantung (A: Timur, B: Selatan, C: Utara, D: Barat)
sl.declare_arg('target_wall', default_value='D', choices=['A', 'B', 'C', 'D'])
# ArduSub SITL is part of the sim, not the companion stack: it is the vehicle.
sl.declare_arg('sitl', default_value='true')

def launch_setup():
    # --- SETUP GZ_SIM_RESOURCE_PATH & GZ_SIM_SYSTEM_PLUGIN_PATH ---
    pkg_share_path = get_package_share_directory('banyu_description')
    workspace_path = os.path.dirname(pkg_share_path)
    
    gz_resource_path = os.environ.get('GZ_SIM_RESOURCE_PATH', '')
    if workspace_path not in gz_resource_path:
        os.environ['GZ_SIM_RESOURCE_PATH'] = f"{workspace_path}:{gz_resource_path}".strip(':')

    ardupilot_gazebo_path = os.path.expanduser('~/ardupilot_gazebo/build')
    gz_plugin_path = os.environ.get('GZ_SIM_SYSTEM_PLUGIN_PATH', '')
    if os.path.exists(ardupilot_gazebo_path) and ardupilot_gazebo_path not in gz_plugin_path:
        os.environ['GZ_SIM_SYSTEM_PLUGIN_PATH'] = f"{ardupilot_gazebo_path}:{gz_plugin_path}".strip(':')
    # ------------------------------------------------

    # Jalankan Gazebo (-r = langsung running agar /clock terbit).
    os.environ.setdefault('GZ_VERSION', 'harmonic')
    sl.gz_launch(sl.arg('world'), '-r')

    # Bridge topik kamera, clock, pose, servo, dan suction antara Gazebo dan ROS 2.
    bridge_args = [
        '/camera_front/image_raw@sensor_msgs/msg/Image[gz.msgs.Image',
        '/camera_bottom/image_raw@sensor_msgs/msg/Image[gz.msgs.Image',
        '/clock@rosgraph_msgs/msg/Clock[gz.msgs.Clock',
        '/model/vaquita/pose@tf2_msgs/msg/TFMessage[gz.msgs.Pose_V',
        '/model/payload/pose@tf2_msgs/msg/TFMessage[gz.msgs.Pose_V',
        '/model/vaquita/servo_cmd@std_msgs/msg/Float64]gz.msgs.Double',
        '/model/vaquita/gripper_tilt_cmd@std_msgs/msg/Float64]gz.msgs.Double',
        '/model/vaquita/suction_attach@std_msgs/msg/Empty]gz.msgs.Empty',
        '/model/vaquita/suction_detach@std_msgs/msg/Empty]gz.msgs.Empty',
        '/model/vaquita/suction_attach_internal@std_msgs/msg/Empty]gz.msgs.Empty',
        '/model/vaquita/suction_detach_internal@std_msgs/msg/Empty]gz.msgs.Empty'
    ]

    sl.node(
        package='ros_gz_bridge',
        executable='parameter_bridge',
        name='ros_gz_bridge',
        arguments=bridge_args,
        remappings=[
            ('/camera_front/image_raw', '/front_camera/image_raw'),
            ('/camera_bottom/image_raw', '/bottom_camera/image_raw'),
        ],
        parameters=[{'use_sim_time': sl.arg('use_sim_time')}]
    )

    # Mirror kamera terkompresi (JPEG) untuk kompatibilitas detector/rosbag.
    if str(sl.arg('compressed')).lower() == 'true':
        for cam in ('front', 'bottom'):
            sl.node('image_transport', 'republish', name=f'{cam}_camera_compressed',
                    arguments=['raw', 'compressed'],
                    remappings=[
                        ('in', f'/{cam}_camera/image_raw'),
                        ('out/compressed', f'/{cam}_camera/image_raw/compressed'),
                    ],
                    parameters=[{'use_sim_time': sl.arg('use_sim_time')}])

    # 4. Spawn Kolam KKI (Dasar kolam di Z=-0.9, Permukaan air di Z=0.0)
    sl.node('ros_gz_sim', 'create', name='spawn_kolam',
            arguments=[
                '-file', sl.find('banyu_description', 'kolam_kki.sdf', 'urdf'),
                '-name', 'kolam', 
                '-x', '0', '-y', '0', '-z', '-0.9'
            ])

    # Normal arah masuk dari masing-masing dinding ke tengah kolam.
    pi = math.pi
    inward = {
        'A': (-1.0, 0.0),   # Pipa 0 / Dinding Timur (+X)
        'B': (0.0, 1.0),    # Pipa 1 / Dinding Selatan (-Y)
        'C': (0.0, -1.0),   # Pipa 2 / Dinding Utara (+Y)
        'D': (1.0, 0.0),    # Pipa 3 / Dinding Barat (-X)
    }

    # Dimensi pipa hook & lubang gantungan payload (meter).
    PIPE_DIST = 2.45
    HOOK_Z = -0.45
    HOOK_R = 0.0125
    HOLE_LOCAL = (0.003, 0.0, 0.030)
    HOLE_R = 0.015
    HOLE_SAG = HOLE_R - HOOK_R
    HOOK_OUT = 0.005
    ROV_STANDOFF = 0.45
    ROV_Z = -0.12

    for i, side in enumerate(('A', 'B', 'C', 'D')):
        nx, ny = inward[side]
        sl.node('ros_gz_sim', 'create', name=f'spawn_pipa_{i}',
                arguments=[
                    '-file', sl.find('banyu_description', 'comp_pipe.sdf', 'urdf'),
                    '-name', f'pipa_{i}',
                    '-x', str(-PIPE_DIST * nx), '-y', str(-PIPE_DIST * ny), '-z', str(HOOK_Z),
                    '-R', '0', '-P', '0', '-Y', str(math.atan2(ny, nx) + pi / 2)
                ])

    # 6. Poses for the target wall.
    target = str(sl.arg('target_wall'))
    nx, ny = inward[target]
    inward_yaw = math.atan2(ny, nx)

    # Hitung pose payload di ujung pipa hook dan pose ROV menghadap dinding.
    hole = (-PIPE_DIST * nx + HOOK_OUT * nx,
            -PIPE_DIST * ny + HOOK_OUT * ny,
            HOOK_Z - HOLE_SAG)
    payload = {
        'x': hole[0] - HOLE_LOCAL[0] * nx,
        'y': hole[1] - HOLE_LOCAL[0] * ny,
        'z': hole[2] - HOLE_LOCAL[2],
        'R': 0.0, 'P': 0.0, 'Y': inward_yaw,
    }
    rov = {
        'x': (-PIPE_DIST + ROV_STANDOFF) * nx,
        'y': (-PIPE_DIST + ROV_STANDOFF) * ny,
        'z': ROV_Z,
        'R': 0.0, 'P': 0.0, 'Y': inward_yaw + pi,   # stood off inboard, looking back at the wall
    }

    # 7. Spawn Payload Terpasang / Ngehook pada Ujung Pipa Dinding
    sl.node('ros_gz_sim', 'create', name='spawn_payload_hook',
            arguments=[
                '-file', sl.find('banyu_description', 'payload.sdf', 'urdf'),
                '-name', 'payload',
                '-x', str(payload['x']), '-y', str(payload['y']), '-z', str(payload['z']),
                '-R', str(payload['R']), '-P', str(payload['P']), '-Y', str(payload['Y'])
            ])

    # Spawn the backdrop directly below the computed payload pose.
    sl.node('ros_gz_sim', 'create', name='spawn_backdrop_hitam',
            arguments=[
                '-file', sl.find('banyu_description', 'backdrop_hitam.sdf', 'urdf'),
                '-name', 'backdrop_hitam',
                '-x', str(payload['x']), '-y', str(payload['y']),
                '-z', str(payload['z'] - 0.10),
                '-R', '0', '-P', '0', '-Y', str(payload['Y'])
            ])

    # Spawn ROV (wajib ParameterValue(str) untuk output xacro).
    urdf_xacro = Command(['xacro ', sl.find('banyu_description', 'vaquita.xacro', 'urdf')])
    sl.node('robot_state_publisher', name='robot_state_publisher',
            parameters=[{'robot_description': ParameterValue(urdf_xacro, value_type=str)}])
    sl.node('ros_gz_sim', 'create', name='ROV_KKI',
            arguments=[
                '-topic', 'robot_description',
                '-name', 'vaquita',
                '-x', str(rov['x']), '-y', str(rov['y']), '-z', str(rov['z']),
                '-R', str(rov['R']), '-P', str(rov['P']), '-Y', str(rov['Y'])
            ])

    # gz-sim 8 DetachableJoint auto-attaches on load and gz transport does not latch,
    # so a one-shot detach races the plugin's subscribe. sim_suction_manager retries it
    # (20x @ 0.2s) and also owns the GRIP->attach the mission needs later.
    sl.node('banyu_description', 'sim_suction_manager.py', name='sim_suction_manager')

    # Jalankan ArduSub SITL dengan frame vectored 6-thruster (port UDP 9002/9003).
    if str(sl.arg('sitl')).lower() != 'true':
        return sl.launch_description()

    sitl = os.path.expanduser('~/ardupilot/Tools/autotest/sim_vehicle.py')
    if not os.path.exists(sitl):
        print('[sim_autonomous.launch] %s not found, skipping SITL' % sitl)
        return sl.launch_description()

    sl.add_action(ExecuteProcess(
        cmd=[sitl, '-v', 'ArduSub', '-f', 'vectored', '--model', 'JSON',
             '--no-mavproxy', '-w',
             '--add-param-file=' + os.path.join(pkg_share_path, 'config', 'banyu_ardusub.parm')],
        output='screen'))

    return sl.launch_description()

generate_launch_description = sl.launch_description(opaque_function=launch_setup)
