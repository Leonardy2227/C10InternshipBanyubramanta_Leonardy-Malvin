import os
import math
from ament_index_python.packages import get_package_share_directory
from simple_launch import SimpleLauncher
from launch.substitutions import Command
from launch_ros.parameter_descriptions import ParameterValue

# 1. Inisialisasi object SimpleLauncher
sl = SimpleLauncher()

# 2. Deklarasi argumen di luar launch_setup
sl.declare_arg('world', default_value=sl.find('banyu_description', 'world.sdf', 'worlds'))
sl.declare_arg('use_sim_time', default_value='true')
# JPEG mirrors of the camera topics, for rosbag/labelling and for parity with the pool stack.
sl.declare_arg('compressed', default_value='true')
# mission: '1' untuk dasar kolam (teleop/random), '5' atau 'autonomous' untuk mode otonom di hook
sl.declare_arg('mission', default_value='1', choices=['1', '5', 'autonomous'])
# target_wall: Sisi dinding tempat payload tergantung (A: Timur, B: Selatan, C: Utara, D: Barat)
sl.declare_arg('target_wall', default_value='D', choices=['A', 'B', 'C', 'D'])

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

    # ROS-Gazebo Bridge Node
    bridge_args = [
        '/camera_front/image_raw@sensor_msgs/msg/Image[gz.msgs.Image',
        '/camera_bottom/image_raw@sensor_msgs/msg/Image[gz.msgs.Image',
        '/clock@rosgraph_msgs/msg/Clock[gz.msgs.Clock',
        '/world/kolam/dynamic_pose/info@tf2_msgs/msg/TFMessage[gz.msgs.Pose_V',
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
            ('/world/kolam/dynamic_pose/info', '/gazebo/dynamic_pose/info'),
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

    # 5. Spawn 4 Pipa Hook di 4 sisi dinding kolam (Ketinggian Z=-0.45 m)
    pi = math.pi
    koor_pipa = [
        (2.45, 0.0, pi),   # Pipa 0 / Dinding A (Timur / +X)
        (0.0, -2.45, pi/2),      # Pipa 1 / Dinding B (Selatan / -Y)
        (0.0, 2.45, -pi/2),      # Pipa 2 / Dinding C (Utara / +Y)
        (-2.45, 0.0, 0)     # Pipa 3 / Dinding D (Barat / -X)
    ]

    for i in range(4):
        sl.node('ros_gz_sim', 'create', name=f'spawn_pipa_{i}',
                arguments=[
                    '-file', sl.find('banyu_description', 'comp_pipe.sdf', 'urdf'),
                    '-name', f'pipa_{i}',
                    '-x', str(koor_pipa[i][0]), '-y', str(koor_pipa[i][1]), '-z', '-0.45',
                    '-R', '0', '-P', '0', '-Y', str(koor_pipa[i][2])
                ])

    # 6. Konfigurasi Spawn Payload & ROV berdasarkan Misi
    wall_configs = {
        'A': {  # Dinding Timur (+X)
            'payload': {'x': 2.401810, 'y': 0.005785, 'z': -0.457689, 'R': -0.162566, 'P': -1.089390, 'Y': 3.111171},
            'rov':     {'x': 2.15,   'y': 0.0,    'z': -0.12,  'R': 0.0, 'P': 0.0, 'Y': 0.0}
        },
        'B': {  # Dinding Selatan (-Y)
            'payload': {'x': 0.005785, 'y': -2.401810, 'z': -0.457689, 'R': -0.162566, 'P': -1.089390, 'Y': 1.540375},
            'rov':     {'x': 0.0,    'y': -2.15,   'z': -0.12,  'R': 0.0, 'P': 0.0, 'Y': -pi/2}
        },
        'C': {  # Dinding Utara (+Y)
            'payload': {'x': -0.005785, 'y': 2.401810, 'z': -0.457689, 'R': -0.162566, 'P': -1.089390, 'Y': -1.601218},
            'rov':     {'x': 0.0,     'y': 2.15,   'z': -0.12,  'R': 0.0, 'P': 0.0, 'Y': pi/2}
        },
        'D': {  # Dinding Barat (-X)
            'payload': {'x': -2.401810, 'y': -0.005785, 'z': -0.457689, 'R': -0.162566, 'P': -1.089390, 'Y': -0.030422},
            'rov':     {'x': -2.15,   'y': 0.0,     'z': -0.12,  'R': 0.0, 'P': 0.0, 'Y': pi}
        }
    }

    target = str(sl.arg('target_wall'))

    # Pemisahan Misi 1 vs Misi 5 (Autonomous)
    if str(sl.arg('mission')) in ['5', 'autonomous', 'auto']:
        cfg = wall_configs[target]
        payload_pose = dict(cfg['payload'])
        payload_args = [
            '-file', sl.find('banyu_description', 'payload.sdf', 'urdf'),
            '-name', 'payload',
            '-x', str(payload_pose['x']), '-y', str(payload_pose['y']), '-z', str(payload_pose['z']),
            '-R', str(payload_pose['R']), '-P', str(payload_pose['P']), '-Y', str(payload_pose['Y'])
        ]
        rov_args = [
            '-topic', 'robot_description',
            '-name', 'vaquita',
            '-x', str(cfg['rov']['x']), '-y', str(cfg['rov']['y']), '-z', str(cfg['rov']['z']),
            '-R', str(cfg['rov']['R']), '-P', str(cfg['rov']['P']), '-Y', str(cfg['rov']['Y'])
        ]
    else:
        # Misi 1: Payload di tengah lantai kolam, ROV di tengah perairan
        payload_pose = {
            'x': 0.0,
            'y': 0.0,
            'z': -0.95,
            'Y': 0.0,
        }
        payload_args = [
            '-file', sl.find('banyu_description', 'payload.sdf', 'urdf'),
            '-name', 'payload',
            '-x', str(payload_pose['x']), '-y', str(payload_pose['y']), '-z', str(payload_pose['z']),
            '-P', '-1.57'
        ]
        rov_args = [
            '-topic', 'robot_description',
            '-name', 'vaquita',
            '-x', '0', '-y', '0', '-z', '-0.2',
            '-R', '0', '-P', '0', '-Y', '0'
        ]

    # Spawn Payload
    sl.node('ros_gz_sim', 'create', name='spawn_payload', arguments=payload_args)

    # Spawn the backdrop directly below the selected payload pose.
    sl.node('ros_gz_sim', 'create', name='spawn_backdrop_hitam',
            arguments=[
                '-file', sl.find('banyu_description', 'backdrop_hitam.sdf', 'urdf'),
                '-name', 'backdrop_hitam',
                '-x', str(payload_pose['x']), '-y', str(payload_pose['y']),
                '-z', str(float(payload_pose['z'])),
                '-R', '1.57', '-P', '0', '-Y', str(payload_pose['Y'])
            ])

    # Spawn ROV (wajib ParameterValue(str) untuk output xacro).
    urdf_xacro = Command(['xacro ', sl.find('banyu_description', 'vaquita.xacro', 'urdf')])
    sl.node('robot_state_publisher', name='robot_state_publisher',
            parameters=[{'robot_description': ParameterValue(urdf_xacro, value_type=str)}])
    rov_spawn_node = sl.node('ros_gz_sim', 'create', name='ROV_KKI', arguments=rov_args)

    # Simulation logic manager (termasuk retry initial detach untuk gz-sim 8 DetachableJoint)
    sl.node('banyu_description', 'sim_suction_manager.py', name='sim_suction_manager')

    return sl.launch_description()

generate_launch_description = sl.launch_description(opaque_function=launch_setup)
